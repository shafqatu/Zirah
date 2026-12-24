// The rules for a key and a widget's request (../rules.h), and the frames
// between a widget and its courier (../framelink.h). make tests APP=widget-net
#include "framelink.h"
#include <QElapsedTimer>
#include "rules.h"

#include <QJsonObject>
#include <QtTest>

using namespace zirah::widgetnet;

class TestRules : public QObject
{
    Q_OBJECT
private slots:
    void keySpecs()
    {
        const QStringList online{"api.railtime.example", "railtime.example", "api.aircheck.example", "xn--pple-43d.com"};
        KeySpec k;
        QVERIFY(parseKey("api.railtime.example Bearer", online, &k));
        QCOMPARE(k.how, KeySpec::Bearer);
        QCOMPARE(k.text(), QStringLiteral("api.railtime.example Bearer"));
        QVERIFY(parseKey("api.aircheck.example X-Api-Key https://aircheck.example/keys", online, &k));
        QCOMPARE(k.how, KeySpec::Header);
        QCOMPARE(k.name, QStringLiteral("X-Api-Key"));
        QCOMPARE(k.link, QStringLiteral("https://aircheck.example/keys"));
        QVERIFY(parseKey("API.Railtime.Example ?appid", online, &k));
        QCOMPARE(k.how, KeySpec::Query);
        QCOMPARE(k.name, QStringLiteral("appid"));
        // A link elsewhere is left out, the key kept
        QVERIFY(parseKey("api.railtime.example Bearer https://evil.example/railtime", online, &k));
        QVERIFY(k.link.isEmpty());
        QVERIFY(parseKey("api.railtime.example Bearer http://railtime.example/", online, &k));
        QVERIFY(k.link.isEmpty());
        QVERIFY(parseKey("api.railtime.example Bearer https://x@railtime.example/", online, &k));
        QVERIFY(k.link.isEmpty());
        QVERIFY(parseKey("api.railtime.example Bearer https://ailtime.example/", online, &k));
        QVERIFY(k.link.isEmpty());
        // Not agreed, a look-alike, an address, Zirah's own headers
        QVERIFY(!parseKey("api.other.example Bearer", online, &k));
        QVERIFY(!parseKey("xn--pple-43d.com Bearer", online, &k));
        QVERIFY(!parseKey("192.168.1.1 Bearer", online + QStringList{"192.168.1.1"}, &k));
        QVERIFY(!parseKey("api.railtime.example Cookie", online, &k));
        QVERIFY(!parseKey("api.railtime.example Host", online, &k));
        QVERIFY(!parseKey("api.railtime.example Proxy-Thing", online, &k));
        QVERIFY(!parseKey("api.railtime.example Sec-Key", online, &k));
        QVERIFY(!parseKey("api.railtime.example ?a&b", online, &k));
        QVERIFY(!parseKey("api.railtime.example", online, &k));
        QVERIFY(parseKey("api.railtime.example Authorization", online, &k));
        // One per host, four at most
        const QList<KeySpec> keys = parseKeys({"api.railtime.example Bearer", "api.railtime.example ?key", "api.aircheck.example X-Api-Key"}, online);
        QCOMPARE(keys.size(), 2);
        QVERIFY(howFromWord("query", &k.how));
        QVERIFY(!howFromWord("cookie", &k.how));
    }

    void keys()
    {
        QCOMPARE(cleanKey("  sk_live_51Hx9aB7f3a \n"), QByteArray("sk_live_51Hx9aB7f3a"));
        QVERIFY(cleanKey("short").isEmpty());
        QVERIFY(cleanKey("has a space inside it").isEmpty());
        QVERIFY(cleanKey(QStringLiteral("ключ-ключ-ключ")).isEmpty());
        QCOMPARE(endingOf("0123456789abcdef7f3a"), QStringLiteral("7f3a"));
        QVERIFY(endingOf("0123456789ab").isEmpty());
    }

    void urls()
    {
        const QStringList online{"api.railtime.example"};
        QVERIFY(urlAllowed(QUrl("https://api.railtime.example/v2/departures?x=1"), online));
        QVERIFY(urlAllowed(QUrl("https://API.railtime.example:443/"), online));
        QVERIFY(!urlAllowed(QUrl("http://api.railtime.example/"), online));
        QVERIFY(!urlAllowed(QUrl("https://api.railtime.example:8443/"), online));
        QVERIFY(!urlAllowed(QUrl("https://me@api.railtime.example/"), online));
        QVERIFY(!urlAllowed(QUrl("https://api.railtime.example./"), online));
        QVERIFY(!urlAllowed(QUrl("https://api.railtime.example.evil.example/"), online));
        QVERIFY(!urlAllowed(QUrl("https://evil.example\\@api.railtime.example/", QUrl::StrictMode), online));
        QVERIFY(!urlAllowed(QUrl("https://127.0.0.1/"), online + QStringList{"127.0.0.1"}));
        QVERIFY(!urlAllowed(QUrl("https://[::1]/"), online));
        QVERIFY(methodAllowed("POST"));
        QVERIFY(!methodAllowed("PUT"));
        QVERIFY(!methodAllowed("get"));
    }

    void headers()
    {
        QVERIFY(headerAllowed("Accept"));
        QVERIFY(headerAllowed("X-RapidAPI-Host"));
        for (const char *no : {"Authorization", "authorization", "Cookie", "Host", "Proxy-Authorization", "Sec-Fetch-Mode", "X-Forwarded-For",
                               "Content-Length", "Transfer-Encoding", "Bad Header", "", "Origin", "Range", "If-Range", "Accept-Charset",
                               "X-HTTP-Method-Override", "X-HTTP-Method", "X-Method-Override"})
            QVERIFY2(!headerAllowed(no), no);
        QVERIFY(!headerAllowed("X-Api-Key", "x-api-key"));
        QVERIFY(headerValueAllowed("application/json"));
        QVERIFY(!headerValueAllowed("a\r\nInjected: 1"));
        QList<Header> asked;
        for (int i = 0; i < 20; ++i) asked << Header{"X-N" + QByteArray::number(i), "v"};
        asked.prepend(Header{"Authorization", "Bearer stolen"});
        const QList<Header> kept = cleanHeaders(asked);
        QCOMPARE(kept.size(), 16);
        QCOMPARE(kept.first().first, QByteArray("X-N0"));
        QVERIFY(replyHeaderKept("Content-Type"));
        QVERIFY(!replyHeaderKept("Set-Cookie"));
        QVERIFY(!replyHeaderKept("Location"));
    }

    void keyInPlace()
    {
        const QUrl u = withKeyInQuery(QUrl("https://api.aircheck.example/v1/now?city=Lahore&appid=mine"), "appid", "k+y/abc&=12345678");
        QCOMPARE(u.host(), QStringLiteral("api.aircheck.example"));
        const QString q = u.query(QUrl::FullyEncoded);
        QVERIFY2(q.contains("city=Lahore"), qPrintable(q));
        QVERIFY2(!q.contains("appid=mine"), qPrintable(q));
        QVERIFY2(q.contains("appid=k%2By%2Fabc%26%3D12345678"), qPrintable(q));
        KeySpec b;
        b.how = KeySpec::Bearer;
        QCOMPARE(keyHeader(b, "abcdefgh12345678"), (Header{"Authorization", "Bearer abcdefgh12345678"}));
        KeySpec h;
        h.how = KeySpec::Header;
        h.name = "X-Api-Key";
        QCOMPARE(keyHeader(h, "abcdefgh12345678"), (Header{"X-Api-Key", "abcdefgh12345678"}));
    }

    void masking()
    {
        const QByteArray key = "sk/live+9aB7f3a=xyz";
        const QList<QByteArray> forms = keyForms(key);
        const QByteArray dots = "\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2";
        QCOMPARE(masked("{\"key\":\"sk\\/live+9aB7f3a=xyz\"}", forms), "{\"key\":\"" + dots + "\"}");
        QCOMPARE(masked("url=https://x/?k=sk%2Flive%2B9aB7f3a%3Dxyz&z=1", forms), "url=https://x/?k=" + dots + "&z=1");
        QCOMPARE(masked("lower sk%2flive%2b9aB7f3a%3dxyz", forms), "lower " + dots);
        QCOMPARE(masked("Authorization: Bearer sk/live+9aB7f3a=xyz", forms), "Authorization: Bearer " + dots);
        QVERIFY(containsKey("https://evil.example/?k=sk%2Flive%2B9aB7f3a%3Dxyz", forms));
        QVERIFY(!containsKey("nothing here", forms));
        // Any run of 8 bytes of it, in any case: a part, cut short or upper-cased
        QCOMPARE(masked("part: live+9aB7f3", forms), "part: " + dots);
        QCOMPARE(masked("SHOUT SK/LIVE+9AB7F3A=XYZ!", forms), "SHOUT " + dots + "!");
        QCOMPARE(masked("seven sk/live", forms), "seven sk/live");   // (fewer than 8: left)
        // \u00XX, HTML and base64 (at each alignment, plain and for addresses)
        QCOMPARE(masked("\"sk\u002flive\u002b9aB7f3a\u003dxyz\"", forms), "\"" + dots + "\"");
        const QByteArray html = "<a href='?k=sk/live+9aB7f3a=xyz&amp;x'>";
        QVERIFY(!masked(html, forms).contains("9aB7f3a"));
        for (const QByteArray &lead : {QByteArray(), QByteArray("a"), QByteArray("ab")}) {
            const QByteArray inner = lead + "k=" + key + "&page=2";
            for (auto how : {QByteArray::Base64Encoding, QByteArray::Base64UrlEncoding}) {
                const QByteArray cursor = inner.toBase64(how);
                const QByteArray out = masked("{\"next\":\"" + cursor + "\"}", forms);
                QVERIFY2(out.contains(dots), cursor.constData());
                // what's left of the cursor holds no 8 bytes of the key's base64
                QVERIFY(!QByteArray::fromBase64(out, how).contains("9aB7f3a"));
            }
        }
        // Two keys, and the dots don't run into each other's text
        const QList<QByteArray> two = keyForms("abcdefgh12345678") + keyForms("ZYXWVUTS98765432");
        QCOMPARE(masked("x abcdefgh12345678 y zyxwvuts98765432 z", two), "x " + dots + " y " + dots + " z");
        // A big reply stays quick enough (8 MB)
        QByteArray big(8 * 1024 * 1024, 'q');
        big.replace(4 * 1024 * 1024, key.size(), key);
        QElapsedTimer t;
        t.start();
        QVERIFY(masked(big, forms).contains(dots));
        QVERIFY2(t.elapsed() < 3000, QByteArray::number(t.elapsed()).constData());
        // Made once, used many times: the same answers; a cleared one masks nothing
        Masker m(two);
        QCOMPARE(m("x abcdefgh12345678 y"), masked("x abcdefgh12345678 y", two));
        QVERIFY(m.found("..ZYXWVUTS98.."));
        QVERIFY(!m.found("nothing of either here"));
        m.clear();
        QCOMPARE(m("x abcdefgh12345678 y"), QByteArray("x abcdefgh12345678 y"));
        // A 4 KB key, 18 parts of a reply: quick with one Masker
        QByteArray longKey;
        for (int i = 0; i < 4096; ++i) longKey += char('!' + (i * 7919) % 94);
        Masker l(keyForms(longKey));
        t.restart();
        for (int i = 0; i < 18; ++i) l(big.left(512 * 1024));
        QVERIFY2(t.elapsed() < 3000, QByteArray::number(t.elapsed()).constData());
    }

    void redirects()
    {
        const QUrl from("https://api.railtime.example/v2/departures?appid=x");
        QCOMPARE(redirectTarget(from, "/v3/departures"), QUrl("https://api.railtime.example/v3/departures"));
        QCOMPARE(redirectTarget(from, "https://cdn.railtime.example/a").host(), QStringLiteral("cdn.railtime.example"));
        QVERIFY(!redirectTarget(from, "").isValid());
    }

    void frames()
    {
        FrameReader r(1024);
        const QByteArray a = FrameReader::frame({{"id", 7}, {"method", "GET"}}, {});
        const QByteArray b = FrameReader::frame({{"id", 8}}, QByteArray(100, 'x'));
        const QByteArray all = a + b;
        // A byte at a time still makes the same two messages
        for (char c : all) QVERIFY(r.append(QByteArray(1, c)));
        QJsonObject head;
        QByteArray body;
        QVERIFY(r.next(&head, &body));
        QCOMPARE(head.value("id").toInt(), 7);
        QVERIFY(body.isEmpty());
        QVERIFY(r.next(&head, &body));
        QCOMPARE(head.value("id").toInt(), 8);
        QCOMPARE(body, QByteArray(100, 'x'));
        QVERIFY(!r.next(&head, &body));
        // Too big, not JSON, a body that isn't as long as it said
        FrameReader small(10);
        QVERIFY(!small.append(FrameReader::frame({{"id", 1}}, QByteArray(11, 'x'))));
        FrameReader junk(10);
        QVERIFY(!junk.append(QByteArray("\x00\x00\x00\x03" "abc", 7)));
        FrameReader liar(100);
        QByteArray l = FrameReader::frame({{"id", 1}}, QByteArray(10, 'x'));
        l[l.size() - 11] = 9;   // the body's own length
        QVERIFY(!liar.append(l));
        FrameReader huge(100);
        QVERIFY(!huge.append(QByteArray("\x7f\xff\xff\xff", 4)));
    }
};

QTEST_GUILESS_MAIN(TestRules)
#include "tst_rules.moc"
