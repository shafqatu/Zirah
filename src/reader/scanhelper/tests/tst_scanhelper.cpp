// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-reader-scanhelper's tests: what scanimage may be given, the phone door's
// refusals and limits, a locked page's round trip (and that the phone page's
// TweetNaCl box opens with libsodium), and the helper process itself.
#include "phonedoor.h"
#include "scanargs.h"

#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>

#include <sodium.h>
#include <sys/stat.h>

#include <functional>
#include <memory>

namespace {

struct Reply {
    int status = 0;
    QByteArray head, body;
    QByteArray header(const QByteArray &name) const
    {
        for (const QByteArray &line : head.split('\n'))
            if (line.toLower().startsWith(name.toLower() + ':')) return line.mid(name.size() + 1).trimmed();
        return {};
    }
    QJsonObject json() const { return QJsonDocument::fromJson(body).object(); }
};

// One request on its own connection, without blocking the event loop the
// door runs in. status 0: the connection closed with no answer.
Reply request(quint16 port, const QByteArray &raw, int timeoutMs = 5000)
{
    QTcpSocket s;
    QByteArray got;
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&s, &QTcpSocket::connected, [&] { s.write(raw); });
    QObject::connect(&s, &QTcpSocket::readyRead, [&] { got += s.readAll(); });
    QObject::connect(&s, &QTcpSocket::disconnected, &loop, &QEventLoop::quit);
    QObject::connect(&s, &QTcpSocket::errorOccurred, &loop, &QEventLoop::quit);
    QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    s.connectToHost(QHostAddress::LocalHost, port);
    timer.start(timeoutMs);
    loop.exec();
    got += s.readAll();
    Reply r;
    const qsizetype end = got.indexOf("\r\n\r\n");
    if (end < 0) return r;
    r.head = got.left(end);
    r.body = got.mid(end + 4);
    const QList<QByteArray> first = r.head.split('\n').first().split(' ');
    if (first.size() >= 2) r.status = first[1].toInt();
    return r;
}

QByteArray req(const QByteArray &method, const QByteArray &path, const QByteArray &host, const QByteArray &body = {}, const QByteArray &extra = {})
{
    QByteArray r = method + ' ' + path + " HTTP/1.1\r\nHost: " + host + "\r\n";
    if (method == "POST") r += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
    return r + extra + "\r\n" + body;
}

QByteArray randomBytes(qsizetype n)
{
    QByteArray b(n, Qt::Uninitialized);
    randombytes_buf(b.data(), size_t(n));
    return b;
}

// nonce ‖ crypto_secretbox_easy(page): what the phone sends
QByteArray lock(const QByteArray &page, const QByteArray &key)
{
    QByteArray out(crypto_secretbox_NONCEBYTES + crypto_secretbox_MACBYTES + page.size(), Qt::Uninitialized);
    auto *o = reinterpret_cast<unsigned char *>(out.data());
    randombytes_buf(o, crypto_secretbox_NONCEBYTES);
    crypto_secretbox_easy(o + crypto_secretbox_NONCEBYTES, reinterpret_cast<const unsigned char *>(page.constData()), page.size(), o,
                          reinterpret_cast<const unsigned char *>(key.constData()));
    return out;
}

QByteArray unlock(const QByteArray &locked, const QByteArray &key)
{
    const qsizetype head = crypto_secretbox_NONCEBYTES + crypto_secretbox_MACBYTES;
    if (locked.size() < head) return {};
    QByteArray out(locked.size() - head, Qt::Uninitialized);
    const auto *in = reinterpret_cast<const unsigned char *>(locked.constData());
    if (crypto_secretbox_open_easy(reinterpret_cast<unsigned char *>(out.data()), in + crypto_secretbox_NONCEBYTES,
                                   locked.size() - crypto_secretbox_NONCEBYTES, in, reinterpret_cast<const unsigned char *>(key.constData())) != 0)
        return {};
    return out;
}

// The helper as Zirah Reader runs it: commands in, events out
struct HelperProcess {
    QProcess p;
    QList<QJsonObject> events;
    QByteArray buf;
    HelperProcess(const QString &runtime, const QStringList &args = {})
    {
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("XDG_RUNTIME_DIR"), runtime);
        p.setProcessEnvironment(env);
        p.setProcessChannelMode(QProcess::ForwardedErrorChannel);
        QObject::connect(&p, &QProcess::readyReadStandardOutput, [this] {
            buf += p.readAllStandardOutput();
            for (qsizetype nl; (nl = buf.indexOf('\n')) >= 0;) {
                events << QJsonDocument::fromJson(buf.left(nl)).object();
                buf.remove(0, nl + 1);
            }
        });
        p.start(QStringLiteral(HELPER_PATH), args);
    }
    void send(const QByteArray &line) { p.write(line + '\n'); }
    // The first event (from the start) that matches
    QJsonObject wait(const std::function<bool(const QJsonObject &)> &match, int ms = 5000)
    {
        QElapsedTimer t;
        t.start();
        while (t.elapsed() < ms) {
            for (const QJsonObject &e : std::as_const(events))
                if (match(e)) return e;
            QTest::qWait(20);
        }
        return {};
    }
    QJsonObject exitOf(int id)
    {
        return wait([id](const QJsonObject &e) { return e.value("event").toString() == "exit" && e.value("id").toInt() == id; });
    }
};

}   // namespace

class TestScanHelper : public QObject
{
    Q_OBJECT

    QTemporaryDir m_tmp;
    QString m_dir;   // like $XDG_RUNTIME_DIR/zirah-reader

    std::unique_ptr<PhoneDoor> door(const PhoneDoor::Limits &limits = {})
    {
        auto d = std::make_unique<PhoneDoor>();
        d->setLimits(limits);
        const QString why = d->open(QHostAddress::LocalHost, m_dir + "/phone", QStringLiteral("Alex’s <computer>"));
        if (!why.isEmpty()) qWarning("open: %s", qPrintable(why));
        return d;
    }
    static QByteArray host(const PhoneDoor &d) { return "127.0.0.1:" + QByteArray::number(d.port()); }
    static QByteArray base(const PhoneDoor &d) { return "/p/" + d.token(); }

private slots:
    void initTestCase()
    {
        QVERIFY(sodium_init() >= 0);
        QVERIFY(m_tmp.isValid());
        m_dir = m_tmp.path() + "/zirah-reader";
        QVERIFY(QDir().mkpath(m_dir + "/phone"));
        QVERIFY(QDir().mkpath(m_dir + "/sane"));
    }

    // ---- what scanimage may be given --------------------------------------

    void argsAllowed_data()
    {
        QTest::addColumn<QStringList>("argv");
        QTest::newRow("list") << QStringList{"scanimage", "-L"};
        QTest::newRow("formatted list") << QStringList{"scanimage", "-f", "%d\t%v\t%m%n"};
        QTest::newRow("scan to a file") << QStringList{"/usr/bin/scanimage", "-d", "airscan:e0:Office", "--format=png", "-o", m_dir + "/scan-1.png", "-p"};
        QTest::newRow("long output") << QStringList{"scanimage", "--output-file=" + m_dir + "/a.png"};
        QTest::newRow("long output, separate") << QStringList{"scanimage", "--output-file", m_dir + "/a.png"};
        QTest::newRow("relative output") << QStringList{"scanimage", "-o", "scan.png"};
        QTest::newRow("stuck-on output") << QStringList{"scanimage", "-po" + m_dir + "/a.png"};
        QTest::newRow("batch here") << QStringList{"scanimage", "--batch=" + m_dir + "/page-%d.png", "--batch-count=3", "--source", "ADF"};
        QTest::newRow("batch, default names") << QStringList{"scanimage", "-b", "--format=pnm"};
        QTest::newRow("device value looks like -o") << QStringList{"scanimage", "-d", "-o/etc/passwd", "-L"};
        QTest::newRow("area") << QStringList{"scanimage", "-x", "210", "-y", "297", "-l", "0", "-t", "0", "-o", "x.pnm"};
        QTest::newRow("backend options") << QStringList{"scanimage", "--mode", "Color", "--resolution=300", "-o", "x.pnm"};
    }
    void argsAllowed()
    {
        QFETCH(QStringList, argv);
        QCOMPARE(scanargs::check(argv, m_dir), QString());
    }

    void argsRefused_data()
    {
        QTest::addColumn<QStringList>("argv");
        QTest::newRow("empty") << QStringList{};
        QTest::newRow("a shell") << QStringList{"/bin/sh", "-c", "id"};
        QTest::newRow("sh by name") << QStringList{"sh"};
        QTest::newRow("another scanimage") << QStringList{"/tmp/scanimage", "-L"};
        QTest::newRow("output elsewhere") << QStringList{"scanimage", "-o", "/etc/cron.d/x"};
        QTest::newRow("output home") << QStringList{"scanimage", "-o", QDir::homePath() + "/.bashrc"};
        QTest::newRow("output up and out") << QStringList{"scanimage", "-o", m_dir + "/../x"};
        QTest::newRow("relative up and out") << QStringList{"scanimage", "-o", "../../x"};
        QTest::newRow("output into a missing folder") << QStringList{"scanimage", "-o", m_dir + "/nowhere/x"};
        QTest::newRow("long output elsewhere") << QStringList{"scanimage", "--output-file=/tmp/x"};
        QTest::newRow("long output abbreviated") << QStringList{"scanimage", "--out=/tmp/x"};
        QTest::newRow("long output shortest") << QStringList{"scanimage", "--o", "/tmp/x"};
        QTest::newRow("long output, no value") << QStringList{"scanimage", "--output-file"};
        QTest::newRow("stuck-on output elsewhere") << QStringList{"scanimage", "-vpo/tmp/x"};
        QTest::newRow("output, no value") << QStringList{"scanimage", "-o"};
        QTest::newRow("batch elsewhere") << QStringList{"scanimage", "--batch=/tmp/p%d.pnm"};
        QTest::newRow("batch abbreviated") << QStringList{"scanimage", "--bat=/tmp/p%d.pnm"};
        QTest::newRow("stuck-on batch elsewhere") << QStringList{"scanimage", "-b/tmp/p%d.pnm"};
        QTest::newRow("unknown switch") << QStringList{"scanimage", "-Z"};
        QTest::newRow("NUL") << QStringList{"scanimage", QStringLiteral("-o") + QChar(0)};
    }
    void argsRefused()
    {
        QFETCH(QStringList, argv);
        QVERIFY(!scanargs::check(argv, m_dir).isEmpty());
    }

    void linkOut()
    {
        // A link inside the folder that leads out of it: written through, it
        // would put scanimage's file somewhere else
        QVERIFY(QFile::link(QDir::tempPath(), m_dir + "/out"));
        QVERIFY(!scanargs::check({"scanimage", "-o", m_dir + "/out/x.png"}, m_dir).isEmpty());
        QFile target(m_tmp.path() + "/target");
        QVERIFY(target.open(QIODevice::WriteOnly));
        target.close();
        QVERIFY(QFile::link(target.fileName(), m_dir + "/file-link.png"));
        QVERIFY(!scanargs::check({"scanimage", "-o", m_dir + "/file-link.png"}, m_dir).isEmpty());
    }

    void env()
    {
        QProcessEnvironment env;
        QCOMPARE(scanargs::checkEnv(QJsonObject{{"SANE_CONFIG_DIR", m_dir + "/sane:"}, {"LC_ALL", "C"}}, m_dir, &env), QString());
        QCOMPARE(env.value("SANE_CONFIG_DIR"), m_dir + "/sane:");
        QCOMPARE(scanargs::checkEnv(QJsonObject{{"SANE_CONFIG_DIR", m_dir + "/sane:/etc/sane.d"}}, m_dir, &env), QString());
        QVERIFY(!scanargs::checkEnv(QJsonObject{{"LD_PRELOAD", "/tmp/x.so"}}, m_dir, &env).isEmpty());
        QVERIFY(!scanargs::checkEnv(QJsonObject{{"PATH", "/tmp"}}, m_dir, &env).isEmpty());
        QVERIFY(!scanargs::checkEnv(QJsonObject{{"SANE_CONFIG_DIR", QDir::homePath() + "/.sane:"}}, m_dir, &env).isEmpty());
        QVERIFY(!scanargs::checkEnv(QJsonObject{{"LANG", "C; rm -rf"}}, m_dir, &env).isEmpty());
        QVERIFY(!scanargs::checkEnv(QJsonObject{{"LANG", 5}}, m_dir, &env).isEmpty());
    }

    // ---- the helper process: run ------------------------------------------

    void runRefusesOthers()
    {
        QTemporaryDir runtime;
        HelperProcess h(runtime.path());
        QVERIFY(h.p.waitForStarted());
        QVERIFY(!h.wait([](const QJsonObject &e) { return e.value("event").toString() == "hello"; }).isEmpty());
        h.send(R"({"cmd":"run","id":1,"argv":["/bin/sh","-c","touch /tmp/zirah-scanhelper-test"]})");
        h.send(R"({"cmd":"run","id":2,"argv":["scanimage","-o","/etc/x"]})");
        h.send(R"({"cmd":"run","id":3,"argv":["scanimage","--output-file=../../x"]})");
        h.send(R"({"cmd":"run","id":4,"argv":["scanimage","-L"],"env":{"LD_PRELOAD":"/tmp/x.so"}})");
        h.send(R"({"cmd":"run","id":5,"argv":["scanimage",7]})");
        h.send(R"({"cmd":"run","id":6,"argv":["scanimage","--version"],"env":{"LC_ALL":"C"}})");
        h.send(R"({"cmd":"run","argv":["scanimage","-L"]})");
        h.send(R"({not json)");
        for (int id = 1; id <= 5; ++id) {
            const QJsonObject e = h.exitOf(id);
            QCOMPARE(e.value("code").toInt(99), -3);
            QVERIFY(!e.value("error").toString().isEmpty());
        }
        QVERIFY(!QFile::exists("/tmp/zirah-scanhelper-test"));
        // Allowed: it really starts scanimage, or says it isn't installed
        const QJsonObject version = h.exitOf(6);
        QVERIFY(!version.isEmpty());
        QVERIFY(version.value("code").toInt() != -3);
        qInfo("scanimage --version: code %d %s", version.value("code").toInt(), qPrintable(version.value("error").toString()));
        QVERIFY(!h.exitOf(-1).isEmpty());   // no id: refused
        QVERIFY(!h.wait([](const QJsonObject &e) { return e.value("event").toString() == "error"; }).isEmpty());
        // Zirah Reader quitting: stdin closes, the helper goes
        h.p.closeWriteChannel();
        QVERIFY(h.p.waitForFinished(3000));
        QCOMPARE(h.p.exitCode(), 0);
    }

    // ---- the phone door -----------------------------------------------------

    void servesPage()
    {
        auto d = door();
        QVERIFY(d->isOpen());
        QCOMPARE(d->token().size(), 22);   // 128 bits, base64url
        QVERIFY(d->url().startsWith("http://127.0.0.1:" + QString::number(d->port()) + "/p/"));
        for (const QByteArray &path : {base(*d), base(*d) + '/'}) {
            const Reply r = request(d->port(), req("GET", path, host(*d)));
            QCOMPARE(r.status, 200);
            QCOMPARE(r.header("Cache-Control"), QByteArray("no-store"));
            QVERIFY(r.header("Content-Security-Policy").contains("default-src 'none'"));
            QVERIFY(r.header("Content-Security-Policy").contains("script-src 'self'"));
            QCOMPARE(r.header("Referrer-Policy"), QByteArray("no-referrer"));
            QCOMPARE(r.header("X-Content-Type-Options"), QByteArray("nosniff"));
            QVERIFY(r.body.contains("Take a photo of a page"));
            QVERIFY(r.body.contains(base(*d) + "/phone.js"));
            QVERIFY(r.body.contains("Alex’s &lt;computer&gt;"));   // the name is escaped
            QVERIFY(!r.body.contains("__BASE__"));
        }
        for (const char *file : {"/phone.js", "/phone.css", "/nacl-fast.min.js", "/mark.svg"}) {
            const Reply r = request(d->port(), req("GET", base(*d) + file, host(*d)));
            QCOMPARE(r.status, 200);
            QVERIFY(r.body.size() > 100);
        }
        const Reply hello = request(d->port(), req("POST", base(*d) + "/hello", host(*d), {}, "Origin: http://" + host(*d) + "\r\n"));
        QCOMPARE(hello.status, 200);
        QCOMPARE(hello.json().value("name").toString(), QStringLiteral("Alex’s <computer>"));
    }

    void refusesPaths_data()
    {
        QTest::addColumn<QByteArray>("method");
        QTest::addColumn<QByteArray>("path");
        QTest::addColumn<int>("status");
        QTest::newRow("root") << QByteArray("GET") << QByteArray("/") << 404;
        QTest::newRow("favicon") << QByteArray("GET") << QByteArray("/favicon.ico") << 404;
        QTest::newRow("no token") << QByteArray("GET") << QByteArray("/p/") << 404;
        QTest::newRow("wrong token") << QByteArray("GET") << QByteArray("/p/AAAAAAAAAAAAAAAAAAAAAA") << 404;
        QTest::newRow("wrong token, page") << QByteArray("POST") << QByteArray("/p/AAAAAAAAAAAAAAAAAAAAAA/page") << 404;
        QTest::newRow("token's start") << QByteArray("GET") << QByteArray("/p/TOKEN-HALF") << 404;
        QTest::newRow("token, more") << QByteArray("GET") << QByteArray("/p/TOKENx") << 404;
        QTest::newRow("up and out") << QByteArray("GET") << QByteArray("/p/TOKEN/../../etc/passwd") << 404;
        QTest::newRow("escaped") << QByteArray("GET") << QByteArray("/p/TOKEN/%2e%2e/%2e%2e/etc/passwd") << 404;
        QTest::newRow("a folder") << QByteArray("GET") << QByteArray("/p/TOKEN/phone/") << 404;
        QTest::newRow("the resource name") << QByteArray("GET") << QByteArray("/p/TOKEN/index.html") << 404;
        QTest::newRow("a page file") << QByteArray("GET") << QByteArray("/p/TOKEN/page-1.locked") << 404;
        QTest::newRow("page by GET") << QByteArray("GET") << QByteArray("/p/TOKEN/page") << 405;
        QTest::newRow("PUT") << QByteArray("PUT") << QByteArray("/p/TOKEN/page") << 405;
        QTest::newRow("DELETE") << QByteArray("DELETE") << QByteArray("/p/TOKEN") << 405;
        QTest::newRow("page script by POST") << QByteArray("POST") << QByteArray("/p/TOKEN/phone.js") << 405;
    }
    void refusesPaths()
    {
        QFETCH(QByteArray, method);
        QFETCH(QByteArray, path);
        QFETCH(int, status);
        auto d = door();
        path.replace("TOKEN-HALF", d->token().left(11)).replace("TOKEN", d->token());
        QByteArray raw = req(method, path, host(*d));
        const Reply r = request(d->port(), raw);
        QCOMPARE(r.status, status);
        QCOMPARE(r.header("Cache-Control"), QByteArray("no-store"));
    }

    void badRequests()
    {
        auto d = door();
        const QByteArray b = base(*d);
        // Another Host (a name pointed at this computer by a page elsewhere)
        QCOMPARE(request(d->port(), req("GET", b, "evil.example:" + QByteArray::number(d->port()))).status, 400);
        QCOMPARE(request(d->port(), "GET " + b + " HTTP/1.1\r\n\r\n").status, 400);   // no Host
        // Not this page's own
        QCOMPARE(request(d->port(), req("POST", b + "/hello", host(*d), {}, "Origin: http://evil.example\r\n")).status, 403);
        QCOMPARE(request(d->port(), req("POST", b + "/hello", host(*d), {}, "Sec-Fetch-Site: cross-site\r\n")).status, 403);
        // Bare LF lines, folded headers, two lengths, odd versions
        QCOMPARE(request(d->port(), "GET " + b + " HTTP/1.1\nHost: " + host(*d) + "\n\r\n\r\n").status, 400);
        QCOMPARE(request(d->port(), req("GET", b, host(*d), {}, "X-A: 1\r\n folded\r\n")).status, 400);
        QCOMPARE(request(d->port(), req("POST", b + "/page", host(*d), "abc", "Content-Length: 3\r\n")).status, 400);
        QCOMPARE(request(d->port(), "GET " + b + " HTTP/2.0\r\nHost: " + host(*d) + "\r\n\r\n").status, 400);
        QCOMPARE(request(d->port(), "POST " + b + "/page HTTP/1.1\r\nHost: " + host(*d) + "\r\nContent-Length: -5\r\n\r\n").status, 400);
        // A body must say its length first
        QCOMPARE(request(d->port(), "POST " + b + "/page HTTP/1.1\r\nHost: " + host(*d) + "\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n0\r\n\r\n").status, 411);
        QCOMPARE(request(d->port(), "POST " + b + "/page HTTP/1.1\r\nHost: " + host(*d) + "\r\n\r\n").status, 411);
        // Headers that never end
        QByteArray big = "GET " + b + " HTTP/1.1\r\nHost: " + host(*d) + "\r\nX-Big: " + QByteArray(20000, 'a') + "\r\n\r\n";
        QCOMPARE(request(d->port(), big).status, 431);
        QByteArray many = "GET " + b + " HTTP/1.1\r\nHost: " + host(*d) + "\r\n";
        for (int i = 0; i < 70; ++i) many += "X-" + QByteArray::number(i) + ": 1\r\n";
        QCOMPARE(request(d->port(), many + "\r\n").status, 431);
        // A page that isn't a locked page (shorter than a nonce and a tag)
        QCOMPARE(request(d->port(), req("POST", b + "/page", host(*d), QByteArray(40, 'x'))).status, 400);
        QVERIFY(d->isOpen());
    }

    void sizeLimit()
    {
        auto d = door();
        QSignalSpy pages(d.get(), &PhoneDoor::page);
        // Refused from its headers, before any of its 26 MB is sent
        QElapsedTimer t;
        t.start();
        const Reply r = request(d->port(), "POST " + base(*d) + "/page HTTP/1.1\r\nHost: " + host(*d) + "\r\nContent-Length: " + QByteArray::number(26 << 20) + "\r\n\r\n");
        QCOMPARE(r.status, 413);
        QVERIFY(t.elapsed() < 2000);
        // A hello can't be big either
        QCOMPARE(request(d->port(), "POST " + base(*d) + "/hello HTTP/1.1\r\nHost: " + host(*d) + "\r\nContent-Length: 5000\r\n\r\n").status, 413);
        // Exactly the limit goes in (a small limit, to keep the test quick)
        PhoneDoor::Limits small;
        small.pageBytes = 100 * 1024;
        auto s = door(small);
        QCOMPARE(request(s->port(), req("POST", base(*s) + "/page", host(*s), QByteArray(100 * 1024, 'x'))).status, 200);
        QCOMPARE(request(s->port(), req("POST", base(*s) + "/page", host(*s), QByteArray(100 * 1024 + 1, 'x'))).status, 413);
        QCOMPARE(pages.count(), 0);
        QDir phone(m_dir + "/phone");
        QCOMPARE(phone.entryList({".in-*"}, QDir::Files | QDir::Hidden), QStringList());   // nothing half-written left
    }

    void expectContinue()
    {
        PhoneDoor::Limits l;
        l.idleMs = 500;
        auto d = door(l);
        const QByteArray head = "POST " + base(*d) + "/page HTTP/1.1\r\nHost: " + host(*d) + "\r\nExpect: 100-continue\r\nContent-Length: ";
        QCOMPARE(request(d->port(), head + "1000\r\n\r\n", 3000).status, 100);                            // welcome: send it
        QCOMPARE(request(d->port(), head + QByteArray::number(26 << 20) + "\r\n\r\n", 3000).status, 413);   // not this one
    }

    void lockedRoundTrip()
    {
        auto d = door();
        QSignalSpy pages(d.get(), &PhoneDoor::page);
        const QByteArray key = randomBytes(crypto_secretbox_KEYBYTES);
        const QByteArray photo = randomBytes(3 << 20);
        const QByteArray locked = lock(photo, key);
        const Reply r = request(d->port(), req("POST", base(*d) + "/page?again=4", host(*d), locked,
                                               "Content-Type: application/octet-stream\r\nOrigin: http://" + host(*d) + "\r\n"), 15000);
        QCOMPARE(r.status, 200);
        QCOMPARE(r.json().value("n").toInt(), 1);
        QCOMPARE(pages.count(), 1);
        const QString file = pages.first().at(1).toString();
        QCOMPARE(file, m_dir + "/phone/page-1.locked");
        QCOMPARE(pages.first().at(2).toInt(), 4);
        struct stat st {};
        QCOMPARE(::stat(QFile::encodeName(file).constData(), &st), 0);
        QCOMPARE(st.st_mode & 0777, mode_t(0600));
        QFile f(file);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray stored = f.readAll();
        QCOMPARE(stored, locked);                        // as sent: the helper can't open it
        QCOMPARE(unlock(stored, key), photo);            // Zirah Reader can
        QVERIFY(unlock(stored, randomBytes(32)).isEmpty());   // and nothing else can
        // A second page: page 2, and the door's time starts again
        QSignalSpy time(d.get(), &PhoneDoor::expiresChanged);
        QCOMPARE(request(d->port(), req("POST", base(*d) + "/page", host(*d), lock("page two", key))).json().value("n").toInt(), 2);
        QCOMPARE(time.count(), 1);
    }

    // The phone page's lock (TweetNaCl's nacl.secretbox, run in Chrome by
    // naclcheck.html) and libsodium's are the same box
    void jsBoxOpens()
    {
        QFile f(QStringLiteral(TESTS_DIR "/jsbox.hex"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray box = QByteArray::fromHex(f.readAll().trimmed());
        QCOMPARE(box.size(), 1000 + crypto_secretbox_MACBYTES);
        QByteArray key(32, 0), nonce(24, 0), page(1000, 0);
        for (int i = 0; i < 32; ++i) key[i] = char(i);
        for (int i = 0; i < 24; ++i) nonce[i] = char(0xA0 + i);
        for (int i = 0; i < 1000; ++i) page[i] = char((i * 7 + 3) & 0xFF);
        QCOMPARE(unlock(nonce + box, key), page);
        QByteArray mine(box.size(), 0);
        crypto_secretbox_easy(reinterpret_cast<unsigned char *>(mine.data()), reinterpret_cast<const unsigned char *>(page.constData()), page.size(),
                              reinterpret_cast<const unsigned char *>(nonce.constData()), reinterpret_cast<const unsigned char *>(key.constData()));
        QCOMPARE(mine, box);
        // One bit changed anywhere and it doesn't open
        QByteArray bent = box;
        bent[500] = char(bent[500] ^ 1);
        QVERIFY(unlock(nonce + bent, key).isEmpty());
    }

    void guessingShutOut()
    {
        PhoneDoor::Limits l;
        l.misses = 5;
        auto d = door(l);
        for (int i = 0; i < 5; ++i) QCOMPARE(request(d->port(), req("GET", "/p/guess" + QByteArray::number(i), host(*d))).status, 404);
        // Shut out now, even with the right token
        QCOMPARE(request(d->port(), req("GET", base(*d), host(*d))).status, 0);
    }

    void tooManyRequests()
    {
        PhoneDoor::Limits l;
        l.perMinute = 5;
        auto d = door(l);
        for (int i = 0; i < 5; ++i) QCOMPARE(request(d->port(), req("GET", base(*d) + "/phone.css", host(*d))).status, 200);
        const Reply r = request(d->port(), req("GET", base(*d) + "/phone.css", host(*d)));
        QCOMPARE(r.status, 429);
        QVERIFY(!r.header("Retry-After").isEmpty());
    }

    void pageLimit()
    {
        PhoneDoor::Limits l;
        l.pages = 2;
        auto d = door(l);
        const QByteArray key = randomBytes(32);
        QCOMPARE(request(d->port(), req("POST", base(*d) + "/page", host(*d), lock("one", key))).status, 200);
        QCOMPARE(request(d->port(), req("POST", base(*d) + "/page", host(*d), lock("two", key))).status, 200);
        const Reply r = request(d->port(), req("POST", base(*d) + "/page", host(*d), lock("three", key)));
        QCOMPARE(r.status, 429);
        QVERIFY(r.json().value("full").toBool());
    }

    void connectionLimit()
    {
        PhoneDoor::Limits l;
        l.perAddress = 3;
        auto d = door(l);
        // Three connections that say nothing hold the address's places
        QList<QTcpSocket *> idle;
        for (int i = 0; i < 3; ++i) {
            auto *s = new QTcpSocket(this);
            s->connectToHost(QHostAddress::LocalHost, d->port());
            QVERIFY(s->waitForConnected(2000));
            idle << s;
        }
        QTest::qWait(100);
        QCOMPARE(request(d->port(), req("GET", base(*d), host(*d))).status, 0);
        qDeleteAll(idle);
        QTest::qWait(100);
        QCOMPARE(request(d->port(), req("GET", base(*d), host(*d))).status, 200);
    }

    void notes()
    {
        auto d = door();
        // Nothing yet: the phone's question waits, then the note answers it
        QTimer::singleShot(300, d.get(), [&d] { d->askAgain(3, QString()); });
        QElapsedTimer t;
        t.start();
        const Reply r = request(d->port(), req("GET", base(*d) + "/notes?after=0", host(*d)));
        QVERIFY(t.elapsed() >= 250);
        QCOMPARE(r.status, 200);
        const QJsonArray notes = r.json().value("notes").toArray();
        QCOMPARE(notes.size(), 1);
        QCOMPARE(notes.first().toObject().value("page").toInt(), 3);
        QCOMPARE(notes.first().toObject().value("label").toString(), QStringLiteral("Page 3"));
        QVERIFY(r.json().value("open").toBool());
        // Seen notes aren't sent again; closing answers a waiting phone
        QTimer::singleShot(200, d.get(), [&d] { d->close(QStringLiteral("stopped")); });
        const Reply end = request(d->port(), req("GET", base(*d) + "/notes?after=1", host(*d)));
        QCOMPARE(end.status, 200);
        QCOMPARE(end.json().value("notes").toArray().size(), 0);
        QCOMPARE(end.json().value("open").toBool(true), false);
    }

    void closesInTime()
    {
        PhoneDoor::Limits l;
        l.openSeconds = 1;
        auto d = door(l);
        QSignalSpy closed(d.get(), &PhoneDoor::closed);
        const quint16 port = d->port();
        QVERIFY(closed.wait(3000));
        QCOMPARE(closed.first().first().toString(), QStringLiteral("time"));
        QVERIFY(!d->isOpen());
        QCOMPARE(request(port, req("GET", base(*d), "127.0.0.1:" + QByteArray::number(port))).status, 0);   // nothing listens
    }

    void idleClosed()
    {
        PhoneDoor::Limits l;
        l.idleMs = 300;
        auto d = door(l);
        QElapsedTimer t;
        t.start();
        // Half a request, then nothing
        const Reply r = request(d->port(), "GET " + base(*d) + " HTTP/1.1\r\nHost: ", 3000);
        QCOMPARE(r.status, 0);
        QVERIFY(t.elapsed() < 2000);
    }

    void deviceNames_data()
    {
        QTest::addColumn<QByteArray>("agent");
        QTest::addColumn<QString>("name");
        QTest::newRow("Pixel") << QByteArray("Mozilla/5.0 (Linux; Android 14; Pixel 8 Build/AP2A.240805.005) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/126.0 Mobile Safari/537.36") << "Pixel 8";
        QTest::newRow("Samsung Internet") << QByteArray("Mozilla/5.0 (Linux; Android 14; SAMSUNG SM-S918B) AppleWebKit/537.36 (KHTML, like Gecko) SamsungBrowser/25.0 Chrome/121.0 Mobile Safari/537.36") << "SAMSUNG SM-S918B";
        QTest::newRow("reduced Chrome") << QByteArray("Mozilla/5.0 (Linux; Android 10; K) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Mobile Safari/537.36") << "A phone";
        QTest::newRow("Firefox Android") << QByteArray("Mozilla/5.0 (Android 14; Mobile; rv:131.0) Gecko/131.0 Firefox/131.0") << "A phone";
        QTest::newRow("iPhone") << QByteArray("Mozilla/5.0 (iPhone; CPU iPhone OS 18_1 like Mac OS X) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/18.1 Mobile/15E148 Safari/604.1") << "A phone";
        QTest::newRow("iPad") << QByteArray("Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/18.1 Safari/605.1.15") << "A tablet";
        QTest::newRow("Android tablet") << QByteArray("Mozilla/5.0 (Linux; Android 13; K) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/126.0 Safari/537.36") << "A tablet";
        QTest::newRow("markup") << QByteArray("Mozilla/5.0 (Linux; Android 14; <script>x</script>) Mobile") << "A phone";
        QTest::newRow("nothing") << QByteArray() << "A phone";
    }
    void deviceNames()
    {
        QFETCH(QByteArray, agent);
        QFETCH(QString, name);
        QCOMPARE(PhoneDoor::deviceName(agent), name);
    }

    // ---- the helper process: phone-* -------------------------------------

    void helperPhone()
    {
        QTemporaryDir runtime;
        HelperProcess h(runtime.path(), {"--test-address", "127.0.0.1"});
        QVERIFY(h.p.waitForStarted());
        h.send(R"({"cmd":"phone-start"})");
        const QJsonObject open = h.wait([](const QJsonObject &e) { return e.value("event").toString() == "phone"; });
        QCOMPARE(open.value("state").toString(), QStringLiteral("open"));
        QCOMPARE(open.value("network").toString(), QStringLiteral("Test"));
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        QVERIFY(open.value("expires").toInteger() > now + 590 && open.value("expires").toInteger() <= now + 601);
        const QUrl url(open.value("url").toString());
        QVERIFY(!url.hasFragment());   // the key is Zirah Reader's to add
        QVERIFY(QRegularExpression("^/p/[A-Za-z0-9_-]{22}$").match(url.path()).hasMatch());
        const quint16 port = quint16(url.port());
        const QByteArray host = "127.0.0.1:" + QByteArray::number(port), b = url.path().toLatin1();

        request(port, req("POST", b + "/hello", host, {}, "User-Agent: Mozilla/5.0 (Linux; Android 14; Pixel 8 Build/X) Mobile\r\n"));
        QCOMPARE(h.wait([](const QJsonObject &e) { return e.value("event").toString() == "phone-joined"; }).value("agent").toString(), QStringLiteral("Pixel 8"));

        const QByteArray key = randomBytes(32), photo = randomBytes(200000);
        QCOMPARE(request(port, req("POST", b + "/page", host, lock(photo, key))).status, 200);
        const QJsonObject page = h.wait([](const QJsonObject &e) { return e.value("event").toString() == "phone-page"; });
        QCOMPARE(page.value("n").toInt(), 1);
        const QString file = page.value("file").toString();
        QCOMPARE(file, runtime.path() + "/zirah-reader/phone/page-1.locked");
        QFile f(file);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(unlock(f.readAll(), key), photo);
        QVERIFY(!h.wait([](const QJsonObject &e) { return e.value("event").toString() == "phone-time"; }).isEmpty());

        h.send(R"({"cmd":"phone-again","page":1,"label":"Page 6"})");
        const Reply notes = request(port, req("GET", b + "/notes?after=0", host));
        QCOMPARE(notes.json().value("notes").toArray().first().toObject().value("label").toString(), QStringLiteral("Page 6"));

        h.send(R"({"cmd":"phone-stop"})");
        const QJsonObject closed = h.wait([](const QJsonObject &e) { return e.value("state").toString() == "closed"; });
        QCOMPARE(closed.value("why").toString(), QStringLiteral("stopped"));
        QCOMPARE(request(port, req("GET", b, host)).status, 0);

        // A new code is a new door
        h.events.clear();
        h.send(R"({"cmd":"phone-start"})");
        const QJsonObject again = h.wait([](const QJsonObject &e) { return e.value("event").toString() == "phone"; });
        QCOMPARE(again.value("state").toString(), QStringLiteral("open"));
        QVERIFY(again.value("url").toString() != open.value("url").toString());

        // Zirah Reader quits: the door closes and nothing the phone sent is left
        h.p.closeWriteChannel();
        QVERIFY(h.p.waitForFinished(3000));
        QVERIFY(!QFileInfo::exists(runtime.path() + "/zirah-reader/phone"));
        QCOMPARE(request(quint16(QUrl(again.value("url").toString()).port()), req("GET", "/", host)).status, 0);
    }

    void testAddressIsLoopbackOnly()
    {
        QProcess p;
        p.start(QStringLiteral(HELPER_PATH), {"--test-address", "192.168.1.20"});
        QVERIFY(p.waitForFinished(3000));
        QCOMPARE(p.exitCode(), 2);
    }
};

QTEST_GUILESS_MAIN(TestScanHelper)
#include "tst_scanhelper.moc"
