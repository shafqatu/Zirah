// zirah-cast-tests (not installed): checks of the parts that need no TV.
//
//   zirah-cast-tests auth DIR     the genuine-device check against fakecast.py's last answer in DIR:
//                                  "not proven" against Google's roots, genuine against DIR/test-root.pem,
//                                  and refused when the nonce or the TLS certificate is swapped
//   zirah-cast-tests units        protobuf, WebVTT shifting, ffprobe JSON and the plans,
//                                  Miracast's RTSP side going away with a display connected,
//                                  and Control Panel › Casting's switch (in this test's own home;
//                                  refused over the bus to anyone but Control Panel and the desktop)
#include "deviceauth.h"
#include "media.h"
#include "miracast/wfd.h"
#include "pb.h"
#include "service.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDateTime>
#include <QElapsedTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>

#include <functional>

#include <cstdio>

namespace
{
int failures = 0;

void check(bool ok, const char *what)
{
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++failures;
}

QByteArray read(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

int auth(const QString &dir)
{
    const QByteArray reply = read(dir + QStringLiteral("/last-reply.bin"));
    const QByteArray nonce = read(dir + QStringLiteral("/last-nonce.bin"));
    const QByteArray peer = read(dir + QStringLiteral("/last-peer.der"));
    const QByteArray testRoot = read(dir + QStringLiteral("/test-root.pem"));
    check(!reply.isEmpty() && nonce.size() == 16 && !peer.isEmpty() && !testRoot.isEmpty(), "fakecast left an exchange to check");
    if (failures) return 1;   // the rest changes bytes inside these (found by AddressSanitizer with an empty folder)
    const qint64 now = QDateTime::currentSecsSinceEpoch();

    const auto google = deviceauth::verify(reply, nonce, peer, now);
    std::printf("      against Google's roots: %s\n", qPrintable(google.why));
    check(!google.genuine && google.why.contains(QLatin1String("Cast roots")), "a made-up chain is not proven against Google's roots");

    const auto own = deviceauth::verifyWithRoots(reply, nonce, peer, now, testRoot);
    std::printf("      against the test root: %s %s\n", own.genuine ? "genuine" : "refused", qPrintable(own.why));
    check(own.genuine, "the same chain is genuine against its own root (signature over nonce + TLS certificate)");

    QByteArray otherNonce = nonce;
    otherNonce[0] = char(otherNonce[0] ^ 1);
    check(!deviceauth::verifyWithRoots(reply, otherNonce, peer, now, testRoot).genuine, "an answer to another nonce is refused");

    QByteArray otherPeer = peer;
    otherPeer[otherPeer.size() - 5] = char(otherPeer[otherPeer.size() - 5] ^ 1);
    check(!deviceauth::verifyWithRoots(reply, nonce, otherPeer, now, testRoot).genuine, "a signature over another TLS certificate is refused");

    check(!deviceauth::verifyWithRoots(reply, nonce, peer, now + 40 * 24 * 3600, testRoot).genuine, "an expired TLS certificate is refused");
    check(!deviceauth::verifyWithRoots(QByteArray("\x12\x03\x0a\x01", 4), nonce, peer, now, testRoot).genuine, "a cut-short answer is refused");
    check(deviceauth::rootsPem().count("BEGIN CERTIFICATE") == 2, "both Cast roots are built in");
    return failures ? 1 : 0;
}

// Events for up to `ms`, or until `done`
bool waitFor(const std::function<bool()> &done, int ms = 3000)
{
    QElapsedTimer t;
    t.start();
    while (!done() && t.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    return done();
}

// Deletes a source; true when nothing of its connection ran meanwhile.
// (Its fail() says "ended": run while the source goes, it stopped timers
// already freed. The memory checker can't see that one, as the freed timers
// are read inside Qt's own code, which it doesn't watch; "ended" can.)
bool goneQuietly(wfd::Source *src)
{
    int ended = 0;
    QObject watcher;
    QObject::connect(src, &wfd::Source::ended, &watcher, [&ended] { ++ended; });
    delete src;
    return ended == 0;
}

// Miracast's RTSP side (wfd::Source) going away while a display is still
// connected, as when the person logs out mid-cast before the display ends
// its TEARDOWN: nothing of the connection's may run on what's gone. (31 Dec
// 2026: the display's socket is the listening socket's, which C++ takes
// apart after the timers, and its "disconnected" ran fail(), which stopped
// those freed timers; the finger broker's fault.)
// Control Panel › Casting's switch (cast.json "on"): off lists and casts
// nothing and looks for nothing, and keeps the screens added by address and
// what else the file holds; forgetting one of those keeps the rest too
void castingSwitch()
{
    const QString path = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/cast.json");
    QDir().mkpath(QFileInfo(path).path());
    {
        QFile f(path);
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
            f.write(QJsonDocument(QJsonObject{{"addresses", QJsonArray{"192.0.2.9:8009"}}, {"sound", "both"}}).toJson());
    }
    auto saved = [&] { return QJsonDocument::fromJson(read(path)).object(); };
    auto screens = [](CastService &svc) { return QJsonDocument::fromJson(svc.Screens().toUtf8()).array(); };
    const QString id = QStringLiteral("googlecast:address-192.0.2.9-8009");
    {
        CastService svc;
        const QJsonArray list = screens(svc);
        check(svc.On() && list.size() == 1 && list[0].toObject().value(QLatin1String("id")).toString() == id
                  && list[0].toObject().value(QLatin1String("manual")).toBool(),
              "casting: on when cast.json doesn't say; a screen added by address is listed, marked so");
        svc.SetOn(false);
        const QJsonObject o = saved();
        check(o.value(QLatin1String("on")) == QJsonValue(false) && o.value(QLatin1String("sound")) == QJsonValue(QStringLiteral("both"))
                  && o.value(QLatin1String("addresses")).toArray().size() == 1,
              "casting off: kept in cast.json, beside the screens added by address and the sound");
        svc.Look(true);
        check(screens(svc).isEmpty() && !svc.discovery()->active(), "casting off: no screen is listed and nothing is looked for");
        check(svc.CastFile(id, path, {}).isEmpty() && svc.AddScreen(QStringLiteral("192.0.2.10")).isEmpty(),
              "casting off: a cast, and a screen added by address, are refused");
        check(QJsonDocument::fromJson(svc.Status().toUtf8()).object().value(QLatin1String("on")) == QJsonValue(false), "casting off: Status says so");
    }
    {
        CastService svc;
        check(!svc.On(), "casting off: still off when the service starts again");
        svc.SetOn(true);
        svc.Look(true);
        check(svc.discovery()->active() && screens(svc).size() == 1, "casting on again: it looks, and lists the screen added by address");
        svc.Look(false);
        svc.ForgetScreen(id);
        const QJsonObject o = saved();
        check(screens(svc).isEmpty() && o.value(QLatin1String("addresses")).toArray().isEmpty()
                  && o.value(QLatin1String("sound")) == QJsonValue(QStringLiteral("both")) && o.value(QLatin1String("on")) == QJsonValue(true),
              "a screen added by address, forgotten: not listed or kept; the rest of cast.json stays");
    }
}

// Only Control Panel and the shell turn casting on or off: asked over the
// bus by anyone else (this test, on a connection of its own), SetOn is
// refused and nothing changes, in the service or in cast.json
void switchOnlyFromOwn()
{
    const QString path = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/cast.json");
    CastService svc;
    if (!svc.registerOnBus()) {
        check(false, "casting's switch: the service is on this test's bus");
        return;
    }
    const bool before = svc.On();
    const QByteArray file = read(path);
    QDBusConnection other = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("someone-else"));
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Cast"), QStringLiteral("/org/zirah/Cast"),
                                                    QStringLiteral("org.zirah.Cast"), QStringLiteral("SetOn"));
    m << !before;
    const QDBusPendingCall call = other.asyncCall(m, 5000);
    waitFor([&] { return call.isFinished(); }, 6000);
    const QDBusMessage reply = call.reply();
    check(other.isConnected() && reply.type() == QDBusMessage::ErrorMessage && reply.errorName() == QLatin1String("org.zirah.Cast.Error.Refused")
              && svc.On() == before && read(path) == file,
          "casting's switch: refused over the bus to anyone but Control Panel and the desktop; nothing changes");
    QDBusConnection::disconnectFromBus(QStringLiteral("someone-else"));
    QDBusConnection::sessionBus().unregisterService(QStringLiteral("org.zirah.Cast"));
    QDBusConnection::sessionBus().unregisterObject(QStringLiteral("/org/zirah/Cast"));
}

void miracastGoes()
{
    // A free port on this computer's own address
    quint16 port = 0;
    {
        QTcpServer probe;
        if (probe.listen(QHostAddress::LocalHost, 0)) port = probe.serverPort();
    }
    const QHostAddress here(QHostAddress::LocalHost);
    // The display, connected: the source asks its OPTIONS (M1)
    auto connectedDisplay = [&](wfd::Source *src, QTcpSocket *display) {
        display->connectToHost(here, port);
        return display->waitForConnected(3000) && waitFor([&] { return src->state() == wfd::Source::Exchanging && display->bytesAvailable() > 0; });
    };
    bool ok = port != 0;
    for (int round = 0; round < 5 && ok; ++round) {
        auto *src = new wfd::Source;
        QTcpSocket display;
        ok = src->listen(here, here, port) && connectedDisplay(src, &display);
        ok = goneQuietly(src) && ok;
        ok = ok && waitFor([&] { return display.state() == QAbstractSocket::UnconnectedState; });
    }
    check(ok, "Miracast: the source goes away with the display connected, and starts again (5 times)");

    // Asked to end: TEARDOWN sent, the display's answer not in yet
    {
        auto *src = new wfd::Source;
        QTcpSocket display;
        bool sent = src->listen(here, here, port) && connectedDisplay(src, &display);
        if (sent) {
            display.readAll();
            src->stop();
            sent = waitFor([&] { return display.bytesAvailable() > 0; });
        }
        sent = goneQuietly(src) && sent;
        check(sent && waitFor([&] { return display.state() == QAbstractSocket::UnconnectedState; }),
              "Miracast: the source goes away while the display is still to answer its TEARDOWN");
    }

    // A display the source hasn't taken in yet (its newConnection not run)
    {
        auto *src = new wfd::Source;
        QTcpSocket display;
        bool in = src->listen(here, here, port);
        display.connectToHost(here, port);
        in = in && display.waitForConnected(3000);
        in = goneQuietly(src) && in;
        check(in && waitFor([&] { return display.state() == QAbstractSocket::UnconnectedState; }),
              "Miracast: the source goes away with a display not taken in yet");
    }
}

int units()
{
    // protobuf
    pb::Writer w;
    w.number(1, 300);
    w.string(2, QStringLiteral("receiver-0"));
    w.bytes(7, QByteArray(200, 'x'));
    QList<pb::Field> f;
    check(pb::parse(w.data(), f) && f.size() == 3 && f[0].value == 300 && f[1].bytes == "receiver-0" && f[2].bytes.size() == 200,
          "protobuf varints and length-delimited fields round-trip");
    QList<pb::Field> bad;
    check(!pb::parse(QByteArray("\x0a\x05" "ab", 4), bad), "a length past the end is refused");
    const QByteArray ch = deviceauth::challenge(QByteArray(16, '\1'));
    QList<pb::Field> c1, c2;
    check(pb::parse(ch, c1) && c1.size() == 1 && pb::parse(c1[0].bytes, c2) && c2.size() == 3 && c2[2].value == 1,
          "the challenge asks for SHA-256");

    // WebVTT
    const QByteArray vtt = "WEBVTT\n\n1\n00:00:01.000 --> 00:00:02.500\nGone\n\n2\n00:01:05.250 --> 00:01:07.000 line:90%\nKept\n";
    const QString shifted = QString::fromUtf8(media::shiftVtt(vtt, 60));
    check(!shifted.contains(QLatin1String("Gone")) && shifted.contains(QLatin1String("00:00:05.250 --> 00:00:07.000 line:90%")),
          "subtitles move with a stream that starts later");

    // Plans from ffprobe's JSON
    auto probeOf = [](const char *format, const char *streams) {
        return media::parseProbe(QByteArray(R"({"format":{"format_name":")") + format + R"(","duration":"100.0"},"streams":[)" + streams + "]}");
    };
    const char *h264 = R"({"index":0,"codec_type":"video","codec_name":"h264","profile":"High","level":40,"width":1920,"height":1080,"pix_fmt":"yuv420p"})";
    const char *aac = R"({"index":1,"codec_type":"audio","codec_name":"aac","channels":2,"disposition":{"default":1}})";
    const char *ac3 = R"({"index":1,"codec_type":"audio","codec_name":"ac3","channels":6})";
    const char *divx = R"({"index":0,"codec_type":"video","codec_name":"mpeg4","width":720,"height":400,"pix_fmt":"yuv420p"})";
    const char *mp3 = R"({"index":1,"codec_type":"audio","codec_name":"mp3","channels":2})";
    const char *pgs = R"({"index":2,"codec_type":"subtitle","codec_name":"hdmv_pgs_subtitle","tags":{"language":"eng"}})";
    const char *srt = R"({"index":3,"codec_type":"subtitle","codec_name":"subrip","tags":{"language":"fra","title":"Français"}})";
    const auto caps = media::Capabilities::forModel(QStringLiteral("Chromecast"));
    const auto gtv = media::Capabilities::forModel(QStringLiteral("Google TV Streamer"));
    check(!caps.hevc && gtv.hevc && gtv.vp9 && gtv.av1, "models: first Chromecasts take H.264, Google TV also HEVC, VP9, AV1");

    auto p1 = media::plan(QStringLiteral("/x/Beach walk.mp4"), probeOf("mov,mp4,m4a,3gp,3g2,mj2", QByteArray(h264) + "," + aac), caps);
    check(p1.how == media::Plan::AsIs && p1.mime == QLatin1String("video/mp4"), "MP4 with H.264 and AAC goes as it is");
    auto p2 = media::plan(QStringLiteral("/x/Beach walk.mkv"), probeOf("matroska,webm", QByteArray(h264) + "," + aac + "," + pgs + "," + srt), caps);
    check(p2.how == media::Plan::Remux && p2.steps.value(2) == QLatin1String("Repackaged as MP4, no loss"), "Matroska with H.264 and AAC is repackaged");
    check(p2.subtitles.size() == 2 && p2.subtitles[0].picture && !p2.subtitles[1].picture && p2.subtitles[1].name == QString::fromUtf8("Français"),
          "picture subtitles are marked, text ones offered by name");
    check(media::defaultSubtitle(p2).isEmpty(), "no subtitles by themselves when none is beside the film or marked default");
    const char *srtDefault = R"({"index":4,"codec_type":"subtitle","codec_name":"subrip","tags":{"language":"eng"},"disposition":{"default":1}})";
    auto p2d = media::plan(QStringLiteral("/x/Beach walk.mkv"), probeOf("matroska,webm", QByteArray(h264) + "," + aac + "," + srtDefault), caps);
    check(media::defaultSubtitle(p2d) == QLatin1String("s4"), "a text track marked default comes on by itself");
    const QStringList args = media::streamArgs(QStringLiteral("/x/Beach walk.mkv"), p2, 61.5);
    check(args.contains(QLatin1String("-ss")) && args.contains(QLatin1String("copy")) && args.contains(QLatin1String("frag_keyframe+empty_moov+default_base_moof")),
          "repackaging copies from the start position into fragmented MP4");
    auto p3 = media::plan(QStringLiteral("/x/Old film.avi"), probeOf("avi", QByteArray(divx) + "," + mp3), caps);
    check(p3.how == media::Plan::Transcode && !p3.copyVideo && p3.copyAudio && p3.steps.value(1) == QString::fromUtf8("MPEG-4 (DivX) · MP3"),
          "DivX is converted as it plays, its MP3 sound kept");
    auto p4 = media::plan(QStringLiteral("/x/Concert.mkv"), probeOf("matroska,webm", QByteArray(h264) + "," + ac3), caps);
    check(p4.how == media::Plan::Transcode && p4.copyVideo && !p4.copyAudio, "Dolby Digital sound is converted, the picture kept");
    auto p5 = media::plan(QStringLiteral("/x/song.flac"), probeOf("flac", R"({"index":0,"codec_type":"audio","codec_name":"flac","channels":2})"), caps);
    check(p5.how == media::Plan::AsIs && p5.audioOnly && p5.mime == QLatin1String("audio/flac"), "FLAC music goes as it is");
    const char *hevc4k = R"({"index":0,"codec_type":"video","codec_name":"hevc","profile":"Main 10","width":3840,"height":2160,"pix_fmt":"yuv420p10le"})";
    check(media::plan(QStringLiteral("/x/a.mp4"), probeOf("mov,mp4", QByteArray(hevc4k) + "," + aac), caps).how == media::Plan::Transcode
              && media::plan(QStringLiteral("/x/a.mp4"), probeOf("mov,mp4", QByteArray(hevc4k) + "," + aac), gtv).how == media::Plan::AsIs,
          "4K HEVC: converted for a first Chromecast, as it is for Google TV");
    miracastGoes();
    castingSwitch();
    switchOnlyFromOwn();
    return failures ? 1 : 0;
}
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QStringList a = app.arguments();
    if (a.value(1) == QLatin1String("auth") && a.size() > 2) return auth(a.at(2));
    if (a.value(1) == QLatin1String("units")) return units();
    std::fprintf(stderr, "usage: zirah-cast-tests auth DIR | units\n");
    return 2;
}
