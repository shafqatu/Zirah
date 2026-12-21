// zirah-downloads-fetch: the Downloads engine without its window, for tests
// and measurements. Its settings and list live in a folder of their own.
//
//   zirah-downloads-fetch URL [--connections N] [--to DIR] [--checksum SUM]
//                              [--limit MBps] [--stop-after SECONDS] [--home DIR] [--via NAME]
//
// --connections 1 fetches on one connection (what a single-connection
// download does); the default is Downloads' automatic 8. --stop-after quits
// partway (the list is saved), and running again with the same --home carries
// on from there. Prints one line of JSON at the end.
#include "conditions.h"
#include "engine.h"
#include "settings.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>
#include <cstdio>

int main(int argc, char *argv[])
{
    QString home = QDir::tempPath() + QStringLiteral("/zirah-fetch");
    for (int i = 1; i + 1 < argc; ++i)
        if (QByteArray(argv[i]) == "--home") home = QString::fromLocal8Bit(argv[i + 1]);
    QDir().mkpath(home + QStringLiteral("/config"));
    qputenv("XDG_CONFIG_HOME", QFile::encodeName(home + QStringLiteral("/config")));
    qputenv("ZIRAH_DOWNLOADS_HOME", QFile::encodeName(home + QStringLiteral("/state")));

    QCoreApplication app(argc, argv);
    QStringList args = app.arguments().mid(1);
    QString url, to = home + QStringLiteral("/files"), checksum, via = QStringLiteral("test");
    int connections = 0;
    double limit = 0, stopAfter = 0;
    for (int i = 0; i < args.size(); ++i) {
        const QString a = args.at(i);
        auto next = [&] { return i + 1 < args.size() ? args.at(++i) : QString(); };
        if (a == QLatin1String("--connections")) connections = next().toInt();
        else if (a == QLatin1String("--to")) to = next();
        else if (a == QLatin1String("--checksum")) checksum = next();
        else if (a == QLatin1String("--limit")) limit = next().toDouble();
        else if (a == QLatin1String("--stop-after")) stopAfter = next().toDouble();
        else if (a == QLatin1String("--home")) next();
        else if (a == QLatin1String("--via")) via = next();   // "firefox": as handed over by Firefox
        else url = a;
    }
    DownloadSettings settings;
    settings.setAutoConnections(connections <= 0);
    if (connections > 0) settings.setPerFile(connections);
    settings.setFilesAtOnce(3);
    settings.setSpeedLimit(limit > 0);
    if (limit > 0) settings.setSpeedLimitMB(limit);
    settings.setPauseOnMetered(false);
    settings.setBatteryPause(false);
    settings.setSchedule(false);
    Conditions conditions(&settings);
    Engine engine(&settings, &conditions);
    engine.load();

    QString id;
    bool resumed = false;
    for (Download *d : engine.downloads())
        if (d->hasWork() && (url.isEmpty() || d->url.toString() == url)) { id = d->id; resumed = true; break; }
    if (id.isEmpty()) {
        if (url.isEmpty()) {
            std::fprintf(stderr, "usage: zirah-downloads-fetch URL [--connections N] [--to DIR] [--checksum SUM] [--limit MBps] [--stop-after S] [--home DIR]\n");
            return 2;
        }
        Engine::NewDownload n;
        n.url = QUrl(url);
        n.folder = to;
        n.checksum = checksum;
        n.via = via;
        id = engine.add(n);
    }
    QElapsedTimer clock;
    clock.start();
    const qint64 startBytes = engine.find(id) ? engine.find(id)->doneBytes() : 0;
    int maxConnections = 0;
    auto report = [&](const char *how) {
        Download *d = engine.find(id);
        const double secs = clock.elapsed() / 1000.0;
        const qint64 got = d ? d->doneBytes() - startBytes : 0;
        QJsonObject o{{"result", QLatin1String(how)}, {"seconds", secs}, {"bytes", double(got)},
                      {"MBps", secs > 0 ? got / secs / 1e6 : 0}, {"maxConnections", maxConnections}, {"resumed", resumed},
                      {"size", d ? double(d->size) : -1}, {"done", d ? double(d->doneBytes()) : 0},
                      {"pieces", d ? int(d->pieces.size()) : 0}, {"ranges", d && d->ranges},
                      {"state", d ? int(d->state) : -1}, {"checksum", d ? d->sumResult : QString()},
                      {"checksumSource", d ? d->sumSource : QString()}, {"error", d ? d->error : QString()},
                      {"startedOver", d && d->startedOver}, {"path", d ? d->finalPath : QString()}};
        std::printf("%s\n", QJsonDocument(o).toJson(QJsonDocument::Compact).constData());
        std::fflush(stdout);
    };
    QObject::connect(&engine, &Engine::ticked, &app, [&] {
        if (Download *d = engine.find(id)) maxConnections = qMax(maxConnections, d->workers());
    });
    QObject::connect(&engine, &Engine::changed, &app, [&] {
        Download *d = engine.find(id);
        if (!d) return;
        static bool reported = false;
        if (reported) return;
        if (d->state == Download::Done || d->state == Download::Mismatch || d->state == Download::Failed) {
            reported = true;
            report(d->state == Download::Done ? "done" : d->state == Download::Mismatch ? "mismatch" : "failed");
            const int code = d->state == Download::Done ? 0 : 1;
            QTimer::singleShot(0, &app, [code] { QCoreApplication::exit(code); });
        }
    });
    if (stopAfter > 0)
        QTimer::singleShot(int(stopAfter * 1000), &app, [&] {
            report("stopped");
            app.exit(3);
        });
    return app.exec();
}
