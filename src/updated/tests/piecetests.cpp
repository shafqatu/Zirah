// zirah-updated-tests (not installed): smaller updates' piece fetcher
// (pieces.cpp) against scripts/range-server.py on 127.0.0.1, with piece
// lists made by scripts/pieces.py, so both ends of the format are checked.
//
//   zirah-updated-tests [ROOT]     ROOT: the source tree (default: the one it was built from)
//
// A new file made from an old one (pieces changed, moved, added) is put
// together from the old one and byte ranges; then: a download cut off
// part-way and carried on by a new job, pieces that don't check out
// ("mismatch"), a server without byte ranges ("noRanges"), a signed address
// that runs out (found again), a server that's away ("unreachable"), and an
// add-on that didn't change (nothing downloaded). Then a whole file
// (fetch.cpp: an add-on's .xz, its piece list) through answers cut off
// part-way: carried on from the bytes already there, by itself and after a
// stop, and what isn't the file is never kept.
#include "../fetch.h"
#include "../pieces.h"
#include "../usrsets.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRandomGenerator>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>

#include <cstdio>

namespace
{
int failures = 0;
QString root;

void check(bool ok, const QString &what)
{
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", qPrintable(what));
    std::fflush(stdout);
    if (!ok) ++failures;
}

QByteArray read(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

void write(const QString &path, const QByteArray &data)
{
    QFile f(path);
    if (f.open(QIODevice::WriteOnly)) f.write(data);
}

QString sha(const QByteArray &data) { return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex()); }

bool pieces(const QString &file, const QString &out)
{
    return QProcess::execute(QStringLiteral("python3"), {QStringLiteral("-I"), root + QStringLiteral("/scripts/pieces.py"), QStringLiteral("make"), file, out}) == 0;
}

int freePort()
{
    QTcpServer s;
    s.listen(QHostAddress::LocalHost, 0);
    return s.serverPort();
}

struct Server {
    QProcess proc;
    int port = 0;
    QString control;
    bool start(const QString &dir, const QString &ctl, const QStringList &extra = {})
    {
        port = freePort();
        control = ctl;
        proc.setProcessChannelMode(QProcess::ForwardedErrorChannel);
        proc.start(QStringLiteral("python3"), QStringList{QStringLiteral("-I"), root + QStringLiteral("/scripts/range-server.py"), QStringLiteral("--port"),
                                                          QString::number(port), QStringLiteral("--directory"), dir, QStringLiteral("--control"), ctl,
                                                          QStringLiteral("--log"), dir + QStringLiteral("/../server.log")}
                                                  + extra);
        if (!proc.waitForStarted(5000)) return false;
        // ready once it answers
        for (int i = 0; i < 50; ++i) {
            QTcpSocket probe;
            probe.connectToHost(QHostAddress::LocalHost, quint16(port));
            if (probe.waitForConnected(200)) return true;
            QEventLoop l;
            QTimer::singleShot(100, &l, &QEventLoop::quit);
            l.exec();
        }
        return false;
    }
    void set(const QJsonObject &o) { write(control, QJsonDocument(o).toJson()); }
    ~Server()
    {
        proc.terminate();
        proc.waitForFinished(3000);
    }
};

// Runs a job to its end (or for at most MS); "" or the result, "timeout"
QString run(PieceJob &job, int ms = 60000, int stopAfterFetched = -1)
{
    QEventLoop loop;
    QString result = QStringLiteral("timeout");
    QObject::connect(&job, &PieceJob::finished, &loop, [&](const QString &r) {
        result = r;
        loop.quit();
    });
    if (stopAfterFetched >= 0) {
        QObject::connect(&job, &PieceJob::changed, &loop, [&] {
            if (job.fetched() >= stopAfterFetched && job.phase() == QLatin1String("downloading")) {
                job.stop();
                result = QStringLiteral("stopped");
                loop.quit();
            }
        });
    }
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    job.start();
    loop.exec();
    return result;
}

// The same for a whole file; STOPAT: stops once that many bytes are in DEST.part
QString run(FileFetch &fetch, int ms = 60000, qint64 stopAt = -1)
{
    QEventLoop loop;
    QString result = QStringLiteral("timeout");
    QObject::connect(&fetch, &FileFetch::finished, &loop, [&](const QString &r) {
        result = r;
        loop.quit();
    });
    if (stopAt >= 0) {
        QObject::connect(&fetch, &FileFetch::progress, &loop, [&] {
            if (fetch.have() >= stopAt && fetch.running()) {
                fetch.stop();
                result = QStringLiteral("stopped");
                loop.quit();
            }
        });
    }
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    fetch.start();
    loop.exec();
    fetch.disconnect(&loop);
    return result;
}

QString okOr(const QString &r) { return r.isEmpty() ? QStringLiteral("ok") : r; }

// The server's log once it has caught up (it writes a line after the last
// byte of an answer, which may be after the download has finished here)
QByteArray serverLog(const QString &path)
{
    QEventLoop l;
    QTimer::singleShot(400, &l, &QEventLoop::quit);
    l.exec();
    return read(path);
}
}   // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    root = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QStringLiteral(ZIRAH_SOURCE_ROOT);

    // Which set of add-ons a service sees (usrsets.h), as a running Zirah
    // has it: the verified /usr, an overlay over it
    const QByteArray usr = "726 1 0:26 / / rw,relatime shared:561 master:1 - ext4 /dev/mapper/root rw\n"
                           "727 726 254:0 / /usr ro,relatime shared:562 master:2 - erofs /dev/mapper/usr ro,user_xattr\n";
    const QByteArray oldOnTop = "728 %1 0:58 / /usr ro,nodev,relatime shared:563 - overlay sysext ro,lowerdir=/run/systemd/sysext/meta/usr:/usr\n";
    const QByteArray newSet = "632 727 0:81 / /usr ro,nodev,relatime shared:191 master:188 - overlay sysext ro,lowerdir=/run/systemd/sysext/meta/usr:/usr\n";
    const QByteArray more = "733 726 0:70 / /usr/share/x ro - overlay sysext ro\n";
    check(!usrsets::overtaken(usr), QStringLiteral("no add-ons: nothing to lift"));
    check(!usrsets::overtaken(usr + QByteArray(oldOnTop).replace("%1", "727") + more), QStringLiteral("one set: nothing to lift"));
    check(usrsets::overtaken(usr + QByteArray(oldOnTop).replace("%1", "632") + newSet), QStringLiteral("the set it started with, on top of the new one: to be lifted"));
    check(!usrsets::overtaken(usr + newSet), QStringLiteral("…and nothing after that"));
    check(!usrsets::overtaken(usr + newSet + "740 632 254:0 / /usr ro - erofs /dev/mapper/usr ro\n"), QStringLiteral("something else on top: left alone"));

    QTemporaryDir tmp;
    const QString srv = tmp.filePath(QStringLiteral("srv")), mine = tmp.filePath(QStringLiteral("mine")), ctl = tmp.filePath(QStringLiteral("control.json"));
    QDir().mkpath(srv);
    QDir().mkpath(mine);
    write(ctl, "{}");

    // The old file: 8 MiB of random pieces (as this copy), and an older one
    // with a few more (as the second copy)
    auto *rng = QRandomGenerator::global();
    QByteArray old(8 << 20, '\0');
    rng->fillRange(reinterpret_cast<quint32 *>(old.data()), old.size() / 4);
    QByteArray second(1 << 20, '\0');
    rng->fillRange(reinterpret_cast<quint32 *>(second.data()), second.size() / 4);
    // The new file: the old one with 40 pieces changed here and there, a
    // stretch moved by whole pieces, 64 pieces from the second copy, 300 KiB
    // new at the end and a short last piece
    QByteArray neu = old;
    for (int i = 0; i < 40; ++i) {
        const qint64 at = qint64(rng->bounded(2040)) * 4096;
        rng->fillRange(reinterpret_cast<quint32 *>(neu.data() + at), 1024);
    }
    neu.replace(2 << 20, 4096 * 64, old.mid(5 << 20, 4096 * 64));
    neu.replace(6 << 20, 4096 * 64, second.mid(0, 4096 * 64));
    QByteArray tail(300 * 1024 + 123, '\0');
    rng->fillRange(reinterpret_cast<quint32 *>(tail.data()), tail.size() / 4);
    neu += tail;
    write(mine + QStringLiteral("/this.raw"), old);
    write(mine + QStringLiteral("/second.raw"), second);
    write(srv + QStringLiteral("/new.raw"), neu);
    check(pieces(srv + QStringLiteral("/new.raw"), srv + QStringLiteral("/new.raw.pieces")), QStringLiteral("pieces.py makes the list"));
    const QList<PieceJob::Source> sources{{mine + QStringLiteral("/this.raw"), -1, 'a'}, {mine + QStringLiteral("/second.raw"), -1, 'b'}};

    Server server;
    check(server.start(srv, ctl), QStringLiteral("range-server.py listens"));
    const QString url = QStringLiteral("http://127.0.0.1:%1/new.raw").arg(server.port);
    QNetworkAccessManager net;

    auto stage = [&](const QString &name) {
        const QString d = tmp.filePath(name);
        QDir(d).removeRecursively();
        QDir().mkpath(d + QStringLiteral("/lists"));
        QFile::copy(srv + QStringLiteral("/new.raw.pieces"), d + QStringLiteral("/lists/new.raw.pieces"));
        return d;
    };

    // 1. Put together: the right file, from the right places, downloading little
    {
        const QString d = stage(QStringLiteral("one"));
        PieceJob job(&net, d, QStringLiteral("new.raw"), url);
        check(job.load(sha(neu)), QStringLiteral("the list loads"));
        check(!job.load(QString(64, QLatin1Char('0'))), QStringLiteral("a list for another SHA-256 doesn't"));
        PieceJob job2(&net, d, QStringLiteral("new.raw"), url);
        job2.load(sha(neu));
        job2.setSources(sources);
        const QString r = run(job2);
        check(r.isEmpty(), QStringLiteral("put together (%1)").arg(r.isEmpty() ? QStringLiteral("ok") : r));
        check(read(d + QStringLiteral("/new.raw")) == neu, QStringLiteral("byte for byte the new file"));
        check(job2.fromSecond() == 64 * 4096, QStringLiteral("64 pieces from the second copy (%1)").arg(job2.fromSecond() / 4096));
        const qint64 need = 40 * 4096 + tail.size();
        check(job2.fetched() >= qint64(tail.size()) && job2.fetched() <= need + 40 * 16 * 4096,
              QStringLiteral("downloaded %1 KiB for at most %2 KiB missing").arg(job2.fetched() >> 10).arg(need >> 10));
        check(job2.fromThis() + job2.fromSecond() + job2.fetched() >= neu.size() - 40 * 4096, QStringLiteral("the rest came from this computer"));
        {   // what the channel's zirah-sizes.json says is what comes down
            pieces(mine + QStringLiteral("/this.raw"), tmp.filePath(QStringLiteral("this.pieces")));
            pieces(mine + QStringLiteral("/second.raw"), tmp.filePath(QStringLiteral("second.pieces")));
            QProcess py;
            py.start(QStringLiteral("python3"), {QStringLiteral("-I"), root + QStringLiteral("/scripts/pieces.py"), QStringLiteral("cost"), srv + QStringLiteral("/new.raw.pieces"),
                                                 tmp.filePath(QStringLiteral("this.pieces")), tmp.filePath(QStringLiteral("second.pieces"))});
            py.waitForFinished(60000);
            const qint64 said = py.readAllStandardOutput().trimmed().toLongLong();
            check(said == job2.fetched(), QStringLiteral("pieces.py's estimate is what came down (%1 = %2)").arg(said).arg(job2.fetched()));
        }
        const QByteArray map = job2.map(64);
        check(map.size() == 64 && map.contains('d') && map.contains('b') && map.contains('a'), QStringLiteral("map: %1").arg(QString::fromLatin1(map)));
        check(QDir(d).entryList(QDir::Files) == QStringList{QStringLiteral("new.raw")},
              QStringLiteral("only the file in its folder (%1)").arg(QDir(d).entryList(QDir::Files).join(u' ')));
    }

    // 2. Broken off: cut after 64 KiB per answer, stopped part-way, carried on by a new job
    {
        const QString d = stage(QStringLiteral("two"));
        server.set(QJsonObject{{"cut", 65536}, {"rate", 2000}});
        qint64 first = 0;
        {
            PieceJob job(&net, d, QStringLiteral("new.raw"), url);
            job.load(sha(neu));
            job.setSources(sources);
            const QString r = run(job, 60000, 128 * 1024);
            first = job.fetched();
            check(r == QLatin1String("stopped") || r == QLatin1String("brokeOff"), QStringLiteral("stopped part-way (%1, %2 KiB)").arg(r).arg(first >> 10));
        }
        server.set(QJsonObject{});
        PieceJob job(&net, d, QStringLiteral("new.raw"), url);
        job.load(sha(neu));
        job.setSources(sources);
        const QString r = run(job);
        check(r.isEmpty(), QStringLiteral("carried on (%1)").arg(r.isEmpty() ? QStringLiteral("ok") : r));
        check(read(d + QStringLiteral("/new.raw")) == neu, QStringLiteral("byte for byte the new file after carrying on"));
        check(job.fetched() >= first, QStringLiteral("counts what came before (%1 KiB)").arg(job.fetched() >> 10));
    }

    // 3. Pieces that don't check out: the whole update instead
    {
        const QString d = stage(QStringLiteral("three"));
        server.set(QJsonObject{{"corrupt", QJsonArray{QStringLiteral("new.raw")}}});
        PieceJob job(&net, d, QStringLiteral("new.raw"), url);
        job.load(sha(neu));
        job.setSources(sources);
        const QString r = run(job);
        check(r == QLatin1String("mismatch"), QStringLiteral("damaged pieces: %1").arg(r));
        server.set(QJsonObject{});
    }

    // 4. A server that sends the whole file for a range
    {
        const QString d = stage(QStringLiteral("four"));
        server.set(QJsonObject{{"noranges", true}});
        PieceJob job(&net, d, QStringLiteral("new.raw"), url);
        job.load(sha(neu));
        job.setSources(sources);
        const QString r = run(job);
        check(r == QLatin1String("noRanges"), QStringLiteral("no byte ranges: %1").arg(r));
        server.set(QJsonObject{});
    }

    // 4b. The same, with the whole file allowed (Zirah's own files: there's
    // no .xz to fall back on after the stepping stone): taken whole, checked
    {
        const QString d = stage(QStringLiteral("fourb"));
        server.set(QJsonObject{{"noranges", true}});
        PieceJob job(&net, d, QStringLiteral("new.raw"), url);
        job.load(sha(neu));
        job.setSources(sources);
        job.setWholeAllowed(true);
        const QString r = run(job);
        check(r.isEmpty() && read(d + QStringLiteral("/new.raw")) == neu,
              QStringLiteral("no byte ranges, taken whole: %1").arg(r.isEmpty() ? QStringLiteral("ok") : r));
        server.set(QJsonObject{});
    }

    // 4c. Everything from the server (no sources: what Zirah does after its
    // own pieces didn't check out), byte ranges as usual
    {
        const QString d = stage(QStringLiteral("fourc"));
        PieceJob job(&net, d, QStringLiteral("new.raw"), url);
        job.load(sha(neu));
        job.setWholeAllowed(true);
        const QString r = run(job);
        check(r.isEmpty() && read(d + QStringLiteral("/new.raw")) == neu && job.fromThis() == 0 && job.fromSecond() == 0,
              QStringLiteral("all from the server: %1").arg(r.isEmpty() ? QStringLiteral("ok") : r));
    }

    // 5. A signed address that runs out on the way (GitHub's lasts 5 minutes).
    // Here each one answers 3 requests, then 403: the same every run, where a
    // second's lifetime wasn't (the 16 KiB grouping left few enough requests
    // to start them all within it). Slow answers keep 4 requests going, so
    // several are already on their way to an address that ran out: each gets
    // 403, none counts as a failure, and the address is found again.
    {
        Server gh;
        check(gh.start(srv, tmp.filePath(QStringLiteral("gh.json")), {QStringLiteral("--redirect"), QStringLiteral("--redirect-uses"), QStringLiteral("3")}),
              QStringLiteral("a server like GitHub's listens"));
        gh.set(QJsonObject{{"rate", 60}});
        const QString d = stage(QStringLiteral("five"));
        PieceJob job(&net, d, QStringLiteral("new.raw"), QStringLiteral("http://127.0.0.1:%1/new.raw").arg(gh.port));
        job.load(sha(neu));
        job.setSources(sources);
        const QString r = run(job, 90000);
        check(r.isEmpty(), QStringLiteral("through redirects that run out (%1)").arg(r.isEmpty() ? QStringLiteral("ok") : r));
        check(read(d + QStringLiteral("/new.raw")) == neu, QStringLiteral("byte for byte the new file through redirects"));
        const QByteArray log = read(tmp.filePath(QStringLiteral("server.log")));
        check(log.count(" 302 ") >= 2 && log.contains(" 403 "),
              QStringLiteral("it was sent on, and asked again after the address ran out (%1 times sent on, %2 refused)")
                  .arg(log.count(" 302 ")).arg(log.count(" 403 ")));
    }

    // 6. The server is away
    {
        const QString d = stage(QStringLiteral("six"));
        server.set(QJsonObject{{"down", true}});
        PieceJob job(&net, d, QStringLiteral("new.raw"), url);
        job.load(sha(neu));
        job.setSources(sources);
        const QString r = run(job);
        check(r == QLatin1String("unreachable") || r == QLatin1String("brokeOff"), QStringLiteral("server away: %1").arg(r));
        server.set(QJsonObject{});
    }

    // 7. Unchanged (an add-on that didn't change): nothing downloaded
    {
        const QString d = tmp.filePath(QStringLiteral("seven"));
        QDir().mkpath(d + QStringLiteral("/lists"));
        write(srv + QStringLiteral("/same.raw"), old);
        pieces(srv + QStringLiteral("/same.raw"), d + QStringLiteral("/lists/same.raw.pieces"));
        PieceJob job(&net, d, QStringLiteral("same.raw"), QStringLiteral("http://127.0.0.1:%1/same.raw").arg(server.port));
        check(job.load(sha(old)), QStringLiteral("unchanged: the list loads"));
        job.setSources({{mine + QStringLiteral("/this.raw"), -1, 'a'}});
        const QString r = run(job);
        check(r.isEmpty() && job.fetched() == 0 && read(d + QStringLiteral("/same.raw")) == old,
              QStringLiteral("unchanged: nothing downloaded (%1 bytes)").arg(job.fetched()));
    }

    // 8. A partition with zeros at its end (/usr: 4 GiB, its erofs much less):
    // the file published stops at the last piece that isn't zeros, and the
    // file put together gets them back, byte for byte the whole partition
    {
        const QString d = tmp.filePath(QStringLiteral("eight"));
        QDir().mkpath(d + QStringLiteral("/lists"));
        const QByteArray part = neu + QByteArray(3 * 1024 * 1024, '\0');
        write(srv + QStringLiteral("/part.raw"), part);
        check(QProcess::execute(QStringLiteral("python3"), {QStringLiteral("-I"), root + QStringLiteral("/scripts/pieces.py"), QStringLiteral("make"),
                                                            QStringLiteral("--trim"), srv + QStringLiteral("/part.raw")}) == 0,
              QStringLiteral("pieces.py --trim makes the list"));
        const QByteArray trimmed = read(srv + QStringLiteral("/part.raw"));
        check(trimmed.size() < neu.size() + 4096 && part.startsWith(trimmed), QStringLiteral("the zeros at the end are off (%1 KiB left)").arg(trimmed.size() >> 10));
        QFile::copy(srv + QStringLiteral("/part.raw.pieces"), d + QStringLiteral("/lists/part.raw.pieces"));
        PieceJob job(&net, d, QStringLiteral("part.raw"), QStringLiteral("http://127.0.0.1:%1/part.raw").arg(server.port));
        check(job.load(sha(trimmed)) && job.total() == part.size(), QStringLiteral("the list knows the whole size (%1)").arg(job.total()));
        job.setSources(sources);
        const QString r = run(job);
        check(r.isEmpty() && read(d + QStringLiteral("/part.raw")) == part, QStringLiteral("put together with its zeros (%1)").arg(r.isEmpty() ? QStringLiteral("ok") : r));
        PieceJob again(&net, d, QStringLiteral("part.raw"), QStringLiteral("http://127.0.0.1:%1/part.raw").arg(server.port));
        check(again.load(sha(trimmed)), QStringLiteral("a finished file loads again"));
        again.setSources(sources);
        const QString r2 = run(again);
        check(r2.isEmpty() && again.fetched() == job.fetched() && read(d + QStringLiteral("/part.raw")) == part,
              QStringLiteral("and is the same again with nothing more downloaded (%1 bytes)").arg(again.fetched() - job.fetched()));
    }

    // 9. A whole file (an add-on's .xz) whose every answer is cut off after
    // 1 MiB, as GitHub's HTTP/2 stream was ("Connection closed"): carried on
    // by itself from the bytes already there, each try asking for the rest
    const QString wholeUrl = QStringLiteral("http://127.0.0.1:%1/new.raw").arg(server.port);
    const QString logPath = tmp.filePath(QStringLiteral("server.log"));
    const QString hereDir = tmp.filePath(QStringLiteral("nine"));
    QDir().mkpath(hereDir);
    const QString dest = hereDir + QStringLiteral("/new.raw.xz"), part = dest + QStringLiteral(".part");
    {
        write(logPath, {});
        server.set(QJsonObject{{"cut", 1 << 20}});
        FileFetch f(&net, QUrl(wholeUrl), dest, sha(neu), neu.size());
        const QString r = run(f);
        check(r.isEmpty() && read(dest) == neu && !QFile::exists(part), QStringLiteral("cut every 1 MiB: carried on to the end (%1)").arg(okOr(r)));
        const int tries = int((neu.size() + (1 << 20) - 1) >> 20);
        check(f.tries() == tries && f.fetched() == neu.size(),
              QStringLiteral("…in %1 tries, %2 KiB downloaded for %3 KiB (each byte once)").arg(f.tries()).arg(f.fetched() >> 10).arg(neu.size() >> 10));
        const QByteArray log = serverLog(logPath);
        bool ranges = true;
        for (int i = 1; i < tries; ++i) ranges = ranges && log.contains(QStringLiteral(" bytes=%1- ").arg(qint64(i) << 20).toLatin1());
        check(ranges && log.count(" CUT") == tries - 1, QStringLiteral("…each try asked for the rest (Range: bytes=N-, %1 cut)").arg(log.count(" CUT")));
        server.set(QJsonObject{});
        QFile::remove(dest);
    }

    // 10. Stopped part-way (the service stopped, the computer restarted):
    // DEST.part stays, and a new download carries on from it
    {
        server.set(QJsonObject{{"rate", 2000}});
        qint64 had = 0;
        {
            FileFetch f(&net, QUrl(wholeUrl), dest, sha(neu), neu.size());
            const QString r = run(f, 60000, 3 << 20);
            had = f.have();
            check(r == QLatin1String("stopped") && QFileInfo(part).size() == had && !QFile::exists(dest),
                  QStringLiteral("stopped at %1 KiB: DEST.part kept").arg(had >> 10));
        }
        server.set(QJsonObject{});
        write(logPath, {});
        FileFetch f(&net, QUrl(wholeUrl), dest, sha(neu), neu.size());
        const QString r = run(f);
        check(r.isEmpty() && read(dest) == neu && f.fetched() == neu.size() - had,
              QStringLiteral("a new download carried on: %1 KiB more, not %2 (%3)").arg(f.fetched() >> 10).arg(neu.size() >> 10).arg(okOr(r)));
        check(serverLog(logPath).contains(QStringLiteral(" bytes=%1- ").arg(had).toLatin1()), QStringLiteral("…asking for bytes=%1-").arg(had));
        QFile::remove(dest);
    }

    // 11. A server that answers a range with the whole file (200): from the start
    {
        write(part, neu.left(2 << 20));
        server.set(QJsonObject{{"noranges", true}});
        FileFetch f(&net, QUrl(wholeUrl), dest, sha(neu), neu.size());
        const QString r = run(f);
        check(r.isEmpty() && read(dest) == neu && f.fetched() == neu.size(), QStringLiteral("no byte ranges: whole again from the start (%1)").arg(okOr(r)));
        server.set(QJsonObject{});
        QFile::remove(dest);
    }

    // 12. DEST.part from something else: the file doesn't check out, so once
    // more from the start, and then it does
    {
        QByteArray junk(1 << 20, '\0');
        rng->fillRange(reinterpret_cast<quint32 *>(junk.data()), junk.size() / 4);
        write(part, junk);
        FileFetch f(&net, QUrl(wholeUrl), dest, sha(neu), neu.size());
        const QString r = run(f);
        check(r.isEmpty() && read(dest) == neu, QStringLiteral("a wrong DEST.part: downloaded again, checks out (%1)").arg(okOr(r)));
        QFile::remove(dest);
    }

    // 13. Damaged on the server: "mismatch" after a second download, nothing kept
    {
        server.set(QJsonObject{{"corrupt", QJsonArray{QStringLiteral("new.raw")}}});
        write(logPath, {});
        FileFetch f(&net, QUrl(wholeUrl), dest, sha(neu), neu.size());
        const QString r = run(f);
        const QByteArray log = serverLog(logPath);
        check(r == QLatin1String("mismatch") && !QFile::exists(dest) && !QFile::exists(part) && f.tries() == 2 && log.count(" 200 ") == 2,
              QStringLiteral("damaged: %1 after %2 downloads, nothing kept").arg(r).arg(log.count(" 200 ")));
        server.set(QJsonObject{});
    }

    // 14. Larger than the add-on's signed .json says: not downloaded (a
    // server can't fill the disk), "mismatch"
    {
        FileFetch f(&net, QUrl(wholeUrl), dest, sha(neu), neu.size() - 4096);
        const QString r = run(f);
        check(r == QLatin1String("mismatch") && !QFile::exists(dest) && QFileInfo(part).size() == 0,
              QStringLiteral("larger than signed: %1, %2 bytes kept").arg(r).arg(QFileInfo(part).size()));
        QFile::remove(part);
    }

    // 15. All of it came before (size not known: the server's 416 says it's all there)
    {
        write(part, neu);
        write(logPath, {});
        FileFetch f(&net, QUrl(wholeUrl), dest, sha(neu));
        const QString r = run(f);
        check(r.isEmpty() && read(dest) == neu && f.fetched() == 0 && f.tries() == 1 && serverLog(logPath).contains(" 416 "),
              QStringLiteral("all there before: checked, nothing downloaded (%1, %2 bytes)").arg(okOr(r)).arg(f.fetched()));
        QFile::remove(dest);
    }

    // 16. No server: tried again after each wait, then "unreachable"; and a
    // server that went away part-way: "brokeOff", DEST.part kept
    {
        FileFetch f(&net, QUrl(QStringLiteral("http://127.0.0.1:%1/new.raw").arg(freePort())), dest, sha(neu), neu.size());
        f.setWaits({100, 100, 100});
        const QString r = run(f);
        check(r == QLatin1String("unreachable") && f.tries() == 4, QStringLiteral("server away: %1 after %2 tries").arg(r).arg(f.tries()));
        server.set(QJsonObject{{"cut", 1 << 20}});
        FileFetch g(&net, QUrl(wholeUrl), dest, sha(neu), neu.size());
        g.setWaits({100, 100, 100});
        QObject::connect(&g, &FileFetch::progress, &g, [&] { if (g.have() >= (2 << 20)) server.set(QJsonObject{{"down", true}}); });
        const QString r2 = run(g);
        check(r2 == QLatin1String("brokeOff") && QFileInfo(part).size() == (2 << 20),
              QStringLiteral("away part-way: %1, %2 KiB kept for the next try").arg(r2).arg(QFileInfo(part).size() >> 10));
        server.set(QJsonObject{});
        QFile::remove(part);
    }

    // 17. Through signed addresses that run out after one request (GitHub's
    // last 5 minutes), cut every 1 MiB: each try is sent on to a new one
    // (Range goes with it)
    {
        Server gh;
        check(gh.start(srv, tmp.filePath(QStringLiteral("gh2.json")), {QStringLiteral("--redirect"), QStringLiteral("--redirect-uses"), QStringLiteral("1")}),
              QStringLiteral("a server like GitHub's listens"));
        gh.set(QJsonObject{{"cut", 1 << 20}});
        FileFetch f(&net, QUrl(QStringLiteral("http://127.0.0.1:%1/new.raw").arg(gh.port)), dest, sha(neu), neu.size());
        const QString r = run(f);
        check(r.isEmpty() && read(dest) == neu && f.fetched() == neu.size(),
              QStringLiteral("cut, through redirects: carried on to the end in %1 tries (%2)").arg(f.tries()).arg(okOr(r)));
        QFile::remove(dest);
    }

    // 18. A server that ignores ranges and breaks off every time: it gets no
    // further than the first try, so it gives up (not for ever)
    {
        server.set(QJsonObject{{"noranges", true}, {"cut", 1 << 20}});
        FileFetch f(&net, QUrl(wholeUrl), dest, sha(neu), neu.size());
        f.setWaits({100, 100, 100});
        const QString r = run(f);
        check(r == QLatin1String("brokeOff") && f.tries() == 5, QStringLiteral("ranges ignored, cut each time: %1 after %2 tries").arg(r).arg(f.tries()));
        server.set(QJsonObject{});
        QFile::remove(part);
    }

    std::printf("%s\n", failures ? "FAILED" : "all passed");
    return failures ? 1 : 0;
}
