// zirah-cast: the Cast service (see service.h), and a few commands for
// testing without the desktop:
//
//   zirah-cast                                   the service on the session bus (D-Bus activated)
//   zirah-cast --list [SECONDS]                  screens on this network, each checked if genuine
//   zirah-cast --play FILE --to NAME|IP[:PORT] [--trust] [--at SECONDS] [--subtitle ID]
//   zirah-cast --photos FILE... --to NAME|IP[:PORT] [--trust] [--slideshow SECONDS]
//   zirah-cast --plan FILE [--model MODEL]       how FILE would get to such a TV (JSON), nothing sent
//   zirah-cast --live --to NAME|IP[:PORT]        a live test picture, as the screen goes (tests the live path)
//   zirah-cast --prove IP[:PORT]                 only the genuine-device check (nothing shows on the TV)
//   zirah-cast --mice IP[:PORT]                  a live test picture to a network Miracast display (MS-MICE)
#include "channel.h"
#include "googlecast.h"
#include "httpserver.h"
#include "miracast/miracast.h"
#include "miracast/p2p.h"
#include "livestream.h"
#include "pipereader.h"
#include "media.h"
#include "service.h"

#include <QCommandLineParser>
#include <QDir>
#include <QElapsedTimer>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>

#include <csignal>
#include <sys/socket.h>
#include <unistd.h>
#include <cstdio>

namespace
{
void out(const QJsonObject &o)
{
    std::printf("%s\n", QJsonDocument(o).toJson(QJsonDocument::Compact).constData());
    std::fflush(stdout);
}

// --to: a name seen on the network, or an address (for a TV Avahi can't see, or a test receiver)
bool findScreen(CastService &service, const QString &to, std::function<void(const Screen &)> found)
{
    QString host = to;
    quint16 port = 8009;
    if (to.count(QLatin1Char(':')) == 1) {
        host = to.section(QLatin1Char(':'), 0, 0);
        port = quint16(to.section(QLatin1Char(':'), 1).toUInt());
    }
    const QHostAddress address(host);
    if (!address.isNull()) {
        Screen s;
        s.id = QStringLiteral("googlecast:manual-") + to;
        s.kind = QStringLiteral("googlecast");
        s.name = to;
        s.address = address;
        s.port = port;
        found(s);
        return true;
    }
    service.discovery()->setActive(true);
    auto *poll = new QTimer(&service);
    auto tries = std::make_shared<int>(0);
    QObject::connect(poll, &QTimer::timeout, &service, [&service, poll, to, found, tries] {
        for (const Screen &s : service.discovery()->screens())
            if (s.name.compare(to, Qt::CaseInsensitive) == 0) {
                poll->stop();
                found(s);
                return;
            }
        if (++*tries > 20) {
            std::fprintf(stderr, "No screen called %s here.\n", qPrintable(to));
            QCoreApplication::exit(2);
        }
    });
    poll->start(500);
    return true;
}
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-cast"));
    std::signal(SIGPIPE, SIG_IGN);   // a TV hanging up mid-stream is not a reason to die

    QCommandLineParser p;
    p.addHelpOption();
    p.addOption({QStringLiteral("list"), QStringLiteral("List screens on this network.")});
    p.addOption({QStringLiteral("play"), QStringLiteral("Cast a video or sound file."), QStringLiteral("file")});
    p.addOption({QStringLiteral("photos"), QStringLiteral("Cast photos (the files are the arguments).")});
    p.addOption({QStringLiteral("advertise"), QStringLiteral("Tests: the TV fetches from HOST:PORT (a forwarder to this machine's PORT)."), QStringLiteral("host:port")});
    p.addOption({QStringLiteral("forwarder"), QStringLiteral("Tests: the forwarder's address as this machine sees it."), QStringLiteral("address")});
    p.addOption({QStringLiteral("serve-port"), QStringLiteral("Tests: listen on this port for the forwarder."), QStringLiteral("port")});
    p.addOption({QStringLiteral("prove"), QStringLiteral("Only check a Cast device is genuine."), QStringLiteral("ip[:port]")});
    p.addOption({QStringLiteral("mice"), QStringLiteral("Cast a test picture to a network Miracast display."), QStringLiteral("ip[:port]")});
    p.addOption({QStringLiteral("live"), QStringLiteral("Cast a live test picture.")});
    p.addOption({QStringLiteral("plan"), QStringLiteral("Say how a file would go to the TV."), QStringLiteral("file")});
    p.addOption({QStringLiteral("model"), QStringLiteral("The TV's model for --plan."), QStringLiteral("model"), QStringLiteral("Google TV Streamer")});
    p.addOption({QStringLiteral("to"), QStringLiteral("The screen: its name or address."), QStringLiteral("screen")});
    p.addOption({QStringLiteral("trust"), QStringLiteral("Cast even if it can't prove it's genuine.")});
    p.addOption({QStringLiteral("at"), QStringLiteral("Start here (seconds)."), QStringLiteral("seconds"), QStringLiteral("0")});
    p.addOption({QStringLiteral("subtitle"), QStringLiteral("Subtitle id (from --plan)."), QStringLiteral("id")});
    p.addOption({QStringLiteral("slideshow"), QStringLiteral("Next photo every N seconds."), QStringLiteral("seconds"), QStringLiteral("0")});
    p.addPositionalArgument(QStringLiteral("files"), QStringLiteral("Photos for --photos; seconds for --list."));
    p.process(app);

    if (p.isSet(QStringLiteral("plan"))) {
        const QString file = QFileInfo(p.value(QStringLiteral("plan"))).absoluteFilePath();
        const media::Probe probe = media::probe(file);
        if (!probe.ok) {
            out({{"error", probe.error}});
            return 1;
        }
        const media::Plan pl = media::plan(file, probe, media::Capabilities::forModel(p.value(QStringLiteral("model"))));
        static const char *how[] = {"as-is", "remux", "convert", "unplayable"};
        QJsonArray subs;
        for (const auto &s : pl.subtitles) subs.append(QJsonObject{{"id", s.id}, {"name", s.name}, {"picture", s.picture}, {"file", s.file}});
        out({{"how", how[pl.how]}, {"mime", pl.mime}, {"steps", QJsonArray::fromStringList(pl.steps)}, {"duration", pl.duration},
             {"subtitles", subs}, {"why", pl.why},
             {"ffmpeg", pl.how == media::Plan::Remux || pl.how == media::Plan::Transcode ? QJsonArray::fromStringList(media::streamArgs(file, pl, 0)) : QJsonArray()}});
        return 0;
    }

    if (p.isSet(QStringLiteral("advertise"))) {
        const QString a = p.value(QStringLiteral("advertise"));
        MediaServer::testRoute.host = a.section(QLatin1Char(':'), 0, 0);
        MediaServer::testRoute.port = quint16(a.section(QLatin1Char(':'), 1).toUInt());
        MediaServer::testRoute.forwarder = QHostAddress(p.value(QStringLiteral("forwarder")));
        MediaServer::testRoute.listenPort = quint16(p.value(QStringLiteral("serve-port")).toUInt());
        if (!MediaServer::testRoute.listenPort) MediaServer::testRoute.listenPort = MediaServer::testRoute.port;
    }

    if (p.isSet(QStringLiteral("prove"))) {
        const QString to = p.value(QStringLiteral("prove"));
        auto *ch = new CastChannel(&app);
        QObject::connect(ch, &CastChannel::opened, &app, [ch] {
            const deviceauth::Result &r = ch->proof();
            out({{"genuine", r.genuine}, {"audioOnly", r.audioOnly}, {"device", r.subject}, {"why", r.why}});
            ch->close();
            QCoreApplication::exit(r.genuine ? 0 : 3);
        });
        QObject::connect(ch, &CastChannel::closed, &app, [](const QString &why) {
            std::fprintf(stderr, "closed: %s\n", qPrintable(why));
            QCoreApplication::exit(1);
        });
        ch->open(QHostAddress(to.section(QLatin1Char(':'), 0, 0)), quint16(to.contains(QLatin1Char(':')) ? to.section(QLatin1Char(':'), 1).toUInt() : 8009));
        return app.exec();
    }
    if (p.isSet(QStringLiteral("mice"))) {
        // Network Miracast with a moving test picture made as the mirror makes it
        const QString to = p.value(QStringLiteral("mice"));
        Screen s;
        s.kind = QStringLiteral("mice");
        s.id = QStringLiteral("mice:test");
        s.name = to;
        s.address = QHostAddress(to.section(QLatin1Char(':'), 0, 0));
        s.port = quint16(to.contains(QLatin1Char(':')) ? to.section(QLatin1Char(':'), 1).toUInt() : 7250);
        auto *p2p = new P2P(&app);
        auto *session = new MiracastSession(s, QStringLiteral("m1"), p2p, QStringLiteral("screen"), QStringLiteral("Test picture"), &app);
        QObject::connect(session, &MiracastSession::changed, &app, [session] {
            const QJsonObject st = session->status();
            out(st);
            static bool fed = false;
            if (!fed && st.value(QLatin1String("phase")).toString() == QLatin1String("wants-picture")) {
                fed = true;
                const QJsonObject w = st.value(QLatin1String("wants")).toObject();
                auto *ff = new PipedProcess(session);
                QStringList args{"-nostdin", "-hide_banner", "-loglevel", "error", "-re", "-f", "lavfi", "-i",
                                 QStringLiteral("testsrc2=size=%1x%2:rate=%3").arg(w.value("width").toInt()).arg(w.value("height").toInt()).arg(w.value("fps").toInt()),
                                 "-f", "lavfi", "-i", "sine=frequency=330:sample_rate=48000",
                                 "-c:v", "libx264", "-preset", "ultrafast", "-tune", "zerolatency", "-profile:v", "baseline",
                                 "-level:v", w.value("level").toString(), "-x264-params", "repeat-headers=1", "-pix_fmt", "yuv420p",
                                 "-g", "15", "-b:v", "5M", "-c:a", w.value("audio").toString() == "lpcm" ? "pcm_bluray" : "aac", "-ac", "2",
                                 "-f", "mpegts", "-muxdelay", "0", "-muxpreload", "0", "-flush_packets", "1", "pipe:1"};
                QString err;
                if (!ff->start(QStringLiteral("ffmpeg"), args, &err)) std::fprintf(stderr, "ffmpeg: %s\n", qPrintable(err));
                session->givePicture(ff->output());
            }
        });
        QObject::connect(session, &MiracastSession::ended, &app, [](const QString &why) {
            std::fprintf(stderr, "Ended: %s\n", qPrintable(why));
            QCoreApplication::exit(0);
        });
        static MiracastSession *current = session;
        std::signal(SIGINT, [](int) { QMetaObject::invokeMethod(current, [] { current->stop(QStringLiteral("Stopped.")); }, Qt::QueuedConnection); });
        session->start(QString());
        return app.exec();
    }

    CastService service;
    if (p.isSet(QStringLiteral("list"))) {
        const int seconds = qMax(2, p.positionalArguments().value(0, QStringLiteral("6")).toInt());
        service.Look(true);
        QTimer::singleShot(seconds * 1000, &app, [&service] {
            const QJsonArray screens = QJsonDocument::fromJson(service.Screens().toUtf8()).array();
            for (const QJsonValue &v : screens) out(v.toObject());
            if (screens.isEmpty()) std::fprintf(stderr, "No screens found.\n");
            QCoreApplication::quit();
        });
        return app.exec();
    }
    if (p.isSet(QStringLiteral("play")) || p.isSet(QStringLiteral("photos")) || p.isSet(QStringLiteral("live"))) {
        if (!p.isSet(QStringLiteral("to"))) {
            std::fprintf(stderr, "Say where with --to.\n");
            return 2;
        }
        const bool trust = p.isSet(QStringLiteral("trust"));
        findScreen(service, p.value(QStringLiteral("to")), [&](const Screen &s) {
            QString error;
            GoogleCastSession *session = service.startGoogleCast(s, trust, &error);
            if (!session) {
                std::fprintf(stderr, "%s\n", qPrintable(error));
                QCoreApplication::exit(1);
                return;
            }
            QObject::connect(session, &GoogleCastSession::changed, session, [session] { out(session->status()); });
            QObject::connect(session, &GoogleCastSession::ended, &app, [session](const QString &why) {
                std::fprintf(stderr, "Ended: %s\n", qPrintable(why));
                QCoreApplication::exit(session->notProven() ? 3 : 0);
            });
            if (p.isSet(QStringLiteral("live"))) {
                // The same encoder settings as the mirror, on a moving test picture with a clock
                auto *ff = new PipedProcess(session);
                QString err;
                if (!ff->start(QStringLiteral("ffmpeg"),
                               {"-nostdin", "-hide_banner", "-loglevel", "error", "-re", "-f", "lavfi", "-i", "testsrc2=size=1920x1080:rate=30",
                                "-f", "lavfi", "-i", "sine=frequency=330:sample_rate=48000", "-vf", "drawtext=text='%{localtime}':fontsize=64:x=40:y=40:fontcolor=white:box=1:boxcolor=black",
                                "-c:v", "libx264", "-preset", "ultrafast", "-tune", "zerolatency", "-profile:v", "main", "-pix_fmt", "yuv420p",
                                "-g", "15", "-keyint_min", "15", "-sc_threshold", "0", "-b:v", "8M", "-maxrate", "10M", "-bufsize", "5M",
                                "-c:a", "aac", "-b:a", "160k", "-f", "mp4", "-movflags", "frag_keyframe+empty_moov+default_base_moof",
                                "-flush_packets", "1", "pipe:1"},
                               &err)) {
                    std::fprintf(stderr, "ffmpeg: %s\n", qPrintable(err));
                    QCoreApplication::exit(1);
                    return;
                }
                session->playLive(new LiveStream(ff->output()), QStringLiteral("screen"), QStringLiteral("Test picture"));
            } else if (p.isSet(QStringLiteral("play")))
                session->playFile(QFileInfo(p.value(QStringLiteral("play"))).absoluteFilePath(), p.value(QStringLiteral("at")).toDouble(),
                                  p.value(QStringLiteral("subtitle")), -1, true);
            else {
                QStringList files;
                for (const QString &f : p.positionalArguments()) files.append(QFileInfo(f).absoluteFilePath());
                session->showPhotos(files, 0, p.value(QStringLiteral("slideshow")).toInt());
            }
            // Ctrl-C stops the cast properly
            static GoogleCastSession *current = session;
            std::signal(SIGINT, [](int) { QMetaObject::invokeMethod(current, [] { current->stop(QStringLiteral("Stopped.")); }, Qt::QueuedConnection); });
        });
        return app.exec();
    }

    if (!service.registerOnBus()) {
        std::fprintf(stderr, "zirah-cast: couldn't take org.zirah.Cast on the session bus (already running?)\n");
        return 1;
    }
    // Photos left by a service that didn't end cleanly
    QDir(QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + QStringLiteral("/zirah-cast")).removeRecursively();
    // Logging out (SIGTERM from systemd): the TVs go back to their own screens
    static int sigFds[2];
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sigFds) == 0) {
        auto *notifier = new QSocketNotifier(sigFds[1], QSocketNotifier::Read, &app);
        QObject::connect(notifier, &QSocketNotifier::activated, &app, [] { QCoreApplication::quit(); });
        struct sigaction sa {};
        sa.sa_handler = [](int) {
            const char c = 1;
            (void)!::write(sigFds[0], &c, 1);
        };
        sigaction(SIGTERM, &sa, nullptr);
        sigaction(SIGINT, &sa, nullptr);
    }
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &service, [&service] { service.StopAll(); });
    const int rc = app.exec();
    // Let the STOPs reach the TVs
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < 300) QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    return rc;
}
