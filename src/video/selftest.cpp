#include "selftest.h"

#include "app.h"
#include "player.h"
#include "thumbnailer.h"

#include <mpv/client.h>
#include <mpv/render.h>

#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QProcess>
#include <QStandardPaths>
#include <QTimer>
#include <cmath>
#include <cstdio>

namespace Video
{
namespace
{
int g_pass = 0, g_fail = 0;

void check(const QString &name, bool ok, const QString &detail = QString())
{
    (ok ? g_pass : g_fail)++;
    std::printf("%s  %s%s\n", ok ? "pass" : "FAIL", qPrintable(name), detail.isEmpty() ? "" : qPrintable(QStringLiteral("  (") + detail + QLatin1Char(')')));
    std::fflush(stdout);
}

bool ffmpeg(const QStringList &args, QString *err = nullptr)
{
    QProcess p;
    p.start(QStringLiteral("ffmpeg"), QStringList{"-hide_banner", "-loglevel", "error", "-nostdin", "-y"} + args);
    if (!p.waitForFinished(240000)) return false;
    if (err) *err = QString::fromUtf8(p.readAllStandardError()).left(300);
    return p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
}

bool hasEncoder(const QString &name)
{
    QProcess p;
    p.start(QStringLiteral("ffmpeg"), {"-hide_banner", "-encoders"});
    p.waitForFinished(20000);
    return QString::fromUtf8(p.readAllStandardOutput()).contains(QLatin1Char(' ') + name + QLatin1Char(' '));
}

void write(const QString &path, const QByteArray &text)
{
    QFile f(path);
    if (f.open(QIODevice::WriteOnly)) f.write(text);
}

// The player's frames have to go somewhere: a small memory picture, as the
// window's view would take them
struct Drain
{
    mpv_render_context *ctx = nullptr;
    QImage image{320, 180, QImage::Format_RGB32};
    QTimer timer;
    explicit Drain(Player *p)
    {
        mpv_render_param params[] = {{MPV_RENDER_PARAM_API_TYPE, const_cast<char *>(MPV_RENDER_API_TYPE_SW)}, {MPV_RENDER_PARAM_INVALID, nullptr}};
        if (mpv_render_context_create(&ctx, p->handle(), params) < 0) ctx = nullptr;
        QObject::connect(&timer, &QTimer::timeout, [this] {
            if (!ctx) return;
            if (!(mpv_render_context_update(ctx) & MPV_RENDER_UPDATE_FRAME)) return;
            int size[2] = {image.width(), image.height()};
            size_t stride = size_t(image.bytesPerLine());
            mpv_render_param r[] = {{MPV_RENDER_PARAM_SW_SIZE, size}, {MPV_RENDER_PARAM_SW_FORMAT, const_cast<char *>("bgr0")},
                                    {MPV_RENDER_PARAM_SW_STRIDE, &stride}, {MPV_RENDER_PARAM_SW_POINTER, image.bits()}, {MPV_RENDER_PARAM_INVALID, nullptr}};
            mpv_render_context_render(ctx, r);
        });
        timer.start(10);
    }
    ~Drain() { timer.stop(); if (ctx) mpv_render_context_free(ctx); }
};

bool near(double a, double b, double tolerance) { return std::abs(a - b) <= tolerance; }

bool varied(const QImage &img)
{
    if (img.isNull()) return false;
    const QRgb first = img.pixel(img.width() / 2, img.height() / 2);
    for (int y = 0; y < img.height(); y += 7)
        for (int x = 0; x < img.width(); x += 7)
            if (qAbs(qGray(img.pixel(x, y)) - qGray(first)) > 30) return true;
    return false;
}
}

int runSelfTest(const QString &folder)
{
    QDir().mkpath(folder);
    const QString d = QDir(folder).absolutePath();
    auto at = [&d](const QString &name) { return d + QLatin1Char('/') + name; };
    std::printf("Zirah Video self-test, samples in %s\n", qPrintable(d));

    // ---- sample media ----------------------------------------------------------------------------
    write(at("chapters.txt"), ";FFMETADATA1\n[CHAPTER]\nTIMEBASE=1/1000\nSTART=0\nEND=4000\ntitle=Into the blue\n"
                              "[CHAPTER]\nTIMEBASE=1/1000\nSTART=4000\nEND=8000\ntitle=Sunlight forests\n"
                              "[CHAPTER]\nTIMEBASE=1/1000\nSTART=8000\nEND=12000\ntitle=The twilight zone\n");
    write(at("lines.srt"), "1\n00:00:01,000 --> 00:00:03,000\nThe light fades fast below two hundred metres.\n\n"
                           "2\n00:00:05,000 --> 00:00:07,000\nDown here, the animals make their own.\n");
    write(at("lines.ass"), "[Script Info]\nScriptType: v4.00+\nPlayResX: 640\nPlayResY: 360\n\n[V4+ Styles]\n"
                           "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
                           "Style: Default,DejaVu Sans,28,&H00FFFF00,&H000000FF,&H00000000,&H64000000,0,0,0,0,100,100,0,0,1,2,0,2,10,10,20,1\n\n"
                           "[Events]\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
                           "Dialogue: 0,0:00:01.00,0:00:04.00,Default,,0,0,0,,La luz se apaga deprisa.\n");
    struct Sample { QString name; QStringList args; bool needed; };
    const bool svt = hasEncoder(QStringLiteral("libsvtav1")), aom = hasEncoder(QStringLiteral("libaom-av1"));
    const QList<Sample> samples = {
        {"h264.mp4", {"-f", "lavfi", "-i", "testsrc2=size=640x360:rate=25", "-f", "lavfi", "-i", "sine=frequency=440:sample_rate=48000",
                      "-t", "10", "-c:v", "libx264", "-preset", "ultrafast", "-pix_fmt", "yuv420p", "-c:a", "aac", "-shortest", at("h264.mp4")}, true},
        {"hevc.mkv", {"-f", "lavfi", "-i", "testsrc=size=640x360:rate=24", "-f", "lavfi", "-i", "sine=frequency=330:sample_rate=48000",
                      "-f", "lavfi", "-i", "sine=frequency=550:sample_rate=48000", "-i", at("lines.srt"), "-i", at("lines.ass"), "-i", at("chapters.txt"),
                      "-map", "0:v", "-map", "1:a", "-map", "2:a", "-map", "3:s", "-map", "4:s", "-map_metadata", "5", "-map_chapters", "5", "-t", "12",
                      "-c:v", "libx265", "-preset", "ultrafast", "-x265-params", "log-level=error", "-pix_fmt", "yuv420p10le",
                      "-filter:a:0", "pan=5.1|FL=c0|FR=c0|FC=c0|LFE=c0|BL=c0|BR=c0", "-c:a:0", "ac3", "-c:a:1", "aac",
                      "-c:s:0", "srt", "-c:s:1", "ass",
                      "-metadata:s:a:0", "language=eng", "-metadata:s:a:1", "language=eng", "-metadata:s:a:1", "title=Commentary",
                      "-metadata:s:s:0", "language=eng", "-metadata:s:s:1", "language=spa", at("hevc.mkv")}, true},
        {"vp9.webm", {"-f", "lavfi", "-i", "testsrc2=size=320x180:rate=25", "-f", "lavfi", "-i", "sine=frequency=500:sample_rate=48000", "-t", "5",
                      "-c:v", "libvpx-vp9", "-deadline", "realtime", "-cpu-used", "8", "-b:v", "300k", "-c:a", "libopus", "-shortest", at("vp9.webm")}, true},
        {"av1.mkv", svt ? QStringList{"-f", "lavfi", "-i", "testsrc2=size=320x180:rate=25", "-t", "3", "-c:v", "libsvtav1", "-preset", "12", at("av1.mkv")}
                        : QStringList{"-f", "lavfi", "-i", "testsrc2=size=320x180:rate=25", "-t", "3", "-c:v", "libaom-av1", "-cpu-used", "8", "-row-mt", "1", at("av1.mkv")}, svt || aom},
        {"mpeg2.mpg", {"-f", "lavfi", "-i", "testsrc2=size=352x288:rate=25", "-f", "lavfi", "-i", "sine=frequency=600:sample_rate=48000", "-t", "4",
                       "-c:v", "mpeg2video", "-q:v", "4", "-c:a", "mp2", "-shortest", at("mpeg2.mpg")}, true},
        {"letterbox.mp4", {"-f", "lavfi", "-i", "testsrc2=size=640x272:rate=25", "-t", "4", "-vf", "pad=640:360:0:44:black",
                           "-c:v", "libx264", "-preset", "ultrafast", "-pix_fmt", "yuv420p", at("letterbox.mp4")}, true},
        {"song.mp3", {"-f", "lavfi", "-i", "sine=frequency=262:sample_rate=44100", "-t", "6", "-c:a", "libmp3lame", "-q:a", "5", at("song.mp3")}, true},
        {"song.flac", {"-f", "lavfi", "-i", "sine=frequency=392:sample_rate=44100", "-t", "6", "-c:a", "flac", at("song.flac")}, true},
    };
    for (const Sample &s : samples) {
        if (QFileInfo(at(s.name)).size() > 0) continue;
        QString err;
        const bool ok = s.needed && ffmpeg(s.args, &err);
        check(QStringLiteral("make %1").arg(s.name), ok || !s.needed, ok ? QString() : (s.needed ? err : QStringLiteral("no AV1 encoder here")));
    }
    // A subtitle beside a video, found by name; a playlist file that points at the web
    write(at("h264.en.srt"), "1\n00:00:01,000 --> 00:00:04,000\nFound beside the video.\n");
    write(at("web.m3u"), "#EXTM3U\n#EXTINF:10,Somewhere on the web\nhttp://192.0.2.10/video.mp4\n");
    // Episodes, to see the folder become a playlist in the right order
    const QString eps = at("episodes");
    QDir().mkpath(eps);
    for (const QString &n : {QStringLiteral("Ocean.Light.S01E10.Deep.Water.mp4"), QStringLiteral("Ocean.Light.S01E02.Reef.Light.mp4"), QStringLiteral("Ocean.Light.S01E01.Into.the.Blue.mp4")})
        if (!QFileInfo::exists(eps + QLatin1Char('/') + n)) QFile::copy(at("h264.mp4"), eps + QLatin1Char('/') + n);

    VideoApp *app = VideoApp::instance();
    Player *p = app->player();
    check(QStringLiteral("the engine starts"), p->handle() != nullptr, p->error());
    if (!p->handle()) return 1;
    Drain drain(p);
    check(QStringLiteral("a view can draw (render context)"), drain.ctx != nullptr);

    auto openAndWait = [p](const QString &path) {
        if (!p->open(path)) return false;
        return p->waitFor([p] { return p->loaded() && p->duration() > 0; }, 15000);
    };

    // ---- every kind plays --------------------------------------------------------------------------
    struct Kind { QString file; double dur; bool video; QString codec; };
    const QList<Kind> kinds = {{"h264.mp4", 10, true, "h264"}, {"hevc.mkv", 12, true, "hevc"}, {"vp9.webm", 5, true, "vp9"},
                               {"av1.mkv", 3, true, "av1"}, {"mpeg2.mpg", 4, true, "mpeg2video"}, {"song.mp3", 6, false, ""}, {"song.flac", 6, false, ""}};
    for (const Kind &k : kinds) {
        if (!QFileInfo::exists(at(k.file))) continue;
        const bool ok = openAndWait(at(k.file));
        p->waitFor([p] { return !p->video().value("format").toString().isEmpty() || !p->hasVideo(); }, 3000);
        const QString fmt = p->video().value("format").toString();
        check(QStringLiteral("plays %1").arg(k.file), ok && near(p->duration(), k.dur, 0.6) && p->hasVideo() == k.video && (k.codec.isEmpty() || fmt == k.codec),
              QStringLiteral("%1 s, video %2, %3").arg(p->duration(), 0, 'f', 2).arg(p->hasVideo()).arg(fmt));
    }

    // ---- seeking and frames ---------------------------------------------------------------------------
    openAndWait(at("h264.mp4"));
    p->setPaused(true);
    p->seekTo(5.0);
    p->waitFor([p] { return !p->seeking() && near(p->position(), 5.0, 0.05); }, 5000);
    check(QStringLiteral("seeks to the exact time"), near(p->position(), 5.0, 0.05), QString::number(p->position(), 'f', 3));
    p->waitFor([] { return false; }, 300);
    const qint64 f0 = p->frameNumber();
    p->frameStep(true);
    p->waitFor([p, f0] { return p->frameNumber() == f0 + 1; }, 3000);
    check(QStringLiteral("one frame on"), p->frameNumber() == f0 + 1, QStringLiteral("%1 → %2").arg(f0).arg(p->frameNumber()));
    p->frameStep(false);
    p->waitFor([p, f0] { return p->frameNumber() == f0; }, 5000);
    check(QStringLiteral("one frame back"), p->frameNumber() == f0, QStringLiteral("%1").arg(p->frameNumber()));
    check(QStringLiteral("frames counted"), p->frameCount() >= 240 && p->frameCount() <= 260, QString::number(p->frameCount()));
    check(QStringLiteral("time with milliseconds"), app->clockMs(1272.48) == QLatin1String("21:12.480"), app->clockMs(1272.48));
    check(QStringLiteral("clock"), app->clock(2885) == QLatin1String("48:05") && app->clock(3725) == QLatin1String("1:02:05"), app->clock(2885) + QLatin1Char(' ') + app->clock(3725));

    // ---- A–B loop ------------------------------------------------------------------------------------
    p->setLoop(2.0, 3.0);
    p->waitFor([p] { return p->loopA() >= 0 && p->loopB() >= 0; }, 2000);
    check(QStringLiteral("A–B marks"), near(p->loopA(), 2.0, 0.01) && near(p->loopB(), 3.0, 0.01));
    p->seekTo(2.6);
    p->setPaused(false);
    bool wrapped = false;
    double last = 0;
    p->waitFor([p, &wrapped, &last] {
        if (p->position() + 0.3 < last && p->position() < 2.5) wrapped = true;
        last = p->position();
        return wrapped;
    }, 4000);
    check(QStringLiteral("A–B loops back to A"), wrapped && p->position() >= 1.95 && p->position() <= 3.05, QString::number(p->position(), 'f', 2));
    p->setPaused(true);
    p->clearLoop();
    check(QStringLiteral("A–B cleared"), p->loopA() < 0 && p->loopB() < 0);
    p->markLoop();
    p->waitFor([p] { return p->loopA() >= 0; }, 2000);
    check(QStringLiteral("L marks A"), p->loopA() >= 0 && near(p->mpvProperty(QStringLiteral("ab-loop-a")).toDouble(), p->loopA(), 0.001));
    p->markLoop();
    p->waitFor([] { return false; }, 200);
    check(QStringLiteral("L at the same spot clears"), p->loopA() < 0 && p->loopB() < 0);

    // ---- saving a frame and a clip ---------------------------------------------------------------------
    p->seekTo(1.5);
    p->waitFor([p] { return !p->seeking(); }, 3000);
    p->waitFor([] { return false; }, 400);
    const QString shot = p->saveFrame(true, at("frames"));
    const QImage shotImg(shot);
    check(QStringLiteral("saves the frame as PNG, full size"), !shot.isEmpty() && shotImg.width() == 640 && shotImg.height() == 360, shot);
    const QString shot2 = p->saveFrame(false, at("frames"));
    check(QStringLiteral("a second frame gets its own name"), !shot2.isEmpty() && shot2 != shot, QFileInfo(shot2).fileName());
    check(QStringLiteral("copies the frame"), p->copyFrame(false) && !QGuiApplication::clipboard()->image().isNull());
    p->setLoop(2.0, 6.0);
    p->waitFor([p] { return p->loopB() > 0; }, 2000);
    QString clip, clipError;
    QObject::connect(p, &Player::clipSaved, p, [&clip](const QString &path) { clip = path; });
    QObject::connect(p, &Player::clipFailed, p, [&clipError](const QString &why) { clipError = why; });
    p->saveClip(at("clips"));
    p->waitFor([&clip, &clipError] { return !clip.isEmpty() || !clipError.isEmpty(); }, 20000);
    const double clipDur = clip.isEmpty() ? 0 : Thumbnailer::instance()->duration(clip);
    check(QStringLiteral("saves A–B as a clip without re-encoding"), !clip.isEmpty() && clipDur > 3.0 && clipDur < 6.5,
          clip.isEmpty() ? clipError : QStringLiteral("%1, %2 s").arg(QFileInfo(clip).fileName()).arg(clipDur, 0, 'f', 2));
    p->clearLoop();

    // ---- tracks, subtitles, chapters ---------------------------------------------------------------------
    openAndWait(at("hevc.mkv"));
    p->waitFor([p] { return p->audioTracks().size() >= 2; }, 3000);
    const QVariantList audio = p->audioTracks(), subs = p->subtitleTracks();
    check(QStringLiteral("two sound tracks"), audio.size() == 2, QString::number(audio.size()));
    check(QStringLiteral("5.1 sound shows its channels"), !audio.isEmpty() && audio.first().toMap().value("badge") == QLatin1String("5.1"),
          audio.isEmpty() ? QString() : audio.first().toMap().value("badge").toString() + QLatin1String(" · ") + audio.first().toMap().value("detail").toString());
    check(QStringLiteral("the commentary track has its name"), audio.size() == 2 && audio.at(1).toMap().value("title") == QLatin1String("Commentary"));
    if (audio.size() == 2) {
        p->setAudioTrack(audio.at(1).toMap().value("id").toInt());
        check(QStringLiteral("switches sound track"), p->aid() == audio.at(1).toMap().value("id").toInt(), QString::number(p->aid()));
    }
    check(QStringLiteral("two subtitle tracks, SRT and styled ASS"), subs.size() == 2 && subs.at(1).toMap().value("detail").toString().contains(QLatin1String("styled")),
          QString::number(subs.size()));
    if (subs.size() == 2) {
        p->setSubtitleTrack(subs.at(0).toMap().value("id").toInt());
        p->setSecondarySubtitle(subs.at(1).toMap().value("id").toInt());
        check(QStringLiteral("two subtitle lines at once"), p->sid() == subs.at(0).toMap().value("id").toInt() && p->secondarySid() == subs.at(1).toMap().value("id").toInt());
        p->cycleSubtitles();
        check(QStringLiteral("V skips the second line's track"), p->sid() == 0, QString::number(p->sid()));
        p->setSecondarySubtitle(0);
        p->cycleSubtitles();
        p->cycleSubtitles();
        p->cycleSubtitles();
        check(QStringLiteral("V cycles through to off"), p->sid() == 0, QString::number(p->sid()));
    }
    check(QStringLiteral("chapters with their names"), p->chapters().size() == 3 && p->chapters().at(1).toMap().value("title") == QLatin1String("Sunlight forests"),
          QString::number(p->chapters().size()));
    p->chapterStep(1);
    p->waitFor([p] { return p->chapter() >= 1; }, 3000);
    check(QStringLiteral("next chapter"), p->chapter() == 1, QString::number(p->chapter()));
    const int before = p->subtitleTracks().size();
    check(QStringLiteral("adds a subtitle file"), p->addSubtitleFile(at("lines.srt")) && p->subtitleTracks().size() == before + 1);
    p->setSubDelay(-0.4);
    p->waitFor([p] { return near(p->subDelay(), -0.4, 0.001); }, 1000);
    check(QStringLiteral("subtitle timing"), near(p->subDelay(), -0.4, 0.001));
    p->setSubLook(QStringLiteral("box"));
    check(QStringLiteral("subtitles in a box"), p->mpvProperty(QStringLiteral("sub-border-style")).toString() == QLatin1String("background-box"),
          p->mpvProperty(QStringLiteral("sub-border-style")).toString());
    p->setSubLook(QStringLiteral("plain"));
    p->setSubRoom(0.2);
    check(QStringLiteral("subtitles rise above the control bar"), p->mpvProperty(QStringLiteral("sub-margin-y")).toInt() == 144,
          p->mpvProperty(QStringLiteral("sub-margin-y")).toString() + QLatin1Char('/') + p->mpvProperty(QStringLiteral("secondary-sub-pos")).toString());
    p->setSubRoom(0);
    openAndWait(at("h264.mp4"));
    p->waitFor([p] { return !p->subtitleTracks().isEmpty(); }, 3000);
    check(QStringLiteral("finds the subtitle file beside the video"), !p->subtitleTracks().isEmpty() && p->subtitleTracks().first().toMap().value("external").toBool());

    // ---- sound and the picture ------------------------------------------------------------------------------
    p->setVolume(180);
    p->waitFor([p] { return near(p->volume(), 150, 0.01); }, 1000);
    check(QStringLiteral("volume up to 150%"), near(p->volume(), 150, 0.01), QString::number(p->volume()));
    p->setVolume(100);
    p->setSpeed(1.5);
    p->waitFor([p] { return near(p->speed(), 1.5, 0.001); }, 1000);
    check(QStringLiteral("speed, voices kept"), near(p->speed(), 1.5, 0.001) && p->mpvProperty(QStringLiteral("audio-pitch-correction")).toBool());
    p->setSpeed(1);
    p->setEvenLoudness(true);
    check(QStringLiteral("evens out loud and quiet"), p->mpvProperty(QStringLiteral("af")).toList().size() == 1);
    p->setEvenLoudness(false);
    p->setAudioDelay(0.2);
    p->waitFor([p] { return near(p->audioDelay(), 0.2, 0.001); }, 1000);
    check(QStringLiteral("sound earlier or later"), near(p->audioDelay(), 0.2, 0.001));
    p->setAudioDelay(0);
    p->setPicture(QStringLiteral("rotate"), 90);
    p->setPicture(QStringLiteral("brightness"), 12);
    p->setPicture(QStringLiteral("aspect"), QStringLiteral("4:3"));
    p->setPicture(QStringLiteral("flipH"), true);
    check(QStringLiteral("turns the picture"), p->mpvProperty(QStringLiteral("video-rotate")).toInt() == 90);
    check(QStringLiteral("brightness"), p->mpvProperty(QStringLiteral("brightness")).toInt() == 12);
    check(QStringLiteral("aspect"), p->mpvProperty(QStringLiteral("video-aspect-override")).toDouble() > 1.3);
    check(QStringLiteral("flips"), p->mpvProperty(QStringLiteral("vf")).toList().size() == 1);
    p->setPicture(QStringLiteral("zoom"), 200);
    check(QStringLiteral("zoom"), near(p->mpvProperty(QStringLiteral("video-zoom")).toDouble(), 1.0, 0.001));
    p->resetPicture();
    check(QStringLiteral("back to the picture as made"), p->mpvProperty(QStringLiteral("video-rotate")).toInt() == 0 && p->mpvProperty(QStringLiteral("vf")).toList().isEmpty());

    // ---- thumbnails and black bars ------------------------------------------------------------------------------
    const QImage thumb = Thumbnailer::instance()->frame(at("hevc.mkv"), 6, 160);
    check(QStringLiteral("a thumbnail from inside the video"), thumb.width() == 160 && thumb.height() == 90 && varied(thumb), QStringLiteral("%1×%2").arg(thumb.width()).arg(thumb.height()));
    check(QStringLiteral("thumbnails for music files are none"), Thumbnailer::instance()->frame(at("song.mp3"), 1, 160).isNull());
    const QRect bars = Thumbnailer::instance()->contentRect(at("letterbox.mp4"), 4);
    check(QStringLiteral("finds the black bars"), near(bars.y(), 44, 6) && near(bars.height(), 272, 10) && bars.width() >= 630,
          QStringLiteral("%1,%2 %3×%4").arg(bars.x()).arg(bars.y()).arg(bars.width()).arg(bars.height()));
    check(QStringLiteral("no bars, no crop"), Thumbnailer::instance()->contentRect(at("h264.mp4"), 10).isEmpty());

    // ---- the walls ------------------------------------------------------------------------------------------
    openAndWait(at("h264.mp4"));
    check(QStringLiteral("local files: FFmpeg's network protocols off"), p->mpvProperty(QStringLiteral("demuxer-lavf-o")).toMap().value("protocol_whitelist") == QLatin1String("file,crypto,data"),
          p->mpvProperty(QStringLiteral("demuxer-lavf-o")).toMap().value("protocol_whitelist").toString());
    check(QStringLiteral("local files: references not followed"), !p->mpvProperty(QStringLiteral("access-references")).toBool());
    p->open(at("web.m3u"));
    p->waitFor([p] { return !p->error().isEmpty() || p->loaded(); }, 5000);
    p->waitFor([] { return false; }, 500);
    bool online = false;
    for (const QVariant &e : p->mpvProperty(QStringLiteral("playlist")).toList())
        if (e.toMap().value("filename").toString().startsWith(QLatin1String("http"))) online = true;
    check(QStringLiteral("a playlist file can't send the player online"), !online && !p->loaded());
    check(QStringLiteral("only web addresses play from the web"), !p->openAddress(QStringLiteral("file:///etc/passwd")) && !p->openAddress(QStringLiteral("javascript:alert(1)")));

    // ---- the folder as a playlist ----------------------------------------------------------------------------
    app->open(eps + QStringLiteral("/Ocean.Light.S01E02.Reef.Light.mp4"));
    p->waitFor([p] { return p->loaded(); }, 8000);
    const QVariantList list = app->playlist();
    check(QStringLiteral("the folder's episodes, in order"), list.size() == 3 && list.at(0).toMap().value("number") == 1 && list.at(2).toMap().value("number") == 10,
          QString::number(list.size()));
    check(QStringLiteral("names from the file name"), !list.isEmpty() && list.at(1).toMap().value("title") == QLatin1String("Ocean Light")
          && list.at(1).toMap().value("name") == QLatin1String("Reef Light") && list.at(1).toMap().value("episode").toString() == QStringLiteral("Season 1 · Episode 2"),
          list.size() > 1 ? list.at(1).toMap().value("title").toString() + QLatin1String(" / ") + list.at(1).toMap().value("name").toString() : QString());
    check(QStringLiteral("this one is second"), app->playlistIndex() == 1);
    app->next();
    p->waitFor([p] { return p->loaded() && p->path().contains(QLatin1String("E10")); }, 8000);
    check(QStringLiteral("next plays the next"), p->path().contains(QLatin1String("E10")) && app->playlistIndex() == 2);
    check(QStringLiteral("there's no next after the last"), !app->canGoNext());
    check(QStringLiteral("thumbnail addresses"), app->thumbUrl(QStringLiteral("/a b/c.mp4"), 12.5, 160) == QLatin1String("image://videothumb/12.5/%2Fa%20b%2Fc.mp4?w=160"),
          app->thumbUrl(QStringLiteral("/a b/c.mp4"), 12.5, 160));
    check(QStringLiteral("media files known"), isMediaFile(QStringLiteral("a.MKV")) && isMediaFile(QStringLiteral("b.flac")) && !isMediaFile(QStringLiteral("c.txt")));

    p->stop();
    std::printf("\n%d of %d checks pass\n", g_pass, g_pass + g_fail);
    return g_fail == 0 ? 0 : 1;
}
}
