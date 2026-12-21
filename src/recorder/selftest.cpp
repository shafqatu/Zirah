// zirah-recorder --selftest DIR: the recorder's checks, without a
// microphone. Sound is made here (speech-like with pauses, music-like,
// silence) and fed to the encoders; the files are read back with FFmpeg's
// libraries and ffprobe. When PipeWire runs (the build VM has it, with no
// sound cards), a made-up source and output are put into its graph for a
// real capture: record, pause, resume, the source pulled out, the
// computer's sound and both together.
#include "selftest.h"

#include "basics.h"
#include "capture.h"
#include "edits.h"
#include "library.h"
#include "media.h"
#include "player.h"
#include "presets.h"
#include "recorder.h"
#include "sources.h"
#include "tags.h"
#include "trash.h"
#include "writer.h"

#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QThread>
#include <QUrl>

#include <cmath>
#include <cstdio>
#include <vector>

namespace Rec
{
namespace
{
int g_pass = 0, g_fail = 0;

void check(const QString &name, bool ok, const QString &detail = {})
{
    (ok ? g_pass : g_fail)++;
    std::printf("%s  %s%s\n", ok ? "pass" : "FAIL", qPrintable(name), detail.isEmpty() ? "" : qPrintable(QStringLiteral("  (") + detail + u')'));
    std::fflush(stdout);
}

void note(const QString &text)
{
    std::printf("      %s\n", qPrintable(text));
    std::fflush(stdout);
}

void wait(int ms)
{
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
}

// ---- sound to test with --------------------------------------------------------------------------

struct Rand
{
    quint32 s;
    explicit Rand(quint32 seed) : s(seed) {}
    double next() { s = s * 1664525u + 1013904223u; return double(s >> 8) / double(1 << 24); }
    double noise() { return next() * 2 - 1; }
};

// A two-pole resonator (RBJ band-pass), for formants
struct Resonator
{
    double b0 = 0, b2 = 0, a1 = 0, a2 = 0, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    void set(double f, double q)
    {
        const double w = 2 * M_PI * f / kRate, alpha = std::sin(w) / (2 * q), a0 = 1 + alpha;
        b0 = alpha / a0;
        b2 = -alpha / a0;
        a1 = -2 * std::cos(w) / a0;
        a2 = (1 - alpha) / a0;
    }
    double run(double x)
    {
        const double y = b0 * x + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1; x1 = x; y2 = y1; y1 = y;
        return y;
    }
};

struct Speech
{
    std::vector<float> samples;          // mono
    QList<Media::Range> talk, pauses;
};

// Speech-like: a buzzing voice through three formants that move every
// syllable, syllables at about four a second, talk in bursts of one to
// three seconds with pauses between, and a hiss under everything
Speech speech(double seconds, double hissDb = -62, quint32 seed = 7)
{
    Speech out;
    const qint64 n = qint64(seconds * kRate);
    out.samples.assign(size_t(n), 0.0f);
    Rand r(seed);
    Resonator f1, f2, f3;
    const double hiss = std::pow(10.0, hissDb / 20) * std::sqrt(3.0);   // uniform noise's RMS is 1/√3
    double t = 0.4, phase = 0;
    out.pauses << Media::Range{0, 0.4};
    while (t < seconds) {
        const double talkLen = 1.2 + r.next() * 1.8, pauseLen = 0.45 + r.next() * 1.1;
        const double talkEnd = std::min(seconds, t + talkLen);
        out.talk << Media::Range{t, talkEnd};
        double s = t;
        while (s < talkEnd) {
            const double syl = std::min(talkEnd - s, 0.16 + r.next() * 0.14);
            f1.set(450 + r.next() * 350, 6);
            f2.set(1000 + r.next() * 1200, 8);
            f3.set(2500 + r.next() * 500, 10);
            const double f0 = 105 + r.next() * 50;
            const qint64 a = qint64(s * kRate), b = std::min(n, qint64((s + syl) * kRate));
            for (qint64 i = a; i < b; ++i) {
                const double x = double(i - a) / double(std::max<qint64>(1, b - a));
                const double env = std::pow(std::sin(M_PI * x), 0.7);
                phase += (f0 * (1 + 0.03 * std::sin(i * 2 * M_PI * 5 / kRate))) / kRate;
                phase -= std::floor(phase);
                const double buzz = 2 * phase - 1;
                double v = f1.run(buzz) * 1.0 + f2.run(buzz) * 0.6 + f3.run(buzz) * 0.3;
                if (x < 0.15) v += r.noise() * 0.08 * (1 - x / 0.15);   // a consonant's hiss
                out.samples[size_t(i)] += float(v * env * 0.55);
            }
            s += syl;
        }
        out.pauses << Media::Range{talkEnd, std::min(seconds, talkEnd + pauseLen)};
        t = talkEnd + pauseLen;
    }
    for (float &v : out.samples) v += float(r.noise() * hiss);
    return out;
}

// Music-like, two channels: chords that change every two seconds, a bass, and a hi-hat
std::vector<float> music(double seconds, quint32 seed = 3)
{
    const qint64 n = qint64(seconds * kRate);
    std::vector<float> out(size_t(n) * 2, 0.0f);
    Rand r(seed);
    const double chords[4][3] = {{261.6, 329.6, 392.0}, {220.0, 261.6, 329.6}, {174.6, 220.0, 261.6}, {196.0, 246.9, 293.7}};
    for (qint64 i = 0; i < n; ++i) {
        const double t = double(i) / kRate;
        const int c = int(t / 2) % 4;
        const double inChord = std::fmod(t, 2.0), beat = std::fmod(t, 0.25);
        double l = 0, rr = 0;
        for (int k = 0; k < 3; ++k) {
            const double f = chords[c][k], env = std::exp(-inChord * 1.2);
            double v = 0;
            for (int h = 1; h <= 6; ++h) v += std::sin(2 * M_PI * f * h * t) / (h * h);
            l += v * env * (k == 0 ? 0.9 : 0.5) * 0.18;
            rr += v * env * (k == 2 ? 0.9 : 0.5) * 0.18;
        }
        const double bass = std::sin(2 * M_PI * chords[c][0] / 2 * t) * 0.2 * std::exp(-std::fmod(t, 0.5) * 3);
        const double hat = r.noise() * 0.07 * std::exp(-beat * 120);
        out[size_t(i) * 2] = float(l + bass + hat * 0.6);
        out[size_t(i) * 2 + 1] = float(rr + bass + hat);
    }
    return out;
}

std::vector<float> toChannels(const std::vector<float> &x, int from, int to)
{
    if (from == to) return x;
    const size_t frames = x.size() / size_t(from);
    std::vector<float> out(frames * size_t(to));
    for (size_t i = 0; i < frames; ++i) {
        if (to == 1) out[i] = (x[i * 2] + x[i * 2 + 1]) * 0.5f;
        else out[i * 2] = out[i * 2 + 1] = x[i];
    }
    return out;
}

// Through a FileWriter in pieces of 1024, as the capture brings them
bool encode(const QString &path, const Preset &p, int channels, const std::vector<float> &x, bool part, bool dtx = true, int bits = 16,
            QString *error = nullptr)
{
    FileWriter w;
    WriterOptions o;
    o.preset = &p;
    o.channels = channels;
    o.bits = bits;
    o.part = part;
    o.dtx = dtx;
    if (!w.open(path, o)) {
        if (error) *error = w.error();
        return false;
    }
    const qint64 frames = qint64(x.size()) / channels;
    for (qint64 i = 0; i < frames; i += 1024) {
        if (!w.write(x.data() + i * channels, std::min<qint64>(1024, frames - i))) {
            if (error) *error = w.error();
            return false;
        }
    }
    if (!w.finish()) {
        if (error) *error = w.error();
        return false;
    }
    return true;
}

// A finished recording, as Done makes it: .part, then remux with tags and chapters
QString record(const QString &folder, const QString &name, const Preset &p, int channels, const std::vector<float> &x,
               const Markers &markers = {}, bool dtx = true, QString *error = nullptr)
{
    const QString finalPath = folder + u'/' + name + u'.' + p.extension;
    QFile::remove(finalPath);
    const QString part = partPathFor(finalPath);
    QDir().mkpath(inProgressFolder());
    if (!encode(part, p, channels, x, true, dtx, 16, error)) return {};
    const double seconds = double(x.size()) / channels / kRate;
    const Edit::Result r = Edit::finalize(part, finalPath, p, markers, Tags::defaults(name, QStringLiteral("2026-12-03")), seconds);
    if (!r.ok && error) *error = r.error;
    return r.ok ? r.path : QString();
}

double seconds(const QString &path)
{
    const qint64 f = Media::decodedFrames(path);
    return f < 0 ? -1 : double(f) / kRate;
}

std::vector<float> decodeAll(const QString &path, int channels = 1)
{
    std::vector<float> out;
    Media::decode(path, [&](const float *x, int frames) {
        out.insert(out.end(), x, x + size_t(frames) * channels);
        return true;
    }, channels);
    return out;
}

double rmsDb(const std::vector<float> &x, double from, double to)
{
    const size_t a = size_t(std::max(0.0, from) * kRate), b = std::min(x.size(), size_t(to * kRate));
    double sum = 0;
    for (size_t i = a; i < b; ++i) sum += double(x[i]) * x[i];
    return b > a && sum > 0 ? 10 * std::log10(sum / double(b - a)) : -120;
}

QJsonObject ffprobe(const QString &path)
{
    QProcess p;
    p.start(QStringLiteral("ffprobe"), {"-v", "error", "-show_chapters", "-show_format", "-show_streams", "-of", "json", path});
    if (!p.waitForFinished(30000)) return {};
    return QJsonDocument::fromJson(p.readAllStandardOutput()).object();
}

// Chapters as ffprobe reads them, without the "Start" chapter MP4 needs at 0
QJsonArray chaptersOf(const QJsonObject &probe)
{
    QJsonArray ch = probe.value("chapters").toArray();
    if (!ch.isEmpty() && ch.first().toObject().value("tags").toObject().value("title").toString() == QLatin1String("Start")
        && ch.first().toObject().value("start_time").toString().toDouble() < 0.001)
        ch.removeFirst();
    return ch;
}

QString probeTag(const QJsonObject &probe, const QString &key)
{
    auto find = [&key](const QJsonObject &tags) {
        for (auto it = tags.begin(); it != tags.end(); ++it)
            if (it.key().compare(key, Qt::CaseInsensitive) == 0) return it.value().toString();
        return QString();
    };
    QString v = find(probe.value("format").toObject().value("tags").toObject());
    if (v.isEmpty()) v = find(probe.value("streams").toArray().first().toObject().value("tags").toObject());
    return v;
}

bool near(double a, double b, double tolerance)
{
    return std::abs(a - b) <= tolerance;
}

QString markersText(const Markers &m)
{
    QStringList parts;
    for (const Marker &x : m) parts << QStringLiteral("%1@%2").arg(x.name).arg(x.time, 0, 'f', 3);
    return parts.join(QStringLiteral(", "));
}

bool markersAt(const Markers &got, const QList<QPair<QString, double>> &want, double tolerance = 0.025)
{
    if (got.size() != want.size()) return false;
    for (int i = 0; i < got.size(); ++i)
        if (got[i].name != want[i].first || !near(got[i].time, want[i].second, tolerance)) return false;
    return true;
}

QString trashInfoPath(const QString &inTrash)
{
    return Trash::folder() + QStringLiteral("/info/") + QFileInfo(inTrash).fileName() + QStringLiteral(".trashinfo");
}

bool trashedAs(const QString &inTrash, const QString &original)
{
    QFile f(trashInfoPath(inTrash));
    if (!QFileInfo::exists(inTrash) || !f.open(QIODevice::ReadOnly)) return false;
    const QString text = QString::fromUtf8(f.readAll());
    return text.startsWith(QLatin1String("[Trash Info]")) && text.contains(QStringLiteral("Path=") + QString::fromLatin1(QUrl::toPercentEncoding(original, "/")))
           && text.contains(QLatin1String("DeletionDate="));
}

// ---- PipeWire nodes made up for the capture test -------------------------------------------------

class TestNodes
{
  public:
    bool start()
    {
        pw_init(nullptr, nullptr);
        m_loop = pw_thread_loop_new("selftest", nullptr);
        m_context = pw_context_new(pw_thread_loop_get_loop(m_loop), nullptr, 0);
        m_core = pw_context_connect(m_context, nullptr, 0);
        if (!m_core) return false;
        return pw_thread_loop_start(m_loop) == 0;
    }
    ~TestNodes()
    {
        if (!m_loop) return;
        removeSource();
        removeSink();
        pw_thread_loop_stop(m_loop);
        if (m_core) pw_core_disconnect(m_core);
        if (m_context) pw_context_destroy(m_context);
        pw_thread_loop_destroy(m_loop);
    }

    // A source node (like a microphone) that sings 440 Hz at −12 dBFS
    void addSource(const char *name)
    {
        pw_thread_loop_lock(m_loop);
        m_source = makeStream(name, "Audio/Source", nullptr, 440, &m_sourceTone);
        pw_thread_loop_unlock(m_loop);
    }
    void removeSource()
    {
        pw_thread_loop_lock(m_loop);
        if (m_source) {
            pw_stream_destroy(m_source);
            m_source = nullptr;
        }
        pw_thread_loop_unlock(m_loop);
    }
    // An output (null sink) and something playing 660 Hz into it
    void addSink(const char *name)
    {
        pw_thread_loop_lock(m_loop);
        pw_properties *props = pw_properties_new("factory.name", "support.null-audio-sink", PW_KEY_NODE_NAME, name,
                                                 PW_KEY_NODE_DESCRIPTION, "Selftest speakers", PW_KEY_MEDIA_CLASS, "Audio/Sink",
                                                 "audio.position", "FL,FR", "object.linger", "false", "priority.session", "2000", nullptr);
        m_sink = static_cast<pw_proxy *>(pw_core_create_object(m_core, "adapter", PW_TYPE_INTERFACE_Node, PW_VERSION_NODE, &props->dict, 0));
        pw_properties_free(props);
        pw_thread_loop_unlock(m_loop);
        QThread::msleep(300);
        pw_thread_loop_lock(m_loop);
        m_player = makeStream("selftest-player", nullptr, name, 660, &m_playerTone);
        pw_thread_loop_unlock(m_loop);
    }
    void removeSink()
    {
        pw_thread_loop_lock(m_loop);
        if (m_player) {
            pw_stream_destroy(m_player);
            m_player = nullptr;
        }
        if (m_sink) {
            pw_proxy_destroy(m_sink);
            m_sink = nullptr;
        }
        pw_thread_loop_unlock(m_loop);
    }

  private:
    struct Tone
    {
        pw_stream *stream = nullptr;
        spa_hook listener{};
        double freq = 440, phase = 0;
    };
    static void onProcess(void *data)
    {
        auto *t = static_cast<Tone *>(data);
        pw_buffer *b = pw_stream_dequeue_buffer(t->stream);
        if (!b) return;
        spa_data &d = b->buffer->datas[0];
        if (d.data) {
            uint32_t n = d.maxsize / sizeof(float);
            if (b->requested) n = std::min<uint32_t>(n, uint32_t(b->requested));
            auto *out = static_cast<float *>(d.data);
            for (uint32_t i = 0; i < n; ++i) {
                out[i] = float(0.25 * std::sin(t->phase));
                t->phase += 2 * M_PI * t->freq / kRate;
            }
            t->phase = std::fmod(t->phase, 2 * M_PI);
            d.chunk->offset = 0;
            d.chunk->stride = sizeof(float);
            d.chunk->size = n * sizeof(float);
        }
        pw_stream_queue_buffer(t->stream, b);
    }
    pw_stream *makeStream(const char *name, const char *mediaClass, const char *target, double freq, Tone *tone)
    {
        static const pw_stream_events events = {.version = PW_VERSION_STREAM_EVENTS, .process = &TestNodes::onProcess};
        pw_properties *props = pw_properties_new(PW_KEY_MEDIA_TYPE, "Audio", PW_KEY_NODE_NAME, name, PW_KEY_NODE_DESCRIPTION, name,
                                                 PW_KEY_APP_NAME, "Zirah Recorder self-test", nullptr);
        if (mediaClass) pw_properties_set(props, PW_KEY_MEDIA_CLASS, mediaClass);
        else pw_properties_set(props, PW_KEY_MEDIA_CATEGORY, "Playback");
        if (target) pw_properties_set(props, PW_KEY_TARGET_OBJECT, target);
        pw_stream *s = pw_stream_new(m_core, name, props);
        tone->stream = s;
        tone->freq = freq;
        pw_stream_add_listener(s, &tone->listener, &events, tone);
        uint8_t buffer[512];
        spa_pod_builder b{};
        spa_pod_builder_init(&b, buffer, sizeof buffer);
        spa_audio_info_raw info{};
        info.format = SPA_AUDIO_FORMAT_F32;
        info.rate = kRate;
        info.channels = 1;
        info.position[0] = SPA_AUDIO_CHANNEL_MONO;
        const spa_pod *params[1] = {spa_format_audio_raw_build(&b, SPA_PARAM_EnumFormat, &info)};
        const auto flags = pw_stream_flags(PW_STREAM_FLAG_MAP_BUFFERS | (mediaClass ? 0 : PW_STREAM_FLAG_AUTOCONNECT));
        pw_stream_connect(s, PW_DIRECTION_OUTPUT, PW_ID_ANY, flags, params, 1);
        return s;
    }

    pw_thread_loop *m_loop = nullptr;
    pw_context *m_context = nullptr;
    pw_core *m_core = nullptr;
    pw_stream *m_source = nullptr, *m_player = nullptr;
    pw_proxy *m_sink = nullptr;
    Tone m_sourceTone, m_playerTone;
};

// Our capture stream as the shell's microphone light sees it (src/shell/status.cpp)
struct LightView
{
    bool found = false, running = false, fromSource = false;
    QString app, role, cls;
};
LightView lightView(const char *nodeName = "zirah-recorder")
{
    LightView v;
    QProcess p;
    p.start(QStringLiteral("pw-dump"), {QStringLiteral("-N")});
    if (!p.waitForFinished(5000)) return v;
    const QJsonArray all = QJsonDocument::fromJson(p.readAllStandardOutput()).array();
    QHash<int, QString> classOf;
    QMultiHash<int, int> feeds;
    int id = -1;
    for (const QJsonValue &x : all) {
        const QJsonObject o = x.toObject();
        const QJsonObject info = o.value("info").toObject();
        if (o.value("type").toString() == QLatin1String("PipeWire:Interface:Link"))
            feeds.insert(info.value("input-node-id").toInt(), info.value("output-node-id").toInt());
        if (o.value("type").toString() != QLatin1String("PipeWire:Interface:Node")) continue;
        const QJsonObject props = info.value("props").toObject();
        classOf.insert(o.value("id").toInt(), props.value("media.class").toString());
        if (props.value("node.name").toString() != QLatin1String(nodeName)) continue;
        v.found = true;
        id = o.value("id").toInt();
        v.running = info.value("state").toString() == QLatin1String("running");
        v.app = props.value("application.name").toString();
        v.role = props.value("media.role").toString();
        v.cls = props.value("media.class").toString();
    }
    for (int from : feeds.values(id))
        if (classOf.value(from).startsWith(QLatin1String("Audio/Source")) || classOf.value(from).startsWith(QLatin1String("Audio/Sink"))) v.fromSource = true;
    return v;
}
}

int runSelfTest(const QString &folder)
{
    QDir().mkpath(folder);
    const QString d = QDir(folder).absolutePath();
    // Everything the recorder writes goes under DIR
    for (const char *sub : {"Recordings", "data", "home-data", "config", "cache", "work"}) QDir().mkpath(d + u'/' + QLatin1String(sub));
    qputenv("ZIRAH_RECORDER_DIR", QFile::encodeName(d + QStringLiteral("/Recordings")));
    qputenv("ZIRAH_RECORDER_DATA", QFile::encodeName(d + QStringLiteral("/data")));
    qputenv("ZIRAH_RECORDER_CACHE", QFile::encodeName(d + QStringLiteral("/cache")));
    qputenv("XDG_DATA_HOME", QFile::encodeName(d + QStringLiteral("/home-data")));
    qputenv("XDG_CONFIG_HOME", QFile::encodeName(d + QStringLiteral("/config")));
    qputenv("XDG_CACHE_HOME", QFile::encodeName(d + QStringLiteral("/cache")));
    QDir(Trash::folder()).removeRecursively();
    const QString work = d + QStringLiteral("/work");
    std::printf("Zirah Recorder self-test, files in %s\n", qPrintable(d));

    const Preset &voice = *presetById("voice");
    const Preset &smallest = *presetById("smallest");
    const Preset &musicP = *presetById("music");
    const Preset &lossless = *presetById("lossless");
    const Preset &m4aVoice = *presetById("m4a-voice");
    const Preset &m4a = *presetById("m4a");
    const Preset &wav = *presetById("wav");

    std::printf("\n-- sound to test with\n");
    QElapsedTimer clock;
    clock.start();
    const Speech talk = speech(120);
    const std::vector<float> tune = music(60);
    const std::vector<float> quiet(size_t(60 * kRate), 0.0f);
    double talkShare = 0;
    for (const Media::Range &r : talk.talk) talkShare += r.to - r.from;
    note(QStringLiteral("speech 120 s (%1% talking, hiss at -62 dBFS), music 60 s stereo, silence 60 s; made in %2 ms")
             .arg(qRound(talkShare / 120 * 100)).arg(clock.elapsed()));

    // ---- every preset, and what an hour costs --------------------------------------------------
    std::printf("\n-- presets: bytes an hour (Opus via libopus, Ogg via libavformat; FLAC, AAC, PCM via libavcodec)\n");
    struct Measure { const Preset *p; double speech = 0, music = 0, silence = 0; };
    QList<Measure> table;
    for (const Preset *p : {&voice, &smallest, &musicP, &lossless, &m4aVoice, &m4a, &wav}) {
        Measure m{p};
        struct Sig { const char *what; const std::vector<float> *x; int ch; double len; double *out; };
        const Sig sigs[] = {{"speech", &talk.samples, 1, 120, &m.speech}, {"music", &tune, 2, 60, &m.music}, {"silence", &quiet, 1, 60, &m.silence}};
        for (const Sig &s : sigs) {
            const int ch = p->channels > 0 ? p->channels : s.ch;
            QString why;
            const QString path = record(work, QStringLiteral("%1-%2").arg(p->id, QLatin1String(s.what)), *p, ch, toChannels(*s.x, s.ch, ch), {}, true, &why);
            if (path.isEmpty()) {
                check(QStringLiteral("%1 %2 written").arg(p->id, QLatin1String(s.what)), false, why);
                continue;
            }
            *s.out = QFileInfo(path).size() * (3600.0 / s.len) / 1e6;
            const double got = seconds(path);
            check(QStringLiteral("%1 %2: length kept").arg(p->id, QLatin1String(s.what)), near(got, s.len, 0.025),
                  QStringLiteral("%1 s for %2 s").arg(got, 0, 'f', 4).arg(s.len));
        }
        table << m;
    }
    std::printf("\n      %-10s %14s %14s %14s\n", "preset", "speech MB/h", "music MB/h", "silence MB/h");
    for (const Measure &m : table)
        std::printf("      %-10s %14.2f %14.2f %14.3f\n", qPrintable(m.p->id), m.speech, m.music, m.silence);
    std::fflush(stdout);
    check("Voice is small (under 12 MB an hour of speech)", table[0].speech > 0 && table[0].speech < 12, QString::number(table[0].speech, 'f', 2));
    check("Smallest is smaller than Voice", table[1].speech > 0 && table[1].speech < table[0].speech);
    check("Lossless is bigger than Music", table[3].music > table[2].music);
    check("an estimate for every preset, and hours left on this disk", Presets::instance()->hoursLeft("voice") > 0 && Presets::instance()->mbPerHour("music") > 0,
          Presets::instance()->estimateText("voice"));

    // ---- DTX ------------------------------------------------------------------------------------
    std::printf("\n-- DTX (pauses cost almost nothing)\n");
    {
        const QString on = record(work, "dtx-on", voice, 1, quiet), off = record(work, "dtx-off", voice, 1, quiet, {}, false);
        const qint64 a = QFileInfo(on).size(), b = QFileInfo(off).size();
        check("silence with DTX is far smaller than without", a > 0 && b > 0 && a * 4 < b, QStringLiteral("%1 vs %2 bytes for 60 s").arg(a).arg(b));
        const QString son = record(work, "dtx-speech-on", voice, 1, talk.samples), soff = record(work, "dtx-speech-off", voice, 1, talk.samples, {}, false);
        const qint64 c = QFileInfo(son).size(), e = QFileInfo(soff).size();
        check("speech with pauses is smaller with DTX", c > 0 && c < e, QStringLiteral("%1 vs %2 bytes for 120 s (%3% saved)").arg(c).arg(e).arg(qRound(100.0 - 100.0 * c / e)));
    }

    // ---- crashes ----------------------------------------------------------------------------------
    std::printf("\n-- the .part file after a crash, and recovering it\n");
    for (const Preset *p : {&voice, &m4aVoice, &lossless, &wav}) {
        const QString finalPath = d + QStringLiteral("/Recordings/crash-%1.%2").arg(p->id, p->extension);
        const QString part = partPathFor(finalPath);
        QDir().mkpath(inProgressFolder());
        FileWriter w;
        WriterOptions o;
        o.preset = p;
        o.channels = 1;
        w.open(part, o);
        const std::vector<float> &x = talk.samples;
        for (qint64 i = 0; i < 10 * kRate; i += 1024) w.write(x.data() + i, std::min<qint64>(1024, 10 * kRate - i));
        w.abandon();
        const double kept = seconds(part);
        check(QStringLiteral("%1: a crash leaves a playable .part").arg(p->id), kept >= 8.5, QStringLiteral("%1 s of 10 s, %2 bytes").arg(kept, 0, 'f', 2).arg(QFileInfo(part).size()));
        // As the recorder leaves it: a note beside it, then found and recovered at the next start
        QFile side(part.left(part.size() - 5) + QStringLiteral(".json"));
        if (side.open(QIODevice::WriteOnly))
            side.write(QJsonDocument(QJsonObject{{"final", finalPath}, {"preset", p->id}, {"started", "2026-12-03T14:22:00"},
                                                 {"markers", QJsonArray{QJsonObject{{"name", "Before the crash"}, {"time", 2.5}}}}}).toJson());
        side.close();
        Recorder::instance()->findLeftovers();
        bool listed = false;
        for (const QVariant &v : Recorder::instance()->leftovers()) listed = listed || v.toMap().value("path").toString() == part;
        check(QStringLiteral("%1: offered for recovery at the next start").arg(p->id), listed);
        const bool ok = Recorder::instance()->recover(part);
        const auto entry = Recordings::instance()->entry(finalPath);
        const double got = seconds(finalPath);
        check(QStringLiteral("%1: recovered into ~/Music/Recordings").arg(p->id),
              ok && !QFileInfo::exists(part) && near(got, kept, 0.025) && entry && entry->markers.size() == 1,
              QStringLiteral("%1 s, marker kept: %2").arg(got, 0, 'f', 3).arg(entry && entry->markers.size() == 1 ? "yes" : "no"));
    }

    // ---- remux with chapters and tags ---------------------------------------------------------------
    std::printf("\n-- Done: the remux, with tags and the markers as chapters\n");
    const Markers two = {{QStringLiteral("Intro"), 1.5}, {QStringLiteral("Marker 2"), 4.25}};
    const std::vector<float> tenSeconds(talk.samples.begin(), talk.samples.begin() + 10 * kRate);
    for (const Preset *p : {&voice, &lossless, &m4aVoice, &wav}) {
        const QString path = record(work, QStringLiteral("chapters-%1").arg(p->id), *p, 1, tenSeconds, two);
        const QJsonObject probe = ffprobe(path);
        const QJsonArray ch = chaptersOf(probe);
        const QString title = probeTag(probe, "title"), date = probeTag(probe, "date"), enc = probeTag(probe, "encoder");
        const bool tagsOk = title == QStringLiteral("chapters-%1").arg(p->id) && date == QLatin1String("2026-12-03") && enc == QLatin1String("Zirah Recorder");
        if (p->codec == Preset::Pcm) {
            check("wav: tags in the INFO list (title, date, encoder)", tagsOk, QStringLiteral("%1 · %2 · %3").arg(title, date, enc));
            check("wav: no chapters in the file (markers are in the index)", ch.isEmpty());
            continue;
        }
        bool chaptersOk = ch.size() == 2;
        for (int i = 0; chaptersOk && i < 2; ++i) {
            const QJsonObject c = ch[i].toObject();
            chaptersOk = near(c.value("start_time").toString().toDouble(), two[i].time, 0.025) && c.value("tags").toObject().value("title").toString() == two[i].name;
        }
        check(QStringLiteral("%1: chapters read back by ffprobe").arg(p->id), chaptersOk,
              QString::fromUtf8(QJsonDocument(ch).toJson(QJsonDocument::Compact)).left(160));
        check(QStringLiteral("%1: tags (title, date, encoder)").arg(p->id), tagsOk, QStringLiteral("%1 · %2 · %3").arg(title, date, enc));
    }

    // ---- trim, cut, split ---------------------------------------------------------------------------
    std::printf("\n-- trim, cut and split (markers move with them; the old version goes to the Trash)\n");
    const std::vector<float> twenty(talk.samples.begin(), talk.samples.begin() + 20 * kRate);
    const Markers three = {{QStringLiteral("A"), 2.0}, {QStringLiteral("B"), 10.0}, {QStringLiteral("C"), 15.0}};
    for (const Preset *p : {&voice, &m4aVoice, &lossless, &wav}) {
        const QString base = record(work, QStringLiteral("edit-%1").arg(p->id), *p, 1, twenty, three);
        auto copyOf = [&](const QString &what) {
            const QString c = QStringLiteral("%1/%2-%3.%4").arg(work, what, p->id, p->extension);
            QFile::remove(c);
            QFile::copy(base, c);
            return c;
        };
        const std::vector<float> original = decodeAll(base);
        // Trim to 3–12 s
        {
            const QString f = copyOf("trim");
            const Edit::Result r = Edit::trim(f, 3, 12, three, *p);
            const double len = seconds(f);
            check(QStringLiteral("%1: trim 3–12 s keeps 9 s").arg(p->id), r.ok && near(len, 9, 0.025), QStringLiteral("%1 s%2").arg(len, 0, 'f', 4).arg(r.ok ? QString() : u' ' + r.error));
            check(QStringLiteral("%1: trim moves marker B to 7 s, drops A and C").arg(p->id), markersAt(r.markers, {{"B", 7.0}}), markersText(r.markers));
            check(QStringLiteral("%1: trim's old version in the Trash, with its .trashinfo").arg(p->id), trashedAs(r.trashed, f), r.trashed);
            if (p->lossless()) {
                const std::vector<float> after = decodeAll(f);
                bool same = after.size() == size_t(9 * kRate);
                for (size_t i = 0; same && i < after.size(); ++i) same = after[i] == original[i + size_t(3 * kRate)];
                check(QStringLiteral("%1: trim is exact, bit for bit").arg(p->id), same);
            }
        }
        // Cut out 5–8 s
        {
            const QString f = copyOf("cut");
            const Edit::Result r = Edit::cut(f, 5, 8, three, *p);
            const double len = seconds(f);
            check(QStringLiteral("%1: cut 5–8 s leaves 17 s").arg(p->id), r.ok && near(len, 17, 0.025), QStringLiteral("%1 s").arg(len, 0, 'f', 4));
            check(QStringLiteral("%1: cut moves the markers").arg(p->id), markersAt(r.markers, {{"A", 2.0}, {"B", 7.0}, {"C", 12.0}}), markersText(r.markers));
            if (p->cutsByCopy()) {
                const QJsonArray ch = chaptersOf(ffprobe(f));
                check(QStringLiteral("%1: the file's chapters moved too").arg(p->id), ch.size() == 3 && near(ch[1].toObject().value("start_time").toString().toDouble(), 7.0, 0.025));
            }
        }
        // Split at 7 s
        {
            const QString f = copyOf("split");
            const Edit::Result r = Edit::split(f, 7, three, *p);
            const double a = seconds(f), b = seconds(r.path2);
            check(QStringLiteral("%1: split at 7 s makes 7 s and 13 s").arg(p->id), r.ok && near(a, 7, 0.025) && near(b, 13, 0.025),
                  QStringLiteral("%1 s + %2 s, “%3”").arg(a, 0, 'f', 4).arg(b, 0, 'f', 4).arg(QFileInfo(r.path2).fileName()));
            check(QStringLiteral("%1: split shares the markers out").arg(p->id), markersAt(r.markers, {{"A", 2.0}}) && markersAt(r.markers2, {{"B", 3.0}, {"C", 8.0}}),
                  markersText(r.markers) + QStringLiteral(" | ") + markersText(r.markers2));
            // Undo: the old version comes back from the Trash
            const Edit::Result u = Edit::restore(f, r.trashed);
            const double back = seconds(f);
            check(QStringLiteral("%1: undo puts the old version back").arg(p->id), u.ok && near(back, 20, 0.025) && !QFileInfo::exists(trashInfoPath(r.trashed)),
                  QStringLiteral("%1 s%2").arg(back, 0, 'f', 4).arg(u.ok ? QString() : u' ' + u.error));
        }
    }

    // ---- noise reduction ------------------------------------------------------------------------------
    std::printf("\n-- noise reduction (afftdn, learned from the quietest half second)\n");
    {
        const Speech noisy = speech(20, -40, 11);
        for (const Preset *p : {&lossless, &voice}) {
            const QString f = record(work, QStringLiteral("noisy-%1").arg(p->id), *p, 1, noisy.samples);
            const QByteArray peaks = Media::peaksOf(f);
            const Media::Range q = Edit::quietestStretch(peaks);
            bool inPause = false;
            for (const Media::Range &r : noisy.pauses) inPause = inPause || (q.from >= r.from - 0.03 && q.to <= r.to + 0.03);
            check(QStringLiteral("%1: the quietest half second is a pause").arg(p->id), q.from >= 0 && inPause, QStringLiteral("%1–%2 s").arg(q.from, 0, 'f', 2).arg(q.to, 0, 'f', 2));
            Media::NoiseSettings ns;
            ns.strength = QStringLiteral("medium");
            ns.sampleFrom = q.from;
            ns.sampleTo = q.to;
            const QString before = d + QStringLiteral("/cache/before.wav"), after = d + QStringLiteral("/cache/after.wav");
            QString why;
            const bool pv = Edit::preview(f, ns, std::clamp(q.from - 1, 0.0, 10.0), 10, before, after, &why);
            check(QStringLiteral("%1: a 10-second preview, before and after").arg(p->id), pv && near(seconds(before), 10, 0.025) && near(seconds(after), 10, 0.025), why);
            const std::vector<float> was = decodeAll(f);
            const Edit::Result r = Edit::denoise(f, ns, {}, *p);
            const std::vector<float> now = decodeAll(f);
            // The longest pause other than the learned one, and the longest talk
            Media::Range pause{0, 0}, speaking{0, 0};
            for (const Media::Range &x : noisy.pauses)
                if (x.to - x.from > pause.to - pause.from && !(q.from >= x.from && q.to <= x.to)) pause = x;
            for (const Media::Range &x : noisy.talk)
                if (x.to - x.from > speaking.to - speaking.from) speaking = x;
            const double nb = rmsDb(was, pause.from + 0.1, pause.to - 0.1), na = rmsDb(now, pause.from + 0.1, pause.to - 0.1);
            const double sb = rmsDb(was, speaking.from, speaking.to), sa = rmsDb(now, speaking.from, speaking.to);
            check(QStringLiteral("%1: the noise floor drops").arg(p->id), r.ok && na < nb - 6,
                  QStringLiteral("pause %1 → %2 dBFS, speech %3 → %4 dBFS").arg(nb, 0, 'f', 1).arg(na, 0, 'f', 1).arg(sb, 0, 'f', 1).arg(sa, 0, 'f', 1));
            check(QStringLiteral("%1: the voice stays (within 3 dB) and the length too").arg(p->id), std::abs(sa - sb) < 3 && near(seconds(f), 20, 0.025));
            // The filter's delay is made up for: talk starts where it did
            double bestLag = 0, best = -1;
            for (int lag = -2400; lag <= 2400; lag += 48) {
                double s = 0;
                for (size_t i = size_t(speaking.from * kRate); i < size_t(speaking.to * kRate); i += 4) {
                    const qint64 j = qint64(i) + lag;
                    if (j >= 0 && j < qint64(now.size())) s += double(was[i]) * now[size_t(j)];
                }
                if (s > best) { best = s; bestLag = lag; }
            }
            check(QStringLiteral("%1: nothing shifted in time").arg(p->id), std::abs(bestLag) <= 96, QStringLiteral("%1 ms").arg(bestLag / 48.0, 0, 'f', 1));
            if (p == &lossless) check("lossless: the old version in the Trash", trashedAs(r.trashed, f));
        }
    }

    // ---- TagLib -----------------------------------------------------------------------------------------
    std::printf("\n-- tags through TagLib, and renaming\n");
    for (const Preset *p : {&voice, &lossless, &m4aVoice, &wav}) {
        const QString f = record(work, QStringLiteral("tags-%1").arg(p->id), *p, 1, tenSeconds, two);
        const QVariantMap want = {{"title", QStringLiteral("Team call, 3 Dec")}, {"artist", QStringLiteral("Alex")}, {"album", QStringLiteral("Recordings")},
                                  {"date", QStringLiteral("2026-12-03")}, {"comment", QStringLiteral("Dates for the trip, who brings what")}};
        const Edit::Result r = Edit::setTags(f, want);
        const QVariantMap got = Tags::read(f);
        bool same = r.ok;
        for (auto it = want.begin(); same && it != want.end(); ++it) same = got.value(it.key()) == it.value();
        check(QStringLiteral("%1: tags written and read back").arg(p->id), same && got.value("encoder") == QLatin1String("Zirah Recorder"),
              QStringLiteral("%1 · %2 · %3").arg(got.value("title").toString(), got.value("artist").toString(), got.value("encoder").toString()));
        if (p->codec != Preset::Pcm && p->codec != Preset::Aac)
            check(QStringLiteral("%1: chapters survive a tag change").arg(p->id), ffprobe(f).value("chapters").toArray().size() == 2);
        const Edit::Result n = Edit::rename(f, QStringLiteral("Renamed %1").arg(p->id));
        check(QStringLiteral("%1: renaming changes the file and its title").arg(p->id),
              n.ok && !QFileInfo::exists(f) && QFileInfo::exists(n.path) && Tags::read(n.path).value("title") == QStringLiteral("Renamed %1").arg(p->id),
              QFileInfo(n.path).fileName());
    }

    // ---- the list: index, search, sort, groups, Trash ---------------------------------------------------
    std::printf("\n-- the recordings list (index cache, search, sort, groups, Trash)\n");
    {
        Recordings *lib = Recordings::instance();
        const QString rec = recordingsFolder();
        const QString a = record(rec, "Lecture on chemistry", voice, 1, std::vector<float>(talk.samples.begin(), talk.samples.begin() + 30 * kRate),
                                 {{QStringLiteral("Budget"), 3.0}});
        const QString b = record(rec, "Guitar idea", musicP, 2, std::vector<float>(tune.begin(), tune.begin() + 20 * kRate * 2));
        const QString c = record(rec, "Shopping list", smallest, 1, std::vector<float>(talk.samples.begin(), talk.samples.begin() + 5 * kRate));
        Edit::setTags(c, {{"artist", QStringLiteral("Sam Okafor")}});
        lib->refreshNow();
        auto shows = [lib](const QString &query) {
            lib->setSearch(query);
            QStringList names;
            for (const QString &p : lib->visiblePaths()) names << QFileInfo(p).completeBaseName();
            return names;
        };
        check("search finds a marker's name", shows("budget") == QStringList{"Lecture on chemistry"}, shows("budget").join(u','));
        check("search finds a tag", shows("okafor") == QStringList{"Shopping list"}, shows("okafor").join(u','));
        check("search finds names, all words", shows("guitar idea") == QStringList{"Guitar idea"} && shows("guitar budget").isEmpty());
        lib->setSearch({});
        lib->setSortBy("size");
        lib->setAscending(true);
        QList<qint64> sizes;
        for (const QString &p : lib->visiblePaths()) sizes << QFileInfo(p).size();
        check("sorted by size", !sizes.isEmpty() && std::is_sorted(sizes.begin(), sizes.end()));
        lib->setSortBy("length");
        double last = -1;
        bool byLength = true;
        for (int i = 0; i < lib->count(); ++i) {
            const double len = lib->at(i).value("duration").toDouble();
            byLength = byLength && len >= last;
            last = len;
        }
        check("sorted by length", byLength);
        lib->setSortBy("date");
        lib->setAscending(false);
        const QModelIndex first = lib->index(0);
        check("grouped by day (today's are “Today”)", lib->data(first, Recordings::GroupRole).toString() == QLatin1String("Today")
                                                         && lib->data(first, Recordings::DayLabelRole).toString() == QLatin1String("Today"));
        qint64 total = 0;
        for (const QString &p : lib->visiblePaths()) total += QFileInfo(p).size();
        check("the space all recordings take", lib->totalBytes() == total && total > 0, lib->totalText());
        check("the index is kept in ~/.local/share/zirah/recorder", QFileInfo::exists(indexFolder() + "/index.json") && !lib->peaksOf(a).isEmpty());
        check("markers in the index for WAV too", [&] {
            const QString w = record(rec, "Wave note", wav, 1, tenSeconds, two);
            lib->refreshNow();
            lib->setMarkers(w, markersToVariant(two));
            const auto e = lib->entry(w);
            return e && e->markers.size() == 2;
        }());
        // Delete: into the Trash, twice the same name
        const QString again = record(rec, "Shopping list copy", smallest, 1, std::vector<float>(talk.samples.begin(), talk.samples.begin() + 2 * kRate));
        lib->refreshNow();
        const bool gone = lib->remove(c);
        check("delete moves to the Trash with a .trashinfo", gone && !QFileInfo::exists(c) && trashedAs(Trash::folder() + "/files/Shopping list.opus", c));
        QFile::copy(again, c);
        lib->refreshNow();
        lib->remove(c);
        check("a second file of the same name gets its own Trash name", trashedAs(Trash::folder() + "/files/Shopping list.2.opus", c));
        check("the list forgets what was deleted", lib->indexOf(c) < 0);
    }

    // ---- playback ---------------------------------------------------------------------------------------
    std::printf("\n-- playback (libmpv, sound to nowhere)\n");
    {
        Player *pl = Player::instance();
        const QString f = record(work, "play", voice, 1, std::vector<float>(talk.samples.begin(), talk.samples.begin() + 20 * kRate), three);
        pl->setMarkers(markersToVariant(three));
        pl->open(f, true);
        const bool moving = pl->waitFor([pl] { return pl->position() > 0.5; }, 8000);
        check("plays", moving && pl->error().isEmpty(), QStringLiteral("%1 of %2 s").arg(pl->position(), 0, 'f', 2).arg(pl->duration(), 0, 'f', 2));
        pl->setSpeed(1.5);
        pl->setSkipSilence(true);
        pl->jumpToMarker(1);
        pl->waitFor([pl] { return pl->position() >= 10; }, 3000);
        check("speed 1.5×, skip silences, jump to a marker", pl->speed() == 1.5 && pl->position() >= 10 && pl->position() < 12 && pl->error().isEmpty(),
              QStringLiteral("at %1 s").arg(pl->position(), 0, 'f', 2));
        pl->skip(-15);
        pl->waitFor([pl] { return pl->position() < 5; }, 3000);
        check("15 seconds back", pl->position() < 5);
        pl->close();
    }

    // ---- real capture ---------------------------------------------------------------------------------
    std::printf("\n-- capture from PipeWire\n");
    if (!Capture::available()) {
        note("skipped: PipeWire isn't running here");
    } else {
        TestNodes nodes;
        if (!nodes.start()) {
            note("skipped: couldn't connect to PipeWire for the test nodes");
        } else {
            Recorder *rec = Recorder::instance();
            Sources *src = Sources::instance();
            nodes.addSource("selftest-source");
            wait(600);
            src->refreshNow();
            check("a source shows in Sources", !src->input("selftest-source").isEmpty(),
                  QStringLiteral("%1 sources").arg(src->inputs().size()));
            rec->setMode("input");
            rec->setInput("selftest-source");
            rec->setQuality("voice");
            rec->setKind("opus");
            rec->record();
            wait(2000);
            const LightView on = lightView();
            check("recording: our stream is named for the top bar's light",
                  rec->state() == QLatin1String("recording") && on.found && on.running && on.fromSource && on.app == QLatin1String("Zirah Recorder")
                      && on.role == QLatin1String("Production") && on.cls == QLatin1String("Stream/Input/Audio"),
                  QStringLiteral("%1 · %2 · %3 · %4").arg(on.app, on.role, on.cls, on.running ? "running" : "not running"));
            check("the meter moves", rec->level() > -20, QStringLiteral("%1 dBFS peak").arg(rec->level(), 0, 'f', 1));
            rec->addMarker();
            rec->pause();
            wait(1500);
            const LightView paused = lightView();
            check("paused: the stream stops running, so the light goes out", !paused.running, paused.found ? "found, not running" : "gone");
            rec->resume();
            wait(1500);
            const double before = rec->elapsed();
            nodes.removeSource();   // the USB microphone pulled out
            const bool stopped = rec->waitUntilIdle(8000);
            const QString saved = rec->lastRecording();
            const double len = seconds(saved);
            check("the source pulled out: recording stops and says so", stopped && !rec->message().isEmpty(), rec->message());
            check("what was recorded is kept, with no gap for the pause", QFileInfo::exists(saved) && near(len, before, 0.3) && len > 2.5 && len < 4.2,
                  QStringLiteral("%1 s in “%2”").arg(len, 0, 'f', 2).arg(QFileInfo(saved).fileName()));
            const auto e = Recordings::instance()->entry(saved);
            check("the new recording is in the list with its marker", e && e->markers.size() == 1 && !Recordings::instance()->peaksOf(saved).isEmpty());
            rec->clearMessage();

            // This computer's sound: asks first
            nodes.addSink("selftest-sink");
            wait(800);
            src->refreshNow();
            rec->setMode("computer");
            check("recording the computer's sound asks first", rec->needsConsent() && rec->mode() == QLatin1String("input"));
            rec->answerConsent(true, false);
            check("“just this time” allows it, not for always", rec->mode() == QLatin1String("computer") && !rec->computerSoundAlways());
            rec->record();
            wait(2000);
            rec->stop();
            rec->waitUntilIdle(8000);
            const std::vector<float> heard = decodeAll(rec->lastRecording());
            const double level = rmsDb(heard, 0.3, std::max(0.4, double(heard.size()) / kRate - 0.1));
            check("the computer's sound is recorded", heard.size() > size_t(kRate) && level > -30, QStringLiteral("%1 dBFS").arg(level, 0, 'f', 1));
            nodes.addSource("selftest-source");
            wait(600);
            src->refreshNow();
            rec->setMode("both");
            rec->setInput("selftest-source");
            rec->record();
            wait(2000);
            const LightView sound = lightView("zirah-recorder-sound");
            rec->stop();
            rec->waitUntilIdle(8000);
            const std::vector<float> both = decodeAll(rec->lastRecording());
            const double bothLevel = rmsDb(both, 0.3, std::max(0.4, double(both.size()) / kRate - 0.1));
            check("microphone and computer together", both.size() > size_t(kRate) && bothLevel > level + 1 && sound.found,
                  QStringLiteral("%1 dBFS (the computer alone: %2)").arg(bothLevel, 0, 'f', 1).arg(level, 0, 'f', 1));
            rec->setMode("input");
            nodes.removeSink();
        }
    }

    std::printf("\n%d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
}
