// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-captions-listen: live captions' ears, run by the shell while
// captions are on (src/shell/captions.cpp; docs/design.md, "Live captions").
//
//   zirah-captions-listen --source output|mic --model base.en [--language en]
//   zirah-captions-listen --for voice --model small-q5_1 --language en
//
// It records the computer's sound (what the speakers play: a capture of the
// default output's monitor) or, only when the person picked it, the
// microphone, through PipeWire as "Live captions" (so Privacy and the top
// bar's lights name it), converted by PipeWire to what the engine wants
// (16-bit, one channel, 16 kHz). The sound goes straight into a walled engine
// (/run/zirah-captions.sock, zirah-captions-engine@.service) and nowhere
// else: nothing is written to disk and nothing leaves the computer.
//
// Only this program may connect to the engine's socket: it is installed
// setgid zirah-captions-listen (mkosi.postinst.chroot; the socket is 0660 to
// that group), connects before anything else runs (before Qt, before
// PipeWire, with the loader's secure mode keeping LD_PRELOAD and friends
// out), then gives the group up for good.
//
// Standard output, for the shell, one JSON object per line: the engine's own
// lines ({"ready"…}, {"text"…, "final"…}, {"error"…}), and {"app":"Firefox"}
// for the app that plays sound now (output only; "" when none).
//
// --for voice is voice typing (src/shell/voicetyping.cpp; docs/design.md,
// "Voice typing"): always the microphone, as "Voice typing", into the same
// engine behind its own socket (/run/zirah-voice.sock,
// zirah-voice-engine@.service), which listens its own way (dictate.cpp). The
// sound said while the model loads waits for it; {"level":0.4} comes ten
// times a second for the card's bars; a line "stop" (or the end of standard
// input) turns the microphone off at once, and the engine still types what
// was said up to then before it says {"done":true}.
#include <QByteArray>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QMap>
#include <QSocketNotifier>
#include <QTimer>

#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>
#include <spa/utils/dict.h>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace {

const char *kEngine = "/run/zirah-captions.sock";
const char *kVoiceEngine = "/run/zirah-voice.sock";

// Filled on PipeWire's thread, emptied on the main one
struct Shared {
    std::mutex lock;
    QByteArray sound;
    QMap<uint32_t, QByteArray> players;   // output streams: node id → app name
    bool streamError = false;
    QByteArray why;
    double sumSquares = 0;   // for the level (voice typing's bars)
    qint64 counted = 0;
};

struct Pw {
    pw_thread_loop *loop = nullptr;
    pw_context *context = nullptr;
    pw_core *core = nullptr;
    pw_registry *registry = nullptr;
    spa_hook registryHook{};
    pw_stream *stream = nullptr;
    spa_hook streamHook{};
    Shared *shared = nullptr;
};

void onProcess(void *data)
{
    Pw *pw = static_cast<Pw *>(data);
    pw_buffer *b = pw_stream_dequeue_buffer(pw->stream);
    if (!b) return;
    spa_buffer *buf = b->buffer;
    if (buf->n_datas > 0 && buf->datas[0].data && buf->datas[0].chunk) {
        const spa_data &d = buf->datas[0];
        const uint32_t off = std::min(d.chunk->offset, d.maxsize);
        const uint32_t size = std::min(d.chunk->size, d.maxsize - off);
        std::lock_guard<std::mutex> lock(pw->shared->lock);
        // At most 30 s waiting to be sent (the engine has gone quiet)
        if (pw->shared->sound.size() < 16000 * 2 * 30)
            pw->shared->sound.append(static_cast<const char *>(d.data) + off, int(size));
        const int16_t *s = reinterpret_cast<const int16_t *>(static_cast<const char *>(d.data) + off);
        for (uint32_t i = 0; i < size / 2; ++i) pw->shared->sumSquares += double(s[i]) * s[i];
        pw->shared->counted += size / 2;
    }
    pw_stream_queue_buffer(pw->stream, b);
}

void onState(void *data, pw_stream_state, pw_stream_state state, const char *error)
{
    Pw *pw = static_cast<Pw *>(data);
    if (state == PW_STREAM_STATE_ERROR) {
        std::lock_guard<std::mutex> lock(pw->shared->lock);
        pw->shared->streamError = true;
        pw->shared->why = error ? QByteArray(error) : QByteArray("PipeWire refused the recording");
    }
}

const pw_stream_events kStreamEvents = [] {
    pw_stream_events e{};
    e.version = PW_VERSION_STREAM_EVENTS;
    e.process = onProcess;
    e.state_changed = onState;
    return e;
}();

void onGlobal(void *data, uint32_t id, uint32_t, const char *type, uint32_t, const spa_dict *props)
{
    if (!props || strcmp(type, PW_TYPE_INTERFACE_Node) != 0) return;
    const char *cls = spa_dict_lookup(props, PW_KEY_MEDIA_CLASS);
    if (!cls || strcmp(cls, "Stream/Output/Audio") != 0) return;
    const char *name = spa_dict_lookup(props, PW_KEY_APP_NAME);
    if (!name) name = spa_dict_lookup(props, PW_KEY_NODE_DESCRIPTION);
    if (!name) name = spa_dict_lookup(props, PW_KEY_NODE_NAME);
    Pw *pw = static_cast<Pw *>(data);
    std::lock_guard<std::mutex> lock(pw->shared->lock);
    pw->shared->players.insert(id, name ? QByteArray(name) : QByteArray());
}

void onGlobalRemove(void *data, uint32_t id)
{
    Pw *pw = static_cast<Pw *>(data);
    std::lock_guard<std::mutex> lock(pw->shared->lock);
    pw->shared->players.remove(id);
}

const pw_registry_events kRegistryEvents = [] {
    pw_registry_events e{};
    e.version = PW_VERSION_REGISTRY_EVENTS;
    e.global = onGlobal;
    e.global_remove = onGlobalRemove;
    return e;
}();

void line(const QByteArray &json)
{
    fwrite(json.constData(), 1, size_t(json.size()), stdout);
    fputc('\n', stdout);
    fflush(stdout);
}

void quitWith(const QString &why, int code)
{
    line(QJsonDocument(QJsonObject{{"error", why}}).toJson(QJsonDocument::Compact));
    QCoreApplication::exit(code);
}

}   // namespace

// Connects to the engine's socket while the group is held; -errno if not
int connectEngine(const char *path)
{
    const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -errno;
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, path, sizeof addr.sun_path - 1);
    if (::connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof addr) != 0) {
        const int e = errno;
        close(fd);
        return -e;
    }
    return fd;
}

int main(int argc, char **argv)
{
    const pid_t desktop = getppid();
    // Which engine: voice typing's has a socket of its own
    bool voice = false;
    for (int i = 1; i < argc; ++i)
        if (strcmp(argv[i], "--for=voice") == 0 || (strcmp(argv[i], "--for") == 0 && i + 1 < argc && strcmp(argv[i + 1], "voice") == 0)) voice = true;
    // The engine first, with the group; then the group goes, for good
    const int engineFd = connectEngine(voice ? kVoiceEngine : kEngine);
    const gid_t gid = getgid();
    if (setresgid(gid, gid, gid) != 0) {
        fprintf(stdout, "{\"error\":\"Couldn't give up the captions group.\"}\n");
        return 2;
    }
    // The desktop stops by itself: nothing may go on listening then. Asked for here, and after
    // the group went: the kernel forgets it both for a setgid program and when the group changes
    prctl(PR_SET_PDEATHSIG, SIGTERM);
    if (getppid() != desktop) return 0;
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-captions-listen"));
    QCommandLineParser args;
    args.addOption({QStringLiteral("source"), QStringLiteral("output (the computer's sound) or mic"), QStringLiteral("source"), QStringLiteral("output")});
    args.addOption({QStringLiteral("model"), QStringLiteral("speech model id"), QStringLiteral("model"), QStringLiteral("base.en")});
    args.addOption({QStringLiteral("language"), QStringLiteral("language code, or auto"), QStringLiteral("language"), QStringLiteral("auto")});
    args.addOption({QStringLiteral("for"), QStringLiteral("voice: voice typing"), QStringLiteral("what")});
    args.addHelpOption();
    args.process(app);
    const bool mic = voice || args.value(QStringLiteral("source")) == QLatin1String("mic");
    const char *const name = voice ? "Voice typing" : "Live captions";

    Shared shared;
    Pw pw;
    pw.shared = &shared;

    // The engine first: no recording unless there is somewhere for it to go
    QLocalSocket engine;
    if (engineFd < 0 || !engine.setSocketDescriptor(engineFd)) {
        line(QJsonDocument(QJsonObject{{"error", QStringLiteral("The speech engine isn’t there (%1).").arg(QString::fromLocal8Bit(strerror(engineFd < 0 ? -engineFd : EBADF)))}}).toJson(QJsonDocument::Compact));
        return 2;
    }
    QJsonObject firstLine{{"model", args.value(QStringLiteral("model"))}, {"language", args.value(QStringLiteral("language"))}};
    if (voice) firstLine.insert(QStringLiteral("mode"), QStringLiteral("dictate"));
    engine.write(QJsonDocument(firstLine).toJson(QJsonDocument::Compact) + '\n');
    QByteArray pending;
    bool ready = false;
    bool stopping = false;   // voice typing: the microphone is off, the last words are being read
    QObject::connect(&engine, &QLocalSocket::readyRead, &app, [&] {
        pending += engine.readAll();
        int nl;
        while ((nl = pending.indexOf('\n')) >= 0) {
            const QByteArray l = pending.left(nl).trimmed();
            pending.remove(0, nl + 1);
            // The engine's wall check speaks first ("walled: …"); only its JSON goes on
            if (!l.startsWith('{')) continue;
            if (l.contains("\"ready\"")) ready = true;
            line(l);
        }
    });
    QObject::connect(&engine, &QLocalSocket::disconnected, &app, [&] {
        if (stopping) { QCoreApplication::exit(0); return; }
        quitWith(ready ? QStringLiteral("The speech engine stopped.") : QStringLiteral("The speech engine didn’t start."), 3);
    });

    pw_init(&argc, &argv);
    pw.loop = pw_thread_loop_new("zirah-captions", nullptr);
    pw.context = pw_context_new(pw_thread_loop_get_loop(pw.loop), nullptr, 0);
    pw.core = pw.context ? pw_context_connect(pw.context, nullptr, 0) : nullptr;
    if (!pw.core) {
        line(QJsonDocument(QJsonObject{{"error", QStringLiteral("PipeWire isn’t running.")}}).toJson(QJsonDocument::Compact));
        return 4;
    }
    pw_properties *props = pw_properties_new(PW_KEY_MEDIA_TYPE, "Audio", PW_KEY_MEDIA_CATEGORY, "Capture",
                                             PW_KEY_MEDIA_ROLE, "Accessibility", PW_KEY_APP_NAME, name,
                                             PW_KEY_APP_ICON_NAME, "org.zirah.ControlPanel", PW_KEY_NODE_NAME,
                                             voice ? "zirah-voice-typing" : "zirah-captions", PW_KEY_NODE_DESCRIPTION, name, nullptr);
    if (!mic) pw_properties_set(props, PW_KEY_STREAM_CAPTURE_SINK, "true");
    pw.stream = pw_stream_new(pw.core, name, props);
    pw_stream_add_listener(pw.stream, &pw.streamHook, &kStreamEvents, &pw);
    if (!mic) {
        pw.registry = pw_core_get_registry(pw.core, PW_VERSION_REGISTRY, 0);
        pw_registry_add_listener(pw.registry, &pw.registryHook, &kRegistryEvents, &pw);
    }
    uint8_t podBuf[1024];
    spa_pod_builder b = SPA_POD_BUILDER_INIT(podBuf, sizeof podBuf);
    spa_audio_info_raw info{};
    info.format = SPA_AUDIO_FORMAT_S16_LE;
    info.rate = 16000;
    info.channels = 1;
    info.position[0] = SPA_AUDIO_CHANNEL_MONO;
    const spa_pod *params[1] = {spa_format_audio_raw_build(&b, SPA_PARAM_EnumFormat, &info)};
    pw_stream_connect(pw.stream, PW_DIRECTION_INPUT, PW_ID_ANY,
                      pw_stream_flags(PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS | PW_STREAM_FLAG_RT_PROCESS), params, 1);
    pw_thread_loop_start(pw.loop);

    // Voice typing: "stop" (or the end of standard input) turns the
    // microphone off now; the pump sends what was said and ends the sound
    QSocketNotifier *stdinNote = nullptr;
    if (voice) {
        stdinNote = new QSocketNotifier(STDIN_FILENO, QSocketNotifier::Read, &app);
        QObject::connect(stdinNote, &QSocketNotifier::activated, &app, [&] {
            char buf[256];
            const ssize_t n = read(STDIN_FILENO, buf, sizeof buf);
            if (n < 0 && errno == EINTR) return;
            if (n > 0 && !QByteArray(buf, int(n)).contains("stop")) return;
            stdinNote->setEnabled(false);
            if (stopping) return;
            stopping = true;
            pw_thread_loop_lock(pw.loop);
            pw_stream_disconnect(pw.stream);
            pw_thread_loop_unlock(pw.loop);
        });
    }

    // Ten times a second: the sound to the engine, and which app plays
    QByteArray lastApp = "\x01";
    QTimer pump;
    QObject::connect(&pump, &QTimer::timeout, &app, [&] {
        QByteArray sound, appName, why;
        bool failed;
        double level = -1;
        {
            std::lock_guard<std::mutex> lock(shared.lock);
            // Voice typing keeps what is said while the model loads
            if (ready || !voice) sound.swap(shared.sound);
            failed = shared.streamError;
            why = shared.why;
            for (auto it = shared.players.constBegin(); it != shared.players.constEnd(); ++it)
                if (!it.value().isEmpty() && it.value() != "Live captions") appName = it.value();   // the newest
            if (shared.counted > 0) {
                level = std::sqrt(shared.sumSquares / double(shared.counted)) / 32768.0;
                shared.sumSquares = 0;
                shared.counted = 0;
            }
        }
        if (failed && !stopping) { quitWith(QString::fromUtf8(why), 5); return; }
        // Not before the model is ready: the engine reads its first line first
        if (!sound.isEmpty() && ready) engine.write(sound);
        // The bars: -60 dB is none, -10 dB is full
        if (voice && level >= 0 && !stopping) {
            const double db = level > 0 ? 20 * std::log10(level) : -100;
            line("{\"level\":" + QByteArray::number(std::clamp((db + 60) / 50, 0.0, 1.0), 'f', 2) + "}");
        }
        // Stopped, and all that was said is on its way: the sound ends there
        if (stopping && ready) {
            engine.flush();
            while (engine.bytesToWrite() > 0 && engine.waitForBytesWritten(2000)) {}
            shutdown(int(engine.socketDescriptor()), SHUT_WR);
            pump.stop();
            return;
        }
        if (!mic && appName != lastApp) {
            lastApp = appName;
            line(QJsonDocument(QJsonObject{{"app", QString::fromUtf8(appName)}}).toJson(QJsonDocument::Compact));
        }
    });
    pump.start(100);

    const int code = app.exec();
    pw_thread_loop_stop(pw.loop);
    if (pw.stream) pw_stream_destroy(pw.stream);
    if (pw.registry) pw_proxy_destroy(reinterpret_cast<pw_proxy *>(pw.registry));
    pw_core_disconnect(pw.core);
    pw_context_destroy(pw.context);
    pw_thread_loop_destroy(pw.loop);
    pw_deinit();
    return code;
}
