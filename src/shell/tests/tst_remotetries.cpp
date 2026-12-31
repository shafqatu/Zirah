// Wrong passwords at remote desktop's door (remotetries.h): whom they count
// against, straight here and through the relay, and when sign-ins stop.
//
//   make tests APP=remotetries
#include "remotetries.h"

#include <QTest>

using remotetries::Tries;
using remotetries::who;

namespace {
constexpr qint64 kAt = 1'800'000'000;   // a time, in seconds
const QString kApp = QStringLiteral("0123456789abcdef"), kOther = QStringLiteral("fedcba9876543210");

// N wrong ones (a second apart from AT); the last's tries left
int wrongs(Tries &t, const remotetries::Who &w, int n, qint64 at = kAt)
{
    int left = -1;
    for (int i = 0; i < n; ++i) left = t.wrong(w, at + i);
    return left;
}
}   // namespace

class RemoteTriesTest : public QObject
{
    Q_OBJECT

private slots:
    void places()
    {
        // IPv4 as it is (written as IPv6 too); IPv6 by its /64
        QCOMPARE(remotetries::placeOf(QStringLiteral("198.51.100.7")), QStringLiteral("198.51.100.7"));
        QCOMPARE(remotetries::placeOf(QStringLiteral("::ffff:198.51.100.7")), QStringLiteral("198.51.100.7"));
        QCOMPARE(remotetries::placeOf(QStringLiteral("2001:db8:1:2::5")), QStringLiteral("2001:db8:1:2::/64"));
        QCOMPARE(remotetries::placeOf(QStringLiteral("2001:db8:1:2:ffff:1:2:3")), remotetries::placeOf(QStringLiteral("2001:db8:1:2::5")));
        QVERIFY(remotetries::placeOf(QStringLiteral("2001:db8:1:3::5")) != remotetries::placeOf(QStringLiteral("2001:db8:1:2::5")));
        // Through the relay: no place at all, whatever it says
        QCOMPARE(who(kApp, QStringLiteral("198.51.100.7"), true).place, QString());
        QVERIFY(who(kApp, QStringLiteral("198.51.100.7"), true).relay);
    }

    void straightHere()
    {
        // 5 from one app in ten minutes, from wherever: that app is ignored
        Tries t;
        for (int i = 0; i < 4; ++i) QCOMPARE(t.wrong(who(kApp, QStringLiteral("203.0.113.%1").arg(i + 1), false), kAt + i), 4 - i);
        const auto last = who(kApp, QStringLiteral("203.0.113.9"), false);
        QCOMPARE(t.wrong(last, kAt + 4), 0);
        QVERIFY(!t.ignore(last, kAt + 4));
        QVERIFY(t.ignored(who(kApp, QStringLiteral("192.0.2.1"), false), kAt + 5));
        QVERIFY(t.ignored(who(kApp, QStringLiteral("192.0.2.1"), true), kAt + 5));   // (the app: whichever way it comes)
        QVERIFY(t.ignored(who(kOther, QStringLiteral("203.0.113.9"), false), kAt + 5));   // (and that address)
        QVERIFY(!t.ignored(who(kOther, QStringLiteral("203.0.113.1"), false), kAt + 5));
        // Ten minutes on: in again
        QVERIFY(!t.ignored(who(kApp, QStringLiteral("192.0.2.1"), false), kAt + 4 + 600));

        // 5 from one place (an IPv6 /64), by any apps: that place
        Tries p;
        for (int i = 0; i < 5; ++i) p.wrong(who(QStringLiteral("app%1").arg(i), QStringLiteral("2001:db8:7:7::%1").arg(i + 1), false), kAt + i);
        QVERIFY(!p.ignore(who(QStringLiteral("app4"), QStringLiteral("2001:db8:7:7::5"), false), kAt + 4));
        QVERIFY(p.ignored(who(QStringLiteral("app9"), QStringLiteral("2001:db8:7:7:abcd::1"), false), kAt + 5));
        QVERIFY(!p.ignored(who(QStringLiteral("app9"), QStringLiteral("2001:db8:7:8::1"), false), kAt + 5));
        QVERIFY(!p.ignored(who(QStringLiteral("app0"), QStringLiteral("2001:db8:7:8::1"), false), kAt + 5));

        // Wrong ones older than ten minutes don't count
        Tries o;
        const auto w = who(kApp, QStringLiteral("198.51.100.1"), false);
        QCOMPARE(wrongs(o, w, 4), 1);
        QCOMPARE(o.wrong(w, kAt + 601), 2);   // (the first two are older than that by then)
        // A right password forgets the app's and the place's
        Tries r;
        QCOMPARE(wrongs(r, w, 4), 1);
        r.right(w);
        QCOMPARE(r.wrong(w, kAt + 10), 4);
        QCOMPARE(r.wrong(who(kOther, QStringLiteral("198.51.100.1"), false), kAt + 11), 3);
    }

    void throughTheRelay()
    {
        // A relay that's taken over says a new address each time: none of
        // them counts, the app's key does
        Tries t;
        for (int i = 0; i < 4; ++i) QCOMPARE(t.wrong(who(kApp, QStringLiteral("198.51.100.%1").arg(i + 1), true), kAt + i), 4 - i);
        const auto fifth = who(kApp, QStringLiteral("198.51.100.200"), true);
        QCOMPARE(t.wrong(fifth, kAt + 4), 0);
        QVERIFY(!t.ignore(fifth, kAt + 4));
        QVERIFY(t.ignored(who(kApp, QStringLiteral("192.0.2.77"), true), kAt + 5));
        QVERIFY(t.ignored(who(kApp, QStringLiteral("192.0.2.77"), false), kAt + 5));
        // Nobody else is: not by an address the relay said, through it or straight here
        QVERIFY(!t.ignored(who(kOther, QStringLiteral("198.51.100.200"), true), kAt + 5));
        QVERIFY(!t.ignored(who(kOther, QStringLiteral("198.51.100.200"), false), kAt + 5));
        QCOMPARE(t.wrong(who(kOther, QStringLiteral("198.51.100.200"), false), kAt + 6), 4);

        // 20 through the relay in ten minutes, by any apps: no sign-ins through it for ten
        Tries all;
        int left = -1;
        for (int i = 0; i < 19; ++i) left = all.wrong(who(QStringLiteral("app%1").arg(i / 4), QStringLiteral("192.0.2.%1").arg(i), true), kAt + i);
        QCOMPARE(left, 1);
        const auto w = who(QStringLiteral("app9"), QStringLiteral("192.0.2.99"), true);
        QCOMPARE(all.wrong(w, kAt + 19), 0);
        QVERIFY(all.ignore(w, kAt + 19));
        QVERIFY(all.ignored(who(QStringLiteral("someone"), QStringLiteral("203.0.113.1"), true), kAt + 20));
        QVERIFY(!all.ignored(who(QStringLiteral("someone"), QStringLiteral("203.0.113.1"), false), kAt + 20));   // (straight here: in)
        QVERIFY(!all.ignored(who(QStringLiteral("someone"), QStringLiteral("203.0.113.1"), true), kAt + 19 + 600));
        // (each app's own 5 before that: one app can't stop the relay for everyone)
        Tries one;
        QCOMPARE(wrongs(one, who(kApp, QString(), true), 5), 0);
        QVERIFY(!one.ignore(who(kApp, QString(), true), kAt + 5));
        QVERIFY(!one.ignored(who(kOther, QString(), true), kAt + 6));

        // A right password through the relay forgets the app's, never the relay's
        Tries r;
        for (int i = 0; i < 18; ++i) r.wrong(who(QStringLiteral("app%1").arg(i / 4), QString(), true), kAt + i);
        r.right(who(QStringLiteral("app4"), QString(), true));
        QCOMPARE(r.wrong(who(kApp, QString(), true), kAt + 30), 1);
    }
};

QTEST_GUILESS_MAIN(RemoteTriesTest)
#include "tst_remotetries.moc"
