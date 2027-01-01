// zirah-remote-desktop: one person's look at this screen through Zirah Remote
// (src/remote/CONTRACT.md). The shell starts it once someone is let in, with
// the screen's socket to zirah-remote-line on fd 3 and a line to the shell on
// fd 4 (control.h), and in see and use the sound helper's socket on fd 5
// (sound.h) and the clipboard's to the shell on fd 6 (media.h, clip). See stream.h for what it does, walls.h for what it can't.
//
//   zirah-remote-desktop --can use|see [--layout us --variant "" --xkb-options ""] [--fps N]
//                        [--screens HEADLESS-1,…]   the screens to show (the covered screen's
//                                                   twins, src/capture/cover.hpp, in their real
//                                                   screens' order), the first at the start; without
//                                                   it this computer's own, left to right
//   zirah-remote-desktop --check-sandbox      its walls, tried
//   zirah-remote-desktop --encoders           which H.264 makers this computer has
#include "control.h"
#include "encoder.h"
#include "keys.h"
#include "media.h"
#include "tilepng.h"
#include "screen.h"
#include "sound.h"
#include "stream.h"
#include "walls.h"

#include <QCoreApplication>
#include <QJsonObject>

extern "C" {
#include <libavutil/log.h>
}

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <string>
#include <sys/mman.h>
#include <sys/socket.h>
#include <unistd.h>
#include <vector>

namespace
{
struct Args
{
    std::string can, layout = "us", variant, xkbOptions;
    std::vector<std::string> screens;
    int fps = 0;
    bool check = false, encoders = false;
};

Args parse(int argc, char **argv)
{
    Args a;
    for (int i = 1; i < argc; ++i) {
        const std::string o = argv[i];
        auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : std::string(); };
        if (o == "--can") a.can = next();
        else if (o == "--layout") a.layout = next();
        else if (o == "--variant") a.variant = next();
        else if (o == "--xkb-options") a.xkbOptions = next();
        else if (o == "--fps") a.fps = atoi(next().c_str());
        else if (o == "--screens") {
            const std::string list = next();
            for (size_t at = 0; at <= list.size();) {
                const size_t comma = std::min(list.find(',', at), list.size());
                if (comma > at) a.screens.push_back(list.substr(at, comma - at));
                at = comma + 1;
            }
        }
        else if (o == "--check-sandbox") a.check = true;
        else if (o == "--encoders") a.encoders = true;
    }
    return a;
}

bool encodesBlack(zrd::H264 &h264)
{
    if (!h264.isOpen()) return false;
    std::vector<uint8_t> black(size_t(h264.sourceWidth()) * size_t(h264.sourceHeight()) * 4, 0), bits;
    return h264.encode(black.data(), h264.sourceWidth() * 4, zrd::kBGRX, true, bits) && !bits.empty();
}

bool isStream(int fd, int type)
{
    int t = 0;
    socklen_t len = sizeof t;
    return getsockopt(fd, SOL_SOCKET, SO_TYPE, &t, &len) == 0 && t == type;
}
}

int main(int argc, char **argv)
{
    zrd::walls::early();
    av_log_set_level(AV_LOG_ERROR);   // (x264's own summary of each run isn't for the journal)
    const Args args = parse(argc, argv);

    // Before the walls: the screen's connection
    zrd::Screen screen;
    screen.want(args.screens);
    const bool haveScreen = screen.connect();
    zrd::walls::hide();
    if (!zrd::walls::landlock()) {
        fprintf(stderr, "zirah-remote-desktop: couldn't put up its walls\n");
        return 1;
    }

    // Inside Landlock from here: the keyboard's layout, the H.264 maker (the graphics chip's driver)
    QCoreApplication app(argc, argv);
    const int width = haveScreen && screen.width() > 0 ? screen.width() : 1920, height = haveScreen && screen.height() > 0 ? screen.height() : 1080;
    zrd::Keys keys;
    keys.load(args.layout, args.variant, args.xkbOptions);
    zrd::H264 h264;
    h264.openChip();
    zrd::Options options;
    options.mayUse = args.can == "use";
    options.fps = args.fps > 0 ? std::min(args.fps, 60) : (h264.hasChip() ? 60 : 30);
    h264.open(width, height, options.fps, 2500);
    // (x264 after all, the chip's not opening: 30 at most, as the encoder has it)
    if (h264.isOpen() && args.fps <= 0) options.fps = std::min(options.fps, h264.fps());
    const bool h264Works = encodesBlack(h264);   // (and every library it needs read now)

    if (args.encoders) {
        printf("NVIDIA's card: %s\n", h264.nvidiaName().c_str());
        printf("graphics chip: %s\n", !h264.chipName().empty() ? h264.chipName().c_str() : "none for H.264 (VA-API)");
        printf("H.264: %s (%s) at %d × %d, at most %d frames a second\n", h264Works ? h264.name() : "none", h264.codec().c_str(), width, height,
               options.fps);
        printf("screen: %s\n", haveScreen ? (screen.canCapture() ? "offered" : "not offered to this program here") : "no Wayland screen");
        return h264Works ? 0 : 1;
    }

    if (args.check) {
        const bool seeing = haveScreen && screen.canCapture();
        if (!zrd::walls::seal()) return 1;
        zrd::walls::Works works;
        works.push_back({QStringLiteral("H.264 (%1)").arg(QString::fromLatin1(h264.isOpen() ? h264.name() : "none")), [&] { return encodesBlack(h264); }});
        // (the same maker once the walls are sealed: NVIDIA's encoder was opened before)
        const std::string first = h264.name();
        works.push_back({QStringLiteral("H.264 again at another size (a new screen), %1 again").arg(QString::fromStdString(first)), [&, first] {
                             return h264.open(1280, 720, options.fps, 2500) && first == h264.name() && encodesBlack(h264);
                         }});
        works.push_back({QStringLiteral("H.264 for a second screen at once, %1 too").arg(QString::fromStdString(first)), [&, first] {
                             zrd::H264 second;
                             if (h264.hasChip()) second.shareChip(h264);
                             return second.open(1280, 720, options.fps, 1500) && first == second.name() && encodesBlack(second) && encodesBlack(h264);
                         }});
        works.push_back({QStringLiteral("H.264 at another speed"), [&] {
                             h264.setRate(400, 10000);
                             return encodesBlack(h264);
                         }});
        works.push_back({QStringLiteral("an exact tile (PNG)"), [] {
                             std::vector<uint8_t> px(64 * 64 * 4, 0x80), out;
                             zrd::Frame f;
                             f.data = px.data();
                             f.width = f.height = 64;
                             f.stride = 64 * 4;
                             f.format = zrd::kBGRX;
                             return zrd::png(f, zrd::Rect{0, 0, 64, 64}, out) && out.size() > 8 && memcmp(out.data(), "\x89PNG", 4) == 0;
                         }});
        works.push_back({QStringLiteral("Opus, both ways (the sound, the app's microphone)"), [] {
                             zrd::Sound s(99);   // (an fd number that's never read here)
                             std::vector<int16_t> heard;
                             s.heard = &heard;
                             s.setSending(true);
                             std::vector<int16_t> tone(zrd::Sound::kFrame * 2 * 3);
                             for (size_t i = 0; i < tone.size(); ++i) tone[i] = int16_t((i / 2 % 48) * 400 - 9600);
                             std::vector<std::vector<uint8_t>> packets;
                             s.take(tone.data(), tone.size() / 2, packets);
                             return s.open() && packets.size() == 3 && !packets[0].empty();
                         }});
        works.push_back({QStringLiteral("a keyboard layout (XKB, de)"), [] {
                             zrd::Keys k;
                             return k.load("de", "", "") && !k.keymapText().empty();
                         }});
        works.push_back({QStringLiteral("memory for the screen's pictures (memfd)"), [] {
                             const int fd = memfd_create("check", MFD_CLOEXEC);
                             const bool ok = fd >= 0 && ftruncate(fd, 8 << 20) == 0;
                             if (fd >= 0) close(fd);
                             return ok;
                         }});
        if (seeing)
            works.push_back({QStringLiteral("a picture of the screen (wlr-screencopy)"), [&] {
                                 bool got = false, failed = false;
                                 const std::vector<zrd::ScreenInfo> all = screen.screens();
                                 if (all.empty()) return false;
                                 screen.capture(0, all.front().name, [&](const zrd::Frame &) { got = true; }, [&] { failed = true; });
                                 for (int i = 0; i < 200 && !got && !failed; ++i) {
                                     screen.prepare();
                                     pollfd p{screen.fd(), POLLIN, 0};
                                     const bool readable = poll(&p, 1, 10) > 0;
                                     if (!screen.dispatch(readable)) break;
                                 }
                                 return got;
                             }});
        else
            printf("  --       the screen isn't offered to this program here (only when the shell starts it)\n");
        return zrd::walls::check(works);
    }

    // The screen's socket to the line (3) and the line to the shell (4), from the shell
    if (!isStream(3, SOCK_STREAM) || !isStream(4, SOCK_SEQPACKET) || (args.can != "use" && args.can != "see")) {
        fprintf(stderr, "zirah-remote-desktop: the shell starts this, with the line's socket (fd 3), its own line (fd 4) and --can\n");
        return 2;
    }
    fcntl(3, F_SETFL, fcntl(3, F_GETFL) | O_NONBLOCK);
    zrd::Control control(4);
    if (!haveScreen || !screen.canCapture() || !h264Works) {
        fprintf(stderr, "zirah-remote-desktop: %s\n", !h264Works ? "no H.264 maker works here" : "the compositor didn't offer the screen to this program");
        control.send("bye", QJsonObject{{QStringLiteral("why"), !h264Works ? QStringLiteral("no-encoder") : QStringLiteral("no-screen")}});
        return 3;
    }
    // The sound helper's socket (see and use only; without it, no sound)
    zrd::Sound sound(options.mayUse && isStream(5, SOCK_SEQPACKET) ? 5 : -1);
    // The clipboard's socket to the shell (see and use only; without it, no clipboard)
    const int clipFd = options.mayUse && isStream(6, SOCK_STREAM) ? 6 : -1;
    if (clipFd >= 0) fcntl(clipFd, F_SETFL, fcntl(clipFd, F_GETFL) | O_NONBLOCK);
    if (!zrd::walls::seal()) {
        control.send("bye", QJsonObject{{QStringLiteral("why"), QStringLiteral("error")}});
        return 6;
    }
    zrd::media::Link link(3);
    zrd::media::Link clip(clipFd);
    zrd::Stream stream(screen, h264, keys, control, link, sound, clip, options);
    return stream.run();
}
