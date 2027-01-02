// The security service's side of Zirah Remote's second step (remote.h):
// setting it up for the program that began it, who it's asked of, each code
// once, and the locks on wrong numbers (one app's, and all apps' together);
// where the line over TCP is let in (W1); and the relay (W2): its setting's
// checks, its lookups, what the shell's door gets and says, the status, this
// computer's own key, and the line's rules in the app firewall, and in the
// kernel's through a relay (its scope, where it may go)
#include "../linerules.h"
#include "knock0913.h"
#include "../remote.h"
#include "remote0913.h"
#include "../secondstep.h"
#include "../../keyring/totp.h"
#include "../../shell/remoterelay.h"

#include <openssl/evp.h>

#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkInterface>
#include <QProcess>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>
#include <QUrlQuery>

#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>

namespace remotetests {
void setKeys(const QString &dir);
void setClock(qint64 t);
}

namespace {
const qint64 kStart = 2000000000;   // a clock of the test's own (step 66666666)

QString keyIdOf(const QByteArray &ed25519)
{
    return QString::fromLatin1(QCryptographicHash::hash(ed25519, QCryptographicHash::Sha256).left(8).toHex());
}

// RFC 8032's first Ed25519 test: its secret and its public key
const QByteArray kSeed = QByteArray::fromHex("9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60");
const QString kPublic = QStringLiteral("d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a");
const QString kRelayKey = QStringLiteral("3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c");

// This computer's keys as the line keeps them (keys.rs: ring's PKCS#8 v2, or v1)
QByteArray keysJson(const QByteArray &seed, const QByteArray &pub, bool v2 = true)
{
    QByteArray der = v2 ? QByteArray::fromHex("3053020101300506032b657004220420") : QByteArray::fromHex("302e020100300506032b657004220420");
    der += seed;
    if (v2) der += QByteArray::fromHex("a123032100") + pub;
    return QJsonDocument(QJsonObject{{"v", 1}, {"ed25519_pkcs8", QString::fromLatin1(der.toHex())}, {"mldsa_private", "00"}}).toJson(QJsonDocument::Compact);
}

QString whyNot(const QJsonObject &in)
{
    RemoteAccess::Relay r;
    return RemoteAccess::checkRelay(in, &r);
}

QByteArray keyFromLink(const QString &link)
{
    const QString secret = QUrlQuery(QUrl(link)).queryItemValue(QStringLiteral("secret"));
    keyring::SecureBytes b;
    if (!keyring::totp::base32Decode(secret, &b)) return {};
    return b.toByteArray();
}
}

class TestRemoteSecond : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    uint m_uid = 0;
    QString file() const { return m_dir.path() + u'/' + QString::number(m_uid) + QStringLiteral(".second"); }

    // Set up and confirmed at kStart: its key
    QByteArray setUp(RemoteAccess &r)
    {
        remotetests::setClock(kStart);
        QString link, typed;
        if (!r.beginSecondStep(m_uid, QStringLiteral(":1.10"), &link, &typed).isEmpty()) return {};
        const QByteArray key = keyFromLink(link);
        if (!r.confirmSecondStep(m_uid, QStringLiteral(":1.10"), secondstep::codeAt(key, kStart)).isEmpty()) return {};
        return key;
    }

private slots:
    void init()
    {
        QVERIFY(m_dir.isValid());
        remotetests::setKeys(m_dir.path());
        m_uid = getuid();
        QFile::remove(file());
        QFile::remove(m_dir.path() + u'/' + QString::number(m_uid) + QStringLiteral(".json"));
        remotetests::setClock(kStart);
    }

    void notSetUp()
    {
        RemoteAccess r;
        QCOMPARE(r.secondStep(m_uid).value(QLatin1String("set")).toBool(), false);
        QVERIFY(!r.secondStepAsked(m_uid, QStringLiteral("0011223344556677")));
        QCOMPARE(r.checkCode(m_uid, QStringLiteral("0011223344556677"), QStringLiteral("123456")), QStringLiteral("none"));
        QCOMPARE(r.setSecondStepRequire(m_uid, QStringLiteral("all")), QStringLiteral("Set up the second step first."));
    }

    void settingUp()
    {
        RemoteAccess r;
        remotetests::setClock(kStart);
        QString link, typed;
        QVERIFY(r.beginSecondStep(m_uid, QStringLiteral(":1.10"), &link, &typed).isEmpty());
        QVERIFY(link.startsWith(QLatin1String("otpauth://totp/")));
        const QByteArray key = keyFromLink(link);
        QCOMPARE(int(key.size()), int(secondstep::kKeyBytes));
        QCOMPARE(QString(typed).remove(u' ').toUpper(), keyring::totp::base32Encode(key).remove(u'=').toUpper());
        // Only the program that began it may confirm it, and nothing is saved before
        QCOMPARE(r.confirmSecondStep(m_uid, QStringLiteral(":1.99"), secondstep::codeAt(key, kStart)),
                 QStringLiteral("Something else began setting it up meanwhile. Set it up again."));
        QVERIFY(!QFile::exists(file()));
        QCOMPARE(r.confirmSecondStep(m_uid, QStringLiteral(":1.10"), QStringLiteral("000000") == secondstep::codeAt(key, kStart) ? QStringLiteral("111111") : QStringLiteral("000000")),
                 QStringLiteral("wrong"));
        QVERIFY(r.confirmSecondStep(m_uid, QStringLiteral(":1.10"), secondstep::codeAt(key, kStart)).isEmpty());
        // Saved once, root's own (here the test's), and asked of every app
        QVERIFY(QFile::exists(file()));
        QCOMPARE(QFileInfo(file()).permissions() & (QFileDevice::ReadGroup | QFileDevice::ReadOther | QFileDevice::WriteGroup | QFileDevice::WriteOther),
                 QFileDevice::Permissions());
        const QJsonObject s = r.secondStep(m_uid);
        QCOMPARE(s.value(QLatin1String("set")).toBool(), true);
        QCOMPARE(s.value(QLatin1String("require")).toString(), QStringLiteral("all"));
        QVERIFY(!s.contains(QLatin1String("key")));
        QVERIFY(r.secondStepAsked(m_uid, QStringLiteral("0011223344556677")));
        // The numbers that turned it on are used: not again
        QCOMPARE(r.checkCode(m_uid, QStringLiteral("0011223344556677"), secondstep::codeAt(key, kStart)), QStringLiteral("wrong"));
        // The secret is never in the settings; the last step used is
        const QJsonObject saved = r.saved();
        const QByteArray all = QJsonDocument(saved).toJson();
        QVERIFY(!all.contains(key.toHex()));
        QVERIFY(saved.value(QLatin1String("second")).toObject().value(QString::number(m_uid)).toObject().contains(QLatin1String("last")));
    }

    void setupTimesOutAndTenWrong()
    {
        RemoteAccess r;
        remotetests::setClock(kStart);
        QString link, typed;
        QVERIFY(r.beginSecondStep(m_uid, QStringLiteral(":1.10"), &link, &typed).isEmpty());
        const QByteArray key = keyFromLink(link);
        remotetests::setClock(kStart + 601);
        QCOMPARE(r.confirmSecondStep(m_uid, QStringLiteral(":1.10"), secondstep::codeAt(key, kStart + 601)),
                 QStringLiteral("That took longer than 10 minutes. Set it up again."));
        QVERIFY(!QFile::exists(file()));
        // Ten wrong ones drop it, even with the right ones after
        QVERIFY(r.beginSecondStep(m_uid, QStringLiteral(":1.10"), &link, &typed).isEmpty());
        const QByteArray key2 = keyFromLink(link);
        const QString right = secondstep::codeAt(key2, kStart + 601);
        const QString wrong = right == QLatin1String("000000") ? QStringLiteral("111111") : QStringLiteral("000000");
        for (int i = 0; i < 9; ++i) QCOMPARE(r.confirmSecondStep(m_uid, QStringLiteral(":1.10"), wrong), QStringLiteral("wrong"));
        QCOMPARE(r.confirmSecondStep(m_uid, QStringLiteral(":1.10"), wrong), QStringLiteral("Those numbers were wrong 10 times. Set it up again."));
        QCOMPARE(r.confirmSecondStep(m_uid, QStringLiteral(":1.10"), right), QStringLiteral("That took longer than 10 minutes. Set it up again."));
        QVERIFY(!QFile::exists(file()));
    }

    void eachCodeOnce()
    {
        RemoteAccess r;
        const QByteArray key = setUp(r);
        QVERIFY(!key.isEmpty());
        const QString app = QStringLiteral("aaaaaaaaaaaaaaaa");
        const qint64 t = kStart + 90;
        remotetests::setClock(t);
        QVERIFY(r.checkCode(m_uid, app, secondstep::codeAt(key, t)).isEmpty());
        QCOMPARE(r.checkCode(m_uid, app, secondstep::codeAt(key, t)), QStringLiteral("wrong"));
        // (the step before is older than the one used now: refused too)
        QCOMPARE(r.checkCode(m_uid, app, secondstep::codeAt(key, t - 30)), QStringLiteral("wrong"));
        // A new service reads the last step from its settings: still refused
        RemoteAccess again;
        again.load(r.saved());
        QCOMPARE(again.checkCode(m_uid, app, secondstep::codeAt(key, t)), QStringLiteral("wrong"));
        remotetests::setClock(t + 30);
        QVERIFY(again.checkCode(m_uid, app, secondstep::codeAt(key, t + 30)).isEmpty());
    }

    void oneAppLocked()
    {
        RemoteAccess r;
        const QByteArray key = setUp(r);
        QVERIFY(!key.isEmpty());
        const QString thief = QStringLiteral("1111111111111111"), owner = QStringLiteral("2222222222222222");
        qint64 t = kStart + 300;
        remotetests::setClock(t);
        const auto wrongAt = [&key](qint64 at) { return secondstep::codeAt(key, at) == QLatin1String("000000") ? QStringLiteral("111111") : QStringLiteral("000000"); };
        for (int i = 0; i < 10; ++i) QCOMPARE(r.checkCode(m_uid, thief, wrongAt(t)), QStringLiteral("wrong"));
        // Its own right numbers aren't taken now; the owner's other app's are
        QCOMPARE(r.checkCode(m_uid, thief, secondstep::codeAt(key, t)), QStringLiteral("too-many"));
        QVERIFY(r.checkCode(m_uid, owner, secondstep::codeAt(key, t)).isEmpty());
        // 10 minutes later it may try again; 10 more wrong ones lock it for 20
        t += 601;
        remotetests::setClock(t);
        for (int i = 0; i < 10; ++i) QCOMPARE(r.checkCode(m_uid, thief, wrongAt(t)), QStringLiteral("wrong"));
        remotetests::setClock(t + 15 * 60);
        QCOMPARE(r.checkCode(m_uid, thief, secondstep::codeAt(key, t + 15 * 60)), QStringLiteral("too-many"));
        // then 40, 80… a day at most
        t += 20 * 60 + 1;
        remotetests::setClock(t);
        for (int i = 0; i < 10; ++i) QCOMPARE(r.checkCode(m_uid, thief, wrongAt(t)), QStringLiteral("wrong"));
        remotetests::setClock(t + 39 * 60);
        QCOMPARE(r.checkCode(m_uid, thief, secondstep::codeAt(key, t + 39 * 60)), QStringLiteral("too-many"));
        for (int level = 3; level < 12; ++level) {
            const qint64 minutes = std::min<qint64>(10LL << std::min(level - 1, 8), 24 * 60);
            t += minutes * 60 + 1;
            remotetests::setClock(t);
            for (int i = 0; i < 10; ++i) QCOMPARE(r.checkCode(m_uid, thief, wrongAt(t)), QStringLiteral("wrong"));
        }
        remotetests::setClock(t + 24 * 3600 - 60);
        QCOMPARE(r.checkCode(m_uid, thief, secondstep::codeAt(key, t + 24 * 3600 - 60)), QStringLiteral("too-many"));
        // A day and it may type its numbers; right ones end its lock
        t += 24 * 3600 + 1;
        remotetests::setClock(t);
        QVERIFY(r.checkCode(m_uid, thief, secondstep::codeAt(key, t)).isEmpty());
        t += 30;
        remotetests::setClock(t);
        for (int i = 0; i < 9; ++i) QCOMPARE(r.checkCode(m_uid, thief, wrongAt(t)), QStringLiteral("wrong"));
        QVERIFY(r.checkCode(m_uid, thief, secondstep::codeAt(key, t)).isEmpty());
    }

    void slowGuessingCounts()
    {
        // One wrong a minute, forever: never more than 10 in any 10 minutes,
        // but the 10th within them still locks (counted over 10 minutes, not reset)
        RemoteAccess r;
        const QByteArray key = setUp(r);
        QVERIFY(!key.isEmpty());
        const QString app = QStringLiteral("3333333333333333");
        qint64 t = kStart + 600;
        int taken = 0;
        for (int minute = 0; minute < 24 * 60; ++minute, t += 60) {
            remotetests::setClock(t);
            const QString wrong = secondstep::codeAt(key, t) == QLatin1String("000000") ? QStringLiteral("111111") : QStringLiteral("000000");
            if (r.checkCode(m_uid, app, wrong) == QLatin1String("wrong")) ++taken;
        }
        // A day of it: the locks take most (10, 20, 40… minutes)
        QVERIFY2(taken < 120, qPrintable(QString::number(taken)));
    }

    void allAppsTogether()
    {
        RemoteAccess r;
        const QByteArray key = setUp(r);
        QVERIFY(!key.isEmpty());
        const qint64 t = kStart + 300;
        remotetests::setClock(t);
        const QString wrong = secondstep::codeAt(key, t) == QLatin1String("000000") ? QStringLiteral("111111") : QStringLiteral("000000");
        // 20 wrong from ten apps, two each: none of anyone's taken
        for (int a = 0; a < 10; ++a)
            for (int i = 0; i < 2; ++i) QCOMPARE(r.checkCode(m_uid, QStringLiteral("44444444444444%1").arg(a, 2, 10, QChar(u'0')), wrong), QStringLiteral("wrong"));
        QCOMPARE(r.checkCode(m_uid, QStringLiteral("5555555555555555"), secondstep::codeAt(key, t)), QStringLiteral("too-many"));
        remotetests::setClock(t + 601);
        QVERIFY(r.checkCode(m_uid, QStringLiteral("5555555555555555"), secondstep::codeAt(key, t + 601)).isEmpty());
    }

    void askedOfWhom()
    {
        const QByteArray oldKey(32, '\x01'), newKey(32, '\x02');
        RemoteAccess r;
        remotetests::setClock(kStart);
        const QJsonArray apps{QJsonObject{{"ed25519", QString::fromLatin1(oldKey.toHex())}, {"since", kStart - 40LL * 24 * 3600}},
                              QJsonObject{{"ed25519", QString::fromLatin1(newKey.toHex())}, {"since", kStart - 24 * 3600}}};
        r.load(QJsonObject{{"apps", QJsonObject{{QString::number(m_uid), apps}}}});
        QVERIFY(!setUp(r).isEmpty());
        QVERIFY(r.secondStepAsked(m_uid, keyIdOf(newKey)));
        QVERIFY(r.setSecondStepRequire(m_uid, QStringLiteral("old")).isEmpty());
        QCOMPARE(r.secondStep(m_uid).value(QLatin1String("require")).toString(), QStringLiteral("old"));
        QVERIFY(r.secondStepAsked(m_uid, keyIdOf(oldKey)));
        QVERIFY(!r.secondStepAsked(m_uid, keyIdOf(newKey)));
        QVERIFY(r.secondStepAsked(m_uid, QStringLiteral("9999999999999999")));   // (not paired: asked)
        QVERIFY(r.setSecondStepRequire(m_uid, QStringLiteral("off")).isEmpty());
        QVERIFY(!r.secondStepAsked(m_uid, keyIdOf(oldKey)));
        QCOMPARE(r.setSecondStepRequire(m_uid, QStringLiteral("some")), QStringLiteral("That isn’t a choice."));
        QVERIFY(RemoteAccess::asksMore(QStringLiteral("off"), QStringLiteral("old")));
        QVERIFY(RemoteAccess::asksMore(QStringLiteral("old"), QStringLiteral("all")));
        QVERIFY(!RemoteAccess::asksMore(QStringLiteral("all"), QStringLiteral("off")));
        QVERIFY(!RemoteAccess::asksMore(QStringLiteral("all"), QStringLiteral("all")));
    }

    void unreadableIsAsked()
    {
        RemoteAccess r;
        QVERIFY(!setUp(r).isEmpty());
        QVERIFY(r.setSecondStepRequire(m_uid, QStringLiteral("off")).isEmpty());
        QFile f(file());
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("{\"key\": \"not hex\"");
        f.close();
        // (broken: set, asked of every app, and no numbers are right)
        QCOMPARE(r.secondStep(m_uid).value(QLatin1String("set")).toBool(), true);
        QVERIFY(r.secondStepAsked(m_uid, QStringLiteral("0011223344556677")));
        QCOMPARE(r.checkCode(m_uid, QStringLiteral("0011223344556677"), QStringLiteral("123456")), QStringLiteral("none"));
    }

    // Zirah Remote over TCP (W1): TCP 443 sent to the line's TCP port exactly
    // where and while UDP 4741 is open, nowhere else (the service then does it
    // only for the line itself: service.cpp scanListeners). 4741 itself is
    // never an open port: the firewall takes only what it sent there.
    void tcpWhereTheDesktopIs()
    {
        RemoteAccess r;
        const QString home = QStringLiteral("wifi:home"), cafe = QStringLiteral("wifi:cafe");
        QVERIFY(!r.webDoor(home));
        QVERIFY(r.setDesktop(true, QJsonObject{{"where", "trusted"}, {"hours", 0}}, m_uid, home, QStringLiteral("Home"), false).isEmpty());
        QVERIFY(r.webDoor(home));
        QVERIFY(r.portsUdp(home).contains(4741));
        QVERIFY(!r.webDoor(cafe));
        QVERIFY(r.portsUdp(cafe).isEmpty());
        QVERIFY(!r.webDoor(QStringLiteral("none")));
        // (never as a port of its own: not for any program that takes it)
        QVERIFY(!r.ports(home).contains(4741));
        QVERIFY(!r.portsTrusted().contains(4741));
        QVERIFY(r.setDesktop(false, {}, m_uid, home, QStringLiteral("Home"), false).isEmpty());
        QVERIFY(!r.webDoor(home));
        QVERIFY(r.portsUdp(home).isEmpty());
        // On every network: everywhere but "none"
        QVERIFY(r.setDesktop(true, QJsonObject{{"where", "any"}, {"hours", 0}}, m_uid, home, QStringLiteral("Home"), false).isEmpty());
        QVERIFY(r.webDoor(cafe));
        QVERIFY(!r.webDoor(QStringLiteral("none")));
    }

    // ---- the relay (W2) ----------------------------------------------------------

    void relaySetting()
    {
        RemoteAccess::Relay r;
        QVERIFY(RemoteAccess::checkRelay(QJsonObject{{"host", " Relay.Example.COM. "}, {"key", kRelayKey.toUpper()}}, &r).isEmpty());
        QCOMPARE(r.host, QStringLiteral("relay.example.com"));
        QCOMPARE(r.port, 443);
        QCOMPARE(r.key, kRelayKey);
        QVERIFY(RemoteAccess::checkRelay(QJsonObject{{"host", "203.0.113.5"}, {"port", 4433}, {"key", kRelayKey}}, &r).isEmpty());
        QCOMPARE(r.host, QStringLiteral("203.0.113.5"));
        QCOMPARE(r.port, 4433);
        QVERIFY(RemoteAccess::checkRelay(QJsonObject{{"host", "[2001:DB8::5]"}, {"key", kRelayKey}}, &r).isEmpty());
        QCOMPARE(r.host, QStringLiteral("2001:db8::5"));
        QVERIFY(RemoteAccess::checkRelay(QJsonObject{{"host", "::ffff:203.0.113.9"}, {"key", kRelayKey}}, &r).isEmpty());
        QCOMPARE(r.host, QStringLiteral("203.0.113.9"));
        for (const char *good : {"relay.corp", "relay-1.office.example", "xn--rlay-bpa.example", "10.0.0.7", "a1.b2", "relay.local.example"})
            QVERIFY2(whyNot(QJsonObject{{"host", good}, {"key", kRelayKey}}).isEmpty(), good);
        QCOMPARE(whyNot(QJsonObject{{"host", "relay.example.com"}, {"port", 65535}, {"key", kRelayKey}}), QString());
        QCOMPARE(whyNot(QJsonObject{{"host", "relay.example.com"}, {"port", 1}, {"key", kRelayKey}}), QString());

        // Hosts that aren't one
        const QString host = QStringLiteral("That isn’t an address: a name like relay.example.com, or numbers like 203.0.113.5.");
        const QString self = QStringLiteral("That address is this computer itself, or not one another computer can have.");
        QCOMPARE(whyNot(QJsonObject{{"host", "  "}, {"key", kRelayKey}}), QStringLiteral("Type the relay’s address."));
        for (const QString &bad : {QStringLiteral("relay example.com"), QStringLiteral("relay_1.example.com"), QStringLiteral("-relay.example.com"),
                                   QStringLiteral("relay-.example.com"), QStringLiteral("a..b"), QStringLiteral(".relay"), QString(64, u'a') + QStringLiteral(".com"),
                                   QStringLiteral("1.2.3.4.5"), QStringLiteral("999.1.1.1"), QStringLiteral("010.1.1.1"), QStringLiteral("1.2.3"),
                                   QStringLiteral("relay.123"), QStringLiteral("1.2.3.4:443"), QStringLiteral("relay.example.com:443"),
                                   QStringLiteral("relay.example.com/x"), QStringLiteral("relay.exa\nmple.com"), QStringLiteral("rélay.com"),
                                   QStringLiteral("fe80::1%eth0"), QStringLiteral("[2001:db8::5]:443"), QStringLiteral("2001:db8:::5"),
                                   QStringLiteral("::1.2.3.4"), (QString(62, u'a') + u'.').repeated(4) + QStringLiteral("com"),
                                   // (a newline at the end, inside the brackets: not let through by a "$")
                                   QStringLiteral("[2001:db8::5\n]"), QStringLiteral("[203.0.113.5\n]"), QStringLiteral("[relay.example.com\n]"),
                                   // (looked up over DNS alone: one part, or .local, is anyone's on the network to answer)
                                   QStringLiteral("relay"), QStringLiteral("relay."), QStringLiteral("printer.local"), QStringLiteral("Relay.LOCAL.")})
            QVERIFY2(whyNot(QJsonObject{{"host", bad}, {"key", kRelayKey}}) == host, qPrintable(bad));
        for (const QString &own : {QStringLiteral("127.0.0.1"), QStringLiteral("127.5.5.5"), QStringLiteral("::1"), QStringLiteral("0.0.0.0"),
                                   QStringLiteral("0.1.2.3"), QStringLiteral("::"), QStringLiteral("169.254.10.1"), QStringLiteral("fe80::1"),
                                   QStringLiteral("224.0.0.251"), QStringLiteral("ff02::fb"), QStringLiteral("255.255.255.255"), QStringLiteral("100::5"),
                                   QStringLiteral("::ffff:127.0.0.1"), QStringLiteral("localhost"), QStringLiteral("relay.localhost"), QStringLiteral("LOCALHOST.")})
            QVERIFY2(whyNot(QJsonObject{{"host", own}, {"key", kRelayKey}}) == self, qPrintable(own));
        // (a name of 253 letters is one; 254 isn't)
        const QString longest = (QString(63, u'a') + u'.').repeated(3) + QString(253 - 64 * 3, u'b');
        QCOMPARE(longest.size(), 253);
        QCOMPARE(whyNot(QJsonObject{{"host", longest}, {"key", kRelayKey}}), QString());
        QCOMPARE(whyNot(QJsonObject{{"host", longest + u'b'}, {"key", kRelayKey}}), host);

        // Ports
        const QString port = QStringLiteral("A port is a number from 1 to 65535.");
        for (double p : {0.0, -1.0, 65536.0, 443.5, 1e12})
            QCOMPARE(whyNot(QJsonObject{{"host", "relay.example.com"}, {"port", p}, {"key", kRelayKey}}), port);
        const QString notOne = QStringLiteral("That isn’t a relay’s setting.");
        QCOMPARE(whyNot(QJsonObject{{"host", "relay.example.com"}, {"port", "443"}, {"key", kRelayKey}}), notOne);
        QCOMPARE(whyNot(QJsonObject{{"host", "relay.example.com"}, {"port", QJsonValue::Null}, {"key", kRelayKey}}), notOne);

        // Keys: 64 hex digits in full, never a short print
        const QString key = QStringLiteral("The relay’s key is 64 digits and letters a to f: zirah-relay key prints it on the relay.");
        for (const QString &bad : {kRelayKey.left(63), kRelayKey + u'0', kRelayKey.left(63) + u'g', QString(64, u'0'), kRelayKey.left(32) + u' ' + kRelayKey.mid(32),
                                   QString(), kRelayKey.left(16)})
            QCOMPARE(whyNot(QJsonObject{{"host", "relay.example.com"}, {"key", bad}}), key);
        // Never a key anyone can sign as: the eight points of small order
        // (each written with either sign bit; checked by multiplying by 8 on
        // 31 Dec 2026), nor one whose y is p = 2^255 - 19 or more
        const QString ff = QString(60, u'f');
        for (const QString &weak : {QStringLiteral("01") + QString(62, u'0'), QString(62, u'0') + QStringLiteral("80"), QStringLiteral("01") + QString(60, u'0') + QStringLiteral("80"),
                                    QStringLiteral("26e8958fc2b227b045c3f489f2ef98f0d5dfac05d3c63339b13802886d53fc05"),
                                    QStringLiteral("26e8958fc2b227b045c3f489f2ef98f0d5dfac05d3c63339b13802886d53fc85"),
                                    QStringLiteral("c7176a703d4dd84fba3c0b760d10670f2a2053fa2c39ccc64ec7fd7792ac037a"),
                                    QStringLiteral("C7176A703D4DD84FBA3C0B760D10670F2A2053FA2C39CCC64EC7FD7792AC03FA"),
                                    QStringLiteral("ec") + ff + QStringLiteral("7f"), QStringLiteral("ec") + ff + QStringLiteral("ff"),
                                    QStringLiteral("ed") + ff + QStringLiteral("7f"), QStringLiteral("ee") + ff + QStringLiteral("ff"),
                                    QStringLiteral("ff") + ff + QStringLiteral("7f"), QStringLiteral("ff") + ff + QStringLiteral("ff")})
            QVERIFY2(whyNot(QJsonObject{{"host", "relay.example.com"}, {"key", weak}}) == key, qPrintable(weak));
        // (just below p, or another byte in the middle: written as a key is)
        for (const QString &fine : {QStringLiteral("eb") + ff + QStringLiteral("7f"), QStringLiteral("ff") + QString(58, u'f') + QStringLiteral("fe7f"),
                                    QStringLiteral("02") + QString(62, u'0')})
            QVERIFY2(whyNot(QJsonObject{{"host", "relay.example.com"}, {"key", fine}}).isEmpty(), qPrintable(fine));
        // Nothing else in it, and each of the right kind
        QCOMPARE(whyNot(QJsonObject{{"host", "relay.example.com"}, {"key", kRelayKey}, {"addresses", QJsonArray{"203.0.113.5:443"}}}), notOne);
        QCOMPARE(whyNot(QJsonObject{{"key", kRelayKey}}), notOne);
        QCOMPARE(whyNot(QJsonObject{{"host", "relay.example.com"}}), notOne);
        QCOMPARE(whyNot(QJsonObject{{"host", 5}, {"key", kRelayKey}}), notOne);
        QCOMPARE(whyNot(QJsonObject{{"host", "relay.example.com"}, {"key", QJsonArray{kRelayKey}}}), notOne);
    }

    void relaySetAndRemove()
    {
        RemoteAccess r;
        QSignalSpy logged(&r, &RemoteAccess::logged), changed(&r, &RemoteAccess::changed), lookUp(&r, &RemoteAccess::lookUp);
        // This computer's own key isn't the relay's
        QFile keys(m_dir.path() + u'/' + QString::number(m_uid) + QStringLiteral(".json"));
        QVERIFY(keys.open(QIODevice::WriteOnly));
        keys.write(keysJson(kSeed, QByteArray::fromHex(kPublic.toLatin1())));
        keys.close();
        QVERIFY(r.setDesktop(true, QJsonObject{{"where", "any"}, {"hours", 0}}, m_uid, QStringLiteral("wifi:home"), QStringLiteral("Home"), false).isEmpty());
        QCOMPARE(r.setRelay(QJsonObject{{"host", "relay.example.com"}, {"where", "internet"}, {"key", kPublic}}, m_uid),
                 QStringLiteral("That’s this computer’s own key. The relay’s is the one zirah-relay key prints on the relay."));
        QVERIFY(!r.hasRelay());
        QCOMPARE(r.setRelay(QJsonObject{{"host", "relay example"}, {"key", kRelayKey}}, m_uid).isEmpty(), false);
        QVERIFY(!r.hasRelay());
        // One of this computer's own addresses now: not a relay (when it's set)
        bool triedOwn = false;
        for (const QHostAddress &a : QNetworkInterface::allAddresses()) {
            if (a.isLoopback() || a.isLinkLocal() || !a.scopeId().isEmpty() || a.protocol() != QAbstractSocket::IPv4Protocol) continue;
            QCOMPARE(r.setRelay(QJsonObject{{"host", a.toString()}, {"key", kRelayKey}}, m_uid),
                     QStringLiteral("That address is this computer itself, or not one another computer can have."));
            QVERIFY(!r.hasRelay());
            QCOMPARE(RemoteAccess::usable({a, QHostAddress(QStringLiteral("203.0.113.5"))}, QStringLiteral("internet")), QList<QHostAddress>{QHostAddress(QStringLiteral("203.0.113.5"))});
            QCOMPARE(RemoteAccess::relayKeeps(a, kRelayKey, linerules::addressKind(a)), QStringLiteral("no"));
            // (kept from before, when it wasn't this computer's: never given
            // to the line or the firewall while it is)
            QJsonObject kept = r.saved();
            kept.insert(QStringLiteral("relay"), QJsonObject{{"host", a.toString()}, {"key", kRelayKey}});
            RemoteAccess own;
            own.load(kept);
            QVERIFY(own.hasRelay());
            QVERIFY(own.relayIps().isEmpty());
            QVERIFY(own.relayAddresses().isEmpty());
            QVERIFY(!own.relayActive(QStringLiteral("wifi:home")));
            QCOMPARE(own.relayForLine().value(QLatin1String("addresses")).toArray(), QJsonArray());
            triedOwn = true;
            break;
        }
        if (!triedOwn) qWarning("relaySetAndRemove: this computer has no IPv4 address of its own to try");
        logged.clear();
        changed.clear();
        QCOMPARE(r.setRelay(QJsonObject{{"host", "relay.example.com"}, {"where", "internet"}, {"port", 4433}, {"key", kRelayKey}}, m_uid), QString());
        QVERIFY(r.hasRelay());
        QCOMPARE(changed.size(), 1);
        QCOMPARE(logged.size(), 1);
        QVERIFY(logged.first().at(1).toString().startsWith(QStringLiteral("Zirah Remote goes through the relay relay.example.com:4433 now (on the internet; its key begins 3d4017c3e843895a)")));
        QCOMPARE(logged.first().at(2).toLongLong(), qint64(m_uid));   // (its key: only theirs to see in Security Center)
        // (on: looked up at once)
        QCOMPARE(lookUp.size(), 1);
        QCOMPARE(lookUp.first().at(1).toString(), QStringLiteral("relay.example.com"));
        // The same again: nothing
        QCOMPARE(r.setRelay(QJsonObject{{"host", "relay.example.com"}, {"where", "internet"}, {"port", 4433}, {"key", kRelayKey}}, m_uid), QString());
        QCOMPARE(changed.size(), 1);
        // Kept with the rest, and back from it
        const QJsonObject saved = r.saved().value(QLatin1String("relay")).toObject();
        QCOMPARE(saved, (QJsonObject{{"host", "relay.example.com"}, {"port", 4433}, {"key", kRelayKey}}));
        QVERIFY(!r.saved().contains(QLatin1String("relayWhere")));
        QCOMPARE(r.whereSaved(), (QJsonObject{{"host", "relay.example.com"}, {"key", kRelayKey}, {"where", "internet"}}));
        RemoteAccess again;
        again.load(r.saved(), r.whereSaved());
        QVERIFY(again.relay() == r.relay());
        // (a saved one that doesn't pass the checks is none)
        QJsonObject broken = r.saved();
        broken.insert(QStringLiteral("relay"), QJsonObject{{"host", "127.0.0.1"}, {"key", kRelayKey}});
        RemoteAccess none;
        none.load(broken);
        QVERIFY(!none.hasRelay());
        // Removed
        logged.clear();
        QCOMPARE(r.setRelay(QJsonObject(), m_uid), QString());
        QVERIFY(!r.hasRelay());
        QCOMPARE(logged.size(), 1);
        QVERIFY(logged.first().at(1).toString().startsWith(QStringLiteral("Zirah Remote no longer goes through the relay relay.example.com:4433: removed by ")));
        QVERIFY(r.saved().value(QLatin1String("relay")).toObject().isEmpty());
        QVERIFY(r.relayForLine().isEmpty());
        QVERIFY(!r.relayUsed(QStringLiteral("wifi:home")));
        QCOMPARE(r.setRelay(QJsonObject(), m_uid), QString());
        QCOMPARE(logged.size(), 1);
    }

    void relayLookups()
    {
        RemoteAccess r;
        QSignalSpy lookUp(&r, &RemoteAccess::lookUp), changed(&r, &RemoteAccess::changed), logged(&r, &RemoteAccess::logged);
        const QString home = QStringLiteral("wifi:home");
        // Off: set, but not looked up
        QVERIFY(r.setRelay(QJsonObject{{"host", "relay.example.com"}, {"where", "internet"}, {"key", kRelayKey}}, m_uid).isEmpty());
        r.relayTick(home);
        QCOMPARE(lookUp.size(), 0);
        QVERIFY(!r.relayActive(home));
        QVERIFY(r.setDesktop(true, QJsonObject{{"where", "any"}, {"hours", 0}}, m_uid, home, QStringLiteral("Home"), false).isEmpty());
        r.relayTick(home);
        QCOMPARE(lookUp.size(), 1);
        const quint64 first = lookUp.takeFirst().at(0).toULongLong();
        // (asked: not again until it answers, or 30 seconds have gone)
        r.relayTick(home);
        QCOMPARE(lookUp.size(), 0);
        // What a lookup found that the line may have: once each, no loopback,
        // link-local, multicast, nothing, or the line's own flows' prefix
        const QList<QHostAddress> found{QHostAddress(QStringLiteral("2001:db8::5")), QHostAddress(QStringLiteral("203.0.113.5")),
                                        QHostAddress(QStringLiteral("::ffff:198.51.100.7")), QHostAddress(QStringLiteral("127.0.0.1")),
                                        QHostAddress(QStringLiteral("fe80::1")), QHostAddress(QStringLiteral("203.0.113.5")), QHostAddress(QStringLiteral("100::1")),
                                        QHostAddress(QStringLiteral("::")), QHostAddress(QStringLiteral("224.0.0.1")), QHostAddress(QStringLiteral("::1"))};
        changed.clear();
        r.lookedUp(first + 1, found, QString());   // (an answer to nothing asked)
        QVERIFY(r.relayAddresses().isEmpty());
        r.lookedUp(first, found, QString());
        QCOMPARE(r.relayAddresses(), (QStringList{"[2001:db8::5]:443", "203.0.113.5:443", "198.51.100.7:443"}));
        QCOMPARE(r.relayIps(), (QStringList{"2001:db8::5", "203.0.113.5", "198.51.100.7"}));
        QVERIFY(r.relayActive(home));
        QCOMPARE(changed.size(), 1);
        QVERIFY(logged.last().at(1).toString() == QStringLiteral("Zirah Remote: the relay relay.example.com is at 2001:db8::5, 203.0.113.5, 198.51.100.7"));
        QCOMPARE(logged.last().at(2).toLongLong(), qint64(m_uid));
        // What the shell's door gets (RemoteDoor's relay, start's relay), on
        // any network (on for any: with none too, as IPv6 alone is "none")
        QVERIFY(r.relayUsed(home));
        QVERIFY(r.relayUsed(QStringLiteral("none")));
        QCOMPARE(r.relayForLine(), (QJsonObject{{"name", "relay.example.com"}, {"addresses", QJsonArray{"[2001:db8::5]:443", "203.0.113.5:443", "198.51.100.7:443"}},
                                                {"key", kRelayKey}}));
        // (a second answer to the same question: nothing)
        r.lookedUp(first, {}, QString());
        QCOMPARE(r.relayIps().size(), 3);
        // Each 10 minutes
        remotetests::setClock(kStart + 599);
        r.relayTick(home);
        QCOMPARE(lookUp.size(), 0);
        remotetests::setClock(kStart + 600);
        r.relayTick(home);
        QCOMPARE(lookUp.size(), 1);
        quint64 ask = lookUp.takeFirst().at(0).toULongLong();
        // No answer from the name servers: the addresses stay, asked again in a minute
        changed.clear();
        r.lookedUp(ask, {}, QStringLiteral("org.freedesktop.DBus.Error.NoReply"));
        QCOMPARE(r.relayIps().size(), 3);
        QCOMPARE(changed.size(), 0);
        remotetests::setClock(kStart + 659);
        r.relayTick(home);
        QCOMPARE(lookUp.size(), 0);
        remotetests::setClock(kStart + 660);
        r.relayTick(home);
        QCOMPARE(lookUp.size(), 1);
        ask = lookUp.takeFirst().at(0).toULongLong();
        // At once on another network (the old question's answer is then old)
        r.relayTick(QStringLiteral("wifi:cafe"));
        QCOMPARE(lookUp.size(), 1);
        const quint64 cafe = lookUp.takeFirst().at(0).toULongLong();
        r.lookedUp(ask, {QHostAddress(QStringLiteral("192.0.2.1"))}, QString());
        QCOMPARE(r.relayIps().size(), 3);
        // A name that's gone: nothing found, and no address for the line
        logged.clear();
        r.lookedUp(cafe, {}, QStringLiteral("org.freedesktop.resolve1.DnsError.NXDOMAIN"));
        QVERIFY(r.relayIps().isEmpty());
        QVERIFY(!r.relayActive(QStringLiteral("wifi:cafe")));
        QCOMPARE(r.status(home, QStringLiteral("Home")).value(QLatin1String("desktop")).toObject().value(QLatin1String("relay")).toObject()
                     .value(QLatin1String("found")).toString(), QStringLiteral("no"));
        QCOMPARE(logged.size(), 1);
        QCOMPARE(r.relayForLine().value(QLatin1String("addresses")).toArray(), QJsonArray());
        // (said once until it's found again)
        remotetests::setClock(kStart + 720);
        r.relayTick(QStringLiteral("wifi:cafe"));
        QCOMPARE(lookUp.size(), 1);
        r.lookedUp(lookUp.takeFirst().at(0).toULongLong(), {}, QStringLiteral("org.freedesktop.resolve1.NoSuchRR"));
        QCOMPARE(logged.size(), 1);
        // No network (on for any network): asked, as a network with IPv6
        // alone is "none" too
        remotetests::setClock(kStart + 900);
        r.relayTick(QStringLiteral("none"));
        QCOMPARE(lookUp.size(), 1);
        lookUp.clear();
        // Off: what was found goes; on again, looked up again
        r.relayTick(home);
        r.lookedUp(lookUp.takeFirst().at(0).toULongLong(), {QHostAddress(QStringLiteral("203.0.113.5"))}, QString());
        QVERIFY(r.relayActive(home));
        QVERIFY(r.setDesktop(false, {}, m_uid, home, QStringLiteral("Home"), false).isEmpty());
        QVERIFY(!r.relayActive(home));
        r.relayTick(home);
        QVERIFY(r.relayIps().isEmpty());
        QVERIFY(r.setDesktop(true, QJsonObject{{"where", "any"}, {"hours", 0}}, m_uid, home, QStringLiteral("Home"), false).isEmpty());
        r.relayTick(home);
        QCOMPARE(lookUp.size(), 1);
        r.lookedUp(lookUp.takeFirst().at(0).toULongLong(), {QHostAddress(QStringLiteral("203.0.113.5"))}, QString());
        // Another port: the same addresses at it, not looked up again
        QVERIFY(r.setRelay(QJsonObject{{"host", "relay.example.com"}, {"where", "internet"}, {"port", 8443}, {"key", kRelayKey}}, m_uid).isEmpty());
        QCOMPARE(r.relayAddresses(), QStringList{"203.0.113.5:8443"});
        QCOMPARE(lookUp.size(), 0);
        // Another name: looked up at once, nothing of the old one's kept
        QVERIFY(r.setRelay(QJsonObject{{"host", "relay2.example.com"}, {"where", "internet"}, {"key", kRelayKey}}, m_uid).isEmpty());
        QVERIFY(r.relayIps().isEmpty());
        QCOMPARE(lookUp.size(), 1);
        QCOMPARE(lookUp.takeFirst().at(1).toString(), QStringLiteral("relay2.example.com"));
        // An address: never looked up
        QVERIFY(r.setRelay(QJsonObject{{"host", "2001:db8::7"}, {"port", 4433}, {"key", kRelayKey}}, m_uid).isEmpty());
        QCOMPARE(lookUp.size(), 0);
        QCOMPARE(r.relayAddresses(), QStringList{"[2001:db8::7]:4433"});
        remotetests::setClock(kStart + 5000);
        r.relayTick(QStringLiteral("wifi:office"));
        QCOMPARE(lookUp.size(), 0);
        QCOMPARE(r.relayForLine(), (QJsonObject{{"name", "2001:db8::7"}, {"addresses", QJsonArray{"[2001:db8::7]:4433"}}, {"key", kRelayKey}}));
        // At most four addresses (the line tries no more)
        QCOMPARE(RemoteAccess::usable({QHostAddress(QStringLiteral("203.0.113.1")), QHostAddress(QStringLiteral("203.0.113.2")), QHostAddress(QStringLiteral("2001:db8::3")),
                                       QHostAddress(QStringLiteral("203.0.113.4")), QHostAddress(QStringLiteral("203.0.113.5"))}, QStringLiteral("internet")).size(), 4);
        // Name servers that turn six round: the four it had stay, first
        QList<QHostAddress> six;
        for (int i = 1; i <= 6; ++i) six << QHostAddress(QStringLiteral("203.0.113.%1").arg(i));
        const QList<QHostAddress> had = RemoteAccess::usable(six, QStringLiteral("internet"));
        QCOMPARE(had, six.mid(0, 4));
        for (int turn = 1; turn < 6; ++turn) {
            QList<QHostAddress> turned = six.mid(turn) + six.mid(0, turn);
            QCOMPARE(RemoteAccess::usable(turned, QStringLiteral("internet"), had), had);
        }
        // (one of them gone: the other three first, then the next one found)
        const QList<QHostAddress> less{six[5], six[4], six[0], six[2], six[3]};
        QCOMPARE(RemoteAccess::usable(less, QStringLiteral("internet"), had), (QList<QHostAddress>{six[0], six[2], six[3], six[5]}));
        // (and the line gets them in that order from the lookups too)
        r.relayTick(QStringLiteral("wifi:office"));
        QVERIFY(r.setRelay(QJsonObject{{"host", "relay.example.com"}, {"where", "internet"}, {"key", kRelayKey}}, m_uid).isEmpty());
        r.lookedUp(lookUp.takeLast().at(0).toULongLong(), six, QString());
        QCOMPARE(r.relayIps(), (QStringList{"203.0.113.1", "203.0.113.2", "203.0.113.3", "203.0.113.4"}));
        remotetests::setClock(kStart + 6000);
        r.relayTick(QStringLiteral("wifi:office"));
        changed.clear();
        r.lookedUp(lookUp.takeLast().at(0).toULongLong(), six.mid(3) + six.mid(0, 3), QString());
        QCOMPARE(r.relayIps(), (QStringList{"203.0.113.1", "203.0.113.2", "203.0.113.3", "203.0.113.4"}));
        QCOMPARE(changed.size(), 0);
    }

    // Inside or outside, once (CONTRACT.md): a relay's name leads only to
    // addresses of the kind set for it; numbers work either way; a name set
    // before Zirah asked takes its first lookup's, until an administrator says
    void relayWhere()
    {
        const auto kind = [](const char *a) { return linerules::addressKind(QHostAddress(QString::fromLatin1(a))); };
        for (const char *a : {"10.0.0.5", "10.255.255.254", "172.16.0.1", "172.31.255.1", "192.168.1.10", "100.64.0.1", "100.127.255.1", "fd00::5", "fc00::1",
                              "::ffff:10.0.0.5"})
            QVERIFY2(kind(a) == QLatin1String("office"), a);
        for (const char *a : {"203.0.113.5", "8.8.8.8", "172.32.0.1", "172.15.255.1", "100.128.0.1", "100.63.255.1", "192.169.0.1", "11.0.0.1", "2001:db8::5",
                              "2a00:1450::1", "::ffff:8.8.8.8", "64:ff9b::808:808"})
            QVERIFY2(kind(a) == QLatin1String("internet"), a);
        // (no relay's: loopback, link-local, groups, nothing, kept-back
        // ranges, RFC 6666's, old ways to write IPv4 in IPv6, NAT64 to
        // inside, RFC 8215's local NAT64 to anywhere)
        for (const char *a : {"127.0.0.1", "::1", "169.254.1.1", "fe80::1", "224.0.0.251", "ff02::fb", "0.0.0.0", "0.1.2.3", "::", "255.255.255.255", "240.0.0.1",
                              "198.18.0.1", "198.19.255.1", "192.0.0.8", "fec0::1", "100::5", "::a00:5", "64:ff9b::a00:5", "64:ff9b::7f00:1",
                              "64:ff9b:1::a00:5", "64:ff9b:1::808:808", "64:ff9b:1:ffff:ffff:ffff:ffff:ffff"})
            QVERIFY2(kind(a).isEmpty(), a);
        // (the local prefix's neighbours are as they were)
        QCOMPARE(kind("64:ff9b:2::808:808"), QStringLiteral("internet"));
        QCOMPARE(kind("64:ff9b:0:1::808:808"), QStringLiteral("internet"));
        QCOMPARE(RemoteAccess::relayKeeps(QHostAddress(QStringLiteral("64:ff9b:1::a00:5")), kRelayKey, QStringLiteral("internet")), QStringLiteral("no"));
        // The one kind all answers are (those of neither aside); both kinds: none
        const QHostAddress in(QStringLiteral("10.0.0.5")), in2(QStringLiteral("10.0.0.6")), out(QStringLiteral("203.0.113.5"));
        QCOMPARE(linerules::whereOf({in, in2}), QStringLiteral("office"));
        QCOMPARE(linerules::whereOf({out, QHostAddress(QStringLiteral("2001:db8::5"))}), QStringLiteral("internet"));
        QCOMPARE(linerules::whereOf({in, out}), QString());
        QCOMPARE(linerules::whereOf({in, in2, out}), QString());
        QCOMPARE(linerules::whereOf({in, QHostAddress(QStringLiteral("127.0.0.1"))}), QStringLiteral("office"));
        QCOMPARE(linerules::whereOf({QHostAddress(QStringLiteral("127.0.0.1"))}), QString());
        QCOMPARE(linerules::whereOf({}), QString());
        QVERIFY(linerules::bothKinds({in, out}));
        QVERIFY(linerules::bothKinds({in, in2, QHostAddress(QStringLiteral("2001:db8::5"))}));
        QVERIFY(!linerules::bothKinds({in, in2}));
        QVERIFY(!linerules::bothKinds({out, QHostAddress(QStringLiteral("127.0.0.1"))}));
        QVERIFY(!linerules::bothKinds({in, QHostAddress(QStringLiteral("64:ff9b:1::808:808"))}));
        QVERIFY(!linerules::bothKinds({}));
        // The one check, each way
        QCOMPARE(RemoteAccess::relayKeeps(in, kRelayKey, QStringLiteral("office")), QString());
        QCOMPARE(RemoteAccess::relayKeeps(out, kRelayKey, QStringLiteral("office")), QStringLiteral("internet"));
        QCOMPARE(RemoteAccess::relayKeeps(out, kRelayKey, QStringLiteral("internet")), QString());
        QCOMPARE(RemoteAccess::relayKeeps(in, kRelayKey, QStringLiteral("internet")), QStringLiteral("office"));
        QCOMPARE(RemoteAccess::relayKeeps(QHostAddress(QStringLiteral("::ffff:192.168.1.10")), kRelayKey, QStringLiteral("internet")), QStringLiteral("office"));
        for (const QString &where : {QStringLiteral("office"), QStringLiteral("internet"), QString()})
            for (const char *a : {"127.0.0.1", "fe80::1", "169.254.1.1", "::1"})
                QVERIFY2(RemoteAccess::relayKeeps(QHostAddress(QString::fromLatin1(a)), kRelayKey, where) == QLatin1String("no"), a);
        QCOMPARE(RemoteAccess::relayKeeps(in, kRelayKey, QString()), QStringLiteral("office"));   // (none said: nothing kept)

        // The setting: a name's where, said; numbers either way
        RemoteAccess r;
        QSignalSpy lookUp(&r, &RemoteAccess::lookUp), changed(&r, &RemoteAccess::changed), logged(&r, &RemoteAccess::logged);
        const QString home = QStringLiteral("wifi:home");
        QVERIFY(r.setDesktop(true, QJsonObject{{"where", "any"}, {"hours", 0}}, m_uid, home, QStringLiteral("Home"), false).isEmpty());
        QCOMPARE(r.setRelay(QJsonObject{{"host", "relay.example.com"}, {"key", kRelayKey}}, m_uid), QStringLiteral("Say whether the relay is inside the office or on the internet."));
        QVERIFY(!r.hasRelay());
        QCOMPARE(RemoteAccess::checkRelay(QJsonObject{{"host", "relay.example.com"}, {"key", kRelayKey}, {"where", "inside"}}, nullptr), QStringLiteral("That isn’t a relay’s setting."));
        QCOMPARE(RemoteAccess::checkRelay(QJsonObject{{"host", "relay.example.com"}, {"key", kRelayKey}, {"where", 1}}, nullptr), QStringLiteral("That isn’t a relay’s setting."));
        QCOMPARE(RemoteAccess::checkRelay(QJsonObject{{"host", "relay.example.com"}, {"key", kRelayKey}, {"where", "office"}, {"guessed", "yes"}}, nullptr),
                 QStringLiteral("That isn’t a relay’s setting."));
        for (const char *number : {"10.0.0.5", "203.0.113.5", "fd00::5"}) {
            QVERIFY(r.setRelay(QJsonObject{{"host", number}, {"key", kRelayKey}}, m_uid).isEmpty());
            QCOMPARE(r.relayIps(), QStringList{QString::fromLatin1(number)});
            QVERIFY(r.setRelay(QJsonObject{{"host", number}, {"key", kRelayKey}, {"where", "office"}}, m_uid).isEmpty());
            QCOMPARE(r.relay().where, QString());   // (nothing to hold numbers to)
        }
        QCOMPARE(lookUp.size(), 0);
        const auto found = [&](const QList<QHostAddress> &answers) { r.lookedUp(lookUp.takeLast().at(0).toULongLong(), answers, QString()); };
        const auto relayNow = [&] { return r.status(home, QStringLiteral("Home")).value(QLatin1String("desktop")).toObject().value(QLatin1String("relay")).toObject(); };
        const auto fenced = [&] {
            linerules::Want w;
            w.may = true;
            w.relayIps = r.relayIps();
            w.relayPort = r.relay().port;
            return linerules::fence(w);
        };

        // An office relay's name turning public: kept out, said
        QVERIFY(r.setRelay(QJsonObject{{"host", "relay.example.com"}, {"key", kRelayKey}, {"where", "office"}}, m_uid).isEmpty());
        QCOMPARE(r.whereSaved().value(QLatin1String("where")).toString(), QStringLiteral("office"));
        QVERIFY(!r.saved().value(QLatin1String("relay")).toObject().contains(QLatin1String("where")));
        found({in});
        QCOMPARE(r.relayIps(), QStringList{"10.0.0.5"});
        QCOMPARE(relayNow().value(QLatin1String("keptOut")).toString(), QString());
        remotetests::setClock(kStart + 700);
        r.relayTick(home);
        logged.clear();
        changed.clear();
        found({QHostAddress(QStringLiteral("203.0.113.9"))});
        QVERIFY(r.relayIps().isEmpty());
        QCOMPARE(relayNow().value(QLatin1String("keptOut")).toString(), QStringLiteral("internet"));
        QCOMPARE(relayNow().value(QLatin1String("found")).toString(), QStringLiteral("no"));
        QVERIFY(!fenced().four.join(u' ').contains(QLatin1String("203.0.113.9")));
        QVERIFY(changed.size() >= 1);
        QVERIFY(logged.first().at(1).toString().contains(QStringLiteral("the relay’s name relay.example.com now points to the internet, but the relay is set as inside the office")));
        // (and back: nothing kept out)
        remotetests::setClock(kStart + 800);
        r.relayTick(home);
        found({in});
        QCOMPARE(r.relayIps(), QStringList{"10.0.0.5"});
        QCOMPARE(relayNow().value(QLatin1String("keptOut")).toString(), QString());
        // Mixed: only the office's
        remotetests::setClock(kStart + 1500);
        r.relayTick(home);
        found({out, in, QHostAddress(QStringLiteral("2001:db8::5")), QHostAddress(QStringLiteral("fd00::5")), QHostAddress(QStringLiteral("127.0.0.1"))});
        QCOMPARE(r.relayIps(), (QStringList{"10.0.0.5", "fd00::5"}));
        QCOMPARE(relayNow().value(QLatin1String("keptOut")).toString(), QStringLiteral("internet"));
        QCOMPARE(fenced().four, (QStringList{"10.0.0.5 . udp . 443", "10.0.0.5 . tcp . 443", "224.0.0.251 . udp . 5353"}));

        // The other kind, said by an administrator: looked up again
        QVERIFY(r.setRelay(QJsonObject{{"host", "relay.example.com"}, {"key", kRelayKey}, {"where", "internet"}}, m_uid).isEmpty());
        QVERIFY(r.relayIps().isEmpty());
        QCOMPARE(lookUp.size(), 1);
        // An internet relay's name turning private: kept out, said
        found({out});
        QCOMPARE(r.relayIps(), QStringList{"203.0.113.5"});
        remotetests::setClock(kStart + 2200);
        r.relayTick(home);
        logged.clear();
        found({QHostAddress(QStringLiteral("192.168.1.10")), QHostAddress(QStringLiteral("fd12::1"))});
        QVERIFY(r.relayIps().isEmpty());
        QCOMPARE(relayNow().value(QLatin1String("keptOut")).toString(), QStringLiteral("office"));
        QVERIFY(logged.first().at(1).toString().contains(QStringLiteral("the relay’s name relay.example.com now points inside the office, but the relay is set as on the internet")));
        // Mixed: only the public ones
        remotetests::setClock(kStart + 2900);
        r.relayTick(home);
        found({in, out, QHostAddress(QStringLiteral("fd00::5")), QHostAddress(QStringLiteral("2001:db8::5")), QHostAddress(QStringLiteral("fe80::1"))});
        QCOMPARE(r.relayIps(), (QStringList{"203.0.113.5", "2001:db8::5"}));
        QCOMPARE(relayNow().value(QLatin1String("keptOut")).toString(), QStringLiteral("office"));
        QCOMPARE(fenced().six, (QStringList{"2001:db8::5 . udp . 443", "2001:db8::5 . tcp . 443", "ff02::fb . udp . 5353"}));

        // Set by name in 0.9.13: no where saved. Its first lookup decides,
        // said in the log and kept, until an administrator says
        QJsonObject old = r.saved();
        old.insert(QStringLiteral("relay"), QJsonObject{{"host", "relay.example.com"}, {"key", kRelayKey}});
        RemoteAccess was;
        QSignalSpy wasLookUp(&was, &RemoteAccess::lookUp), wasLogged(&was, &RemoteAccess::logged), wasChanged(&was, &RemoteAccess::changed);
        was.load(old);
        QVERIFY(was.hasRelay());
        QCOMPARE(was.relay().where, QString());
        was.relayTick(home);
        QCOMPARE(wasLookUp.size(), 1);
        // (no answer: nothing decided yet)
        was.lookedUp(wasLookUp.takeLast().at(0).toULongLong(), {}, QStringLiteral("org.freedesktop.DBus.Error.NoReply"));
        QCOMPARE(was.relay().where, QString());
        remotetests::setClock(kStart + 3000);
        was.relayTick(home);
        wasLogged.clear();
        wasChanged.clear();
        was.lookedUp(wasLookUp.takeLast().at(0).toULongLong(), {in, in2}, QString());
        QCOMPARE(was.relay().where, QStringLiteral("office"));
        QVERIFY(was.relay().guessed);
        QCOMPARE(was.relayIps(), (QStringList{"10.0.0.5", "10.0.0.6"}));
        QVERIFY(wasChanged.size() >= 1);   // (and so saved)
        QVERIFY(wasLogged.first().at(1).toString().startsWith(QStringLiteral("Zirah Remote: the relay relay.example.com was set up before Zirah asked where it is; its first lookup points inside the office, so it’s taken to be inside the office until an administrator says")));
        const QJsonObject wasNow = was.status(home, QStringLiteral("Home")).value(QLatin1String("desktop")).toObject().value(QLatin1String("relay")).toObject();
        QCOMPARE(wasNow.value(QLatin1String("where")).toString(), QStringLiteral("office"));
        QCOMPARE(wasNow.value(QLatin1String("guessed")).toBool(), true);
        QCOMPARE(was.saved().value(QLatin1String("relay")).toObject(), (QJsonObject{{"host", "relay.example.com"}, {"port", 443}, {"key", kRelayKey}}));
        QCOMPARE(was.whereSaved(), (QJsonObject{{"host", "relay.example.com"}, {"key", kRelayKey}, {"where", "office"}, {"guessed", true}}));
        QVERIFY(!wasNow.value(QLatin1String("mixed")).toBool());
        // (kept as it was after a restart: not decided again)
        RemoteAccess later;
        later.load(was.saved(), was.whereSaved());
        QCOMPARE(later.relay().where, QStringLiteral("office"));
        QVERIFY(later.relay().guessed);
        // (a later answer of the other kind: kept out, the guess stays)
        remotetests::setClock(kStart + 3700);
        was.relayTick(home);
        was.lookedUp(wasLookUp.takeLast().at(0).toULongLong(), {out}, QString());
        QCOMPARE(was.relay().where, QStringLiteral("office"));
        QVERIFY(was.relay().guessed);
        QVERIFY(was.relayIps().isEmpty());
        remotetests::setClock(kStart + 3800);
        was.relayTick(home);
        was.lookedUp(wasLookUp.takeLast().at(0).toULongLong(), {in2}, QString());
        QCOMPARE(was.relayIps(), QStringList{"10.0.0.6"});
        // An administrator says so (the shown guess saved): no longer a
        // guess, and its addresses stay, not looked up again
        wasLookUp.clear();
        QVERIFY(was.setRelay(QJsonObject{{"host", "relay.example.com"}, {"key", kRelayKey}, {"where", "office"}, {"guessed", true}}, m_uid).isEmpty());
        QVERIFY(!was.relay().guessed);
        QCOMPARE(was.relay().where, QStringLiteral("office"));
        QCOMPARE(was.whereSaved(), (QJsonObject{{"host", "relay.example.com"}, {"key", kRelayKey}, {"where", "office"}}));
        QCOMPARE(wasLookUp.size(), 0);
        QCOMPARE(was.relayIps(), QStringList{"10.0.0.6"});
        // (the first lookup of a relay whose answers are none of either: nothing decided)
        RemoteAccess nothing;
        QSignalSpy nothingLookUp(&nothing, &RemoteAccess::lookUp);
        nothing.load(old);
        nothing.relayTick(home);
        nothing.lookedUp(nothingLookUp.takeLast().at(0).toULongLong(), {QHostAddress(QStringLiteral("127.0.0.1")), QHostAddress(QStringLiteral("fe80::1"))}, QString());
        QCOMPARE(nothing.relay().where, QString());
        QVERIFY(nothing.relayIps().isEmpty());
        // A first lookup of both kinds decides nothing (one false answer
        // inside the office mustn't take the line there): only its answers
        // on the internet are used, and said so, till an administrator says
        RemoteAccess both;
        QSignalSpy bothLookUp(&both, &RemoteAccess::lookUp), bothLogged(&both, &RemoteAccess::logged);
        both.load(old);
        both.relayTick(home);
        bothLogged.clear();
        both.lookedUp(bothLookUp.takeLast().at(0).toULongLong(), {in, out, in2}, QString());
        QCOMPARE(both.relay().where, QStringLiteral("internet"));
        QVERIFY(both.relay().guessed);
        QVERIFY(both.relay().mixed);
        QCOMPARE(both.relayIps(), QStringList{"203.0.113.5"});
        const QJsonObject bothNow = both.status(home, QStringLiteral("Home")).value(QLatin1String("desktop")).toObject().value(QLatin1String("relay")).toObject();
        QCOMPARE(bothNow.value(QLatin1String("where")).toString(), QStringLiteral("internet"));
        QCOMPARE(bothNow.value(QLatin1String("guessed")).toBool(), true);
        QCOMPARE(bothNow.value(QLatin1String("mixed")).toBool(), true);
        QCOMPARE(bothNow.value(QLatin1String("keptOut")).toString(), QStringLiteral("office"));
        QVERIFY(bothLogged.first().at(1).toString().startsWith(QStringLiteral("Zirah Remote: the relay relay.example.com was set up before Zirah asked where it is, and its first lookup points both inside the office and to the internet, so only its answers on the internet are used until an administrator says")));
        QCOMPARE(both.whereSaved(), (QJsonObject{{"host", "relay.example.com"}, {"key", kRelayKey}, {"where", "internet"}, {"guessed", true}, {"mixed", true}}));
        QCOMPARE(both.saved().value(QLatin1String("relay")).toObject(), (QJsonObject{{"host", "relay.example.com"}, {"port", 443}, {"key", kRelayKey}}));
        // (kept over a restart, still of both kinds; later lookups decide nothing)
        RemoteAccess bothLater;
        bothLater.load(both.saved(), both.whereSaved());
        QVERIFY(bothLater.relay() == both.relay());
        remotetests::setClock(kStart + 4500);
        both.relayTick(home);
        both.lookedUp(bothLookUp.takeLast().at(0).toULongLong(), {in, in2}, QString());
        QCOMPARE(both.relay().where, QStringLiteral("internet"));
        QVERIFY(both.relay().mixed);
        QVERIFY(both.relayIps().isEmpty());
        // An administrator says it's inside the office: no longer a guess, its office answers used
        QVERIFY(both.setRelay(QJsonObject{{"host", "relay.example.com"}, {"key", kRelayKey}, {"where", "office"}}, m_uid).isEmpty());
        QVERIFY(!both.relay().guessed);
        QVERIFY(!both.relay().mixed);
        QCOMPARE(both.whereSaved(), (QJsonObject{{"host", "relay.example.com"}, {"key", kRelayKey}, {"where", "office"}}));
        both.lookedUp(bothLookUp.takeLast().at(0).toULongLong(), {in, out, in2}, QString());
        QCOMPARE(both.relayIps(), (QStringList{"10.0.0.5", "10.0.0.6"}));
        // (or the internet, as shown: the same addresses, no longer a guess)
        RemoteAccess shown;
        QSignalSpy shownLookUp(&shown, &RemoteAccess::lookUp);
        shown.load(bothLater.saved(), bothLater.whereSaved());
        QVERIFY(shown.setRelay(QJsonObject{{"host", "relay.example.com"}, {"key", kRelayKey}, {"where", "internet"}}, m_uid).isEmpty());
        QVERIFY(!shown.relay().guessed);
        QVERIFY(!shown.relay().mixed);
        QCOMPARE(shown.whereSaved(), (QJsonObject{{"host", "relay.example.com"}, {"key", kRelayKey}, {"where", "internet"}}));
    }

    // Back to 0.9.13 and forward again: 0.9.13's own relay check and what it
    // keeps (tests/remote0913.h, from 8548c1f6) take the saved relay, key and
    // all; where it is stays in a file of its own (whereSaved), which 0.9.13
    // never writes, so what an administrator said is kept on the way back
    void relayBackAndForth()
    {
        const QString home = QStringLiteral("wifi:home");
        const QHostAddress in(QStringLiteral("10.0.0.5")), out(QStringLiteral("203.0.113.5"));
        RemoteAccess r;
        QSignalSpy lookUp(&r, &RemoteAccess::lookUp);
        QVERIFY(r.setDesktop(true, QJsonObject{{"where", "any"}, {"hours", 0}}, m_uid, home, QStringLiteral("Home"), false).isEmpty());
        QVERIFY(r.setRelay(QJsonObject{{"host", "relay.example.com"}, {"port", 4433}, {"key", kRelayKey}, {"where", "office"}}, m_uid).isEmpty());
        r.lookedUp(lookUp.takeLast().at(0).toULongLong(), {in}, QString());
        const QJsonObject file = r.saved(), whereFile = r.whereSaved();
        QCOMPARE(whereFile, (QJsonObject{{"host", "relay.example.com"}, {"key", kRelayKey}, {"where", "office"}}));
        QVERIFY(!file.contains(QLatin1String("relayWhere")));
        QVERIFY(!file.value(QLatin1String("relay")).toObject().contains(QLatin1String("where")));
        // (the setting as 0.9.14 kept it at first, where inside "relay":
        // 0.9.13 took it for no relay at all)
        QCOMPARE(remote0913::checkRelay(QJsonObject{{"host", "relay.example.com"}, {"port", 4433}, {"key", kRelayKey}, {"where", "office"}}, nullptr),
                 QStringLiteral("That isn’t a relay’s setting."));
        // 0.9.13's check: the relay, its port and its key
        remote0913::Relay old;
        QCOMPARE(remote0913::checkRelay(file.value(QLatin1String("relay")).toObject(), &old), QString());
        QCOMPARE(old.host, QStringLiteral("relay.example.com"));
        QCOMPARE(old.port, 4433);
        QCOMPARE(old.key, kRelayKey);
        // 0.9.13 loads it and saves: the relay kept (the where file it never touches)
        const QJsonObject back = remote0913::loadAndSave(file);
        QCOMPARE(back.value(QLatin1String("relay")).toObject(), file.value(QLatin1String("relay")).toObject());
        // Forward again: the same relay and key, and where an administrator said, no guess
        RemoteAccess forth;
        QSignalSpy forthLookUp(&forth, &RemoteAccess::lookUp);
        forth.load(back, whereFile);
        QVERIFY(forth.hasRelay());
        QCOMPARE(forth.relay().host, QStringLiteral("relay.example.com"));
        QCOMPARE(forth.relay().port, 4433);
        QCOMPARE(forth.relay().key, kRelayKey);
        QCOMPARE(forth.relay().where, QStringLiteral("office"));
        QVERIFY(!forth.relay().guessed);
        QVERIFY(forth.relay() == r.relay());
        // (so a first lookup on the internet is kept out, not taken for a guess)
        forth.relayTick(home);
        QCOMPARE(forthLookUp.size(), 1);
        forth.lookedUp(forthLookUp.takeLast().at(0).toULongLong(), {out}, QString());
        QCOMPARE(forth.relay().where, QStringLiteral("office"));
        QVERIFY(!forth.relay().guessed);
        QVERIFY(forth.relayIps().isEmpty());
        // A guess is kept the same way, of both kinds too; "mixed" only for a
        // guess on the internet
        QJsonObject guessedFile = whereFile;
        guessedFile.insert(QStringLiteral("where"), QStringLiteral("internet"));
        guessedFile.insert(QStringLiteral("guessed"), true);
        guessedFile.insert(QStringLiteral("mixed"), true);
        RemoteAccess guessed;
        guessed.load(back, guessedFile);
        QCOMPARE(guessed.relay().where, QStringLiteral("internet"));
        QVERIFY(guessed.relay().guessed);
        QVERIFY(guessed.relay().mixed);
        QCOMPARE(guessed.whereSaved(), guessedFile);
        QJsonObject saidMixed = whereFile;
        saidMixed.insert(QStringLiteral("mixed"), true);
        RemoteAccess notMixed;
        notMixed.load(back, saidMixed);
        QCOMPARE(notMixed.relay().where, QStringLiteral("office"));
        QVERIFY(!notMixed.relay().mixed);
        // Another relay set in 0.9.13 meanwhile (another host, or the same
        // name with another key): the file isn't for it, so its where is
        // taken from its first lookup
        QJsonObject otherHost = back;
        otherHost.insert(QStringLiteral("relay"), QJsonObject{{"host", "other.example.com"}, {"port", 4433}, {"key", kRelayKey}});
        RemoteAccess notThis;
        notThis.load(otherHost, whereFile);
        QCOMPARE(notThis.relay().host, QStringLiteral("other.example.com"));
        QCOMPARE(notThis.relay().where, QString());
        const QString otherKey = QStringLiteral("9fa238961da6ad38b1311eff6b331cee495a6d825e53e33bc26318b171bd9d35");
        QJsonObject keyChanged = back;
        keyChanged.insert(QStringLiteral("relay"), QJsonObject{{"host", "relay.example.com"}, {"port", 4433}, {"key", otherKey}});
        RemoteAccess newKey;
        newKey.load(keyChanged, whereFile);
        QCOMPARE(newKey.relay().key, otherKey);
        QCOMPARE(newKey.relay().where, QString());
        // A file that doesn't pass: the relay all the same, no where
        for (const QJsonObject &bad : {QJsonObject{{"host", "relay.example.com"}, {"key", kRelayKey}, {"where", "moon"}},
                                       QJsonObject{{"host", "relay.example.com"}, {"key", kRelayKey}, {"where", 1}},
                                       QJsonObject{{"host", "relay.example.com"}, {"where", "office"}}, QJsonObject{{"key", kRelayKey}, {"where", "office"}},
                                       QJsonObject()}) {
            RemoteAccess oddOne;
            oddOne.load(back, bad);
            QVERIFY(oddOne.hasRelay());
            QCOMPARE(oddOne.relay().key, kRelayKey);
            QCOMPARE(oddOne.relay().where, QString());
        }
        // (a where inside "relay", as 0.9.14 kept it at first, isn't taken:
        // the file is the only place)
        QJsonObject inside = back;
        inside.insert(QStringLiteral("relay"), QJsonObject{{"host", "relay.example.com"}, {"port", 4433}, {"key", kRelayKey}, {"where", "office"}});
        RemoteAccess insideOne;
        insideOne.load(inside);
        QVERIFY(insideOne.hasRelay());
        QCOMPARE(insideOne.relay().where, QString());
        // By its numbers: no where file, and 0.9.13 takes it as ever; a file
        // for its numbers isn't used (numbers need no where)
        QVERIFY(r.setRelay(QJsonObject{{"host", "203.0.113.5"}, {"port", 4433}, {"key", kRelayKey}}, m_uid).isEmpty());
        QVERIFY(r.whereSaved().isEmpty());
        QCOMPARE(remote0913::checkRelay(r.saved().value(QLatin1String("relay")).toObject(), nullptr), QString());
        QCOMPARE(remote0913::loadAndSave(r.saved()).value(QLatin1String("relay")).toObject(), r.saved().value(QLatin1String("relay")).toObject());
        RemoteAccess numbers;
        numbers.load(r.saved(), QJsonObject{{"host", "203.0.113.5"}, {"key", kRelayKey}, {"where", "office"}});
        QCOMPARE(numbers.relay().where, QString());
        // (no relay: no file)
        QVERIFY(r.setRelay(QJsonObject(), m_uid).isEmpty());
        QVERIFY(r.whereSaved().isEmpty());
    }

    // state.json's "remote" as 0.9.13 keeps it, key for key: 0.9.13 going
    // back keeps each one 0.9.14 saves. Where a relay is (an administrator's
    // answer, a guess, of both kinds too) is in its own file, relay-where.json
    // (whereSaved), never in state.json, as "relayWhere" or in "relay"
    void stateAsIn0913()
    {
        const QString home = QStringLiteral("wifi:home");
        const auto as0913 = [](const QJsonObject &state) {
            QCOMPARE(remote0913::loadAndSave(state), state);
            QCOMPARE(state.keys(), (QStringList{"apps", "comeBack", "desktop", "endAfter", "held", "login", "relay", "second", "trusted"}));
            const QStringList relayKeys = state.value(QLatin1String("relay")).toObject().keys();
            for (const QString &k : relayKeys) QVERIFY2(k == QLatin1String("host") || k == QLatin1String("port") || k == QLatin1String("key"), qPrintable(k));
            const QByteArray text = QJsonDocument(state).toJson(QJsonDocument::Compact);
            for (const char *word : {"relayWhere", "guessed", "mixed", "\"where\":\"office\"", "\"where\":\"internet\""})
                QVERIFY2(!text.contains(word), word);
        };
        // An administrator's answer
        RemoteAccess r;
        QSignalSpy lookUp(&r, &RemoteAccess::lookUp);
        QVERIFY(r.setDesktop(true, QJsonObject{{"where", "any"}, {"hours", 0}}, m_uid, home, QStringLiteral("Home"), false).isEmpty());
        QVERIFY(r.setRelay(QJsonObject{{"host", "relay.example.com"}, {"port", 4433}, {"key", kRelayKey}, {"where", "office"}}, m_uid).isEmpty());
        r.lookedUp(lookUp.takeLast().at(0).toULongLong(), {QHostAddress(QStringLiteral("10.0.0.5"))}, QString());
        QCOMPARE(r.whereSaved().value(QLatin1String("where")).toString(), QStringLiteral("office"));
        as0913(r.saved());
        // A guess, of both kinds: set by name in 0.9.13, its first lookup here
        RemoteAccess guess;
        QSignalSpy guessLookUp(&guess, &RemoteAccess::lookUp);
        guess.load(remote0913::loadAndSave(r.saved()));
        guess.relayTick(home);
        QVERIFY(!guessLookUp.isEmpty());
        guess.lookedUp(guessLookUp.takeLast().at(0).toULongLong(),
                       {QHostAddress(QStringLiteral("10.0.0.5")), QHostAddress(QStringLiteral("203.0.113.5"))}, QString());
        QVERIFY(guess.relay().guessed);
        QVERIFY(guess.relay().mixed);
        QCOMPARE(guess.whereSaved().value(QLatin1String("mixed")).toBool(), true);
        as0913(guess.saved());
        // By numbers, and none
        QVERIFY(r.setRelay(QJsonObject{{"host", "203.0.113.5"}, {"port", 4433}, {"key", kRelayKey}}, m_uid).isEmpty());
        as0913(r.saved());
        QVERIFY(r.setRelay(QJsonObject(), m_uid).isEmpty());
        as0913(r.saved());
    }

    // The fence's TCP door: the relay's own addresses at port 443, and only
    // there (the line tries TCP on 443 alone, whatever the relay's UDP port);
    // never another address, and this computer's own left out
    void relayTcpDoor()
    {
        RemoteAccess r;
        QSignalSpy lookUp(&r, &RemoteAccess::lookUp);
        const QString home = QStringLiteral("wifi:home");
        QVERIFY(r.setDesktop(true, QJsonObject{{"where", "any"}, {"hours", 0}}, m_uid, home, QStringLiteral("Home"), false).isEmpty());
        QVERIFY(r.setRelay(QJsonObject{{"host", "relay.example.com"}, {"port", 4433}, {"key", kRelayKey}, {"where", "internet"}}, m_uid).isEmpty());
        QList<QHostAddress> answers{QHostAddress(QStringLiteral("203.0.113.5")), QHostAddress(QStringLiteral("2001:db8::5")), QHostAddress(QStringLiteral("127.0.0.1"))};
        QString own;
        for (const QHostAddress &a : QNetworkInterface::allAddresses())
            if (!a.isLoopback() && !a.isLinkLocal() && a.scopeId().isEmpty() && a.protocol() == QAbstractSocket::IPv4Protocol) {
                answers << a;
                own = a.toString();
                break;
            }
        if (own.isEmpty()) qWarning("relayTcpDoor: this computer has no IPv4 address of its own to try");
        r.lookedUp(lookUp.takeLast().at(0).toULongLong(), answers, QString());
        linerules::Want w;
        w.may = true;
        w.relayIps = r.relayIps();
        w.relayPort = r.relay().port;
        w.selfPorts = {41234};
        const linerules::Fence f = linerules::fence(w);
        const auto tcp = [](const QStringList &l) {
            QStringList out;
            for (const QString &e : l) if (e.contains(QLatin1String(" . tcp . "))) out << e;
            return out;
        };
        QCOMPARE(tcp(f.four), QStringList{"203.0.113.5 . tcp . 443"});
        QCOMPARE(tcp(f.six), QStringList{"2001:db8::5 . tcp . 443"});
        QVERIFY(f.four.contains(QStringLiteral("203.0.113.5 . udp . 4433")));
        QVERIFY(!f.four.contains(QStringLiteral("203.0.113.5 . tcp . 4433")));
        QVERIFY(!f.four.contains(QStringLiteral("127.0.0.1 . tcp . 443")));
        if (!own.isEmpty()) QVERIFY2(!f.four.join(u' ').contains(own + QStringLiteral(" . ")), qPrintable(own));
        // (by its numbers, at another UDP port: TCP still 443, at those numbers alone)
        QVERIFY(r.setRelay(QJsonObject{{"host", "198.51.100.7"}, {"port", 8443}, {"key", kRelayKey}}, m_uid).isEmpty());
        w.relayIps = r.relayIps();
        w.relayPort = r.relay().port;
        const linerules::Fence g = linerules::fence(w);
        QCOMPARE(tcp(g.four), QStringList{"198.51.100.7 . tcp . 443"});
        QVERIFY(tcp(g.six).isEmpty());
        QVERIFY(g.four.contains(QStringLiteral("198.51.100.7 . udp . 8443")));
        // (no relay: no TCP door at all)
        QVERIFY(r.setRelay(QJsonObject(), m_uid).isEmpty());
        w.relayIps = r.relayIps();
        const linerules::Fence none = linerules::fence(w);
        QVERIFY(tcp(none.four).isEmpty() && tcp(none.six).isEmpty());
    }

    // Remote desktop on for trusted networks only: on one that isn't, the
    // line has no relay, the firewall none for it, and its name isn't asked
    // there; the same addresses in another order change nothing
    void relayOnlyWhereItIsOn()
    {
        RemoteAccess r;
        QSignalSpy lookUp(&r, &RemoteAccess::lookUp), changed(&r, &RemoteAccess::changed), logged(&r, &RemoteAccess::logged);
        const QString home = QStringLiteral("wifi:home"), cafe = QStringLiteral("wifi:cafe");
        QVERIFY(r.setDesktop(true, QJsonObject{{"where", "trusted"}, {"hours", 0}}, m_uid, home, QStringLiteral("Home"), false).isEmpty());
        QVERIFY(r.setRelay(QJsonObject{{"host", "relay.example.com"}, {"where", "internet"}, {"key", kRelayKey}}, m_uid).isEmpty());
        r.relayTick(home);
        QCOMPARE(lookUp.size(), 1);
        const QHostAddress a(QStringLiteral("203.0.113.5")), b(QStringLiteral("2001:db8::5")), c(QStringLiteral("198.51.100.7"));
        r.lookedUp(lookUp.takeFirst().at(0).toULongLong(), {a, b}, QString());
        QVERIFY(r.relayActive(home));
        QVERIFY(r.relayUsed(home));
        QCOMPARE(r.relayForLine().value(QLatin1String("addresses")).toArray(), (QJsonArray{"203.0.113.5:443", "[2001:db8::5]:443"}));
        const auto usedAt = [&](const QString &net) {
            return r.status(net, QStringLiteral("Net")).value(QLatin1String("desktop")).toObject().value(QLatin1String("relay")).toObject().value(QLatin1String("used")).toBool();
        };
        QVERIFY(usedAt(home));
        // Another network, not trusted
        changed.clear();
        logged.clear();
        r.relayTick(cafe);
        QCOMPARE(lookUp.size(), 0);
        QVERIFY(!r.relayActive(cafe));
        QVERIFY(!r.relayUsed(cafe));
        QVERIFY(!usedAt(cafe));
        QCOMPARE(changed.size(), 1);
        QCOMPARE(logged.size(), 1);
        QCOMPARE(logged.last().at(1).toString(), QStringLiteral("Zirah Remote doesn’t go through the relay relay.example.com on this network: remote desktop is on only on the networks it was turned on for"));
        QCOMPARE(r.status(cafe, QStringLiteral("Cafe")).value(QLatin1String("desktop")).toObject().value(QLatin1String("here")).toBool(), false);
        remotetests::setClock(kStart + 5000);
        r.relayTick(cafe);
        QCOMPARE(lookUp.size(), 0);
        QCOMPARE(changed.size(), 1);
        // Trusted there now: the relay again, looked up at once
        r.setTrusted(cafe, QStringLiteral("Cafe"), true);
        r.relayTick(cafe);
        QCOMPARE(lookUp.size(), 1);
        QVERIFY(changed.size() >= 2);
        QVERIFY(r.relayActive(cafe));
        quint64 ask = lookUp.takeFirst().at(0).toULongLong();
        // The same addresses turned round: nothing changes for the line or the firewall
        changed.clear();
        r.lookedUp(ask, {b, a}, QString());
        QCOMPARE(changed.size(), 0);
        QCOMPARE(r.relayIps(), (QStringList{"203.0.113.5", "2001:db8::5"}));
        // (one gone, another come: changed)
        remotetests::setClock(kStart + 6000);
        r.relayTick(cafe);
        QCOMPARE(lookUp.size(), 1);
        r.lookedUp(lookUp.takeFirst().at(0).toULongLong(), {c, b}, QString());
        QCOMPARE(changed.size(), 1);
        QCOMPARE(r.relayIps(), (QStringList{"2001:db8::5", "198.51.100.7"}));   // (the one it had, first)
        // Home again: still trusted, the relay stays
        changed.clear();
        r.relayTick(home);
        QVERIFY(r.relayActive(home));
        QCOMPARE(changed.size(), 0);
        // No network (a drop, a roam; or IPv6 alone): not where it was turned
        // on, so none, but nothing in the log, and nothing asked
        r.lookedUp(lookUp.takeLast().at(0).toULongLong(), {a, b}, QString());
        lookUp.clear();
        changed.clear();
        logged.clear();
        r.relayTick(QStringLiteral("none"));
        QVERIFY(!r.relayUsed(QStringLiteral("none")));
        QVERIFY(!r.relayActive(QStringLiteral("none")));
        QCOMPARE(changed.size(), 1);
        QCOMPARE(logged.size(), 0);
        QCOMPARE(lookUp.size(), 0);
        QCOMPARE(r.relayIps(), (QStringList{"2001:db8::5", "203.0.113.5"}));   // (kept for when it's back; the one it had first)
        r.relayTick(home);
        QVERIFY(r.relayActive(home));
        QCOMPARE(changed.size(), 2);
    }

    void relayLink()
    {
        RemoteAccess r;
        QSignalSpy logged(&r, &RemoteAccess::logged), changed(&r, &RemoteAccess::changed);
        const QString home = QStringLiteral("wifi:home");
        QVERIFY(r.setDesktop(true, QJsonObject{{"where", "any"}, {"hours", 0}}, m_uid, home, QStringLiteral("Home"), false).isEmpty());
        const auto relayNow = [&] { return r.status(home, QStringLiteral("Home")).value(QLatin1String("desktop")).toObject().value(QLatin1String("relay")).toObject(); };
        // None: an empty relay in the status, all there
        QCOMPARE(relayNow(), (QJsonObject{{"host", ""}, {"port", 443}, {"key", ""}, {"where", ""}, {"guessed", false}, {"mixed", false}, {"keptOut", ""},
                                          {"addresses", QJsonArray()}, {"found", ""}, {"used", false},
                                          {"state", ""}, {"why", ""}, {"via", ""}, {"address", ""}, {"since", 0}}));
        QVERIFY(r.setRelay(QJsonObject{{"host", "203.0.113.5"}, {"key", kRelayKey}}, m_uid).isEmpty());
        QCOMPARE(relayNow().value(QLatin1String("addresses")).toArray(), QJsonArray{"203.0.113.5:443"});
        QCOMPARE(relayNow().value(QLatin1String("found")).toString(), QStringLiteral("yes"));
        QCOMPARE(relayNow().value(QLatin1String("used")).toBool(), true);
        const auto door = [&](const QJsonObject &relay) {
            QJsonObject s{{"print", "AB12 CD34"}, {"sessions", QJsonArray()}};
            if (!relay.isEmpty()) s.insert(QStringLiteral("relay"), relay);
            r.doorState(m_uid, s);
        };
        const QJsonObject mine{{"name", "203.0.113.5"}, {"key", kRelayKey}};
        const auto said = [&](QJsonObject o) { for (auto it = mine.begin(); it != mine.end(); ++it) o.insert(it.key(), it.value()); return o; };
        logged.clear();
        door(said({{"state", "linking"}}));
        QCOMPARE(relayNow().value(QLatin1String("state")).toString(), QStringLiteral("linking"));
        QCOMPARE(logged.size(), 0);
        remotetests::setClock(kStart + 10);
        door(said({{"state", "linked"}, {"via", "udp"}, {"address", "203.0.113.5:443"}}));
        QJsonObject now = relayNow();
        QCOMPARE(now.value(QLatin1String("state")).toString(), QStringLiteral("linked"));
        QCOMPARE(now.value(QLatin1String("via")).toString(), QStringLiteral("udp"));
        QCOMPARE(now.value(QLatin1String("address")).toString(), QStringLiteral("203.0.113.5:443"));
        QCOMPARE(now.value(QLatin1String("since")).toInteger(), kStart + 10);
        QCOMPARE(logged.size(), 1);
        QCOMPARE(logged.last().at(1).toString(), QStringLiteral("Zirah Remote: linked to the relay 203.0.113.5 over UDP; apps can reach this computer through it"));
        // (the same again: nothing new, and no line in the log)
        changed.clear();
        door(said({{"state", "linked"}, {"via", "udp"}, {"address", "203.0.113.5:443"}}));
        QCOMPARE(changed.size(), 0);
        QCOMPARE(logged.size(), 1);
        // Over TCP now
        door(said({{"state", "linked"}, {"via", "tcp"}, {"address", "203.0.113.5:443"}}));
        QCOMPARE(logged.last().at(1).toString(), QStringLiteral("Zirah Remote: linked to the relay 203.0.113.5 over TCP 443; apps can reach this computer through it"));
        // Lost
        door(said({{"state", "linking"}}));
        QCOMPARE(logged.last().at(1).toString(), QStringLiteral("Zirah Remote: the line to the relay 203.0.113.5 was lost; it tries again by itself"));
        // Can't reach it: once, however often it tries
        const int before = logged.size();
        door(said({{"state", "unreachable"}}));
        door(said({{"state", "linking"}}));
        door(said({{"state", "unreachable"}}));
        QCOMPARE(logged.size(), before + 1);
        QCOMPARE(logged.last().at(1).toString(), QStringLiteral("Zirah Remote: can’t reach the relay 203.0.113.5 (UDP port 443, or TCP 443); it tries again by itself"));
        // Refused, and why
        door(said({{"state", "refused"}, {"why", "not-allowed"}, {"via", "udp"}, {"address", "203.0.113.5:443"}}));
        QCOMPARE(relayNow().value(QLatin1String("why")).toString(), QStringLiteral("not-allowed"));
        QCOMPARE(logged.last().at(1).toString(),
                 QStringLiteral("Zirah Remote: the relay 203.0.113.5 refused this computer: this computer’s key isn’t on its list (zirah-relay allow adds it)"));
        door(said({{"state", "refused"}, {"why", "key-changed"}}));
        QCOMPARE(logged.last().at(1).toString(),
                 QStringLiteral("Zirah Remote: the relay 203.0.113.5 refused this computer: its key isn’t the one given here, so it isn’t the relay set up"));
        // Words it doesn't know: none of them
        door(said({{"state", "refused"}, {"why", "<b>odd</b>"}, {"via", "smoke"}, {"address", "203.0.113.5:443<script>"}}));
        now = relayNow();
        QCOMPARE(now.value(QLatin1String("why")).toString(), QString());
        QCOMPARE(now.value(QLatin1String("via")).toString(), QString());
        QCOMPARE(now.value(QLatin1String("address")).toString(), QString());
        for (const char *odd : {"203.0.113.5", "203.0.113.5:0", "203.0.113.5:65536", "[203.0.113.5]:443", "2001:db8::5:443", "[2001:db8::5]:443 ", "relay:443"}) {
            door(said({{"state", "linked"}, {"via", "udp"}, {"address", odd}}));
            QVERIFY2(relayNow().value(QLatin1String("address")).toString().isEmpty(), odd);
        }
        door(said({{"state", "linked"}, {"via", "udp"}, {"address", "[2001:DB8::5]:443"}}));
        QCOMPARE(relayNow().value(QLatin1String("address")).toString(), QStringLiteral("[2001:db8::5]:443"));
        door(said({{"state", "exploded"}}));
        QCOMPARE(relayNow().value(QLatin1String("state")).toString(), QString());
        // Another relay's word (the line's from before), or someone else's door: not taken
        door(said({{"state", "linked"}, {"via", "udp"}}));
        door(QJsonObject{{"name", "203.0.113.6"}, {"key", kRelayKey}, {"state", "refused"}, {"why", "full"}});
        QCOMPARE(relayNow().value(QLatin1String("state")).toString(), QString());
        door(said({{"state", "linked"}, {"via", "udp"}}));
        door(QJsonObject{{"name", "203.0.113.5"}, {"key", QString(kRelayKey).replace(0, 1, u'4')}, {"state", "refused"}, {"why", "full"}});
        QCOMPARE(relayNow().value(QLatin1String("state")).toString(), QString());
        door(said({{"state", "linked"}, {"via", "udp"}}));
        r.doorState(m_uid + 1, QJsonObject{{"relay", said({{"state", "refused"}, {"why", "full"}})}});
        QCOMPARE(relayNow().value(QLatin1String("state")).toString(), QStringLiteral("linked"));
        // The line stopped (its door says nothing of a relay): no state, no line in the log
        const int quiet = logged.size();
        door({});
        QCOMPARE(relayNow().value(QLatin1String("state")).toString(), QString());
        QCOMPARE(logged.size(), quiet);
        // Off: none
        door(said({{"state", "linked"}, {"via", "udp"}}));
        QVERIFY(r.setDesktop(false, {}, m_uid, home, QStringLiteral("Home"), false).isEmpty());
        QCOMPARE(relayNow().value(QLatin1String("state")).toString(), QString());

        // A line that keeps linking and losing it: eight lines an hour, then
        // one that says so, then none until the hour is over
        QVERIFY(r.setDesktop(true, QJsonObject{{"where", "any"}, {"hours", 0}}, m_uid, home, QStringLiteral("Home"), false).isEmpty());
        remotetests::setClock(kStart + 20000);
        logged.clear();
        for (int i = 0; i < 30; ++i) {
            door(said({{"state", "linked"}, {"via", "udp"}}));
            door(said({{"state", "linking"}}));
        }
        QCOMPARE(logged.size(), 9);
        QCOMPARE(logged.last().at(1).toString(), QStringLiteral("Zirah Remote: the line to the relay 203.0.113.5 keeps changing; what it does next isn’t written here for an hour"));
        QCOMPARE(relayNow().value(QLatin1String("state")).toString(), QStringLiteral("linking"));   // (its state is still told)
        remotetests::setClock(kStart + 20000 + 3600);
        door(said({{"state", "linked"}, {"via", "udp"}}));
        QCOMPARE(logged.size(), 10);
        QCOMPARE(logged.last().at(1).toString(), QStringLiteral("Zirah Remote: linked to the relay 203.0.113.5 over UDP; apps can reach this computer through it"));
        // Refusals have their own eight, and its key not being the one given
        // its own too: a line that keeps linking and losing it never pushes
        // out the warning that someone may be in between
        for (int i = 0; i < 30; ++i) {
            door(said({{"state", "linking"}}));
            door(said({{"state", "linked"}, {"via", "udp"}}));
        }
        logged.clear();
        for (int i = 0; i < 12; ++i) {
            door(said({{"state", "refused"}, {"why", "full"}}));
            door(said({{"state", "linking"}}));
        }
        QCOMPARE(logged.size(), 9);
        QCOMPARE(logged.last().at(1).toString(), QStringLiteral("Zirah Remote: the line to the relay 203.0.113.5 keeps changing; what it does next isn’t written here for an hour"));
        door(said({{"state", "refused"}, {"why", "key-changed"}}));
        QCOMPARE(logged.size(), 10);
        QCOMPARE(logged.last().at(1).toString(),
                 QStringLiteral("Zirah Remote: the relay 203.0.113.5 refused this computer: its key isn’t the one given here, so it isn’t the relay set up"));
        QCOMPARE(logged.last().at(2).toLongLong(), qint64(-1));
    }

    void ownKey()
    {
        const auto write = [&](uint uid, const QByteArray &json) {
            QFile f(m_dir.path() + u'/' + QString::number(uid) + QStringLiteral(".json"));
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write(json);
        };
        RemoteAccess r;
        QCOMPARE(r.ownKey(m_uid + 100), QString());
        write(m_uid + 100, keysJson(kSeed, QByteArray::fromHex(kPublic.toLatin1())));
        QCOMPARE(r.ownKey(m_uid + 100), kPublic);
        write(m_uid + 101, keysJson(kSeed, {}, false));
        QCOMPARE(r.ownKey(m_uid + 101), kPublic);
        // As the line writes it (ring: the public key as [1] IMPLICIT, 83 bytes)
        const QByteArray ring = QByteArray::fromHex("3051020101300506032b657004220420") + kSeed + QByteArray::fromHex("812100")
                                + QByteArray::fromHex(kPublic.toLatin1());
        write(m_uid + 105, QJsonDocument(QJsonObject{{"v", 1}, {"ed25519_pkcs8", QString::fromLatin1(ring.toHex())}, {"mldsa_private", "00"}})
                               .toJson(QJsonDocument::Compact));
        QCOMPARE(r.ownKey(m_uid + 105), kPublic);
        QByteArray ringOther = ring;
        ringOther[60] = char(ringOther[60] ^ 1);
        write(m_uid + 106, QJsonDocument(QJsonObject{{"v", 1}, {"ed25519_pkcs8", QString::fromLatin1(ringOther.toHex())}, {"mldsa_private", "00"}})
                               .toJson(QJsonDocument::Compact));
        QCOMPARE(r.ownKey(m_uid + 106), QString());
        // A public key that isn't the secret's: none (never one to tell a relay)
        QByteArray other = QByteArray::fromHex(kPublic.toLatin1());
        other[0] = char(other[0] ^ 1);
        write(m_uid + 102, keysJson(kSeed, other));
        QCOMPARE(r.ownKey(m_uid + 102), QString());
        write(m_uid + 103, "{\"v\":1,\"ed25519_pkcs8\":\"30\"}");
        QCOMPARE(r.ownKey(m_uid + 103), QString());
        write(m_uid + 104, "not json");
        QCOMPARE(r.ownKey(m_uid + 104), QString());
    }

    // The saved key's print, as the line makes it (keys.rs print_of), for
    // Control Panel while no line says it: none without keys, none for keys
    // whose ML-DSA half isn't one
    void ownPrint()
    {
        const auto write = [&](uint uid, const QByteArray &json) {
            QFile f(m_dir.path() + u'/' + QString::number(uid) + QStringLiteral(".json"));
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write(json);
        };
        EVP_PKEY *k = EVP_PKEY_Q_keygen(nullptr, nullptr, "ML-DSA-65");
        QVERIFY(k);
        QByteArray priv(4032, '\0'), pub(1952, '\0');
        size_t np = size_t(priv.size()), nq = size_t(pub.size());
        QVERIFY(EVP_PKEY_get_raw_private_key(k, reinterpret_cast<unsigned char *>(priv.data()), &np) == 1 && np == 4032);
        QVERIFY(EVP_PKEY_get_raw_public_key(k, reinterpret_cast<unsigned char *>(pub.data()), &nq) == 1 && nq == 1952);
        EVP_PKEY_free(k);
        QByteArray keys = keysJson(kSeed, QByteArray::fromHex(kPublic.toLatin1()));
        keys.replace("\"mldsa_private\":\"00\"", "\"mldsa_private\":\"" + priv.toHex() + '"');
        // (keys.rs print_of, said again here)
        QCryptographicHash h(QCryptographicHash::Sha256);
        h.addData(QByteArray("zirah-remote print v1"));
        h.addData(QByteArray::fromHex(kPublic.toLatin1()));
        h.addData(pub);
        const QString x = QString::fromLatin1(h.result().left(8).toHex()).toUpper();
        const QString print = x.mid(0, 4) + u' ' + x.mid(4, 4) + u' ' + x.mid(8, 4) + u' ' + x.mid(12, 4);
        QVERIFY(QRegularExpression(QStringLiteral("^[0-9A-F]{4}( [0-9A-F]{4}){3}$")).match(print).hasMatch());

        RemoteAccess r;
        QCOMPARE(r.ownPrint(m_uid + 110), QString());            // never made
        write(m_uid + 110, keys);
        QCOMPARE(r.ownPrint(m_uid + 110), print);
        QCOMPARE(r.ownKey(m_uid + 110), kPublic);               // the relay's key, from the same keys
        write(m_uid + 111, keysJson(kSeed, QByteArray::fromHex(kPublic.toLatin1())));   // ML-DSA "00"
        QCOMPARE(r.ownPrint(m_uid + 111), QString());
        QByteArray cut = keys;
        cut.replace(priv.toHex(), priv.left(4000).toHex());
        write(m_uid + 112, cut);
        QCOMPARE(r.ownPrint(m_uid + 112), QString());
        // (the Ed25519 half not its secret's: no key, so no print either)
        QByteArray other = QByteArray::fromHex(kPublic.toLatin1());
        other[0] = char(other[0] ^ 1);
        QByteArray wrong = keysJson(kSeed, other);
        wrong.replace("\"mldsa_private\":\"00\"", "\"mldsa_private\":\"" + priv.toHex() + '"');
        write(m_uid + 113, wrong);
        QCOMPARE(r.ownPrint(m_uid + 113), QString());
        priv.fill('\0');
    }

    // Why the door couldn't open (the shell's one word, I9): kept as said,
    // nothing else, and only while remote desktop is on
    void doorTrouble()
    {
        RemoteAccess r;
        const QString home = QStringLiteral("wifi:home");
        QVERIFY(r.setDesktop(true, QJsonObject{{"where", "any"}, {"hours", 0}}, m_uid, home, QStringLiteral("Home"), false).isEmpty());
        const auto trouble = [&] { return r.status(home, QStringLiteral("Home")).value(QLatin1String("desktop")).toObject().value(QLatin1String("trouble")).toString(); };
        QCOMPARE(trouble(), QString());
        for (const char *word : {"user-manager", "firewall", "firewall-library", "stopped-often", "service-away"}) {
            r.doorState(m_uid, QJsonObject{{"print", ""}, {"sessions", QJsonArray()}, {"trouble", word}});
            QCOMPARE(trouble(), QString::fromLatin1(word));
        }
        r.doorState(m_uid, QJsonObject{{"print", ""}, {"sessions", QJsonArray()}, {"trouble", "<b>odd</b>"}});
        QCOMPARE(trouble(), QString());
        r.doorState(m_uid, QJsonObject{{"print", ""}, {"sessions", QJsonArray()}, {"trouble", "firewall"}});
        r.doorState(m_uid + 1, QJsonObject{{"print", ""}, {"sessions", QJsonArray()}});   // (someone else's door: not taken)
        QCOMPARE(trouble(), QStringLiteral("firewall"));
        // Open at last: the shell says none
        r.doorState(m_uid, QJsonObject{{"print", "AB12 CD34"}, {"sessions", QJsonArray()}});
        QCOMPARE(trouble(), QString());
        r.doorState(m_uid, QJsonObject{{"print", ""}, {"sessions", QJsonArray()}, {"trouble", "user-manager"}});
        QVERIFY(r.setDesktop(false, {}, m_uid, home, QStringLiteral("Home"), false).isEmpty());
        QCOMPARE(trouble(), QString());
        // Stopped, its line having stopped too often (the shell's linestops):
        // said while it's on, as the shell says, and only by its owner's shell
        const auto stopped = [&] { return r.status(home, QStringLiteral("Home")).value(QLatin1String("desktop")).toObject().value(QLatin1String("stopped")); };
        QCOMPARE(stopped(), QJsonValue(false));
        QVERIFY(r.setDesktop(true, QJsonObject{{"where", "any"}, {"hours", 0}}, m_uid, home, QStringLiteral("Home"), false).isEmpty());
        QCOMPARE(stopped(), QJsonValue(false));
        r.doorState(m_uid + 1, QJsonObject{{"print", ""}, {"sessions", QJsonArray()}, {"trouble", "stopped-often"}, {"stopped", true}});
        QCOMPARE(stopped(), QJsonValue(false));
        r.doorState(m_uid, QJsonObject{{"print", ""}, {"sessions", QJsonArray()}, {"trouble", "stopped-often"}, {"stopped", true}});
        QCOMPARE(stopped(), QJsonValue(true));
        QCOMPARE(trouble(), QStringLiteral("stopped-often"));
        // (a reason to mend kept with it)
        r.doorState(m_uid, QJsonObject{{"print", ""}, {"sessions", QJsonArray()}, {"trouble", "firewall"}, {"stopped", true}});
        QCOMPARE(stopped(), QJsonValue(true));
        QCOMPARE(trouble(), QStringLiteral("firewall"));
        r.doorState(m_uid, QJsonObject{{"print", ""}, {"sessions", QJsonArray()}, {"stopped", "yes"}});
        QCOMPARE(stopped(), QJsonValue(false));
        // Try again: starting, then open
        r.doorState(m_uid, QJsonObject{{"print", ""}, {"sessions", QJsonArray()}, {"trouble", "stopped-often"}, {"stopped", true}});
        r.doorState(m_uid, QJsonObject{{"print", ""}, {"sessions", QJsonArray()}});
        QCOMPARE(stopped(), QJsonValue(false));
        QCOMPARE(trouble(), QString());
        // Off: not stopped, whatever was said last
        r.doorState(m_uid, QJsonObject{{"print", ""}, {"sessions", QJsonArray()}, {"trouble", "stopped-often"}, {"stopped", true}});
        QVERIFY(r.setDesktop(false, {}, m_uid, home, QStringLiteral("Home"), false).isEmpty());
        QCOMPARE(stopped(), QJsonValue(false));
    }

    void lineRules()
    {
        // Go's way of writing an address
        QCOMPARE(linerules::engineAddress(QHostAddress(QStringLiteral("2001:db8:0:0:1:0:0:1"))), QStringLiteral("2001:db8::1:0:0:1"));
        QCOMPARE(linerules::engineAddress(QHostAddress(QStringLiteral("2001:db8:0:1:1:1:1:1"))), QStringLiteral("2001:db8:0:1:1:1:1:1"));
        QCOMPARE(linerules::engineAddress(QHostAddress(QStringLiteral("2001:0:0:1:0:0:0:1"))), QStringLiteral("2001:0:0:1::1"));
        QCOMPARE(linerules::engineAddress(QHostAddress(QStringLiteral("0:0:0:0:0:0:0:1"))), QStringLiteral("::1"));
        QCOMPARE(linerules::engineAddress(QHostAddress(QStringLiteral("2001:db8:0:0:0:0:0:0"))), QStringLiteral("2001:db8::"));
        QCOMPARE(linerules::engineAddress(QHostAddress(QStringLiteral("2001:DB8::5"))), QStringLiteral("2001:db8::5"));
        QCOMPARE(linerules::engineAddress(QHostAddress(QStringLiteral("203.0.113.5"))), QStringLiteral("203.0.113.5"));

        linerules::Want w;
        w.program = QStringLiteral("/usr/libexec/zirah/zirah-remote-line");
        w.owner = 1000;
        w.may = true;
        w.relayIps = QStringList{"203.0.113.5", "2001:db8::5"};
        w.relayPort = 4433;
        w.relayHost = QStringLiteral("relay.example.com");
        w.selfPorts = {41234, 35000, 41234};
        const auto rules = linerules::rules(w);
        QStringList names;
        for (const auto &r : rules) names << r.first;
        QCOMPARE(names, (QStringList{"000-zirah-line-relay-tcp", "000-zirah-line-relay-udp", "000-zirah-line-self", "000-zirah-remote-line-loopback",
                                     "041-zirah-remote-line-mdns", "060-zirah-remote-line-others"}));
        const auto ops = [&](const QString &name) {
            for (const auto &r : rules)
                if (r.first == name) {
                    const QJsonObject op = r.second.value(QLatin1String("operator")).toObject();
                    return op.value(QLatin1String("type")).toString() == QLatin1String("list") ? op.value(QLatin1String("list")).toArray() : QJsonArray{op};
                }
            return QJsonArray();
        };
        const auto rule = [&](const QString &name) { for (const auto &r : rules) if (r.first == name) return r.second; return QJsonObject(); };
        const QJsonObject who = linerules::simple(QStringLiteral("process.path"), w.program), user = linerules::simple(QStringLiteral("user.id"), QStringLiteral("1000"));
        // The relay's addresses, at its UDP port and at TCP 443, as the engine writes them
        QCOMPARE(ops(QStringLiteral("000-zirah-line-relay-udp")),
                 (QJsonArray{who, user, linerules::regexp("protocol", "^udp6?$"), linerules::regexp("dest.ip", "^(203\\.0\\.113\\.5|2001\\:db8\\:\\:5)$"),
                             linerules::simple("dest.port", "4433")}));
        QCOMPARE(ops(QStringLiteral("000-zirah-line-relay-tcp")),
                 (QJsonArray{who, user, linerules::regexp("protocol", "^tcp6?$"), linerules::regexp("dest.ip", "^(203\\.0\\.113\\.5|2001\\:db8\\:\\:5)$"),
                             linerules::simple("dest.port", "443")}));
        for (const QString &n : {QStringLiteral("000-zirah-line-relay-udp"), QStringLiteral("000-zirah-line-relay-tcp"), QStringLiteral("041-zirah-remote-line-mdns")}) {
            QCOMPARE(rule(n).value(QLatin1String("action")).toString(), QStringLiteral("allow"));
            QCOMPARE(rule(n).value(QLatin1String("precedence")).toBool(), true);
        }
        // (the patterns take only those addresses, whole)
        const QRegularExpression to(ops(QStringLiteral("000-zirah-line-relay-udp")).at(3).toObject().value(QLatin1String("data")).toString());
        QVERIFY(to.isValid());
        for (const char *yes : {"203.0.113.5", "2001:db8::5"}) QVERIFY(to.match(QString::fromLatin1(yes)).hasMatch());
        for (const char *no : {"203.0.113.50", "1203.0.113.5", "203x0x113x5", "2001:db8::55", "2001:db8::5:1", "203.0.113.5 "})
            QVERIFY2(!to.match(QString::fromLatin1(no)).hasMatch(), no);
        // Its mDNS library's own wake-up: 127.0.0.1, at its own sockets'
        // ports only (never another program's), before the loopback one
        QCOMPARE(ops(QStringLiteral("000-zirah-line-self")),
                 (QJsonArray{who, user, linerules::regexp("protocol", "^udp6?$"), linerules::regexp("dest.ip", "^127\\.0\\.0\\.1$"),
                             linerules::regexp("dest.port", "^(41234|35000)$")}));
        QCOMPARE(rule(QStringLiteral("000-zirah-line-self")).value(QLatin1String("action")).toString(), QStringLiteral("allow"));
        QCOMPARE(rule(QStringLiteral("000-zirah-line-self")).value(QLatin1String("precedence")).toBool(), true);
        {
            const QRegularExpression ports(ops(QStringLiteral("000-zirah-line-self")).at(4).toObject().value(QLatin1String("data")).toString());
            QVERIFY(ports.isValid());
            for (const char *yes : {"41234", "35000"}) QVERIFY2(ports.match(QString::fromLatin1(yes)).hasMatch(), yes);
            for (const char *no : {"53317", "53319", "41641", "4123", "412345", "35000 ", "041234", "3500", ""})
                QVERIFY2(!ports.match(QString::fromLatin1(no)).hasMatch(), no);
        }
        // mDNS, and only that
        QCOMPARE(ops(QStringLiteral("041-zirah-remote-line-mdns")),
                 (QJsonArray{who, user, linerules::regexp("protocol", "^udp6?$"), linerules::regexp("dest.ip", "^(224\\.0\\.0\\.251|ff02::fb)$"),
                             linerules::simple("dest.port", "5353")}));
        // Never this computer itself, before everything else; and nothing else, dropped
        QCOMPARE(rule(QStringLiteral("000-zirah-remote-line-loopback")).value(QLatin1String("action")).toString(), QStringLiteral("deny"));
        QCOMPARE(rule(QStringLiteral("000-zirah-remote-line-loopback")).value(QLatin1String("precedence")).toBool(), true);
        const QRegularExpression self(ops(QStringLiteral("000-zirah-remote-line-loopback")).at(1).toObject().value(QLatin1String("data")).toString());
        for (const char *yes : {"127.0.0.1", "127.0.0.53", "127.1.2.3", "::1", "::ffff:127.0.0.1"}) QVERIFY2(self.match(QString::fromLatin1(yes)).hasMatch(), yes);
        for (const char *no : {"203.0.113.5", "10.127.0.1", "::10", "1127.0.0.1"}) QVERIFY2(!self.match(QString::fromLatin1(no)).hasMatch(), no);
        QCOMPARE(ops(QStringLiteral("060-zirah-remote-line-others")), QJsonArray{who});
        QCOMPARE(rule(QStringLiteral("060-zirah-remote-line-others")).value(QLatin1String("action")).toString(), QStringLiteral("deny"));
        QCOMPARE(rule(QStringLiteral("060-zirah-remote-line-others")).value(QLatin1String("precedence")).toBool(), false);
        // Where they sort among the others in the engine's folder (by name):
        // the relay's before the blocklists' (000-zirah-list-*, which reject),
        // the loopback one before every program's own (001, 002), the
        // allows before a person's blocks (050-zirah-), the last before the
        // allow of Zirah's own programs at Standard (100-zirah-builtin-)
        QVERIFY(std::is_sorted(names.begin(), names.end()));
        for (const QString &n : names) {
            const bool line = n.startsWith(QLatin1String("000-zirah-line-"));
            QCOMPARE(n < QStringLiteral("000-zirah-list-malware"), line);
            QVERIFY(n == QLatin1String("060-zirah-remote-line-others") || n < QStringLiteral("001-zirah-loopback") || n.startsWith(QLatin1String("041-")));
            QVERIFY(n < QStringLiteral("100-zirah-builtin-1000-abc"));
            QCOMPARE(n < QStringLiteral("050-zirah-1000-block"), n != QLatin1String("060-zirah-remote-line-others"));
        }

        // No relay (or it's off): no rules for it
        w.relayIps.clear();
        for (const auto &r : linerules::rules(w))
            if (r.first.startsWith(QLatin1String("000-zirah-line-relay-"))) QVERIFY(r.second.isEmpty());
            else QVERIFY(!r.second.isEmpty());
        // None of the line's own sockets seen (yet): no wake-up rule
        w.selfPorts = {0};
        for (const auto &r : linerules::rules(w))
            if (r.first == QLatin1String("000-zirah-line-self")) QVERIFY(r.second.isEmpty());
        w.selfPorts.clear();
        for (const auto &r : linerules::rules(w))
            if (r.first == QLatin1String("000-zirah-line-self")) QVERIFY(r.second.isEmpty());
        w.selfPorts = {41234};
        // Remote desktop blocked (or nobody turned it on): only the two that drop
        w.relayIps = QStringList{"203.0.113.5"};
        w.may = false;
        for (const auto &r : linerules::rules(w))
            QCOMPARE(r.second.isEmpty(), !(r.first == QLatin1String("000-zirah-remote-line-loopback") || r.first.startsWith(QLatin1String("060-"))));
    }

    void lineFence()
    {
        // The line's scope, as systemd-run makes it from the shell's words
        // (remoterelay.h), and nothing else: only that person's, only there
        const QStringList args = remoterelay::scopeArgs(remoterelay::lineUnit(123456), QStringLiteral("/usr/libexec/zirah-seal"), QStringLiteral("remote-line-relay"));
        QVERIFY(args.contains(QStringLiteral("--user")) && args.contains(QStringLiteral("--scope")) && args.contains(QStringLiteral("--slice=app.slice")));
        QCOMPARE(args.mid(args.indexOf(QStringLiteral("--"))), (QStringList{"--", "/usr/libexec/zirah-seal", "remote-line-relay", "--"}));
        QString unit;
        for (const QString &a : args) if (a.startsWith(QLatin1String("--unit="))) unit = a.mid(7);
        QCOMPARE(unit, QStringLiteral("zirah-remote-line-123456"));
        const QString path = QStringLiteral("user.slice/user-1000.slice/user@1000.service/app.slice/") + unit + QStringLiteral(".scope");
        QCOMPARE(linerules::scopeOf("0::/" + path.toUtf8() + '\n', 1000), path);
        QCOMPARE(linerules::scopeOf("0::/" + path.toUtf8(), 1000), path);
        QCOMPARE(path.count(u'/') + 1, linerules::kScopeLevel);
        // (and the folder the shell stops it all by, cgroup.kill: the same one)
        QCOMPARE(remoterelay::scopeDir(1000, unit), QStringLiteral("/sys/fs/cgroup/") + path);
        QVERIFY(linerules::scopeOf("0::/" + path.toUtf8(), 1001).isEmpty());
        QVERIFY(linerules::scopeOf("0::/" + path.toUtf8(), 0).isEmpty());
        for (const char *no : {"0::/user.slice/user-1000.slice/session-2.scope",
                               "0::/user.slice/user-1000.slice/user@1000.service/app.slice/app-zirah-org.zirah.Files-123456.scope",
                               "0::/user.slice/user-1000.slice/user@1000.service/app.slice/zirah-remote-line-12345.scope",
                               "0::/user.slice/user-1000.slice/user@1000.service/app.slice/zirah-remote-line-1234567.scope",
                               "0::/user.slice/user-1000.slice/user@1000.service/app.slice/zirah-remote-line-123456.scope/more",
                               "0::/user.slice/user-1000.slice/user@1000.service/background.slice/zirah-remote-line-123456.scope",
                               "0::/user.slice/user-10000.slice/user@10000.service/app.slice/zirah-remote-line-123456.scope",
                               "0::/system.slice/zirah-remote-line-123456.scope",
                               "1:name=systemd:/x\n0::/user.slice/user-1000.slice/user@1000.service/app.slice/zirah-remote-line-123456.scope",
                               "0::/user.slice/user-1000.slice/user@1000.service/app.slice/zirah-remote-line-123456.scope\n\n",
                               "0::user.slice/user-1000.slice/user@1000.service/app.slice/zirah-remote-line-123456.scope", ""})
            QVERIFY2(linerules::scopeOf(QByteArray(no), 1000).isEmpty(), no);

        // Where it may start connections: what the engine's rules let through
        linerules::Want w;
        w.program = QStringLiteral("/usr/libexec/zirah/zirah-remote-line");
        w.owner = 1000;
        w.may = true;
        w.relayIps = QStringList{"203.0.113.5", "2001:DB8::5", "::ffff:198.51.100.7", "fe80::1%eth0", "not one", "203.0.113.5"};
        w.relayPort = 4433;
        w.selfPorts = {41234, 0, 35000, 41234};
        linerules::Fence f = linerules::fence(w);
        QCOMPARE(f.four, (QStringList{"203.0.113.5 . udp . 4433", "203.0.113.5 . tcp . 443", "198.51.100.7 . udp . 4433", "198.51.100.7 . tcp . 443",
                                      "127.0.0.1 . udp . 41234", "127.0.0.1 . udp . 35000", "224.0.0.251 . udp . 5353"}));
        QCOMPARE(f.six, (QStringList{"2001:db8::5 . udp . 4433", "2001:db8::5 . tcp . 443", "ff02::fb . udp . 5353"}));
        QCOMPARE(linerules::fenceScript(f),
                 QByteArray("flush set inet zirah_line remote_line4\nflush set inet zirah_line remote_line6\n"
                            "add element inet zirah_line remote_line4 { 203.0.113.5 . udp . 4433, 203.0.113.5 . tcp . 443, 198.51.100.7 . udp . 4433, "
                            "198.51.100.7 . tcp . 443, 127.0.0.1 . udp . 41234, 127.0.0.1 . udp . 35000, 224.0.0.251 . udp . 5353 }\n"
                            "add element inet zirah_line remote_line6 { 2001:db8::5 . udp . 4433, 2001:db8::5 . tcp . 443, ff02::fb . udp . 5353 }\n"));
        // No relay on this network (or its addresses not found yet): mDNS and itself
        w.relayIps.clear();
        w.selfPorts.clear();
        f = linerules::fence(w);
        QCOMPARE(f.four, QStringList{"224.0.0.251 . udp . 5353"});
        QCOMPARE(f.six, QStringList{"ff02::fb . udp . 5353"});
        // Remote desktop blocked (or nobody turned it on): nothing new at all
        w.relayIps = QStringList{"203.0.113.5"};
        w.may = false;
        f = linerules::fence(w);
        QVERIFY(f.four.isEmpty() && f.six.isEmpty());
        QCOMPARE(linerules::fenceScript(f), QByteArray("flush set inet zirah_line remote_line4\nflush set inet zirah_line remote_line6\n"));
        QVERIFY(f == linerules::Fence());

        // Where it may go, as the kernel has it (nft 1.1.3's nft -j list set):
        // just what fence() says, in any order, or it's written again (an
        // element added by hand while the table had no owner)
        linerules::Want relayed = w;
        relayed.may = true;
        relayed.relayIps = QStringList{"203.0.113.5", "2001:db8::5"};
        relayed.relayPort = 4433;
        relayed.selfPorts = {41234};
        const linerules::Fence want = linerules::fence(relayed);
        const auto listed = [](const char *set, const char *type, const QByteArray &elems) {
            return QByteArray("{\"nftables\": [{\"metainfo\": {\"version\": \"1.1.3\", \"release_name\": \"Commodore Bullmoose #4\", \"json_schema_version\": 1}}, "
                              "{\"set\": {\"family\": \"inet\", \"name\": \"") + set + "\", \"table\": \"zirah_line\", \"type\": " + type
                   + ", \"handle\": 2" + (elems.isEmpty() ? QByteArray() : ", \"elem\": [" + elems + "]") + "}}]}";
        };
        const char *t4 = "[\"ipv4_addr\", \"inet_proto\", \"inet_service\"]", *t6 = "[\"ipv6_addr\", \"inet_proto\", \"inet_service\"]";
        const QByteArray four = listed("remote_line4", t4, "{\"concat\": [\"224.0.0.251\", \"udp\", 5353]}, {\"concat\": [\"203.0.113.5\", \"tcp\", 443]}, "
                                                           "{\"concat\": [\"127.0.0.1\", \"udp\", 41234]}, {\"concat\": [\"203.0.113.5\", \"udp\", 4433]}");
        const QByteArray six = listed("remote_line6", t6, "{\"concat\": [\"2001:db8::5\", \"udp\", 4433]}, {\"concat\": [\"ff02::fb\", \"udp\", 5353]}, "
                                                          "{\"concat\": [\"2001:db8::5\", \"tcp\", 443]}");
        QVERIFY(linerules::fenceIs(want, four, six));
        QCOMPARE(linerules::listedElements(four), (QStringList{"127.0.0.1 . udp . 41234", "203.0.113.5 . tcp . 443", "203.0.113.5 . udp . 4433", "224.0.0.251 . udp . 5353"}));
        // One more (10.0.0.5 . tcp . 443, by hand), one gone, or another port: not as Zirah has it
        QByteArray more = four;
        more.replace("]}}]}", ", {\"concat\": [\"10.0.0.5\", \"tcp\", 443]}]}}]}");
        QVERIFY(!linerules::fenceIs(want, more, six));
        QByteArray less = four;
        less.replace("{\"concat\": [\"224.0.0.251\", \"udp\", 5353]}, ", "");
        QVERIFY(!linerules::fenceIs(want, less, six));
        QByteArray port = four;
        port.replace("\"tcp\", 443", "\"tcp\", 8443");
        QVERIFY(!linerules::fenceIs(want, port, six));
        // (an element with a counter: its value inside)
        QByteArray counted = six;
        counted.replace("{\"concat\": [\"ff02::fb\", \"udp\", 5353]}", "{\"elem\": {\"val\": {\"concat\": [\"ff02::fb\", \"udp\", 5353]}, \"counter\": {\"packets\": 0, \"bytes\": 0}}}");
        QVERIFY(linerules::fenceIs(want, four, counted));
        // Empty sets are empty only for an empty fence; an answer that isn't a listing never matches one with something in it
        QVERIFY(linerules::fenceIs(linerules::Fence(), listed("remote_line4", t4, {}), listed("remote_line6", t6, {})));
        QVERIFY(!linerules::fenceIs(want, QByteArray(), six));
        QVERIFY(!linerules::fenceIs(want, "not json", six));

        // Its scopes, in one go, added (the set never emptied: a scope in it
        // stays held); anything that isn't plainly a path is left out
        QCOMPARE(linerules::scopesScript({path, path, QStringLiteral("a\" b"), QStringLiteral("a b"), QStringLiteral("../x"), QString()}),
                 QByteArray("add element inet zirah_line remote_line { \"") + path.toLatin1() + "\" }\n");
        QCOMPARE(linerules::scopesScript({}), QByteArray());
        QCOMPARE(linerules::scopesScript({QStringLiteral("../x")}), QByteArray());
        QVERIFY(!linerules::scopesScript({path, path + QStringLiteral("x")}).contains("flush"));

        // The line's own table (this service's: flags owner and persist, so
        // nothing else changes it), made in one go, the chains' rules as the
        // looks want them, jumped to from the output chain only for the
        // line's scope at its level; its sets' elements kept
        const QByteArray take = "add table inet zirah_line { flags owner, persist; }\n";
        QCOMPARE(linerules::takeScript(), take);
        const QByteArray table = linerules::tableScript();
        QCOMPARE(table,
                 take + "add set inet zirah_line remote_line { type cgroupsv2; }\n"
                        "add set inet zirah_line remote_line4 { type ipv4_addr . inet_proto . inet_service; }\n"
                        "add set inet zirah_line remote_line6 { type ipv6_addr . inet_proto . inet_service; }\n"
                        "add chain inet zirah_line remote_line_out\n"
                        "add chain inet zirah_line output { type filter hook output priority filter; policy accept; }\n"
                        "flush chain inet zirah_line output\n"
                        "flush chain inet zirah_line remote_line_out\n"
                        "add rule inet zirah_line remote_line_out ct direction reply accept\n"
                        "add rule inet zirah_line remote_line_out meta l4proto { tcp, udp } ip daddr . meta l4proto . th dport @remote_line4 accept\n"
                        "add rule inet zirah_line remote_line_out meta l4proto { tcp, udp } ip6 daddr . meta l4proto . th dport @remote_line6 accept\n"
                        "add rule inet zirah_line remote_line_out counter drop\n"
                        "add rule inet zirah_line output socket cgroupv2 level 5 @remote_line jump remote_line_out\n");
        QVERIFY(!table.contains("flush set") && !table.contains("delete"));
        // From nothing: the one there deleted in the same go, scopes and fence with it
        linerules::Want some = w;
        some.may = true;
        some.relayIps = QStringList{"203.0.113.5"};
        const linerules::Fence relayFence = linerules::fence(some);
        QCOMPARE(linerules::remadeScript({path}, relayFence),
                 take + "delete table inet zirah_line\n" + table + linerules::scopesScript({path}) + linerules::fenceScript(relayFence));
        // And the firewall's own rules no longer have any of it (a load of them
        // leaves the line's table alone; two holds would be looked at as one)
        QFile conf(QStringLiteral(ZIRAH_NFTABLES_CONF));
        QVERIFY(conf.open(QIODevice::ReadOnly));
        const QString nft = QString::fromUtf8(conf.readAll());
        QVERIFY(nft.contains(QLatin1String("flush ruleset")));
        for (const char *gone : {"remote_line", "socket cgroupv2", "zirah_line {"})
            QVERIFY2(!nft.contains(QLatin1String(gone)), gone);

        // The rules the service looks at before it holds a line, and in its
        // looks: as nft 1.1.3 lists them (Debian 13's; its counters' numbers left out)
        const QByteArray listedOut = "table inet zirah_line {\n\tchain output {\n\t\ttype filter hook output priority filter; policy accept;\n"
                                     "\t\tsocket cgroupv2 level 5 @remote_line jump remote_line_out\n\t}\n}\n";
        const QByteArray listedLine = "table inet zirah_line {\n\tchain remote_line_out {\n\t\tct direction reply accept\n"
                                      "\t\tmeta l4proto { tcp, udp } ip daddr . meta l4proto . th dport @remote_line4 accept\n"
                                      "\t\tmeta l4proto { tcp, udp } ip6 daddr . meta l4proto . th dport @remote_line6 accept\n"
                                      "\t\tcounter packets 12 bytes 3456 drop\n\t}\n}\n";
        QCOMPARE(linerules::chainsWhy(listedOut, listedLine), QString());
        // Anything else: not held (a rule before the jump, the jump taken out,
        // another level, a rule let through, a chain or the table not there)
        QByteArray chain = listedOut;
        QVERIFY(!linerules::chainsWhy(chain.replace("\t\tsocket cgroupv2", "\t\taccept\n\t\tsocket cgroupv2"), listedLine).isEmpty());
        chain = listedOut;
        QVERIFY(!linerules::chainsWhy(chain.replace("\t\tsocket cgroupv2 level 5 @remote_line jump remote_line_out\n", ""), listedLine).isEmpty());
        chain = listedOut;
        QVERIFY(!linerules::chainsWhy(chain.replace("level 5", "level 4"), listedLine).isEmpty());
        chain = listedOut;
        QVERIFY(!linerules::chainsWhy(chain.replace("hook output priority filter", "hook output priority 10"), listedLine).isEmpty());
        QByteArray line = listedLine;
        QVERIFY(!linerules::chainsWhy(listedOut, line.replace("\t\tcounter packets", "\t\tudp dport 53 accept\n\t\tcounter packets")).isEmpty());
        line = listedLine;
        QVERIFY(!linerules::chainsWhy(listedOut, line.replace(" drop\n", " accept\n")).isEmpty());
        line = listedLine;
        QVERIFY(!linerules::chainsWhy(listedOut, line.replace("\t\tct direction reply accept\n", "")).isEmpty());
        QVERIFY(!linerules::chainsWhy(listedOut, QByteArray()).isEmpty());
        QVERIFY(!linerules::chainsWhy(QByteArray(), listedLine).isEmpty());
        QVERIFY(!linerules::chainsWhy("table inet zirah_line {\n\tchain output {\n", listedLine).isEmpty());   // (cut short)
    }

    void firewallChanges()
    {
        // What the kernel says of the firewall's changes, as it writes them:
        // a message's head, nfgenmsg, then its attributes
        const auto message = [](int type, int family, const QList<QPair<int, QByteArray>> &attrs) {
            QByteArray body(NLMSG_ALIGN(sizeof(nfgenmsg)), '\0');
            reinterpret_cast<nfgenmsg *>(body.data())->nfgen_family = quint8(family);
            for (const auto &[kind, value] : attrs) {
                QByteArray a(NLA_HDRLEN, '\0');
                auto *h = reinterpret_cast<nlattr *>(a.data());
                h->nla_type = quint16(kind);
                h->nla_len = quint16(NLA_HDRLEN + value.size() + 1);
                a += value;
                a += '\0';
                a.append(NLA_ALIGN(a.size()) - a.size(), '\0');
                body += a;
            }
            QByteArray m(NLMSG_HDRLEN, '\0');
            auto *h = reinterpret_cast<nlmsghdr *>(m.data());
            h->nlmsg_type = quint16((NFNL_SUBSYS_NFTABLES << 8) | type);
            h->nlmsg_len = quint32(NLMSG_HDRLEN + body.size());
            return m + body;
        };
        const auto look = [](const QByteArray &d) { return linerules::worthALook(d.constData(), int(d.size())); };
        const QList<QPair<int, QByteArray>> line{{NFTA_SET_ELEM_LIST_TABLE, "zirah_line"}, {NFTA_SET_ELEM_LIST_SET, "remote_line"}};
        const QList<QPair<int, QByteArray>> zirah{{NFTA_TABLE_NAME, "zirah"}};
        const QList<QPair<int, QByteArray>> own{{NFTA_TABLE_NAME, "zirah_line"}};
        // inet zirah loaded, a rule or chain of it taken out or put in, a set
        // of it gone: looked at; the same of another table (the service's own
        // zirah_offline, a VPN's, OpenSnitch's) or family isn't
        for (const int t : {NFT_MSG_NEWTABLE, NFT_MSG_DELTABLE, NFT_MSG_NEWCHAIN, NFT_MSG_DELCHAIN, NFT_MSG_NEWRULE, NFT_MSG_DELRULE, NFT_MSG_DELSET}) {
            QVERIFY(look(message(t, NFPROTO_INET, zirah)));
            QVERIFY(look(message(t, NFPROTO_INET, {{NFTA_RULE_TABLE, "zirah"}, {NFTA_RULE_CHAIN, "output"}})));
            QVERIFY(!look(message(t, NFPROTO_INET, {{NFTA_TABLE_NAME, "zirah_offline"}})));
            QVERIFY(!look(message(t, NFPROTO_INET, {{NFTA_TABLE_NAME, "opensnitch"}})));
            QVERIFY(!look(message(t, NFPROTO_IPV4, zirah)));
            QVERIFY(!look(message(t, NFPROTO_INET, {})));
        }
        // The line's own table (only this service changes it while it runs):
        // something of it gone, as while it had no owner, is looked at; what's
        // put in (the service's own making of it) isn't
        for (const int t : {NFT_MSG_DELTABLE, NFT_MSG_DELCHAIN, NFT_MSG_DELRULE, NFT_MSG_DELSET}) {
            QVERIFY(look(message(t, NFPROTO_INET, own)));
            QVERIFY(look(message(t, NFPROTO_INET, {{NFTA_RULE_TABLE, "zirah_line"}, {NFTA_RULE_CHAIN, "output"}})));
            QVERIFY(!look(message(t, NFPROTO_IPV4, own)));
        }
        for (const int t : {NFT_MSG_NEWTABLE, NFT_MSG_NEWCHAIN, NFT_MSG_NEWRULE}) QVERIFY(!look(message(t, NFPROTO_INET, own)));
        // A scope taken out of remote_line (never the service itself): looked at
        QVERIFY(look(message(NFT_MSG_DELSETELEM, NFPROTO_INET, line)));
        // The service's own writes: elements put in, or out of its other sets
        QVERIFY(!look(message(NFT_MSG_NEWSETELEM, NFPROTO_INET, line)));
        QVERIFY(!look(message(NFT_MSG_DELSETELEM, NFPROTO_INET, {{NFTA_SET_ELEM_LIST_TABLE, "zirah_line"}, {NFTA_SET_ELEM_LIST_SET, "remote_line4"}})));
        // (inet zirah has no remote_line any more: its elements are its own)
        QVERIFY(!look(message(NFT_MSG_DELSETELEM, NFPROTO_INET, {{NFTA_SET_ELEM_LIST_TABLE, "zirah"}, {NFTA_SET_ELEM_LIST_SET, "remote_line"}})));
        QVERIFY(!look(message(NFT_MSG_DELSETELEM, NFPROTO_INET, {{NFTA_SET_ELEM_LIST_TABLE, "zirah"}, {NFTA_SET_ELEM_LIST_SET, "open_tcp"}})));
        QVERIFY(!look(message(NFT_MSG_NEWSET, NFPROTO_INET, {})));
        QVERIFY(!look(message(NFT_MSG_NEWGEN, NFPROTO_UNSPEC, {})));
        // Another table's set of that name, another family, a name that only starts so
        QVERIFY(!look(message(NFT_MSG_DELSETELEM, NFPROTO_INET, {{NFTA_SET_ELEM_LIST_TABLE, "opensnitch"}, {NFTA_SET_ELEM_LIST_SET, "remote_line"}})));
        QVERIFY(!look(message(NFT_MSG_DELSETELEM, NFPROTO_IPV4, line)));
        QVERIFY(!look(message(NFT_MSG_DELSETELEM, NFPROTO_INET, {{NFTA_SET_ELEM_LIST_TABLE, "zirah_line"}, {NFTA_SET_ELEM_LIST_SET, "remote_l"}})));
        QVERIFY(!look(message(NFT_MSG_DELSETELEM, NFPROTO_INET, {{NFTA_SET_ELEM_LIST_TABLE, "zirah_l"}, {NFTA_SET_ELEM_LIST_SET, "remote_line"}})));
        // Another subsystem's message (conntrack's) isn't the firewall's
        QByteArray other = message(NFT_MSG_NEWRULE, NFPROTO_INET, zirah);
        reinterpret_cast<nlmsghdr *>(other.data())->nlmsg_type = quint16((NFNL_SUBSYS_CTNETLINK << 8) | NFT_MSG_NEWRULE);
        QVERIFY(!look(other));
        // Several in one datagram: the one worth it is found after others
        QVERIFY(look(message(NFT_MSG_NEWSETELEM, NFPROTO_INET, line) + message(NFT_MSG_NEWGEN, NFPROTO_UNSPEC, {}) + message(NFT_MSG_DELRULE, NFPROTO_INET, zirah)));
        // Cut short or lying about its lengths: read no further than it is
        QByteArray cut = message(NFT_MSG_DELSETELEM, NFPROTO_INET, line);
        QVERIFY(!look(cut.left(cut.size() - 8)));
        reinterpret_cast<nlattr *>(cut.data() + NLMSG_LENGTH(NLMSG_ALIGN(sizeof(nfgenmsg))))->nla_len = 0xffff;
        QVERIFY(!look(cut));
        QVERIFY(!look(QByteArray(3, '\xff')));
        QVERIFY(!look(QByteArray()));
        // From a port of the service's own (its writes, as when it makes the
        // line's table so again): not looked at, or each would start another
        // look. The kernel's own (port 0) and anyone else's are
        QByteArray mine = message(NFT_MSG_DELSETELEM, NFPROTO_INET, line);
        reinterpret_cast<nlmsghdr *>(mine.data())->nlmsg_pid = 4242;
        const auto lookOwn = [](const QByteArray &d, const QList<quint32> &own) { return linerules::worthALook(d.constData(), int(d.size()), own); };
        QVERIFY(!lookOwn(mine, {4242}));
        QVERIFY(!lookOwn(mine, {7, 4242}));
        QVERIFY(lookOwn(mine, {4243}));
        QVERIFY(lookOwn(mine, {}));
        QVERIFY(lookOwn(message(NFT_MSG_DELTABLE, NFPROTO_INET, own), {0}));
        QByteArray theirs = message(NFT_MSG_DELRULE, NFPROTO_INET, own);
        reinterpret_cast<nlmsghdr *>(theirs.data())->nlmsg_pid = 4243;
        QVERIFY(!lookOwn(mine + mine, {4242}));
        QVERIFY(lookOwn(mine + theirs, {4242}));
        QVERIFY(!lookOwn(mine + theirs, {4242, 4243}));
    }

    // The service's own ports, as the kernel's messages say them: its
    // netfilter sockets' only
    void ownPortsKnown()
    {
        const auto bound = [](int protocol) -> QPair<int, quint32> {
            const int fd = ::socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, protocol);
            sockaddr_nl a{};
            a.nl_family = AF_NETLINK;
            socklen_t n = sizeof a;
            if (fd < 0 || ::bind(fd, reinterpret_cast<sockaddr *>(&a), sizeof a) != 0 || ::getsockname(fd, reinterpret_cast<sockaddr *>(&a), &n) != 0) {
                if (fd >= 0) ::close(fd);
                return {-1, 0};
            }
            return {fd, a.nl_pid};
        };
        // Ports are each protocol's own: a process's first route socket and
        // its first netfilter one both get its pid. So only netfilter ones
        // count, whatever their numbers, and what this process had open
        // before (another test's, the firewall's library's) is left as it is
        const auto sorted = [] { QList<quint32> p = linerules::ownNetfilterPorts(); std::sort(p.begin(), p.end()); return p; };
        const QList<quint32> before = sorted();
        QVERIFY(!before.contains(0));
        const auto [route, routePort] = bound(NETLINK_ROUTE);
        const auto [route2, route2Port] = bound(NETLINK_ROUTE);
        QVERIFY(route >= 0 && routePort != 0 && route2 >= 0 && route2Port != 0 && route2Port != routePort);
        QCOMPARE(sorted(), before);
        const auto [filter, filterPort] = bound(NETLINK_NETFILTER);
        if (filter < 0) {
            ::close(route);
            ::close(route2);
            QSKIP("no netfilter netlink here");
        }
        QVERIFY(!before.contains(filterPort));
        QList<quint32> with = before;
        with.append(filterPort);
        std::sort(with.begin(), with.end());
        QCOMPARE(sorted(), with);
        ::close(filter);
        QCOMPARE(sorted(), before);
        ::close(route);
        ::close(route2);
    }

    // Gone scopes in remote_line, as nft -j lists them (by number: it can't
    // name them), taken out; the ones still there put back in the same go
    void goneScopes()
    {
        const QString a = QStringLiteral("user.slice/user-1000.slice/user@1000.service/app.slice/zirah-remote-line-123456.scope");
        const QString b = QStringLiteral("user.slice/user-1000.slice/user@1000.service/app.slice/zirah-remote-line-654321.scope");
        const auto listing = [](const QJsonArray &elem) {
            QJsonObject set{{"family", "inet"}, {"name", "remote_line"}, {"table", "zirah_line"}, {"type", "cgroupsv2"}, {"handle", 3}};
            if (!elem.isEmpty()) set.insert(QStringLiteral("elem"), elem);
            return QJsonDocument(QJsonObject{{"nftables", QJsonArray{QJsonObject{{"metainfo", QJsonObject{{"version", "1.1.3"}}}}, QJsonObject{{"set", set}}}}})
                .toJson(QJsonDocument::Compact);
        };
        QStringList there;
        QVERIFY(linerules::goneListed(listing({a, QStringLiteral("8123"), b}), &there));
        QCOMPARE(there, (QStringList{a, b}));
        QVERIFY(linerules::goneListed(listing({8123, 9001}), &there));
        QCOMPARE(there, QStringList());
        // Nothing gone, or nothing there: as it is
        QVERIFY(!linerules::goneListed(listing({a, b}), &there));
        QVERIFY(!linerules::goneListed(listing({}), &there));
        // A listing it can't read all of, or none: nothing taken out
        QVERIFY(!linerules::goneListed(listing({a, QStringLiteral("8123"), QJsonObject{{"elem", QJsonObject{{"val", a}}}}}), &there));
        QVERIFY(!linerules::goneListed(listing({QStringLiteral("8123"), QString()}), &there));
        QVERIFY(!linerules::goneListed({}, &there));
        QVERIFY(!linerules::goneListed("not json", &there));
        // Emptied and put back in one go; with none to put back, just emptied
        QCOMPARE(linerules::rescopedScript({a, b}), QByteArray("flush set inet zirah_line remote_line\nadd element inet zirah_line remote_line { \"")
                                                        + a.toLatin1() + "\", \"" + b.toLatin1() + "\" }\n");
        QCOMPARE(linerules::rescopedScript({}), QByteArray("flush set inet zirah_line remote_line\n"));
        QCOMPARE(linerules::rescopedScript({QStringLiteral("x\"; flush ruleset")}), QByteArray("flush set inet zirah_line remote_line\n"));
    }

    // The security service's ExecStopPost (zirah-remote-lines-stop): each of
    // the lines' scopes still there once it has stopped is stopped, all of
    // it; nothing else. It waits for them first (the shell's own way, 3 s),
    // and not when there are none
    void linesStopAfterService()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const auto scope = [&root](const QString &path) {
            QVERIFY(QDir().mkpath(root.filePath(path)));
            QFile kill(root.filePath(path + QStringLiteral("/cgroup.kill")));
            QVERIFY(kill.open(QIODevice::WriteOnly));
        };
        const auto killed = [&root](const QString &path) {
            QFile kill(root.filePath(path + QStringLiteral("/cgroup.kill")));
            return kill.open(QIODevice::ReadOnly) ? kill.readAll() : QByteArray("?");
        };
        const auto run = [&root](int tenths, QByteArray *out = nullptr) {
            QProcess p;
            QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
            env.insert(QStringLiteral("ZIRAH_CGROUP_ROOT"), root.path());
            env.insert(QStringLiteral("ZIRAH_LINES_WAIT"), QString::number(tenths));
            p.setProcessEnvironment(env);
            p.start(QStringLiteral("/bin/sh"), {QStringLiteral(ZIRAH_LINES_STOP)});
            const bool ok = p.waitForFinished(20000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
            if (out) *out = p.readAllStandardOutput();
            return ok;
        };
        const QString app = QStringLiteral("user.slice/user-1000.slice/user@1000.service/app.slice/");
        const QString other = QStringLiteral("user.slice/user-1001.slice/user@1001.service/app.slice/");
        // None: at once, even with 3 s to wait
        QElapsedTimer t;
        t.start();
        QVERIFY(run(30));
        QVERIFY(t.elapsed() < 2000);
        for (const QString &s : {app + QStringLiteral("zirah-remote-line-123456.scope"), app + QStringLiteral("zirah-remote-line-654321.scope"),
                                 other + QStringLiteral("zirah-remote-line-000001.scope"), app + QStringLiteral("zirah-remote-line-12.scope"),
                                 app + QStringLiteral("zirah-remote-line-1234567.scope"), app + QStringLiteral("app-other.scope"),
                                 QStringLiteral("user.slice/user-1000.slice/zirah-remote-line-222222.scope"),
                                 QStringLiteral("system.slice/zirah-remote-line-333333.scope")})
            scope(s);
        // Still there (these never go by themselves): waited for, then stopped
        t.restart();
        QByteArray said;
        QVERIFY(run(3, &said));
        QVERIFY(t.elapsed() >= 250);
        QCOMPARE(killed(app + QStringLiteral("zirah-remote-line-123456.scope")), QByteArray("1\n"));
        QCOMPARE(killed(app + QStringLiteral("zirah-remote-line-654321.scope")), QByteArray("1\n"));
        QCOMPARE(killed(other + QStringLiteral("zirah-remote-line-000001.scope")), QByteArray("1\n"));
        QVERIFY(said.contains("zirah-remote-line-123456.scope") && said.contains("zirah-remote-line-000001.scope"));
        // Not the lines' own (not the shell's names, or not in a person's app.slice)
        for (const QString &s : {app + QStringLiteral("zirah-remote-line-12.scope"), app + QStringLiteral("zirah-remote-line-1234567.scope"),
                                 app + QStringLiteral("app-other.scope"), QStringLiteral("user.slice/user-1000.slice/zirah-remote-line-222222.scope"),
                                 QStringLiteral("system.slice/zirah-remote-line-333333.scope")})
            QVERIFY2(killed(s).isEmpty(), qPrintable(s));
        // The unit runs it after the service, however it stopped
        QFile unit(QStringLiteral(ZIRAH_LINES_STOP).section(u'/', 0, -2) + QStringLiteral("/zirah-securityd.service"));
        QVERIFY(unit.open(QIODevice::ReadOnly));
        QVERIFY(unit.readAll().contains("\nExecStopPost=/usr/libexec/zirah/zirah-remote-lines-stop\n"));
    }

    // The line's table made so again once a minute at most
    void remakeOncePerMinute()
    {
        qint64 last = -1;
        QVERIFY(linerules::remakeDue(last, 5000));
        QCOMPARE(last, 5000);
        QVERIFY(!linerules::remakeDue(last, 5050));
        QVERIFY(!linerules::remakeDue(last, 64999));
        QCOMPARE(last, 5000);
        QVERIFY(linerules::remakeDue(last, 65000));
        QCOMPARE(last, 65000);
        // (the first, at a clock's start, too)
        last = -1;
        QVERIFY(linerules::remakeDue(last, 0));
        QVERIFY(!linerules::remakeDue(last, 59999));
    }

    // The line's table's socket isn't given to programs the service starts
    // (libnftables opens it without SOCK_CLOEXEC): netlink sockets only
    void netlinkKeptHere()
    {
        const int route = ::socket(AF_NETLINK, SOCK_RAW, NETLINK_ROUTE);
        const int kept = ::socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_ROUTE);
        const int udp = ::socket(AF_INET, SOCK_DGRAM, 0);
        int pipe[2] = {-1, -1};
        QVERIFY(route >= 0 && kept >= 0 && udp >= 0 && ::pipe(pipe) == 0);
        QVERIFY(!(::fcntl(route, F_GETFD) & FD_CLOEXEC));
        QVERIFY(linerules::keepNetlinkHere() >= 1);
        QVERIFY(::fcntl(route, F_GETFD) & FD_CLOEXEC);
        QVERIFY(::fcntl(kept, F_GETFD) & FD_CLOEXEC);
        QVERIFY(!(::fcntl(udp, F_GETFD) & FD_CLOEXEC));
        QVERIFY(!(::fcntl(pipe[0], F_GETFD) & FD_CLOEXEC));
        QCOMPARE(linerules::keepNetlinkHere(), 0);
        // A program started: the pipe and the UDP socket are there, the netlink one isn't
        const auto there = [](int fd) {
            QProcess p;
            p.start(QStringLiteral("/bin/sh"), {QStringLiteral("-c"), QStringLiteral("[ -e /proc/self/fd/%1 ]").arg(fd)});
            return p.waitForFinished(10000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
        };
        QVERIFY(there(pipe[1]));
        QVERIFY(there(udp));
        QVERIFY(!there(route));
        for (const int fd : {route, kept, udp, pipe[0], pipe[1]}) ::close(fd);
    }

    // Each pairing's knock secret (CONTRACT.md "A knock of its own"): made when
    // paired, root's alone, given to the door only, held once the door says so,
    // new when paired again, wiped when forgotten (by hand, after 6 months, or
    // found without its app)
    void knockSecrets()
    {
        remotetests::setClock(kStart);
        const QString ed = QString::fromLatin1(QByteArray(32, '\x07').toHex()), other = QString::fromLatin1(QByteArray(32, '\x08').toHex());
        const QString mldsa = QString::fromLatin1(QByteArray(1952, '\x09').toHex());
        const auto knockFile = [&](const QString &key) { return m_dir.path() + u'/' + QString::number(m_uid) + QStringLiteral(".knock-") + key; };
        const auto fileText = [&](const QString &key) {
            QFile f(knockFile(key));
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        };
        RemoteAccess r;
        QSignalSpy logged(&r, &RemoteAccess::logged);
        r.load(QJsonObject{{"desktop", QJsonObject{{"on", true}, {"owner", qint64(m_uid)}, {"where", "any"}}}});
        QVERIFY(r.openPairing(m_uid, QStringLiteral("use")).isEmpty());
        QVERIFY(r.paired(m_uid, QJsonObject{{"ed25519", ed}, {"mldsa", mldsa}, {"name", "Laptop"}, {"system", "macos"}}).isEmpty());
        // Made when paired: 32 bytes in hex, with when it was paired (the
        // pairing it's for), root's alone (0600 in a 0700 folder)
        const QByteArray firstFile = fileText(ed), first = firstFile.left(64);
        QCOMPARE(firstFile, first + '\n' + QByteArray::number(kStart) + '\n');
        QVERIFY(QRegularExpression(QStringLiteral("^[0-9a-f]{64}$")).match(QString::fromLatin1(first)).hasMatch());
        QCOMPARE(QFileInfo(knockFile(ed)).permissions().toInt() & 0x7777, 0x6600);
        QCOMPARE(QFileInfo(m_dir.path()).permissions().toInt() & 0x0077, 0);
        // The door gets it with the app, and that it doesn't hold it yet; Control
        // Panel and the saved state never (only that it knocks the old way)
        const auto door = [&] { return r.doorApps(m_uid).at(0).toObject(); };
        QCOMPARE(door().value(QLatin1String("knockSecret")).toString().toLatin1(), first);
        QCOMPARE(door().value(QLatin1String("own")).toBool(), false);
        QVERIFY(!door().contains(QLatin1String("knock")));
        const auto shown = [&] { return r.status(QStringLiteral("wifi:home"), QStringLiteral("Home")).value(QLatin1String("desktop")).toObject().value(QLatin1String("apps")).toArray().at(0).toObject(); };
        QCOMPARE(shown().value(QLatin1String("knock")).toString(), QStringLiteral("old"));
        QVERIFY(!shown().contains(QLatin1String("knockSecret")));
        QVERIFY(!QJsonDocument(r.saved()).toJson().contains(first));
        QVERIFY(!QJsonDocument(r.status(QStringLiteral("wifi:home"), QStringLiteral("Home"))).toJson().contains(first));
        // Held, as the door says: own from now on, kept as such; an app that
        // isn't paired, or one without a secret here, isn't held
        QVERIFY(!r.knockHeld(m_uid, other));
        QVERIFY(r.knockHeld(m_uid, ed));
        QCOMPARE(shown().value(QLatin1String("knock")).toString(), QStringLiteral("own"));
        QCOMPARE(door().value(QLatin1String("own")).toBool(), true);
        QVERIFY(logged.last().at(1).toString().contains(QLatin1String("Laptop now knocks with a knock of its own")));
        QVERIFY(r.knockHeld(m_uid, ed));   // (again: nothing changes)
        RemoteAccess kept;
        kept.load(r.saved());
        QCOMPARE(kept.doorApps(m_uid).at(0).toObject().value(QLatin1String("own")).toBool(), true);
        QCOMPARE(kept.doorApps(m_uid).at(0).toObject().value(QLatin1String("knockSecret")).toString().toLatin1(), first);
        // Its file made for another pairing of these keys, once its app holds
        // its own: used as it is (what its app knocks with; a new one would
        // shut it out), never made again
        {
            QFile other(knockFile(ed));
            QVERIFY(other.open(QIODevice::WriteOnly));
            other.write(first + '\n' + QByteArray::number(kStart - 60) + '\n');
        }
        QCOMPARE(door().value(QLatin1String("knockSecret")).toString().toLatin1(), first);
        QCOMPARE(shown().value(QLatin1String("knock")).toString(), QStringLiteral("own"));
        QVERIFY(r.knockHeld(m_uid, ed));
        QCOMPARE(fileText(ed), first + '\n' + QByteArray::number(kStart - 60) + '\n');
        // Paired again: a new secret, and the old way until it's held
        remotetests::setClock(kStart + 30);
        QVERIFY(r.openPairing(m_uid, QStringLiteral("use")).isEmpty());
        QVERIFY(r.paired(m_uid, QJsonObject{{"ed25519", ed}, {"mldsa", mldsa}, {"name", "Laptop"}, {"system", "macos"}}).isEmpty());
        const QByteArray second = fileText(ed);
        QCOMPARE(second.size(), 64 + 1 + QByteArray::number(kStart + 30).size() + 1);
        QVERIFY(second.endsWith('\n' + QByteArray::number(kStart + 30) + '\n'));
        QVERIFY(second.left(64) != first);
        QCOMPARE(shown().value(QLatin1String("knock")).toString(), QStringLiteral("old"));
        QCOMPARE(door().value(QLatin1String("own")).toBool(), false);
        // Its file gone once held: none made (a new one would shut its app out
        // for good: review L2), said in the log once, and still its own (never
        // back to the old way): no answer until it's forgotten and paired again
        QVERIFY(r.knockHeld(m_uid, ed));
        QFile::remove(knockFile(ed));
        QVERIFY(!r.knockHeld(m_uid, ed));
        QCOMPARE(door().value(QLatin1String("own")).toBool(), true);
        QVERIFY(!door().contains(QLatin1String("knockSecret")));
        QVERIFY(!QFile::exists(knockFile(ed)));
        QVERIFY(logged.last().at(1).toString().contains(QLatin1String("Laptop's knock secret was lost on this computer; to connect it again, forget it on this Zirah first, then pair it again")));
        qsizetype said = logged.size();
        door();
        door();
        QCOMPARE(logged.size(), said);
        QCOMPARE(shown().value(QLatin1String("knock")).toString(), QStringLiteral("lost"));
        // There but unreadable (broken here): none given, the file kept as it
        // is, said once, and shown as such (not "lost": forgetting it would
        // lose a pairing that may read again: review L2); readable again, given again
        {
            QFile broken(knockFile(ed));
            QVERIFY(broken.open(QIODevice::WriteOnly));
            broken.write(QByteArray(64, 'Z'));
        }
        QVERIFY(!door().contains(QLatin1String("knockSecret")));
        QCOMPARE(fileText(ed), QByteArray(64, 'Z'));
        QCOMPARE(door().value(QLatin1String("own")).toBool(), true);
        QCOMPARE(logged.size(), said + 1);
        QVERIFY(logged.last().at(1).toString().contains(QLatin1String("Laptop's knock secret can't be read on this computer, so it gets no answer; the file is kept as it is")));
        door();
        QCOMPARE(logged.size(), said + 1);
        QCOMPARE(shown().value(QLatin1String("knock")).toString(), QStringLiteral("unreadable"));
        // (one there that can't even be opened: the same)
        QVERIFY(QFile::setPermissions(knockFile(ed), QFileDevice::WriteOwner));
        if (::geteuid() != 0) QCOMPARE(shown().value(QLatin1String("knock")).toString(), QStringLiteral("unreadable"));
        QVERIFY(QFile::setPermissions(knockFile(ed), QFileDevice::ReadOwner | QFileDevice::WriteOwner));
        QVERIFY(!shown().contains(QLatin1String("knockSecret")));
        {
            QFile fixed(knockFile(ed));
            QVERIFY(fixed.open(QIODevice::WriteOnly));
            fixed.write(second);
        }
        QCOMPARE(door().value(QLatin1String("knockSecret")).toString().toLatin1(), second.left(64));
        QCOMPARE(shown().value(QLatin1String("knock")).toString(), QStringLiteral("own"));
        // A secret without when it was paired (as the branch's first builds
        // wrote it), or with something else there, can't be read: the same
        for (const QByteArray &wrong : {second.left(64), second.left(64) + "\n", second.left(64) + "\n-1\n", second.left(64) + "\n12x\n",
                                        second.left(64) + "\n1\n\n", second.left(64) + "\n99999999999999999999\n", second.toUpper()}) {
            QFile w(knockFile(ed));
            QVERIFY(w.open(QIODevice::WriteOnly | QIODevice::Truncate));
            w.write(wrong);
            w.close();
            QVERIFY2(!door().contains(QLatin1String("knockSecret")), wrong.constData());
            QCOMPARE(shown().value(QLatin1String("knock")).toString(), QStringLiteral("unreadable"));
            QCOMPARE(fileText(ed), wrong);
        }
        {
            QFile fixed(knockFile(ed));
            QVERIFY(fixed.open(QIODevice::WriteOnly | QIODevice::Truncate));
            fixed.write(second);
        }
        QCOMPARE(door().value(QLatin1String("knockSecret")).toString().toLatin1(), second.left(64));
        // Forgotten: wiped and gone
        QVERIFY(r.forgetApp(ed));
        QVERIFY(!QFile::exists(knockFile(ed)));
        // A pairing from before (none made then): made the first time the door asks
        RemoteAccess before;
        before.load(QJsonObject{{"desktop", QJsonObject{{"on", true}, {"owner", qint64(m_uid)}, {"where", "any"}}},
                                {"apps", QJsonObject{{QString::number(m_uid), QJsonArray{QJsonObject{{"ed25519", other}, {"mldsa", mldsa}, {"name", "Old laptop"}, {"since", kStart}}}}}}});
        QVERIFY(!QFile::exists(knockFile(other)));
        const QJsonObject d = before.doorApps(m_uid).at(0).toObject();
        QCOMPARE(d.value(QLatin1String("knockSecret")).toString().toLatin1() + '\n' + QByteArray::number(kStart) + '\n', fileText(other));
        QCOMPARE(d.value(QLatin1String("own")).toBool(), false);
        // Its file there but unreadable: kept, never made again; it knocks the old way meanwhile
        {
            QFile broken(knockFile(other));
            QVERIFY(broken.open(QIODevice::WriteOnly));
            broken.write("short");
        }
        QSignalSpy beforeSaid(&before, &RemoteAccess::logged);
        QVERIFY(!before.doorApps(m_uid).at(0).toObject().contains(QLatin1String("knockSecret")));
        QCOMPARE(fileText(other), QByteArray("short"));
        QCOMPARE(before.doorApps(m_uid).at(0).toObject().value(QLatin1String("own")).toBool(), false);
        QCOMPARE(beforeSaid.size(), 1);
        QVERIFY(beforeSaid.last().at(1).toString().contains(QLatin1String("Old laptop's knock secret can't be read on this computer; the file is kept as it is, and Old laptop still knocks the old way")));
        // Unused for 6 months: forgotten, and its secret with it
        remotetests::setClock(kStart + 184LL * 24 * 3600);
        before.tick();
        QVERIFY(before.doorApps(m_uid).isEmpty());
        QVERIFY(!QFile::exists(knockFile(other)));
        // A secret found without its app (or with a name that isn't one): wiped at load
        remotetests::setClock(kStart);
        for (const QString &f : {knockFile(other), m_dir.path() + QStringLiteral("/12.knock-nothex")}) {
            QFile w(f);
            QVERIFY(w.open(QIODevice::WriteOnly));
            w.write(QByteArray(64, 'a'));
        }
        RemoteAccess later;
        later.load(QJsonObject{});
        QVERIFY(!QFile::exists(knockFile(other)));
        QVERIFY(!QFile::exists(m_dir.path() + QStringLiteral("/12.knock-nothex")));
    }

    // Back to 0.9.13 and forward again (tests/knock0913.h, 0.9.13's own code
    // from 8548c1f6): how each pairing knocks and its secret are kept
    void knockAcross0913()
    {
        remotetests::setClock(kStart);
        const auto key = [](char c) { return QString::fromLatin1(QByteArray(32, c).toHex()); };
        const QString own = key('\x11'), old = key('\x12'), gone = key('\x13'), again = key('\x14');
        const QString mldsa = QString::fromLatin1(QByteArray(1952, '\x09').toHex());
        const auto knockFile = [&](const QString &k) { return m_dir.path() + u'/' + QString::number(m_uid) + QStringLiteral(".knock-") + k; };
        const auto fileText = [&](const QString &k) {
            QFile f(knockFile(k));
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        };
        RemoteAccess r;
        r.load(QJsonObject{{"desktop", QJsonObject{{"on", true}, {"owner", qint64(m_uid)}, {"where", "any"}}}});
        for (const QString &k : {own, old, gone, again}) {
            QVERIFY(r.openPairing(m_uid, QStringLiteral("use")).isEmpty());
            QVERIFY(r.paired(m_uid, QJsonObject{{"ed25519", k}, {"mldsa", mldsa}, {"name", k.left(4)}, {"system", "macos"}}).isEmpty());
        }
        // Three hold their own; one still knocks the old way. Each file says
        // the pairing it was made for (when it was paired)
        for (const QString &k : {own, gone, again}) QVERIFY(r.knockHeld(m_uid, k));
        QHash<QString, QByteArray> file, secret;
        for (const QString &k : {own, old, gone, again}) {
            file.insert(k, fileText(k));
            secret.insert(k, file.value(k).left(64));
            QCOMPARE(file.value(k), secret.value(k) + '\n' + QByteArray::number(kStart) + '\n');
        }

        // 0.9.13 takes the state as saved, and does what it does with it: one
        // app may only see now, one was used (its hour noted), one forgotten,
        // one forgotten and then paired again (the same app's keys), then saves it
        QJsonObject apps = knock0913::load(r.saved());
        QVERIFY(knock0913::setAppMay(apps, own, QStringLiteral("see")));
        knock0913::used(apps, m_uid, QJsonArray{QJsonObject{{"key", own}}}, kStart + 7200);
        knock0913::forgetUnused(apps, kStart + 7200, {});
        QVERIFY(knock0913::forgetApp(apps, gone));
        QVERIFY(knock0913::forgetApp(apps, again));
        knock0913::paired(apps, m_uid, again, mldsa, QStringLiteral("Again"), QStringLiteral("macos"), QStringLiteral("use"), kStart + 7200);
        const QJsonObject back = knock0913::saved(r.saved(), apps);
        const auto entry = [&](const QString &k) {
            for (const QJsonValue &v : knock0913::appsOf(apps, m_uid))
                if (v.toObject().value(QLatin1String("ed25519")).toString() == k) return v.toObject();
            return QJsonObject();
        };
        // It keeps how the one that holds its own knocks (it keeps what it
        // doesn't know of an entry it changes); the one paired again is a new
        // pairing; it never touches the secrets
        QCOMPARE(entry(own).value(QLatin1String("knock")).toString(), QStringLiteral("own"));
        QCOMPARE(entry(own).value(QLatin1String("may")).toString(), QStringLiteral("see"));
        QCOMPARE(entry(own).value(QLatin1String("used")).toInteger(), kStart + 7200);
        QVERIFY(!entry(old).contains(QLatin1String("knock")));
        QVERIFY(!entry(again).contains(QLatin1String("knock")));
        QVERIFY(entry(gone).isEmpty());
        QCOMPARE(entry(again).value(QLatin1String("since")).toInteger(), kStart + 7200);
        for (const QString &k : {own, old, gone, again}) QCOMPARE(fileText(k), file.value(k));
        QVERIFY(!QJsonDocument(back).toJson().contains(secret.value(own)));

        // Forward again: the same secrets, each app as it knocked; the
        // forgotten one's wiped; the one paired again a new pairing, with a
        // new secret (the one kept for its keys from before the Forget is
        // wiped: review low 2; no app holds the new one yet), which its app
        // takes on its way in, the old way until it holds it
        RemoteAccess forward;
        forward.load(back);
        QVERIFY(!QFile::exists(knockFile(gone)));
        const auto door = [&](const QString &k) {
            for (const QJsonValue &v : forward.doorApps(m_uid))
                if (v.toObject().value(QLatin1String("ed25519")).toString() == k) return v.toObject();
            return QJsonObject();
        };
        QCOMPARE(forward.doorApps(m_uid).size(), 3);
        QCOMPARE(door(own).value(QLatin1String("own")).toBool(), true);
        QCOMPARE(door(own).value(QLatin1String("knockSecret")).toString().toLatin1(), secret.value(own));
        QCOMPARE(door(own).value(QLatin1String("may")).toString(), QStringLiteral("see"));
        QCOMPARE(door(old).value(QLatin1String("own")).toBool(), false);
        QCOMPARE(door(old).value(QLatin1String("knockSecret")).toString().toLatin1(), secret.value(old));
        QCOMPARE(door(again).value(QLatin1String("own")).toBool(), false);
        const QByteArray fresh = door(again).value(QLatin1String("knockSecret")).toString().toLatin1();
        QVERIFY(QRegularExpression(QStringLiteral("^[0-9a-f]{64}$")).match(QString::fromLatin1(fresh)).hasMatch());
        QVERIFY(fresh != secret.value(again));
        QCOMPARE(fileText(again), fresh + '\n' + QByteArray::number(kStart + 7200) + '\n');
        QCOMPARE(door(again).value(QLatin1String("knockSecret")).toString().toLatin1(), fresh);   // (made once: the same the next time)
        for (const QString &k : {own, old}) QCOMPARE(fileText(k), file.value(k));
        secret.insert(again, fresh);
        const QJsonArray shown = forward.status(QStringLiteral("wifi:home"), QStringLiteral("Home")).value(QLatin1String("desktop")).toObject().value(QLatin1String("apps")).toArray();
        QStringList knocks;
        for (const QJsonValue &v : shown) knocks << v.toObject().value(QLatin1String("key")).toString().left(2) + u'=' + v.toObject().value(QLatin1String("knock")).toString();
        knocks.sort();
        QCOMPARE(knocks, (QStringList{QStringLiteral("11=own"), QStringLiteral("12=old"), QStringLiteral("14=old")}));
        QVERIFY(forward.knockHeld(m_uid, again));
        QCOMPARE(door(again).value(QLatin1String("own")).toBool(), true);
        // And back and forth again: nothing changes (each file is its pairing's)
        RemoteAccess third;
        third.load(knock0913::saved(forward.saved(), knock0913::load(forward.saved())));
        QStringList held, same;
        for (const QJsonValue &v : third.doorApps(m_uid)) {
            const QString k = v.toObject().value(QLatin1String("ed25519")).toString();
            if (v.toObject().value(QLatin1String("knockSecret")).toString().toLatin1() == secret.value(k)) same << k;
            if (v.toObject().value(QLatin1String("own")).toBool()) held << k;
        }
        held.sort();
        same.sort();
        QCOMPARE(held, (QStringList{own, again}));
        QCOMPARE(same, (QStringList{own, old, again}));
    }

    void removing()
    {
        RemoteAccess r;
        QVERIFY(!setUp(r).isEmpty());
        QVERIFY(r.removeSecondStep(m_uid));
        QVERIFY(!QFile::exists(file()));
        QCOMPARE(r.secondStep(m_uid).value(QLatin1String("set")).toBool(), false);
        QVERIFY(!r.saved().value(QLatin1String("second")).toObject().contains(QString::number(m_uid)));
    }

    // Long days (CONTRACT.md): sessions end some time after signing in, if the owner says
    void endAfter()
    {
        RemoteAccess r;
        QSignalSpy logged(&r, &RemoteAccess::logged);
        QCOMPARE(r.endAfter(), 0);   // never, unless chosen
        const auto shown = [&] { return r.status(QStringLiteral("wifi:home"), QStringLiteral("Home")).value(QLatin1String("desktop")).toObject().value(QLatin1String("endAfter")).toInt(-1); };
        QCOMPARE(shown(), 0);
        r.setEndAfter(8 * 3600);
        QCOMPARE(r.endAfter(), 8 * 3600);
        QCOMPARE(shown(), 8 * 3600);
        QCOMPARE(logged.size(), 1);
        QVERIFY(logged.at(0).at(1).toString().contains(QLatin1String("8 hours")));
        // The same again: nothing logged
        r.setEndAfter(8 * 3600);
        QCOMPARE(logged.size(), 1);
        // Kept, and read back as it was
        RemoteAccess again;
        again.load(r.saved());
        QCOMPARE(again.endAfter(), 8 * 3600);
        // Out of range: an hour at least, a day at most; 0 or less: never
        r.setEndAfter(60);
        QCOMPARE(r.endAfter(), 3600);
        r.setEndAfter(7 * 24 * 3600);
        QCOMPARE(r.endAfter(), 24 * 3600);
        r.setEndAfter(-5);
        QCOMPARE(r.endAfter(), 0);
        QVERIFY(logged.last().at(1).toString().contains(QLatin1String("no longer")));
        // A saved file with nonsense in it: never, or in range
        RemoteAccess odd;
        odd.load(QJsonObject{{"endAfter", 5}});
        QCOMPARE(odd.endAfter(), 3600);
        odd.load(QJsonObject{{"endAfter", "twelve"}});
        QCOMPARE(odd.endAfter(), 0);
        // Sooner is anyone's at the computer; later or never the administrator's
        QVERIFY(RemoteAccess::endsSooner(4 * 3600, 0));
        QVERIFY(RemoteAccess::endsSooner(4 * 3600, 8 * 3600));
        QVERIFY(!RemoteAccess::endsSooner(0, 8 * 3600));
        QVERIFY(!RemoteAccess::endsSooner(12 * 3600, 8 * 3600));
        QVERIFY(!RemoteAccess::endsSooner(8 * 3600, 8 * 3600));
    }
};

QTEST_GUILESS_MAIN(TestRemoteSecond)
#include "tst_remotesecond.moc"
