// zirah-remote-sound: Zirah Remote's sound on the Zirah (src/remote/CONTRACT.md
// "Sound and the microphone"). The shell starts one for each person working at
// this Zirah from another computer (see and use), with the sound socket to that
// person's screen program on fd 3 and a line to the shell on fd 4.
//
//   - "Sound on <computer>": an output of its own (a PipeWire sink), the one
//     every program plays to while the person is in (WirePlumber's Zirah hook,
//     wireplumber/scripts/zirah/remote-sound.lua, makes it the default and
//     nothing is kept: when this ends, the default the person picked is back).
//     So this Zirah's own speakers stay quiet, and what comes in goes to the
//     screen's program as plain samples, which makes Opus of it for the app.
//   - "Microphone on <computer>": only between the shell's `mic {"on": true}`
//     and `mic {"on": false}` (the person asked, each time; the shell shows it
//     on the top bar): an input of its own, the default one while it's there,
//     with what the screen's program decoded from the app's microphone.
//
// It never reads anything from the other computer but plain samples the
// screen's program made (the Opus decoder is there, behind that program's
// walls), and it holds only PipeWire: Landlock before its first thread, then,
// once PipeWire is connected, seccomp (no new sockets or connections, no
// programs, no files written: walls.h), and its AppArmor profile
// (zirah.remote-sound).
//
// fd 3, a SOCK_SEQPACKET socket, one piece of sound a packet: a kind byte, then
// signed 16-bit samples (little-endian) at 48 kHz:
//   1  to the screen's program: what the Zirah plays, two channels (left, right)
//   2  from the screen's program: the app's microphone, one channel
//
// fd 4 (control.h's way: a kind, a space and JSON):
//   from the shell   mic {"on": true, "name": "Microphone on …"} | mic {"on": false}
//                    stop {}
//   to the shell     ready {}             the sink is there (or bye)
//                    mic {"on": bool, "why"?: "error"}
//                    bye {"why": "pipewire|error|shell"}
//
//   zirah-remote-sound --id ID            (ZIRAH_REMOTE_NAME="Sound on …": the
//                                         computer's name never in its arguments,
//                                         which every account here may read)
//   zirah-remote-sound --check-sandbox    its walls, tried (with PipeWire, if it's there)
//
// Only the protected shell starts it (src/capture/trust.hpp: fd 4 is a
// socket pair the shell made, so its peer is the shell): it's setgid
// zirah-remote-sound, the group WirePlumber's hook trusts, and run by any
// other program it gives that group up before it connects to anything, and
// ends (--check-sandbox goes on, without the group).
#include "control.h"
#include "trust.hpp"
#include "walls.h"

#include <QByteArray>
#include <QJsonObject>
#include <QString>

#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>
#include <spa/pod/builder.h>
#include <spa/utils/result.h>
#include <spa/utils/ringbuffer.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <string>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace
{
constexpr uint32_t kRate = 48000;
constexpr uint8_t kSpeakers = 1, kMicrophone = 2;
// The microphone's samples held here: what the app's line didn't smooth (its
// 60 ms is the screen's program's job); kept short, or a call would lag
constexpr uint32_t kMicRing = 1 << 15;              // samples (0.68 s): a power of two
constexpr uint32_t kMicStart = kRate * 60 / 1000;   // played from once 60 ms are here
constexpr uint32_t kMicMost = kRate * 200 / 1000;   // more than this: the oldest go

struct Args
{
    std::string id;
    bool check = false;
};

Args parse(int argc, char **argv)
{
    Args a;
    for (int i = 1; i < argc; ++i) {
        const std::string o = argv[i];
        auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : std::string(); };
        if (o == "--id") a.id = next();
        else if (o == "--check-sandbox") a.check = true;
    }
    return a;
}

// A name PipeWire keeps for the node: the connection's id, letters, digits and - only
std::string nodeId(const std::string &id)
{
    std::string out;
    for (char c : id)
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '-') out += c;
    return out.substr(0, 40);
}

// What people see in Sound settings: printable, short
std::string shown(const std::string &s)
{
    QString q = QString::fromUtf8(s.c_str()).simplified();
    QString out;
    for (const QChar c : q)
        if (c.isPrint()) out += c;
    return out.left(80).toStdString();
}

struct Helper
{
    pw_main_loop *loop = nullptr;
    pw_context *context = nullptr;
    pw_core *core = nullptr;
    spa_hook coreListener{};
    pw_stream *speakers = nullptr;
    spa_hook speakersListener{};
    pw_stream *mic = nullptr;
    spa_hook micListener{};
    spa_source *pcmSource = nullptr, *shellSource = nullptr;
    spa_source *micGone = nullptr;   // the microphone's stream failed: gone, from the loop (not inside its own callback)
    int pcm = 3;
    zrd::Control *shell = nullptr;
    std::string id, name, why;
    bool ready = false, failed = false;

    // The microphone: written by the main loop (from fd 3), read by PipeWire's
    // real-time thread
    spa_ringbuffer ring = SPA_RINGBUFFER_INIT();
    int16_t ringData[kMicRing] = {};
    std::atomic<bool> playing{false};   // (the real-time thread's: started from kMicStart)
};

void quit(Helper &h, const char *why)
{
    if (h.why.empty()) h.why = why;
    pw_main_loop_quit(h.loop);
}

// ---- what the Zirah plays: to the screen's program ----------------------------------

void speakersProcess(void *data)
{
    auto &h = *static_cast<Helper *>(data);
    pw_buffer *b = pw_stream_dequeue_buffer(h.speakers);
    if (!b) return;
    spa_buffer *buf = b->buffer;
    if (buf->n_datas > 0 && buf->datas[0].data && buf->datas[0].chunk) {
        const spa_data &d = buf->datas[0];
        const uint32_t offset = std::min(d.chunk->offset, d.maxsize);
        uint32_t size = std::min(d.chunk->size, d.maxsize - offset);
        size -= size % 4;   // whole frames (two 16-bit channels)
        const auto *bytes = static_cast<const uint8_t *>(d.data) + offset;
        // In pieces of at most 4096 frames; never waits: the screen's program
        // takes them as they come, and a piece it has no room for is dropped
        static const uint8_t kind = kSpeakers;
        for (uint32_t at = 0; at < size;) {
            const uint32_t n = std::min<uint32_t>(size - at, 4096 * 4);
            iovec io[2] = {{const_cast<uint8_t *>(&kind), 1}, {const_cast<uint8_t *>(bytes + at), n}};
            msghdr m{};
            m.msg_iov = io;
            m.msg_iovlen = 2;
            if (sendmsg(h.pcm, &m, MSG_DONTWAIT | MSG_NOSIGNAL) < 0 && errno != EAGAIN && errno != ENOBUFS) break;
            at += n;
        }
    }
    pw_stream_queue_buffer(h.speakers, b);
}

void speakersState(void *data, pw_stream_state, pw_stream_state state, const char *error)
{
    auto &h = *static_cast<Helper *>(data);
    if (state == PW_STREAM_STATE_ERROR) {
        fprintf(stderr, "zirah-remote-sound: the sink: %s\n", error ? error : "error");
        h.failed = true;
        quit(h, "pipewire");
    } else if ((state == PW_STREAM_STATE_PAUSED || state == PW_STREAM_STATE_STREAMING) && !h.ready) {
        h.ready = true;
        pw_main_loop_quit(h.loop);   // (the first run of the loop waits for this)
    }
}

const pw_stream_events kSpeakersEvents = [] {
    pw_stream_events e{};
    e.version = PW_VERSION_STREAM_EVENTS;
    e.state_changed = speakersState;
    e.process = speakersProcess;
    return e;
}();

// ---- the app's microphone: from the screen's program -------------------------------

void micProcess(void *data)
{
    auto &h = *static_cast<Helper *>(data);
    pw_buffer *b = pw_stream_dequeue_buffer(h.mic);
    if (!b) return;
    spa_buffer *buf = b->buffer;
    if (buf->n_datas == 0 || !buf->datas[0].data) {
        pw_stream_queue_buffer(h.mic, b);
        return;
    }
    spa_data &d = buf->datas[0];
    uint32_t want = d.maxsize / 2;
    if (b->requested) want = std::min<uint32_t>(want, uint32_t(b->requested));
    auto *out = static_cast<int16_t *>(d.data);
    uint32_t index = 0;
    int32_t have = spa_ringbuffer_get_read_index(&h.ring, &index);
    if (have < 0 || uint32_t(have) > kMicRing) have = 0;   // (can't be; nothing then)
    // Too much held (the app's clock runs faster, or the line caught up): the oldest go
    if (uint32_t(have) > kMicMost) {
        index += uint32_t(have) - kMicStart;
        have = int32_t(kMicStart);
        spa_ringbuffer_read_update(&h.ring, index);
    }
    if (!h.playing.load(std::memory_order_relaxed) && uint32_t(have) >= kMicStart) h.playing.store(true, std::memory_order_relaxed);
    uint32_t n = 0;
    if (h.playing.load(std::memory_order_relaxed)) {
        n = std::min<uint32_t>(want, uint32_t(have));
        spa_ringbuffer_read_data(&h.ring, h.ringData, sizeof h.ringData, (index % kMicRing) * 2, out, n * 2);
        spa_ringbuffer_read_update(&h.ring, index + n);
        if (n < want) h.playing.store(false, std::memory_order_relaxed);   // ran dry: wait for 60 ms again
    }
    std::fill(out + n, out + want, int16_t(0));
    d.chunk->offset = 0;
    d.chunk->stride = 2;
    d.chunk->size = want * 2;
    pw_stream_queue_buffer(h.mic, b);
}

void micState(void *data, pw_stream_state, pw_stream_state state, const char *error)
{
    auto &h = *static_cast<Helper *>(data);
    if (state == PW_STREAM_STATE_ERROR) {
        fprintf(stderr, "zirah-remote-sound: the microphone: %s\n", error ? error : "error");
        h.shell->send("mic", QJsonObject{{QStringLiteral("on"), false}, {QStringLiteral("why"), QStringLiteral("error")}});
        timespec now{0, 1};
        if (h.micGone) pw_loop_update_timer(pw_main_loop_get_loop(h.loop), h.micGone, &now, nullptr, false);
    }
}

const pw_stream_events kMicEvents = [] {
    pw_stream_events e{};
    e.version = PW_VERSION_STREAM_EVENTS;
    e.state_changed = micState;
    e.process = micProcess;
    return e;
}();

const spa_pod *format(spa_pod_builder &b, uint32_t channels)
{
    spa_audio_info_raw info{};
    info.format = SPA_AUDIO_FORMAT_S16_LE;
    info.rate = kRate;
    info.channels = channels;
    if (channels == 2) {
        info.position[0] = SPA_AUDIO_CHANNEL_FL;
        info.position[1] = SPA_AUDIO_CHANNEL_FR;
    } else {
        info.position[0] = SPA_AUDIO_CHANNEL_MONO;
    }
    return spa_format_audio_raw_build(&b, SPA_PARAM_EnumFormat, &info);
}

pw_stream *makeStream(Helper &h, bool microphone, const std::string &description, spa_hook &listener)
{
    const std::string node = std::string(microphone ? "zirah-remote.microphone." : "zirah-remote.speakers.") + nodeId(h.id);
    pw_properties *props = pw_properties_new(PW_KEY_MEDIA_TYPE, "Audio", PW_KEY_MEDIA_CLASS, microphone ? "Audio/Source" : "Audio/Sink",
                                             PW_KEY_NODE_NAME, node.c_str(), PW_KEY_NODE_DESCRIPTION, description.c_str(),
                                             PW_KEY_NODE_LATENCY, "960/48000", PW_KEY_APP_NAME, "Zirah Remote",
                                             // (not a program's own stream: what WirePlumber restores for programs isn't kept for these)
                                             "state.restore-props", "false", "device.intended-roles", microphone ? "Communication" : "",
                                             "zirah.remote", nodeId(h.id).c_str(), nullptr);
    pw_stream *s = pw_stream_new(h.core, microphone ? "Zirah Remote microphone" : "Zirah Remote sound", props);
    if (!s) return nullptr;
    pw_stream_add_listener(s, &listener, microphone ? &kMicEvents : &kSpeakersEvents, &h);
    uint8_t buffer[1024];
    spa_pod_builder b = SPA_POD_BUILDER_INIT(buffer, sizeof buffer);
    const spa_pod *params[1] = {format(b, microphone ? 1 : 2)};
    const int rc = pw_stream_connect(s, microphone ? PW_DIRECTION_OUTPUT : PW_DIRECTION_INPUT, PW_ID_ANY,
                                     pw_stream_flags(PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS | PW_STREAM_FLAG_RT_PROCESS), params, 1);
    if (rc < 0) {
        fprintf(stderr, "zirah-remote-sound: %s: %s\n", microphone ? "the microphone" : "the sink", spa_strerror(rc));
        pw_stream_destroy(s);
        return nullptr;
    }
    return s;
}

void micOff(Helper &h)
{
    if (!h.mic) return;
    spa_hook_remove(&h.micListener);
    pw_stream_destroy(h.mic);
    h.mic = nullptr;
}

void micOn(Helper &h, const std::string &description)
{
    if (h.mic) return;
    // Nothing old: what came before this time was dropped (fromScreen)
    uint32_t w = 0;
    spa_ringbuffer_get_write_index(&h.ring, &w);
    spa_ringbuffer_read_update(&h.ring, w);
    h.playing.store(false);
    h.mic = makeStream(h, true, description, h.micListener);
}

// fd 3: the app's microphone (only while it's on; dropped otherwise), and the
// screen's program going away
void fromScreen(void *data, int, uint32_t mask)
{
    auto &h = *static_cast<Helper *>(data);
    if (mask & (SPA_IO_ERR | SPA_IO_HUP)) {
        quit(h, "screen");
        return;
    }
    for (;;) {
        uint8_t packet[1 + 4096 * 2];
        const ssize_t n = recv(h.pcm, packet, sizeof packet, MSG_DONTWAIT);
        if (n == 0) {
            quit(h, "screen");
            return;
        }
        if (n < 0) return;
        if (packet[0] != kMicrophone || n < 3 || !h.mic) continue;
        const uint32_t samples = uint32_t(n - 1) / 2;
        uint32_t index = 0;
        const int32_t filled = spa_ringbuffer_get_write_index(&h.ring, &index);
        if (filled < 0 || uint32_t(filled) + samples > kMicRing) continue;   // no room: these go (the reader drops the oldest itself)
        spa_ringbuffer_write_data(&h.ring, h.ringData, sizeof h.ringData, (index % kMicRing) * 2, packet + 1, samples * 2);
        spa_ringbuffer_write_update(&h.ring, index + samples);
    }
}

// fd 4: the shell
void fromShell(void *data, int, uint32_t mask)
{
    auto &h = *static_cast<Helper *>(data);
    QByteArray kind;
    QJsonObject body;
    while (h.shell->receive(kind, body)) {
        if (kind == "mic") {
            if (body.value(QLatin1String("on")).toBool()) {
                micOn(h, shown(body.value(QLatin1String("name")).toString().toStdString()));
                h.shell->send("mic", h.mic ? QJsonObject{{QStringLiteral("on"), true}}
                                           : QJsonObject{{QStringLiteral("on"), false}, {QStringLiteral("why"), QStringLiteral("error")}});
            } else {
                micOff(h);
                h.shell->send("mic", QJsonObject{{QStringLiteral("on"), false}});
            }
        } else if (kind == "stop") {
            quit(h, "shell");
            return;
        }
    }
    if (h.shell->closed() || (mask & (SPA_IO_ERR | SPA_IO_HUP))) quit(h, "shell");
}

void coreError(void *data, uint32_t id, int, int res, const char *message)
{
    auto &h = *static_cast<Helper *>(data);
    fprintf(stderr, "zirah-remote-sound: PipeWire: %s (%s)\n", message ? message : "", spa_strerror(res));
    if (id == PW_ID_CORE && res == -EPIPE) {
        h.failed = true;
        quit(h, "pipewire");
    }
}

const pw_core_events kCoreEvents = [] {
    pw_core_events e{};
    e.version = PW_VERSION_CORE_EVENTS;
    e.error = coreError;
    return e;
}();

// PipeWire, connected, with the sink there: false if it can't be
bool connect(Helper &h)
{
    // A client only: no real-time help over D-Bus, no devices of its own
    pw_properties *props = pw_properties_new(PW_KEY_CONFIG_NAME, "client.conf", "module.rt", "false", "module.client-device", "false",
                                             "module.session-manager", "false", "support.dbus", "false", PW_KEY_APP_NAME, "Zirah Remote",
                                             nullptr);
    h.loop = pw_main_loop_new(nullptr);
    if (!h.loop) return false;
    h.context = pw_context_new(pw_main_loop_get_loop(h.loop), props, 0);
    if (!h.context) {
        fprintf(stderr, "zirah-remote-sound: PipeWire: %s\n", strerror(errno));
        return false;
    }
    h.core = pw_context_connect(h.context, nullptr, 0);
    if (!h.core) {
        fprintf(stderr, "zirah-remote-sound: PipeWire isn't running here (%s)\n", strerror(errno));
        return false;
    }
    // Connected: PipeWire has its group from the socket (SO_PEERCRED, at
    // connect), which is how WirePlumber's hook knows it (remote-sound.lua).
    // It needs it for nothing else: given up now, for good
    const gid_t mine = getgid();
    if (getegid() != mine && setresgid(mine, mine, mine) != 0) {
        fprintf(stderr, "zirah-remote-sound: couldn't give its group up (%s)\n", strerror(errno));
        return false;
    }
    pw_core_add_listener(h.core, &h.coreListener, &kCoreEvents, &h);
    h.speakers = makeStream(h, false, h.name, h.speakersListener);
    if (!h.speakers) return false;
    // Until the sink is there (paused or playing), or 5 seconds
    spa_source *timer = pw_loop_add_timer(pw_main_loop_get_loop(h.loop), [](void *data, uint64_t) {
        auto &hh = *static_cast<Helper *>(data);
        if (!hh.ready) {
            hh.failed = true;
            pw_main_loop_quit(hh.loop);
        }
    }, &h);
    timespec five{5, 0};
    pw_loop_update_timer(pw_main_loop_get_loop(h.loop), timer, &five, nullptr, false);
    pw_main_loop_run(h.loop);
    pw_loop_destroy_source(pw_main_loop_get_loop(h.loop), timer);
    return h.ready && !h.failed;
}

bool isSocket(int fd, int type)
{
    int t = 0;
    socklen_t len = sizeof t;
    return getsockopt(fd, SOL_SOCKET, SO_TYPE, &t, &len) == 0 && t == type;
}
}

// Started by the protected shell: its line (fd 4) is a socket pair the shell
// made (SO_PEERCRED and the pidfd are the shell's), the same account's
bool fromTheShell()
{
    ucred cred{};
    socklen_t len = sizeof cred;
    return isSocket(4, SOCK_SEQPACKET) && getsockopt(4, SOL_SOCKET, SO_PEERCRED, &cred, &len) == 0 && cred.uid == getuid()
           && zirah_trust::peer_is_protected(4, zirah_trust::protected_program::shell);
}

// zirah-remote-sound's group, given up for good (all three ids)
bool giveUpGroup()
{
    const gid_t mine = getgid();
    return getegid() == mine || setresgid(mine, mine, mine) == 0;
}

// It runs setgid zirah-remote-sound: of what it was started with, only where
// PipeWire is and its own settings (not where it loads plugins from)
void keepOnly()
{
    static const char *const kKept[] = {"XDG_RUNTIME_DIR", "PIPEWIRE_RUNTIME_DIR", "PIPEWIRE_REMOTE", "HOME", "XDG_CONFIG_HOME", "PIPEWIRE_DEBUG", "LANG"};
    std::vector<std::pair<std::string, std::string>> kept;
    for (const char *k : kKept)
        if (const char *v = getenv(k)) kept.emplace_back(k, v);
    clearenv();
    for (const auto &[k, v] : kept) setenv(k.c_str(), v.c_str(), 1);
}

int main(int argc, char **argv)
{
    // (the sink's name, from the shell: never an argument)
    const char *named = getenv("ZIRAH_REMOTE_NAME");
    const std::string name = named ? std::string(named).substr(0, 512) : std::string();
    keepOnly();
    zrd::walls::name("zirah-remote-sound");
    zrd::walls::early();
    zrd::walls::hide();
    const Args args = parse(argc, argv);
    // Only for the protected shell: anyone else gets no group, before anything
    // is connected
    if (!fromTheShell()) {
        if (!giveUpGroup()) return 1;
        if (!args.check) {
            fprintf(stderr, "zirah-remote-sound: only the desktop (the protected shell) starts this\n");
            return 2;
        }
        printf("  --       not started by the desktop: tried without zirah-remote-sound's group\n");
    }
    // Before its first thread (PipeWire's start theirs)
    if (!zrd::walls::landlock(zrd::walls::For::Sound)) {
        fprintf(stderr, "zirah-remote-sound: couldn't put up its walls\n");
        return 1;
    }
    pw_init(&argc, &argv);
    // (only what goes wrong: its walls refuse a thread's name, which PipeWire warns about)
    if (!getenv("PIPEWIRE_DEBUG")) pw_log_set_level(SPA_LOG_LEVEL_ERROR);
    Helper h;
    h.id = args.id.empty() ? "check" : args.id;
    h.name = shown(name.empty() ? "Zirah Remote" : name);

    if (args.check) {
        const bool pipewire = connect(h);
        if (!zrd::walls::seal()) return 1;
        zrd::walls::Works works;
        if (pipewire) {
            works.push_back({QStringLiteral("a sink of its own (PipeWire)"), [&] { return h.speakers != nullptr && h.ready; }});
            works.push_back({QStringLiteral("a microphone of its own, made after the walls"), [&] {
                                 zrd::Control quiet(-1);
                                 h.shell = &quiet;
                                 micOn(h, "Zirah Remote check");
                                 // Until PipeWire has it (or a second)
                                 bool there = false;
                                 for (int i = 0; i < 100 && h.mic && !there; ++i) {
                                     pw_loop_iterate(pw_main_loop_get_loop(h.loop), 10);
                                     const pw_stream_state s = pw_stream_get_state(h.mic, nullptr);
                                     there = s == PW_STREAM_STATE_PAUSED || s == PW_STREAM_STATE_STREAMING;
                                 }
                                 micOff(h);
                                 h.shell = nullptr;
                                 return there;
                             }});
        } else {
            printf("  --       PipeWire isn't running for this account here: its sink wasn't tried\n");
        }
        return zrd::walls::check(works);
    }

    if (!isSocket(3, SOCK_SEQPACKET) || !isSocket(4, SOCK_SEQPACKET) || args.id.empty()) {
        fprintf(stderr, "zirah-remote-sound: the shell starts this, with the sound socket (fd 3), its own line (fd 4) and --id\n");
        return 2;
    }
    fcntl(3, F_SETFL, fcntl(3, F_GETFL) | O_NONBLOCK);
    fcntl(4, F_SETFL, fcntl(4, F_GETFL) | O_NONBLOCK);
    zrd::Control shell(4);
    h.shell = &shell;
    if (!connect(h)) {
        shell.send("bye", QJsonObject{{QStringLiteral("why"), QStringLiteral("pipewire")}});
        return 3;
    }
    h.micGone = pw_loop_add_timer(pw_main_loop_get_loop(h.loop), [](void *data, uint64_t) { micOff(*static_cast<Helper *>(data)); }, &h);
    if (!zrd::walls::seal()) {
        shell.send("bye", QJsonObject{{QStringLiteral("why"), QStringLiteral("error")}});
        return 6;
    }
    pw_loop *loop = pw_main_loop_get_loop(h.loop);
    h.pcmSource = pw_loop_add_io(loop, 3, SPA_IO_IN | SPA_IO_ERR | SPA_IO_HUP, false, fromScreen, &h);
    h.shellSource = pw_loop_add_io(loop, 4, SPA_IO_IN | SPA_IO_ERR | SPA_IO_HUP, false, fromShell, &h);
    shell.send("ready");
    pw_main_loop_run(h.loop);
    micOff(h);
    shell.send("bye", QJsonObject{{QStringLiteral("why"), QString::fromStdString(h.why.empty() ? "error" : h.why)}});
    if (h.speakers) pw_stream_destroy(h.speakers);
    pw_core_disconnect(h.core);
    pw_context_destroy(h.context);
    pw_main_loop_destroy(h.loop);
    pw_deinit();
    return 0;
}
