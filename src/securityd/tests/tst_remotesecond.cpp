// The security service's side of Zirah Remote's second step (remote.h):
// setting it up for the program that began it, who it's asked of, each code
// once, and the locks on wrong numbers (one app's, and all apps' together);
// and where the line over TCP is let in (W1)
#include "../remote.h"
#include "../secondstep.h"
#include "../../keyring/totp.h"

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>
#include <QUrlQuery>

#include <unistd.h>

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

    void removing()
    {
        RemoteAccess r;
        QVERIFY(!setUp(r).isEmpty());
        QVERIFY(r.removeSecondStep(m_uid));
        QVERIFY(!QFile::exists(file()));
        QCOMPARE(r.secondStep(m_uid).value(QLatin1String("set")).toBool(), false);
        QVERIFY(!r.saved().value(QLatin1String("second")).toObject().contains(QString::number(m_uid)));
    }
};

QTEST_GUILESS_MAIN(TestRemoteSecond)
#include "tst_remotesecond.moc"
