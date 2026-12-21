#include "editor.h"

#include "askopener.h"
#include "edits.h"
#include "library.h"
#include "media.h"
#include "presets.h"
#include "trash.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QtConcurrent/QtConcurrentRun>

#include <cmath>
#include <vector>

namespace Rec
{
// What a job on the worker thread brings back
struct EditorSession::Outcome
{
    bool ok = false;
    QString error, message;
    QString path;                      // the recording now
    Entry entry, entry2;               // for the list (entry2: a split's second part)
    QByteArray peaks, peaks2;
    bool hasEntry2 = false;
    Undo undo;
    bool pushUndo = false;
    bool popUndo = false;
    QString forget;                    // a file the list should drop
    // previews
    QString before, after;
    QByteArray beforePeaks, afterPeaks;
    double levels[4] = {-90, -90, -90, -90};
};

namespace
{
QString minutesText(double s)
{
    const qint64 t = qint64(std::max(0.0, s));
    return t >= 3600 ? QStringLiteral("%1:%2:%3").arg(t / 3600).arg((t / 60) % 60, 2, 10, QLatin1Char('0')).arg(t % 60, 2, 10, QLatin1Char('0'))
                     : QStringLiteral("%1:%2").arg(t / 60).arg(t % 60, 2, 10, QLatin1Char('0'));
}

// The list's entry for a file the editor just changed: read again, with what the app knows kept
Entry refreshed(const QString &path, const Entry &was, const Markers &markers)
{
    Entry e = Recordings::readFile(path, nullptr);
    e.preset = was.preset.isEmpty() ? e.preset : was.preset;
    e.markers = markers;
    if (was.recorded.isValid()) e.recorded = was.recorded;
    return e;
}

// Hiss and voice levels of a preview, before and after: the quietest half
// second of "before" against the same stretch of "after", and the loud parts
// (within 20 dB of the loudest) of each
void previewLevels(const QString &before, const QString &after, double out[4])
{
    auto blocks = [](const QString &path) {
        std::vector<double> power;
        double sum = 0;
        int n = 0;
        Media::decode(path, [&](const float *x, int frames) {
            for (int i = 0; i < frames; ++i) {
                sum += double(x[i]) * x[i];
                if (++n == kPeakFrames) {
                    power.push_back(sum / n);
                    sum = 0;
                    n = 0;
                }
            }
            return true;
        }, 1);
        return power;
    };
    const std::vector<double> b = blocks(before), a = blocks(after);
    const size_t n = std::min(a.size(), b.size());
    auto db = [](double p) { return p > 0 ? std::max(-90.0, 10 * std::log10(p)) : -90.0; };
    if (n == 0) return;
    const size_t w = std::min<size_t>(25, n);
    size_t bestAt = 0;
    double best = 1e300;
    for (size_t i = 0; i + w <= n; ++i) {
        double s = 0;
        bool silent = true;
        for (size_t k = i; k < i + w; ++k) { s += b[k]; silent = silent && b[k] == 0; }
        if (!silent && s < best) { best = s; bestAt = i; }
    }
    double qb = 0, qa = 0;
    for (size_t k = bestAt; k < bestAt + w; ++k) { qb += b[k]; qa += a[k]; }
    out[0] = db(qb / double(w));
    out[1] = db(qa / double(w));
    const double loudest = *std::max_element(b.begin(), b.begin() + qsizetype(n));
    double vb = 0, va = 0;
    int count = 0;
    for (size_t k = 0; k < n; ++k)
        if (b[k] > 0 && db(b[k]) >= db(loudest) - 20) { vb += b[k]; va += a[k]; ++count; }
    if (count) {
        out[2] = db(vb / count);
        out[3] = db(va / count);
    }
}
}

EditorSession::EditorSession(QObject *parent) : QObject(parent)
{
}

EditorSession::~EditorSession() = default;

void EditorSession::setPath(const QString &path)
{
    if (path == m_path && !m_demo) return;
    m_demo = false;
    m_path = path;
    m_undo.clear();
    m_selFrom = m_selTo = -1;
    m_noiseFrom = m_noiseTo = -1;
    m_noisePicked = false;
    m_previewBefore.clear();
    m_previewAfter.clear();
    m_beforePeaks.clear();
    m_afterPeaks.clear();
    reload();
    emit undoChanged();
    emit selectionChanged();
    emit noiseChanged();
    emit previewChanged();
}

void EditorSession::reload()
{
    if (m_path.isEmpty()) {
        m_name.clear();
        m_duration = 0;
        m_peaks.clear();
        m_markers.clear();
        m_tags.clear();
        emit loaded();
        return;
    }
    Recordings *lib = Recordings::instance();
    std::optional<Entry> e = lib->entry(m_path);
    if (!e) {
        QByteArray peaks;
        lib->put(Recordings::readFile(m_path, &peaks), peaks);
        e = lib->entry(m_path);
    }
    if (!e) return;
    m_name = e->name;
    m_duration = e->duration;
    m_size = e->size;
    m_markers = e->markers;
    m_tags = e->tags;
    m_preset = e->preset;
    m_peaks = lib->peaksOf(m_path);
    const Preset *p = presetById(m_preset);
    const QString ch = e->channels == 1 ? tr("mono") : tr("stereo");
    const QString label = Media::formatLabel(e->codec);
    if (e->codec == QLatin1String("opus") || e->codec == QLatin1String("aac"))
        m_kindText = tr("%1 · %2 · %3 kbit/s").arg(label, ch).arg(p && p->bitrate ? p->bitrate * (p->codec == Preset::Aac ? std::max(1, e->channels) : 1) / 1000 : int(e->bitrate / 1000));
    else
        m_kindText = tr("%1 · %2 · %3-bit").arg(label, ch).arg(e->bits);
    emit loaded();
}

QString EditorSession::summary() const
{
    const Preset *p = presetById(m_preset);
    return tr("%1 · %2 · %3").arg(minutesText(m_duration), p ? p->name : QString(), sizeText());
}

QString EditorSession::sizeText() const
{
    return Rec::sizeText(m_size);
}

QString EditorSession::where() const
{
    return tr("Music › Recordings");
}

QString EditorSession::cutNote() const
{
    const QString e = QFileInfo(m_path).suffix().toLower();
    if (e == QLatin1String("opus") || e == QLatin1String("ogg")) return tr("Cut between Opus packets: nothing is re-encoded, no quality lost. The old version goes to the Trash.");
    if (e == QLatin1String("m4a")) return tr("Cut between AAC packets: nothing is re-encoded, no quality lost. The old version goes to the Trash.");
    if (e == QLatin1String("flac")) return tr("Cut to the exact sample; FLAC is written again without loss. The old version goes to the Trash.");
    return tr("Cut to the exact sample. The old version goes to the Trash.");
}

void EditorSession::setSelectionFrom(double v)
{
    v = std::clamp(v, 0.0, m_duration);
    if (qFuzzyCompare(v + 1, m_selFrom + 1)) return;
    m_selFrom = v;
    if (m_selTo >= 0 && m_selTo < m_selFrom) std::swap(m_selFrom, m_selTo);
    emit selectionChanged();
}

void EditorSession::setSelectionTo(double v)
{
    v = std::clamp(v, 0.0, m_duration);
    if (qFuzzyCompare(v + 1, m_selTo + 1)) return;
    m_selTo = v;
    if (m_selFrom >= 0 && m_selTo < m_selFrom) std::swap(m_selFrom, m_selTo);
    emit selectionChanged();
}

void EditorSession::select(double from, double to)
{
    m_selFrom = std::clamp(std::min(from, to), 0.0, m_duration);
    m_selTo = std::clamp(std::max(from, to), 0.0, m_duration);
    emit selectionChanged();
}

void EditorSession::clearSelection()
{
    m_selFrom = m_selTo = -1;
    emit selectionChanged();
}

QString EditorSession::undoText() const
{
    if (m_undo.isEmpty()) return {};
    const QString w = m_undo.last().what;
    if (w == QLatin1String("trim")) return tr("Undo the trim");
    if (w == QLatin1String("cut")) return tr("Undo the cut");
    if (w == QLatin1String("split")) return tr("Undo the split");
    if (w == QLatin1String("noise")) return tr("Undo noise reduction");
    if (w == QLatin1String("rename")) return tr("Undo the new name");
    return tr("Undo");
}

void EditorSession::setError(const QString &e)
{
    if (e == m_error) return;
    m_error = e;
    emit errorChanged();
}

void EditorSession::run(const QString &what, std::function<Outcome()> job)
{
    if (m_busy || m_path.isEmpty() || m_demo) return;
    m_busy = true;
    m_progress = 0;
    setError({});
    emit busyChanged();
    emit progressChanged();
    auto *watch = new QFutureWatcher<Outcome>(this);
    connect(watch, &QFutureWatcherBase::finished, this, [this, watch, what] {
        const Outcome o = watch->result();
        watch->deleteLater();
        Recordings *lib = Recordings::instance();
        if (o.ok) {
            if (!o.forget.isEmpty()) lib->forget(o.forget);
            if (!o.entry.path.isEmpty()) {
                if (o.path != m_path) lib->moved(m_path, o.entry);
                else lib->put(o.entry, o.peaks);
            }
            if (o.hasEntry2) lib->put(o.entry2, o.peaks2);
            if (o.pushUndo) m_undo << o.undo;
            if (o.popUndo && !m_undo.isEmpty()) m_undo.removeLast();
            if (what == QLatin1String("preview")) {
                m_previewBefore = o.before;
                m_previewAfter = o.after;
                m_beforePeaks = o.beforePeaks;
                m_afterPeaks = o.afterPeaks;
                std::copy(std::begin(o.levels), std::end(o.levels), std::begin(m_levels));
                emit previewChanged();
            } else {
                if (!o.path.isEmpty()) m_path = o.path;
                if (what != QLatin1String("markers") && what != QLatin1String("tags")) {
                    m_selFrom = m_selTo = -1;
                    emit selectionChanged();
                    m_previewBefore.clear();
                    m_previewAfter.clear();
                    emit previewChanged();
                }
                reload();
            }
            emit undoChanged();
        } else {
            setError(o.error);
        }
        m_busy = false;
        emit busyChanged();
        emit done(what, o.ok, o.ok ? o.message : o.error);
    });
    // Progress comes from the worker thread: passed back through the event loop
    watch->setFuture(QtConcurrent::run(std::move(job)));
}

namespace
{
Edit::Progress progressTo(EditorSession *s, double *store)
{
    return [s, store](double f) {
        QMetaObject::invokeMethod(s, [s, store, f] {
            *store = f;
            emit s->progressChanged();
        }, Qt::QueuedConnection);
        return true;
    };
}
}

void EditorSession::trimToSelection()
{
    if (m_selFrom < 0 || m_selTo <= m_selFrom) {
        setError(tr("Select the part to keep first."));
        return;
    }
    const QString path = m_path;
    const double a = m_selFrom, b = m_selTo;
    const Markers markers = m_markers;
    const Entry was = Recordings::instance()->entry(path).value_or(Entry{});
    const Preset &preset = presetById(m_preset) ? *presetById(m_preset) : defaultPreset();
    const Edit::Progress progress = progressTo(this, &m_progress);
    run(QStringLiteral("trim"), [=]() {
        Outcome o;
        const Edit::Result r = Edit::trim(path, a, b, markers, preset, progress);
        o.ok = r.ok;
        o.error = r.error;
        if (!r.ok) return o;
        o.path = path;
        o.entry = refreshed(path, was, r.markers);
        o.peaks = Media::peaksOf(path);
        o.undo = Undo{QStringLiteral("trim"), path, r.trashed, {}};
        o.pushUndo = !r.trashed.isEmpty();
        o.message = tr("Trimmed to %1. The old version is in the Trash.").arg(minutesText(r.duration));
        return o;
    });
}

void EditorSession::cutSelection()
{
    if (m_selFrom < 0 || m_selTo <= m_selFrom) {
        setError(tr("Select the part to cut out first."));
        return;
    }
    const QString path = m_path;
    const double a = m_selFrom, b = m_selTo;
    const Markers markers = m_markers;
    const Entry was = Recordings::instance()->entry(path).value_or(Entry{});
    const Preset &preset = presetById(m_preset) ? *presetById(m_preset) : defaultPreset();
    const Edit::Progress progress = progressTo(this, &m_progress);
    run(QStringLiteral("cut"), [=]() {
        Outcome o;
        const Edit::Result r = Edit::cut(path, a, b, markers, preset, progress);
        o.ok = r.ok;
        o.error = r.error;
        if (!r.ok) return o;
        o.path = path;
        o.entry = refreshed(path, was, r.markers);
        o.peaks = Media::peaksOf(path);
        o.undo = Undo{QStringLiteral("cut"), path, r.trashed, {}};
        o.pushUndo = !r.trashed.isEmpty();
        o.message = tr("%1 cut out. The old version is in the Trash.").arg(minutesText(b - a));
        return o;
    });
}

void EditorSession::splitAt(double seconds)
{
    const QString path = m_path;
    const Markers markers = m_markers;
    const Entry was = Recordings::instance()->entry(path).value_or(Entry{});
    const Preset &preset = presetById(m_preset) ? *presetById(m_preset) : defaultPreset();
    const Edit::Progress progress = progressTo(this, &m_progress);
    run(QStringLiteral("split"), [=]() {
        Outcome o;
        const Edit::Result r = Edit::split(path, seconds, markers, preset, progress);
        o.ok = r.ok;
        o.error = r.error;
        if (!r.ok) return o;
        o.path = path;
        o.entry = refreshed(path, was, r.markers);
        o.peaks = Media::peaksOf(path);
        o.entry2 = refreshed(r.path2, was, r.markers2);
        o.peaks2 = Media::peaksOf(r.path2);
        o.hasEntry2 = true;
        o.undo = Undo{QStringLiteral("split"), path, r.trashed, r.path2};
        o.pushUndo = !r.trashed.isEmpty();
        o.message = tr("Split in two: “%1” is the second part.").arg(QFileInfo(r.path2).completeBaseName());
        return o;
    });
}

void EditorSession::undo()
{
    if (m_undo.isEmpty()) return;
    const Undo u = m_undo.last();
    const Entry was = Recordings::instance()->entry(u.path).value_or(Entry{});
    run(QStringLiteral("undo"), [=]() {
        Outcome o;
        if (u.what == QLatin1String("rename")) {
            const Edit::Result r = Edit::rename(u.path, QFileInfo(u.extra).completeBaseName());
            o.ok = r.ok;
            o.error = r.error;
            if (!r.ok) return o;
            o.path = r.path;
            Entry e = refreshed(r.path, was, was.markers);
            o.entry = e;
            o.popUndo = true;
            return o;
        }
        const Edit::Result r = Edit::restore(u.path, u.trashed);
        o.ok = r.ok;
        o.error = r.error;
        if (!r.ok) return o;
        // The second part of a split goes to the Trash too
        if (!u.extra.isEmpty() && QFileInfo::exists(u.extra)) {
            Trash::move(u.extra);
            o.forget = u.extra;
        }
        o.path = u.path;
        o.entry = refreshed(u.path, was, Media::probe(u.path).chapters);
        // WAV keeps markers only in the index: read back from what the file says otherwise
        if (o.entry.markers.isEmpty()) o.entry.markers = was.markers;
        o.peaks = Media::peaksOf(u.path);
        o.popUndo = true;
        o.message = tr("Back as it was.");
        return o;
    });
}

void EditorSession::rename(const QString &newName)
{
    const QString path = m_path;
    const Entry was = Recordings::instance()->entry(path).value_or(Entry{});
    run(QStringLiteral("rename"), [=]() {
        Outcome o;
        const Edit::Result r = Edit::rename(path, newName);
        o.ok = r.ok;
        o.error = r.error;
        if (!r.ok) return o;
        o.path = r.path;
        o.entry = refreshed(r.path, was, was.markers);
        if (r.path != path) {
            o.undo = Undo{QStringLiteral("rename"), r.path, {}, path};
            o.pushUndo = true;
        }
        return o;
    });
}

void EditorSession::setTag(const QString &key, const QString &value)
{
    if (key == QLatin1String("title")) {
        // The title is the name: renaming changes both
        if (!value.trimmed().isEmpty() && value.trimmed() != m_name) rename(value);
        return;
    }
    setTags({{key, value}});
}

void EditorSession::setTags(const QVariantMap &tags)
{
    QVariantMap t = tags;
    t.remove(QStringLiteral("title"));
    if (t.isEmpty()) return;
    const QString path = m_path;
    const Entry was = Recordings::instance()->entry(path).value_or(Entry{});
    run(QStringLiteral("tags"), [=]() {
        Outcome o;
        const Edit::Result r = Edit::setTags(path, t);
        o.ok = r.ok;
        o.error = r.error;
        if (!r.ok) return o;
        o.path = path;
        o.entry = refreshed(path, was, was.markers);
        return o;
    });
}

void EditorSession::addMarker(double seconds, const QString &name)
{
    Markers m = m_markers;
    m << Marker{name.isEmpty() ? nextMarkerName(m) : name, std::clamp(seconds, 0.0, m_duration)};
    sortMarkers(m);
    const QString path = m_path;
    const double duration = m_duration;
    const Entry was = Recordings::instance()->entry(path).value_or(Entry{});
    run(QStringLiteral("markers"), [=]() {
        Outcome o;
        const Edit::Result r = Edit::setMarkers(path, m, duration);
        o.ok = r.ok;
        o.error = r.error;
        if (!r.ok) return o;
        o.path = path;
        o.entry = refreshed(path, was, m);
        return o;
    });
}

void EditorSession::renameMarker(int index, const QString &name)
{
    if (index < 0 || index >= m_markers.size() || name.trimmed().isEmpty()) return;
    Markers m = m_markers;
    m[index].name = name.trimmed();
    const QString path = m_path;
    const double duration = m_duration;
    const Entry was = Recordings::instance()->entry(path).value_or(Entry{});
    run(QStringLiteral("markers"), [=]() {
        Outcome o;
        const Edit::Result r = Edit::setMarkers(path, m, duration);
        o.ok = r.ok;
        o.error = r.error;
        o.path = path;
        if (r.ok) o.entry = refreshed(path, was, m);
        return o;
    });
}

void EditorSession::removeMarker(int index)
{
    if (index < 0 || index >= m_markers.size()) return;
    Markers m = m_markers;
    m.removeAt(index);
    const QString path = m_path;
    const double duration = m_duration;
    const Entry was = Recordings::instance()->entry(path).value_or(Entry{});
    run(QStringLiteral("markers"), [=]() {
        Outcome o;
        const Edit::Result r = Edit::setMarkers(path, m, duration);
        o.ok = r.ok;
        o.error = r.error;
        o.path = path;
        if (r.ok) o.entry = refreshed(path, was, m);
        return o;
    });
}

// ---- noise reduction -----------------------------------------------------------------------------

void EditorSession::setNoiseStrength(const QString &s)
{
    static const QStringList all = {"light", "medium", "strong"};
    if (!all.contains(s) || s == m_strength) return;
    m_strength = s;
    emit noiseChanged();
}

void EditorSession::setRumbleCut(bool on)
{
    if (on == m_rumble) return;
    m_rumble = on;
    emit noiseChanged();
}

void EditorSession::setNoiseFrom(double v)
{
    m_noiseFrom = v;
    m_noisePicked = v >= 0;
    emit noiseChanged();
}

void EditorSession::setNoiseTo(double v)
{
    m_noiseTo = v;
    emit noiseChanged();
}

QString EditorSession::noiseAt() const
{
    return m_noiseFrom >= 0 ? minutesText(m_noiseFrom) : QString();
}

void EditorSession::findQuietStretch()
{
    const Media::Range r = Edit::quietestStretch(m_peaks, 0.5);
    m_noiseFrom = r.from;
    m_noiseTo = r.to;
    m_noisePicked = false;
    emit noiseChanged();
}

void EditorSession::makePreview(double at)
{
    if (m_noiseFrom < 0) findQuietStretch();
    if (!m_temp) {
        QDir().mkpath(cacheFolder());
        m_temp = std::make_unique<QTemporaryDir>(cacheFolder() + QStringLiteral("/preview-XXXXXX"));
    }
    // Ten seconds that start a second before the quiet stretch, so the hiss is in it
    if (at < 0) at = std::max(0.0, std::min(m_noiseFrom - 1.0, m_duration - 10.0));
    m_previewAt = at;
    const QString path = m_path;
    const QString stamp = QString::number(QDateTime::currentMSecsSinceEpoch());
    const QString before = m_temp->filePath(QStringLiteral("before-%1.wav").arg(stamp)), after = m_temp->filePath(QStringLiteral("after-%1.wav").arg(stamp));
    Media::NoiseSettings ns;
    ns.strength = m_strength;
    ns.rumbleCut = m_rumble;
    ns.sampleFrom = m_noiseFrom;
    ns.sampleTo = m_noiseTo;
    run(QStringLiteral("preview"), [=]() {
        Outcome o;
        QString why;
        o.ok = Edit::preview(path, ns, at, 10, before, after, &why);
        o.error = why;
        if (!o.ok) return o;
        o.before = before;
        o.after = after;
        o.beforePeaks = Media::peaksOf(before);
        o.afterPeaks = Media::peaksOf(after);
        previewLevels(before, after, o.levels);
        return o;
    });
}

void EditorSession::applyNoiseReduction()
{
    if (m_noiseFrom < 0) findQuietStretch();
    const QString path = m_path;
    const Markers markers = m_markers;
    const Entry was = Recordings::instance()->entry(path).value_or(Entry{});
    const Preset &preset = presetById(m_preset) ? *presetById(m_preset) : defaultPreset();
    Media::NoiseSettings ns;
    ns.strength = m_strength;
    ns.rumbleCut = m_rumble;
    ns.sampleFrom = m_noiseFrom;
    ns.sampleTo = m_noiseTo;
    const Edit::Progress progress = progressTo(this, &m_progress);
    run(QStringLiteral("noise"), [=]() {
        Outcome o;
        const Edit::Result r = Edit::denoise(path, ns, markers, preset, progress);
        o.ok = r.ok;
        o.error = r.error;
        if (!r.ok) return o;
        o.path = path;
        o.entry = refreshed(path, was, markers);
        o.peaks = Media::peaksOf(path);
        o.undo = Undo{QStringLiteral("noise"), path, r.trashed, {}};
        o.pushUndo = !r.trashed.isEmpty();
        o.message = tr("Noise reduced. The old version is in the Trash.");
        return o;
    });
}

// ---- passing it on -------------------------------------------------------------------------------

void EditorSession::share()
{
    if (!m_path.isEmpty()) Recordings::instance()->share({m_path});
}

void EditorSession::showInFiles()
{
    if (!m_path.isEmpty()) Recordings::instance()->showInFiles(m_path);
}

void EditorSession::openInAudio()
{
    // In its default app (Zirah Audio), through zirah-open: the recorder's
    // AppArmor profile lets it start nothing else
    if (m_path.isEmpty()) return;
    const QString why = zirah::askOpener({QStringLiteral("file"), m_path});
    if (!why.isEmpty()) setError(why);
}

bool EditorSession::waitUntilDone(int timeoutMs)
{
    QElapsedTimer t;
    t.start();
    while (m_busy && t.elapsed() < timeoutMs) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    return !m_busy;
}

void EditorSession::setDemo(const QString &name, double duration, const QByteArray &peaks, const Markers &markers, const QVariantMap &tags,
                            const QString &kindText, qint64 size)
{
    m_demo = true;
    m_path = recordingsFolder() + u'/' + name + QStringLiteral(".opus");
    m_name = name;
    m_duration = duration;
    m_peaks = peaks;
    m_markers = markers;
    m_tags = tags;
    m_kindText = kindText;
    m_size = size;
    m_preset = QStringLiteral("voice");
    emit loaded();
}

void EditorSession::setDemoPreview(const QByteArray &before, const QByteArray &after, double at, double noiseFrom, double noiseTo, const QList<double> &levels)
{
    m_previewAt = at;
    m_beforePeaks = before;
    m_afterPeaks = after;
    m_previewBefore = QStringLiteral("demo-before.wav");
    m_previewAfter = QStringLiteral("demo-after.wav");
    m_noiseFrom = noiseFrom;
    m_noiseTo = noiseTo;
    for (int i = 0; i < 4 && i < levels.size(); ++i) m_levels[i] = levels[i];
    emit noiseChanged();
    emit previewChanged();
}
}
