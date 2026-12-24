// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-read-play: read aloud's player (docs/design.md, "Read aloud"), run
// by the shell (src/shell/readaloud.cpp) while it reads. It hands sentences
// to the walled speech engine (zirah-read-engine, /run/zirah-read.sock) and
// plays what comes back through PipeWire as "Read aloud", saying when each
// sentence and word starts so the card and the page can follow.
//
// Only this program may reach the engine: it runs setgid zirah-read-play
// (mkosi.postinst.chroot), connects first thing and gives the group up for
// good before reading anything (as live captions' listener, src/captions).
//
//   zirah-read-play --voice VOICE   (a natural voice's id, or espeak:NAME)
//   in:  {"say":"…","speed":1.25,"n":3}   a sentence, numbered by the shell
//        {"pause":true} / {"pause":false}
//        {"flush":true}                   everything queued or playing goes
//   out: {"ready":true}, {"start":3,"seconds":2.4}, {"mark":3,"k":0,"at":-1},
//        {"done":3}, {"error":"…"}
// Nothing is written anywhere: text and sound only pass through.
#include <QCoreApplication>
#include <QCommandLineParser>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QSocketNotifier>
#include <QTimer>

#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <vector>

namespace {

const char *kEngine = "/run/zirah-read.sock";

// Filled on the main thread, played on PipeWire's
struct Shared {
    std::mutex lock;
    std::deque<int16_t> sound;
    quint64 played = 0;       // samples played since the start (or the last flush's place)
    bool streamError = false;
    QByteArray why;
};

struct Pw {
    pw_thread_loop *loop = nullptr;
    pw_context *context = nullptr;
    pw_core *core = nullptr;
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
    if (buf->n_datas > 0 && buf->datas[0].data) {
        spa_data &d = buf->datas[0];
        uint32_t frames = d.maxsize / sizeof(int16_t);
        if (b->requested > 0) frames = std::min<uint32_t>(frames, uint32_t(b->requested));
        int16_t *out = static_cast<int16_t *>(d.data);
        uint32_t i = 0;
        {
            std::lock_guard<std::mutex> lock(pw->shared->lock);
            for (; i < frames && !pw->shared->sound.empty(); ++i) {
                out[i] = pw->shared->sound.front();
                pw->shared->sound.pop_front();
            }
            pw->shared->played += i;
        }
        // Between sentences (the next is still being made): quiet
        for (; i < frames; ++i) out[i] = 0;
        d.chunk->offset = 0;
        d.chunk->stride = sizeof(int16_t);
        d.chunk->size = frames * sizeof(int16_t);
    }
    pw_stream_queue_buffer(pw->stream, b);
}

void onState(void *data, pw_stream_state, pw_stream_state state, const char *error)
{
    Pw *pw = static_cast<Pw *>(data);
    if (state == PW_STREAM_STATE_ERROR) {
        std::lock_guard<std::mutex> lock(pw->shared->lock);
        pw->shared->streamError = true;
        pw->shared->why = error ? QByteArray(error) : QByteArray("PipeWire refused to play");
    }
}

const pw_stream_events kStreamEvents = [] {
    pw_stream_events e{};
    e.version = PW_VERSION_STREAM_EVENTS;
    e.process = onProcess;
    e.state_changed = onState;
    return e;
}();

void line(const QJsonObject &o)
{
    const QByteArray json = QJsonDocument(o).toJson(QJsonDocument::Compact);
    fwrite(json.constData(), 1, size_t(json.size()), stdout);
    fputc('\n', stdout);
    fflush(stdout);
}

int connectEngine()
{
    const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -errno;
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, kEngine, sizeof addr.sun_path - 1);
    if (::connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof addr) != 0) {
        const int e = errno;
        close(fd);
        return -e;
    }
    return fd;
}

// A sentence on its way or playing
struct Sentence {
    int n = 0;
    quint64 start = 0;           // where it starts among the samples played
    quint64 length = 0;
    QList<QPair<int, quint64>> marks;   // (place in the sentence or -1, sample)
    int nextMark = 0;
    bool started = false;
};

}   // namespace

int main(int argc, char **argv)
{
    const pid_t desktop = getppid();
    // The engine first, with the group; then the group goes, for good
    const int engineFd = connectEngine();
    const gid_t gid = getgid();
    if (setresgid(gid, gid, gid) != 0) {
        fprintf(stdout, "{\"error\":\"Couldn't give up the read aloud group.\"}\n");
        return 2;
    }
    // When the desktop goes, so does the reading (asked for after the group went:
    // the kernel forgets it for a setgid program and when the group changes)
    prctl(PR_SET_PDEATHSIG, SIGTERM);
    if (getppid() != desktop) return 0;
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-read-play"));
    QCommandLineParser args;
    args.addOption({QStringLiteral("voice"), QStringLiteral("a voice of voices.json, or espeak:NAME"), QStringLiteral("voice")});
    args.addHelpOption();
    args.process(app);

    QLocalSocket engine;
    if (engineFd < 0 || !engine.setSocketDescriptor(engineFd)) {
        line({{"error", QStringLiteral("The speech engine isn’t there (%1).").arg(QString::fromLocal8Bit(strerror(engineFd < 0 ? -engineFd : EBADF)))}});
        return 2;
    }
    engine.write(QJsonDocument(QJsonObject{{"voice", args.value(QStringLiteral("voice"))}}).toJson(QJsonDocument::Compact) + '\n');

    Shared shared;
    Pw pw;
    pw.shared = &shared;
    int rate = 0;
    bool ready = false;
    bool paused = false;
    quint64 queued = 0;             // samples handed to PipeWire since the start
    std::deque<std::pair<int, bool>> asked;   // sentences sent to the engine (n, dropped)
    std::deque<Sentence> playing;
    QByteArray pending;
    qint64 soundLeft = -1;          // bytes of sound still to come for the sentence in front
    Sentence coming;
    std::vector<int16_t> comingSound;
    bool comingDropped = false;

    const auto startStream = [&] {
        pw_init(&argc, &argv);
        pw.loop = pw_thread_loop_new("zirah-read", nullptr);
        pw.context = pw_context_new(pw_thread_loop_get_loop(pw.loop), nullptr, 0);
        pw.core = pw.context ? pw_context_connect(pw.context, nullptr, 0) : nullptr;
        if (!pw.core) { line({{"error", QStringLiteral("PipeWire isn’t running.")}}); QCoreApplication::exit(4); return; }
        pw_properties *props = pw_properties_new(PW_KEY_MEDIA_TYPE, "Audio", PW_KEY_MEDIA_CATEGORY, "Playback",
                                                 PW_KEY_MEDIA_ROLE, "Accessibility", PW_KEY_APP_NAME, "Read aloud",
                                                 PW_KEY_APP_ICON_NAME, "org.zirah.ControlPanel", PW_KEY_NODE_NAME, "zirah-read-aloud",
                                                 PW_KEY_NODE_DESCRIPTION, "Read aloud", nullptr);
        pw.stream = pw_stream_new(pw.core, "Read aloud", props);
        pw_stream_add_listener(pw.stream, &pw.streamHook, &kStreamEvents, &pw);
        uint8_t podBuf[1024];
        spa_pod_builder b = SPA_POD_BUILDER_INIT(podBuf, sizeof podBuf);
        spa_audio_info_raw info{};
        info.format = SPA_AUDIO_FORMAT_S16_LE;
        info.rate = uint32_t(rate);
        info.channels = 1;
        info.position[0] = SPA_AUDIO_CHANNEL_MONO;
        const spa_pod *params[1] = {spa_format_audio_raw_build(&b, SPA_PARAM_EnumFormat, &info)};
        pw_stream_connect(pw.stream, PW_DIRECTION_OUTPUT, PW_ID_ANY,
                          pw_stream_flags(PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS | PW_STREAM_FLAG_RT_PROCESS), params, 1);
        pw_thread_loop_start(pw.loop);
    };

    // What the engine sends: a line, then that sentence's sound
    QObject::connect(&engine, &QLocalSocket::readyRead, &app, [&] {
        pending += engine.readAll();
        for (;;) {
            if (soundLeft < 0) {
                const int nl = pending.indexOf('\n');
                if (nl < 0) return;
                const QByteArray l = pending.left(nl).trimmed();
                pending.remove(0, nl + 1);
                // The wall check speaks first ("walled: …"); only the engine's JSON counts
                if (!l.startsWith('{')) continue;
                const QJsonObject o = QJsonDocument::fromJson(l).object();
                if (o.contains(QLatin1String("error"))) { line({{"error", o.value(QLatin1String("error")).toString()}}); QCoreApplication::exit(3); return; }
                if (!ready) {
                    if (!o.value(QLatin1String("ready")).toBool()) continue;
                    rate = std::clamp(o.value(QLatin1String("rate")).toInt(22050), 8000, 48000);
                    ready = true;
                    startStream();
                    line({{"ready", true}});
                    continue;
                }
                const qint64 samples = qint64(o.value(QLatin1String("samples")).toDouble());
                if (asked.empty() || samples < 0 || samples > qint64(rate) * 600) { line({{"error", QStringLiteral("The speech engine said something odd.")}}); QCoreApplication::exit(3); return; }
                coming = Sentence{};
                coming.n = asked.front().first;
                comingDropped = asked.front().second;
                asked.pop_front();
                coming.length = quint64(samples);
                for (const QJsonValue &m : o.value(QLatin1String("marks")).toArray()) {
                    const QJsonArray a = m.toArray();
                    if (a.size() == 2) coming.marks.append({a.at(0).toInt(-1), quint64(std::max(0.0, a.at(1).toDouble()))});
                }
                comingSound.clear();
                comingSound.reserve(size_t(samples));
                soundLeft = samples * 2;
            }
            const qint64 take = std::min<qint64>(soundLeft & ~qint64(1), pending.size() & ~qsizetype(1));
            if (take > 0) {
                const int16_t *s = reinterpret_cast<const int16_t *>(pending.constData());
                comingSound.insert(comingSound.end(), s, s + take / 2);
                pending.remove(0, take);
                soundLeft -= take;
            }
            if (soundLeft > 0) return;
            soundLeft = -1;
            if (comingDropped) continue;
            // In the queue: it starts where the sound before it ends
            {
                std::lock_guard<std::mutex> lock(shared.lock);
                const quint64 now = shared.played + shared.sound.size();
                queued = std::max(queued, now);
                coming.start = queued;
                shared.sound.insert(shared.sound.end(), comingSound.begin(), comingSound.end());
            }
            queued += coming.length;
            playing.push_back(coming);
        }
    });
    QObject::connect(&engine, &QLocalSocket::disconnected, &app, [&] {
        line({{"error", ready ? QStringLiteral("The speech engine stopped.") : QStringLiteral("The speech engine didn’t start.")}});
        QCoreApplication::exit(3);
    });

    // The shell's lines
    QByteArray input;
    QSocketNotifier in(STDIN_FILENO, QSocketNotifier::Read);
    QObject::connect(&in, &QSocketNotifier::activated, &app, [&] {
        char buf[16384];
        const ssize_t n = read(STDIN_FILENO, buf, sizeof buf);
        if (n < 0 && errno == EINTR) return;
        if (n <= 0) { QCoreApplication::exit(0); return; }
        input.append(buf, int(n));
        if (input.size() > (1 << 20)) input.clear();
        int nl;
        while ((nl = input.indexOf('\n')) >= 0) {
            const QJsonObject o = QJsonDocument::fromJson(input.left(nl)).object();
            input.remove(0, nl + 1);
            if (o.contains(QLatin1String("say"))) {
                const int num = o.value(QLatin1String("n")).toInt();
                QJsonObject out{{"say", o.value(QLatin1String("say")).toString().left(2000)},
                                {"speed", std::clamp(o.value(QLatin1String("speed")).toDouble(1.0), 0.5, 3.0)}};
                engine.write(QJsonDocument(out).toJson(QJsonDocument::Compact) + '\n');
                asked.push_back({num, false});
            } else if (o.contains(QLatin1String("pause"))) {
                paused = o.value(QLatin1String("pause")).toBool();
                if (pw.loop) {
                    pw_thread_loop_lock(pw.loop);
                    pw_stream_set_active(pw.stream, !paused);
                    pw_thread_loop_unlock(pw.loop);
                }
            } else if (o.value(QLatin1String("flush")).toBool()) {
                // What's playing stops now; what the engine is still making is dropped when it comes
                for (auto &a : asked) a.second = true;
                if (soundLeft >= 0) comingDropped = true;
                std::lock_guard<std::mutex> lock(shared.lock);
                shared.sound.clear();
                queued = shared.played;
                playing.clear();
            }
        }
    });

    // Fifty times a second: which sentence and word are being heard
    QTimer follow;
    QObject::connect(&follow, &QTimer::timeout, &app, [&] {
        quint64 played;
        bool failed;
        QByteArray why;
        {
            std::lock_guard<std::mutex> lock(shared.lock);
            played = shared.played;
            failed = shared.streamError;
            why = shared.why;
        }
        if (failed) { line({{"error", QString::fromUtf8(why)}}); QCoreApplication::exit(5); return; }
        while (!playing.empty()) {
            Sentence &s = playing.front();
            if (played < s.start) break;
            if (!s.started) {
                s.started = true;
                line({{"start", s.n}, {"seconds", double(s.length) / rate}});
            }
            while (s.nextMark < s.marks.size() && played >= s.start + s.marks.at(s.nextMark).second) {
                line({{"mark", s.n}, {"k", s.nextMark}, {"at", s.marks.at(s.nextMark).first}});
                ++s.nextMark;
            }
            if (played < s.start + s.length) break;
            line({{"done", s.n}});
            playing.pop_front();
        }
    });
    follow.start(20);

    const int code = app.exec();
    if (pw.loop) {
        pw_thread_loop_stop(pw.loop);
        if (pw.stream) pw_stream_destroy(pw.stream);
        pw_core_disconnect(pw.core);
        pw_context_destroy(pw.context);
        pw_thread_loop_destroy(pw.loop);
        pw_deinit();
    }
    return code;
}
