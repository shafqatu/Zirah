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
#include "../secondstep.h"
#include "../../keyring/totp.h"
#include "../../shell/remoterelay.h"

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkInterface>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>
#include <QUrlQuery>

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
        QCOMPARE(r.setRelay(QJsonObject{{"host", "relay.example.com"}, {"key", kPublic}}, m_uid),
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
            QCOMPARE(RemoteAccess::usable({a, QHostAddress(QStringLiteral("203.0.113.5"))}), QList<QHostAddress>{QHostAddress(QStringLiteral("203.0.113.5"))});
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
        QCOMPARE(r.setRelay(QJsonObject{{"host", "relay.example.com"}, {"port", 4433}, {"key", kRelayKey}}, m_uid), QString());
        QVERIFY(r.hasRelay());
        QCOMPARE(changed.size(), 1);
        QCOMPARE(logged.size(), 1);
        QVERIFY(logged.first().at(1).toString().startsWith(QStringLiteral("Zirah Remote goes through the relay relay.example.com:4433 now (its key begins 3d4017c3e843895a)")));
        QCOMPARE(logged.first().at(2).toLongLong(), qint64(m_uid));   // (its key: only theirs to see in Security Center)
        // (on: looked up at once)
        QCOMPARE(lookUp.size(), 1);
        QCOMPARE(lookUp.first().at(1).toString(), QStringLiteral("relay.example.com"));
        // The same again: nothing
        QCOMPARE(r.setRelay(QJsonObject{{"host", "relay.example.com"}, {"port", 4433}, {"key", kRelayKey}}, m_uid), QString());
        QCOMPARE(changed.size(), 1);
        // Kept with the rest, and back from it
        const QJsonObject saved = r.saved().value(QLatin1String("relay")).toObject();
        QCOMPARE(saved, (QJsonObject{{"host", "relay.example.com"}, {"port", 4433}, {"key", kRelayKey}}));
        RemoteAccess again;
        again.load(r.saved());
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
        QVERIFY(r.setRelay(QJsonObject{{"host", "relay.example.com"}, {"key", kRelayKey}}, m_uid).isEmpty());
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
        QVERIFY(r.setRelay(QJsonObject{{"host", "relay.example.com"}, {"port", 8443}, {"key", kRelayKey}}, m_uid).isEmpty());
        QCOMPARE(r.relayAddresses(), QStringList{"203.0.113.5:8443"});
        QCOMPARE(lookUp.size(), 0);
        // Another name: looked up at once, nothing of the old one's kept
        QVERIFY(r.setRelay(QJsonObject{{"host", "relay2.example.com"}, {"key", kRelayKey}}, m_uid).isEmpty());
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
                                       QHostAddress(QStringLiteral("203.0.113.4")), QHostAddress(QStringLiteral("203.0.113.5"))}).size(), 4);
        // Name servers that turn six round: the four it had stay, first
        QList<QHostAddress> six;
        for (int i = 1; i <= 6; ++i) six << QHostAddress(QStringLiteral("203.0.113.%1").arg(i));
        const QList<QHostAddress> had = RemoteAccess::usable(six);
        QCOMPARE(had, six.mid(0, 4));
        for (int turn = 1; turn < 6; ++turn) {
            QList<QHostAddress> turned = six.mid(turn) + six.mid(0, turn);
            QCOMPARE(RemoteAccess::usable(turned, had), had);
        }
        // (one of them gone: the other three first, then the next one found)
        const QList<QHostAddress> less{six[5], six[4], six[0], six[2], six[3]};
        QCOMPARE(RemoteAccess::usable(less, had), (QList<QHostAddress>{six[0], six[2], six[3], six[5]}));
        // (and the line gets them in that order from the lookups too)
        r.relayTick(QStringLiteral("wifi:office"));
        QVERIFY(r.setRelay(QJsonObject{{"host", "relay.example.com"}, {"key", kRelayKey}}, m_uid).isEmpty());
        r.lookedUp(lookUp.takeLast().at(0).toULongLong(), six, QString());
        QCOMPARE(r.relayIps(), (QStringList{"203.0.113.1", "203.0.113.2", "203.0.113.3", "203.0.113.4"}));
        remotetests::setClock(kStart + 6000);
        r.relayTick(QStringLiteral("wifi:office"));
        changed.clear();
        r.lookedUp(lookUp.takeLast().at(0).toULongLong(), six.mid(3) + six.mid(0, 3), QString());
        QCOMPARE(r.relayIps(), (QStringList{"203.0.113.1", "203.0.113.2", "203.0.113.3", "203.0.113.4"}));
        QCOMPARE(changed.size(), 0);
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
        QVERIFY(r.setRelay(QJsonObject{{"host", "relay.example.com"}, {"key", kRelayKey}}, m_uid).isEmpty());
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
        QCOMPARE(relayNow(), (QJsonObject{{"host", ""}, {"port", 443}, {"key", ""}, {"addresses", QJsonArray()}, {"found", ""}, {"used", false},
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
                 QByteArray("flush set inet zirah remote_line4\nflush set inet zirah remote_line6\n"
                            "add element inet zirah remote_line4 { 203.0.113.5 . udp . 4433, 203.0.113.5 . tcp . 443, 198.51.100.7 . udp . 4433, "
                            "198.51.100.7 . tcp . 443, 127.0.0.1 . udp . 41234, 127.0.0.1 . udp . 35000, 224.0.0.251 . udp . 5353 }\n"
                            "add element inet zirah remote_line6 { 2001:db8::5 . udp . 4433, 2001:db8::5 . tcp . 443, ff02::fb . udp . 5353 }\n"));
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
        QCOMPARE(linerules::fenceScript(f), QByteArray("flush set inet zirah remote_line4\nflush set inet zirah remote_line6\n"));
        QVERIFY(f == linerules::Fence());

        // Its scopes, in one go, added (the set never emptied: a scope in it
        // stays held); anything that isn't plainly a path is left out
        QCOMPARE(linerules::scopesScript({path, path, QStringLiteral("a\" b"), QStringLiteral("a b"), QStringLiteral("../x"), QString()}),
                 QByteArray("add element inet zirah remote_line { \"") + path.toLatin1() + "\" }\n");
        QCOMPARE(linerules::scopesScript({}), QByteArray());
        QCOMPARE(linerules::scopesScript({QStringLiteral("../x")}), QByteArray());
        QVERIFY(!linerules::scopesScript({path, path + QStringLiteral("x")}).contains("flush"));

        // And the firewall's fixed part has them, at the scope's level, jumped
        // to from the output chain only for that scope
        QFile conf(QStringLiteral(ZIRAH_NFTABLES_CONF));
        QVERIFY(conf.open(QIODevice::ReadOnly));
        const QString nft = QString::fromUtf8(conf.readAll());
        for (const char *set : {"set remote_line {\n\t\ttype cgroupsv2\n", "set remote_line4 {\n\t\ttype ipv4_addr . inet_proto . inet_service\n",
                                "set remote_line6 {\n\t\ttype ipv6_addr . inet_proto . inet_service\n"})
            QVERIFY2(nft.contains(QLatin1String(set)), set);
        QVERIFY(nft.contains(QStringLiteral("socket cgroupv2 level %1 @remote_line jump remote_line_out\n").arg(linerules::kScopeLevel)));
        const qsizetype out = nft.indexOf(QLatin1String("chain remote_line_out {"));
        QVERIFY(out > 0);
        QCOMPARE(nft.mid(out, nft.indexOf(QLatin1String("\n\t}"), out) - out + 3),
                 QStringLiteral("chain remote_line_out {\n"
                                "\t\t# Answers only (the reply direction of a connection that came in, as\n"
                                "\t\t# the input chain decided): never another program's flow that the\n"
                                "\t\t# line's packet happens to fit (a port another socket just closed)\n"
                                "\t\tct direction reply accept\n"
                                "\t\tmeta l4proto { tcp, udp } ip daddr . meta l4proto . th dport @remote_line4 accept\n"
                                "\t\tmeta l4proto { tcp, udp } ip6 daddr . meta l4proto . th dport @remote_line6 accept\n"
                                "\t\tcounter drop\n"
                                "\t}"));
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
