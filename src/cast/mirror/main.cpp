// zirah-cast-mirror: the screen or one window as a live picture for a TV.
//
//   /usr/libexec/zirah-cast-mirror --output NAME | --view ID  --label TV [--fps N] [--sound] [--no-pointer]
//       [--format ts --size WxH --level 3.1|4.1 --audio aac|lpcm]   Miracast: MPEG-TS at the agreed size
//       [--format vp8]   for a friend who helps (src/friend/mirror/vp8out.h), where that was built in
//   /usr/libexec/zirah-cast-mirror --thumbnails ID,ID,... --dir DIR
//                                   small pictures of those windows (DIR/ID.png) for the shell's window picker
//
// Writes fragmented MP4 (H.264, AAC when --sound) to standard output, which
// the shell hands to zirah-cast, which hands it to the TV. One of Zirah's
// capture programs (setgid zirah-capture, see src/capture/capture.h): it
// reads the screen through the capture plugin, so Passwords, admin questions
// and the lock screen come out black, as in every screenshot. Only the shell
// may start it, after the person chose what to cast in its Cast panel; started
// by anything else it refuses.
//
// Signals: SIGUSR1 pauses or resumes the picture (the TV keeps the last one),
// SIGTERM ends it cleanly.
#include "capture.h"
#include "trust.hpp"
#ifdef ZIRAH_FRIEND_VP8
#include "vp8out.h"
#endif

#include <QCommandLineParser>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>

#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <spawn.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

extern char **environ;

namespace
{
std::atomic<bool> g_stop{false};
std::atomic<bool> g_paused{false};


// Half size, each pixel the mean of four: cheap, and kinder to text than skipping
QImage halve(const QImage &src)
{
    const int w = src.width() / 2, h = src.height() / 2;
    QImage out(w, h, QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < h; ++y) {
        const auto *a = reinterpret_cast<const quint32 *>(src.constScanLine(2 * y));
        const auto *b = reinterpret_cast<const quint32 *>(src.constScanLine(2 * y + 1));
        auto *d = reinterpret_cast<quint32 *>(out.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const quint32 p[4] = {a[2 * x], a[2 * x + 1], b[2 * x], b[2 * x + 1]};
            quint32 r = 0;
            for (int shift = 0; shift < 32; shift += 8) {
                quint32 sum = 0;
                for (quint32 q : p) sum += (q >> shift) & 0xFF;
                r |= ((sum + 2) / 4) << shift;
            }
            d[x] = r;
        }
    }
    return out;
}

// What the TV shows while the window is hidden or minimised: the last
// picture, dimmed, with a pause sign
QImage pausePicture(const QImage &last, QSize size)
{
    QImage img = last.isNull() ? QImage(size, QImage::Format_ARGB32_Premultiplied) : last.copy();
    if (last.isNull()) img.fill(Qt::black);
    QPainter p(&img);
    p.fillRect(img.rect(), QColor(0, 0, 0, 150));
    const int s = qMax(24, qMin(img.width(), img.height()) / 6);
    const QRectF bar(0, 0, s * 0.28, s);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(255, 255, 255, 220));
    p.drawRoundedRect(bar.translated(img.width() / 2.0 - s * 0.38, img.height() / 2.0 - s / 2.0), s * 0.06, s * 0.06);
    p.drawRoundedRect(bar.translated(img.width() / 2.0 + s * 0.10, img.height() / 2.0 - s / 2.0), s * 0.06, s * 0.06);
    return img;
}

QImage fitInto(const QImage &img, QSize size)
{
    if (img.size() == size) return img;
    QImage out(size, QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::black);
    QPainter p(&out);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const QSize fitted = img.size().scaled(size, Qt::KeepAspectRatio);
    p.drawImage(QRect(QPoint((size.width() - fitted.width()) / 2, (size.height() - fitted.height()) / 2), fitted), img);
    return out;
}

bool writeAll(int fd, const uchar *data, size_t n)
{
    while (n > 0) {
        const ssize_t w = ::write(fd, data, n);
        if (w < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        data += w;
        n -= size_t(w);
    }
    return true;
}
}

int main(int argc, char **argv)
{
    // Installed setgid zirah-capture: the kernel set our group from the file
    const bool asCaptureProgram = getegid() != getgid();
    ZirahCapture::startProgram(argc, argv);

    // Only the shell starts a cast of the screen: anything else that runs
    // this file gets nothing (the shell runs it only after the person chose)
    if (asCaptureProgram) {
        const pid_t parent = getppid();
        // The kernel-protected shell (capture.h): known by the group it keeps
        const std::string why = zirah_trust::is_protected(parent, -1, zirah_trust::protected_program::shell, getuid())
            ? std::string() : std::string("isn't the desktop");
        if (!why.empty()) {
            std::fprintf(stderr, "zirah-cast-mirror: refused: the program that started it %s\n", why.c_str());
            return 3;
        }
        // The desktop stops by itself: nobody could end this any more, so it ends too
        // (asked for here, as the kernel forgets it when it starts a setgid program)
        ::prctl(PR_SET_PDEATHSIG, SIGTERM);
        if (::getppid() != parent) return 3;
    }

    std::signal(SIGPIPE, SIG_IGN);
    QGuiApplication app(argc, argv);
    QCommandLineParser p;
    p.addOption({QStringLiteral("output"), QStringLiteral("A whole screen (its name)."), QStringLiteral("name")});
    p.addOption({QStringLiteral("view"), QStringLiteral("One window (its view id)."), QStringLiteral("id")});
    p.addOption({QStringLiteral("label"), QStringLiteral("Where it goes, for the top bar."), QStringLiteral("tv"), QStringLiteral("TV")});
    p.addOption({QStringLiteral("fps"), QStringLiteral("Pictures a second."), QStringLiteral("n"), QStringLiteral("30")});
    p.addOption({QStringLiteral("sound"), QStringLiteral("Send what plays on this computer as well.")});
    p.addOption({QStringLiteral("no-pointer"), QStringLiteral("Leave the pointer out.")});
    p.addOption({QStringLiteral("format"), QStringLiteral("mp4 (Google Cast), ts (Miracast) or vp8 (help from a friend)."), QStringLiteral("format"), QStringLiteral("mp4")});
    p.addOption({QStringLiteral("size"), QStringLiteral("The picture's size (Miracast: as agreed)."), QStringLiteral("WxH")});
    p.addOption({QStringLiteral("level"), QStringLiteral("H.264 level (Miracast: as agreed)."), QStringLiteral("level"), QStringLiteral("4.1")});
    p.addOption({QStringLiteral("audio"), QStringLiteral("Sound codec with --sound: aac or lpcm."), QStringLiteral("codec"), QStringLiteral("aac")});
    p.addOption({QStringLiteral("thumbnails"), QStringLiteral("Small pictures of these windows."), QStringLiteral("ids")});
    p.addOption({QStringLiteral("dir"), QStringLiteral("Where the small pictures go."), QStringLiteral("dir")});
    p.process(app);

    if (p.isSet(QStringLiteral("thumbnails"))) {
        // The window picker's live pictures: each window once, 360 wide
        ZirahCapture::Client capture;
        if (!capture.available()) return 4;
        const QString dir = p.value(QStringLiteral("dir"));
        if (dir.isEmpty() || !QFileInfo(dir).isDir()) return 2;
        for (const QString &id : p.value(QStringLiteral("thumbnails")).split(QLatin1Char(','), Qt::SkipEmptyParts)) {
            const ZirahCapture::Shot shot = capture.captureView(id.toUInt(), 0);
            if (!shot.ok()) continue;
            QImage small = shot.image.width() > 360 ? shot.image.scaledToWidth(360, Qt::SmoothTransformation) : shot.image;
            const QString file = dir + QLatin1Char('/') + QString::number(id.toUInt()) + QStringLiteral(".png");
            small.save(file + QStringLiteral(".part"), "PNG", 50);
            ::rename(QFile::encodeName(file + QStringLiteral(".part")).constData(), QFile::encodeName(file).constData());
        }
        return 0;
    }
    const QString output = p.value(QStringLiteral("output"));
    const quint32 view = p.value(QStringLiteral("view")).toUInt();
    if (output.isEmpty() == (view == 0)) {
        std::fprintf(stderr, "zirah-cast-mirror: give --output or --view\n");
        return 2;
    }
    const int fps = qBound(5, p.value(QStringLiteral("fps")).toInt(), 60);
    const int flags = ZirahCapture::Stream | (p.isSet(QStringLiteral("no-pointer")) ? 0 : ZirahCapture::Cursor);

    struct sigaction sa {};
    sa.sa_handler = [](int sig) {
        if (sig == SIGUSR1) g_paused = !g_paused;
        else g_stop = true;
    };
    sigaction(SIGTERM, &sa, nullptr);
    sigaction(SIGINT, &sa, nullptr);
    sigaction(SIGUSR1, &sa, nullptr);

    int status = 0;
    std::thread worker([&] {
        ZirahCapture::Client capture;
        if (!capture.available()) {
            std::fprintf(stderr, "zirah-cast-mirror: the compositor doesn't let this program capture\n");
            status = 4;
            return;
        }
        const bool forFriend = p.value(QStringLiteral("format")) == QLatin1String("vp8");
        capture.setLabel(QStringLiteral("%1 · %2").arg(forFriend ? QStringLiteral("Friend") : QStringLiteral("Cast"), p.value(QStringLiteral("label"))));
        auto grab = [&] { return view ? capture.captureView(view, flags) : capture.captureOutput(output, flags); };

        // The first picture decides the stream's size
        ZirahCapture::Shot first = grab();
        if (!first.ok()) {
            std::fprintf(stderr, "zirah-cast-mirror: no picture: %s\n", qPrintable(first.error));
            status = 5;
            return;
        }
        QImage img = first.image;
        if (forFriend) {
#ifdef ZIRAH_FRIEND_VP8
            // Sharp text matters more than a TV's size: every dot, unless it's a 4K screen
            QImage last = img;
            status = friendmirror::stream([&] {
                while (!g_stop) {
                    const ZirahCapture::Shot shot = grab();
                    if (shot.ok()) return last = shot.image.width() > 2600 ? halve(shot.image) : shot.image;
                    if (shot.error == QLatin1String("gone")) return QImage();
                    if (shot.error != QLatin1String("locked") && shot.error != QLatin1String("busy")) return pausePicture(last, last.size());
                    if (shot.error == QLatin1String("locked")) return pausePicture(QImage(), last.size());
                    std::this_thread::sleep_for(std::chrono::milliseconds(60));
                }
                return QImage();
            }, fps, g_stop, g_paused);
#else
            std::fprintf(stderr, "zirah-cast-mirror: built without pictures for a friend (libvpx)\n");
            status = 6;
#endif
            return;
        }
        // A big screen goes at half size (a 4K screen as 1080p); fewer bytes
        // through the pipe, and the TV gets 1080p either way
        const bool half = img.width() > 2600;
        if (half) img = halve(img);
        const QSize native((img.width() / 2) * 2, (img.height() / 2) * 2);
        // What the TV gets: fitted into 1080p (a window filled up to it);
        // Miracast: exactly the size agreed with the display, black around
        const bool ts = p.value(QStringLiteral("format")) == QLatin1String("ts");
        const QStringList wh = p.value(QStringLiteral("size")).split(QLatin1Char('x'));
        const QSize agreed = wh.size() == 2 ? QSize(wh[0].toInt(), wh[1].toInt()) : QSize();
        const QSize tv = native.scaled(agreed.isValid() ? agreed : QSize(1920, 1080), Qt::KeepAspectRatio);
        const QSize out = agreed.isValid() ? agreed : QSize((tv.width() / 2) * 2, (tv.height() / 2) * 2);
        const QSize fit((tv.width() / 2) * 2, (tv.height() / 2) * 2);

        // ffmpeg: raw pictures in, fragmented MP4 out on our standard output
        int pipeFds[2];
        if (pipe2(pipeFds, O_CLOEXEC) != 0) {
            status = 6;
            return;
        }
        QList<QByteArray> args{"ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "error",
                               "-f", "rawvideo", "-pix_fmt", "bgra", "-video_size",
                               QByteArray::number(native.width()) + 'x' + QByteArray::number(native.height()),
                               "-use_wallclock_as_timestamps", "1", "-thread_queue_size", "64", "-i", "pipe:0"};
        const bool sound = p.isSet(QStringLiteral("sound"));
        if (sound) args << "-f" << "pulse" << "-thread_queue_size" << "1024" << "-i" << "@DEFAULT_MONITOR@";
        args << "-map" << "0:v";
        if (sound) args << "-map" << "1:a";
        QByteArray vf = "scale=" + QByteArray::number(fit.width()) + ':' + QByteArray::number(fit.height()) + ":flags=bicubic";
        if (fit != out)
            vf += ",pad=" + QByteArray::number(out.width()) + ':' + QByteArray::number(out.height()) + ":(ow-iw)/2:(oh-ih)/2";
        args << "-vf" << vf + ",format=yuv420p";
        if (ts) {
            // Miracast: Constrained Baseline at the agreed level, a steady rate,
            // SPS/PPS before every keyframe (a display may join late)
            args << "-fps_mode" << "cfr" << "-r" << QByteArray::number(fps)
                 << "-c:v" << "libx264" << "-preset" << "ultrafast" << "-tune" << "zerolatency" << "-profile:v" << "baseline"
                 << "-level:v" << p.value(QStringLiteral("level")).toLatin1() << "-x264-params" << "repeat-headers=1"
                 << "-g" << QByteArray::number(fps / 2) << "-keyint_min" << QByteArray::number(fps / 2) << "-sc_threshold" << "0"
                 << "-b:v" << (out.height() > 720 ? "8M" : "5M") << "-maxrate" << (out.height() > 720 ? "10M" : "6M") << "-bufsize" << "2M";
            if (sound && p.value(QStringLiteral("audio")) == QLatin1String("lpcm"))
                args << "-c:a" << "pcm_bluray" << "-ar" << "48000" << "-ac" << "2";
            else if (sound)
                args << "-c:a" << "aac" << "-b:a" << "128k" << "-ar" << "48000" << "-ac" << "2";
            args << "-f" << "mpegts" << "-muxdelay" << "0" << "-muxpreload" << "0" << "-flush_packets" << "1" << "pipe:1";
        } else {
            args << "-fps_mode" << "passthrough"
                 << "-c:v" << "libx264" << "-preset" << "ultrafast" << "-tune" << "zerolatency" << "-profile:v" << "main"
                 << "-g" << QByteArray::number(fps / 2) << "-keyint_min" << QByteArray::number(fps / 2) << "-sc_threshold" << "0"
                 << "-b:v" << "8M" << "-maxrate" << "10M" << "-bufsize" << "5M";
            if (sound) args << "-c:a" << "aac" << "-b:a" << "160k" << "-ac" << "2";
            args << "-f" << "mp4" << "-movflags" << "frag_keyframe+empty_moov+default_base_moof" << "-flush_packets" << "1" << "pipe:1";
        }
        std::vector<char *> argvFf;
        for (QByteArray &a : args) argvFf.push_back(a.data());
        argvFf.push_back(nullptr);
        posix_spawn_file_actions_t fa;
        posix_spawn_file_actions_init(&fa);
        posix_spawn_file_actions_adddup2(&fa, pipeFds[0], 0);
        pid_t ff = 0;
        const int rc = posix_spawnp(&ff, "ffmpeg", &fa, nullptr, argvFf.data(), environ);
        posix_spawn_file_actions_destroy(&fa);
        ::close(pipeFds[0]);
        const int toFf = pipeFds[1];
        if (rc != 0) {
            std::fprintf(stderr, "zirah-cast-mirror: ffmpeg couldn't start: %s\n", strerror(rc));
            ::close(toFf);
            status = 6;
            return;
        }
        // Our own copy of the output: ffmpeg writes there now, not us
        ::close(1);

        using clock = std::chrono::steady_clock;
        const auto frame = std::chrono::microseconds(1000000 / fps);
        auto next = clock::now();
        QImage last = fitInto(img, native).convertToFormat(QImage::Format_ARGB32_Premultiplied);
        bool showingPause = false;
        while (!g_stop) {
            QImage send;
            if (g_paused) {
                // Paused: the same picture, now and then, so the TV doesn't wait
                send = last;
                std::this_thread::sleep_for(std::chrono::milliseconds(250));
            } else {
                const ZirahCapture::Shot shot = grab();
                if (shot.ok()) {
                    QImage pic = half ? halve(shot.image) : shot.image;
                    // An odd pixel over the even size is cut off rather than rescaled
                    if (pic.size() != native && pic.width() - native.width() <= 1 && pic.height() - native.height() <= 1
                        && pic.width() >= native.width() && pic.height() >= native.height())
                        pic = pic.copy(QRect(QPoint(0, 0), native));
                    last = fitInto(pic, native);
                    send = last;
                    showingPause = false;
                } else if (shot.error == QLatin1String("gone")) {
                    std::fprintf(stderr, "zirah-cast-mirror: the %s went away\n", view ? "window" : "screen");
                    break;
                } else {
                    // Locked (the lock screen never goes out), minimised, busy: a pause picture
                    if (!showingPause) last = pausePicture(shot.error == QLatin1String("locked") ? QImage() : last, native);
                    showingPause = true;
                    send = last;
                    std::this_thread::sleep_for(std::chrono::milliseconds(200));
                }
                next += frame;
                const auto now = clock::now();
                if (next > now) std::this_thread::sleep_until(next);
                else next = now;   // behind: don't try to catch up
            }
            const QImage bgra = send.format() == QImage::Format_ARGB32_Premultiplied ? send : send.convertToFormat(QImage::Format_ARGB32_Premultiplied);
            bool ok = true;
            for (int y = 0; y < bgra.height() && ok; ++y) ok = writeAll(toFf, bgra.constScanLine(y), size_t(bgra.width()) * 4);
            if (!ok) break;   // ffmpeg ended (the TV side went away)
        }
        ::close(toFf);
        int st = 0;
        waitpid(ff, &st, 0);
    });
    worker.join();
    return status;
}
