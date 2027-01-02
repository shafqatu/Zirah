// Zirah Remote through a relay, the shell's plain rules (remoterelay.h):
// what the line is given, when it starts again, and what it says of its link.
//
//   make tests APP=remoterelay
#include "remoterelay.h"

#include <QTest>

namespace {
const QString kKey = QStringLiteral("3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c");
const QString kOther = QStringLiteral("d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a");

QJsonObject door(const QString &name, const QString &key, const QStringList &addresses)
{
    return QJsonObject{{"relay", QJsonObject{{"name", name}, {"addresses", QJsonArray::fromStringList(addresses)}, {"key", key}}}};
}

QVariantMap status(const QString &host, const QString &key, const QStringList &addresses)
{
    // (as Control Panel's status has it: the desktop's relay, with what Control Panel shows too)
    return QVariantMap{{QStringLiteral("here"), true},
                       {QStringLiteral("relay"), QVariantMap{{QStringLiteral("host"), host}, {QStringLiteral("port"), 443},
                                                             {QStringLiteral("key"), key}, {QStringLiteral("addresses"), addresses},
                                                             {QStringLiteral("used"), true}, {QStringLiteral("state"), QStringLiteral("linked")}}}};
}
}   // namespace

class RemoteRelayTest : public QObject
{
    Q_OBJECT

private slots:
    void fromTheSecurityService()
    {
        // RemoteDoor's and the status's say the same relay the same way
        const QStringList at{QStringLiteral("203.0.113.5:443"), QStringLiteral("[2001:db8::5]:443")};
        const QJsonObject a = remoterelay::fromDoor(door(QStringLiteral("relay.example.com"), kKey, at));
        const QJsonObject b = remoterelay::fromStatus(status(QStringLiteral("relay.example.com"), kKey, at));
        QCOMPARE(a, b);
        QCOMPARE(a.value("name").toString(), QStringLiteral("relay.example.com"));
        QCOMPARE(a.value("key").toString(), kKey);
        QCOMPARE(a.value("addresses").toArray(), QJsonArray::fromStringList(at));
        QCOMPARE(a.keys(), (QStringList{"addresses", "key", "name"}));
        // (none, before it's looked up: the line starts with its name and key and waits)
        QCOMPARE(remoterelay::fromDoor(door(QStringLiteral("relay.example.com"), kKey, {})).value("addresses").toArray(), QJsonArray());
        // None set
        QVERIFY(remoterelay::fromDoor(QJsonObject{{"keys", "x"}}).isEmpty());
        QVERIFY(remoterelay::fromStatus(QVariantMap{{QStringLiteral("relay"), QVariantMap()}}).isEmpty());
        QVERIFY(remoterelay::fromStatus(QVariantMap()).isEmpty());
        // Where it isn't used (on for trusted networks only, on one that
        // isn't): none, but it's still the one set
        QVariantMap away = status(QStringLiteral("relay.example.com"), kKey, at);
        QVariantMap r = away.value(QStringLiteral("relay")).toMap();
        r.insert(QStringLiteral("used"), false);
        away.insert(QStringLiteral("relay"), r);
        QVERIFY(remoterelay::fromStatus(away).isEmpty());
        QCOMPARE(remoterelay::setOf(away), QStringLiteral("relay.example.com ") + kKey);
        r.remove(QStringLiteral("used"));
        away.insert(QStringLiteral("relay"), r);
        QVERIFY(remoterelay::fromStatus(away).isEmpty());
        // (with no network at all, "here" is false, but on any network it's used)
        QVariantMap none = status(QStringLiteral("relay.example.com"), kKey, at);
        none.insert(QStringLiteral("here"), false);
        QCOMPARE(remoterelay::fromStatus(none), a);
        // The one set: by its name and key, as idOf says the one used
        QCOMPARE(remoterelay::setOf(status(QStringLiteral("relay.example.com"), kKey, at)), remoterelay::idOf(a));
        QCOMPARE(remoterelay::setOf(status(QStringLiteral("relay.example.com"), kKey, {})), remoterelay::idOf(a));
        QCOMPARE(remoterelay::setOf(QVariantMap{{QStringLiteral("relay"), QVariantMap{{QStringLiteral("host"), QString()}, {QStringLiteral("key"), QString()}}}}), QString());
        QCOMPARE(remoterelay::setOf(status(QStringLiteral("relay.example.com"), QString(), at)), QString());   // (not the owner: no key)
        QCOMPARE(remoterelay::setOf(status(QStringLiteral("Relay.example.com"), kKey, at)), QString());
        QCOMPARE(remoterelay::setOf(QVariantMap()), QString());
    }

    void onlyWhatItShouldBe()
    {
        // Anything else the security service would never send is no relay
        const QStringList at{QStringLiteral("203.0.113.5:443")};
        for (const QString &name : {QString(), QStringLiteral("Relay.example.com"), QStringLiteral("relay example.com"), QStringLiteral("relay/x"),
                                    QStringLiteral("relay\n.example.com"), QStringLiteral("relay.example.com\n"), QString(254, u'a')})
            QVERIFY2(remoterelay::fromDoor(door(name, kKey, at)).isEmpty(), qPrintable(name));
        for (const QString &key : {QString(), kKey.left(63), kKey + u'0', kKey + u'\n', kKey.toUpper(), QString(kKey).replace(0, 1, u'g')})
            QVERIFY2(remoterelay::fromDoor(door(QStringLiteral("relay.example.com"), key, at)).isEmpty(), qPrintable(key));
        QVERIFY(!remoterelay::fromDoor(door(QString(253, u'a'), kKey, at)).isEmpty());
        QVERIFY(!remoterelay::fromDoor(door(QStringLiteral("2001:db8::5"), kKey, at)).isEmpty());
        // Addresses: only ip:port and [ip6]:port, each once, at most 16
        QStringList many{QStringLiteral("203.0.113.5:443"), QStringLiteral("203.0.113.5:443"), QStringLiteral("relay.example.com:443"),
                         QStringLiteral("203.0.113.6"), QStringLiteral("203.0.113.7:0"), QStringLiteral("203.0.113.8:65536"),
                         QStringLiteral("2001:db8::5:443"), QStringLiteral("[2001:db8::5]:443"), QStringLiteral("[2001:db8::5%eth0]:443"),
                         QStringLiteral("203.0.113.9:443 "), QStringLiteral("203.0.113.10:443\n"), QStringLiteral("[2001:db8::6]:65535")};
        QCOMPARE(remoterelay::fromDoor(door(QStringLiteral("relay.example.com"), kKey, many)).value("addresses").toArray(),
                 QJsonArray::fromStringList({QStringLiteral("203.0.113.5:443"), QStringLiteral("[2001:db8::5]:443"), QStringLiteral("[2001:db8::6]:65535")}));
        QStringList twenty;
        for (int i = 1; i <= 20; ++i) twenty << QStringLiteral("203.0.113.%1:443").arg(i);
        QCOMPARE(remoterelay::fromDoor(door(QStringLiteral("relay.example.com"), kKey, twenty)).value("addresses").toArray().size(), 16);
    }

    void startsAgainOrTells()
    {
        using remoterelay::Change;
        const QJsonObject none;
        const QJsonObject one = remoterelay::make(QStringLiteral("relay.example.com"), kKey, QJsonArray{"203.0.113.5:443"});
        const QJsonObject moved = remoterelay::make(QStringLiteral("relay.example.com"), kKey, QJsonArray{"203.0.113.6:443"});
        const QJsonObject otherPort = remoterelay::make(QStringLiteral("relay.example.com"), kKey, QJsonArray{"203.0.113.5:8443"});
        const QJsonObject otherName = remoterelay::make(QStringLiteral("relay2.example.com"), kKey, QJsonArray{"203.0.113.5:443"});
        const QJsonObject otherKey = remoterelay::make(QStringLiteral("relay.example.com"), kOther, QJsonArray{"203.0.113.5:443"});
        const QString unset, set = remoterelay::idOf(one), setName = remoterelay::idOf(otherName), setKey = remoterelay::idOf(otherKey);
        // (the line started for WALLS, going through RUNNING; the service says SET, NOW)
        QCOMPARE(remoterelay::change(unset, none, unset, none), Change::None);
        QCOMPARE(remoterelay::change(set, one, set, one), Change::None);
        QCOMPARE(remoterelay::change(set, none, set, none), Change::None);
        // Set, removed, another name or key: the line starts again (its walls)
        QCOMPARE(remoterelay::change(unset, none, set, one), Change::Again);
        QCOMPARE(remoterelay::change(unset, none, set, none), Change::Again);
        QCOMPARE(remoterelay::change(set, one, unset, none), Change::Again);
        QCOMPARE(remoterelay::change(set, none, unset, none), Change::Again);
        QCOMPARE(remoterelay::change(set, one, setName, otherName), Change::Again);
        QCOMPARE(remoterelay::change(set, one, setKey, otherKey), Change::Again);
        QCOMPARE(remoterelay::change(set, none, setKey, none), Change::Again);
        // Not used on this network any more, or used again: told, not started
        // again (kept sessions stay kept)
        QCOMPARE(remoterelay::change(set, one, set, none), Change::Tell);
        QCOMPARE(remoterelay::change(set, none, set, one), Change::Tell);
        // New addresses (or another port, the same relay): told to the line
        QCOMPARE(remoterelay::change(set, one, set, moved), Change::Tell);
        QCOMPARE(remoterelay::change(set, one, set, otherPort), Change::Tell);
        QCOMPARE(remoterelay::change(set, one, set, remoterelay::make(QStringLiteral("relay.example.com"), kKey, {})), Change::Tell);
        // The same addresses in another order: nothing for the line
        const QJsonObject two = remoterelay::make(QStringLiteral("relay.example.com"), kKey, QJsonArray{"203.0.113.5:443", "[2001:db8::5]:443"});
        const QJsonObject turned = remoterelay::make(QStringLiteral("relay.example.com"), kKey, QJsonArray{"[2001:db8::5]:443", "203.0.113.5:443"});
        QCOMPARE(remoterelay::change(set, two, set, turned), Change::None);
        QCOMPARE(remoterelay::change(set, two, set, one), Change::Tell);
        // The seal's walls: by the relay set, used here or not
        QCOMPARE(remoterelay::spec(unset), QStringLiteral("remote-line"));
        QCOMPARE(remoterelay::spec(set), QStringLiteral("remote-line-relay"));
    }

    // A line that keeps stopping (linestops): the 5th start in ten minutes
    // is the last; older ones let go; what Control Panel is told then
    void stopsTooOften()
    {
        QList<qint64> starts;
        const qint64 t0 = 1798845600;
        for (int i = 0; i < linestops::kMost; ++i) {
            QVERIFY(!linestops::tooOften(starts, t0 + i * 60));
            starts.append(t0 + i * 60);
        }
        // (five started, each stopped: the sixth isn't)
        QVERIFY(linestops::tooOften(starts, t0 + 5 * 60));
        QCOMPARE(starts.size(), 5);
        // Ten minutes after the first: it's let go, one more start
        QVERIFY(!linestops::tooOften(starts, t0 + 601));
        QCOMPARE(starts.size(), 4);
        starts.append(t0 + 601);
        QVERIFY(linestops::tooOften(starts, t0 + 602));
        // A long quiet: all let go
        QVERIFY(!linestops::tooOften(starts, t0 + 3600));
        QVERIFY(starts.isEmpty());
        // Said as the last reason while it's one to mend
        QCOMPARE(linestops::stoppedWhy(QString()), QStringLiteral("stopped-often"));
        QCOMPARE(linestops::stoppedWhy(QStringLiteral("service-away")), QStringLiteral("stopped-often"));
        QCOMPARE(linestops::stoppedWhy(QStringLiteral("stopped-often")), QStringLiteral("stopped-often"));
        QCOMPARE(linestops::stoppedWhy(QStringLiteral("odd")), QStringLiteral("stopped-often"));
        for (const char *w : {"user-manager", "firewall", "firewall-library"})
            QCOMPARE(linestops::stoppedWhy(QString::fromLatin1(w)), QString::fromLatin1(w));
    }

    void theLineSays()
    {
        // As CONTRACT.md has it
        QCOMPARE(remoterelay::linkOf(QJsonObject{{"state", "linked"}, {"why", ""}, {"via", "udp"}, {"address", "203.0.113.5:443"}}),
                 (QJsonObject{{"state", "linked"}, {"why", ""}, {"via", "udp"}, {"address", "203.0.113.5:443"}}));
        QCOMPARE(remoterelay::linkOf(QJsonObject{{"state", "linked"}, {"via", "tcp"}, {"address", "[2001:DB8::5]:443"}}),
                 (QJsonObject{{"state", "linked"}, {"why", ""}, {"via", "tcp"}, {"address", "[2001:db8::5]:443"}}));
        QCOMPARE(remoterelay::linkOf(QJsonObject{{"state", "refused"}, {"why", "not-allowed"}, {"via", "udp"}}),
                 (QJsonObject{{"state", "refused"}, {"why", "not-allowed"}, {"via", "udp"}, {"address", ""}}));
        for (const char *why : {"not-allowed", "key-changed", "other-version", "full"})
            QCOMPARE(remoterelay::linkOf(QJsonObject{{"state", "refused"}, {"why", why}}).value("why").toString(), QString::fromLatin1(why));
        QCOMPARE(remoterelay::linkOf(QJsonObject{{"state", "linking"}}),
                 (QJsonObject{{"state", "linking"}, {"why", ""}, {"via", ""}, {"address", ""}}));
        QCOMPARE(remoterelay::linkOf(QJsonObject{{"state", "unreachable"}}).value("state").toString(), QStringLiteral("unreachable"));
        // Kept to what's known: a why only when refused, no other words
        QCOMPARE(remoterelay::linkOf(QJsonObject{{"state", "linked"}, {"why", "full"}}).value("why").toString(), QString());
        QCOMPARE(remoterelay::linkOf(QJsonObject{{"state", "refused"}, {"why", "<b>hello</b>"}}).value("why").toString(), QString());
        QCOMPARE(remoterelay::linkOf(QJsonObject{{"state", "linked"}, {"via", "quic"}}).value("via").toString(), QString());
        QCOMPARE(remoterelay::linkOf(QJsonObject{{"state", "linked"}, {"address", "relay.example.com:443"}}).value("address").toString(), QString());
        QCOMPARE(remoterelay::linkOf(QJsonObject{{"state", "linked"}, {"address", "203.0.113.5:99999"}}).value("address").toString(), QString());
        QCOMPARE(remoterelay::linkOf(QJsonObject{{"state", "linked"}, {"address", 443}}).value("address").toString(), QString());
        QVERIFY(remoterelay::linkOf(QJsonObject{{"state", "up"}}).isEmpty());
        QVERIFY(remoterelay::linkOf(QJsonObject{{"state", 1}}).isEmpty());
        QVERIFY(remoterelay::linkOf(QJsonObject()).isEmpty());
    }

    void toTheSecurityService()
    {
        // RemoteDoorState's relay: what the line said, and which relay it's about
        const QJsonObject one = remoterelay::make(QStringLiteral("relay.example.com"), kKey, QJsonArray{"203.0.113.5:443"});
        const QJsonObject link = remoterelay::linkOf(QJsonObject{{"state", "linked"}, {"via", "tcp"}, {"address", "203.0.113.5:443"}});
        QCOMPARE(remoterelay::forSecurity(link, one), (QJsonObject{{"state", "linked"}, {"why", ""}, {"via", "tcp"}, {"address", "203.0.113.5:443"},
                                                                   {"name", "relay.example.com"}, {"key", kKey}}));
        // (nothing said yet, or no relay: nothing)
        QVERIFY(remoterelay::forSecurity({}, one).isEmpty());
        QVERIFY(remoterelay::forSecurity(link, {}).isEmpty());
    }

    void howAnAppCameIn()
    {
        QCOMPARE(remoterelay::pathWords(QString()), QString());
        QCOMPARE(remoterelay::pathWords(QStringLiteral("udp")), QString());
        QCOMPARE(remoterelay::pathWords(QStringLiteral("tcp")), QStringLiteral(" over TCP 443"));
        QCOMPARE(remoterelay::pathWords(QStringLiteral("relay")), QStringLiteral(" through the relay"));
        QCOMPARE(remoterelay::pathWords(QStringLiteral("relay-tcp")), QStringLiteral(" through the relay, over TCP 443"));
        QCOMPARE(remoterelay::pathWords(QStringLiteral("<b>")), QString());
    }
};

QTEST_GUILESS_MAIN(RemoteRelayTest)
#include "tst_remoterelay.moc"
