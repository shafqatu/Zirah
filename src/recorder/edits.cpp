#include "edits.h"

#include "tags.h"
#include "trash.h"
#include "writer.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRandomGenerator>

#include <cerrno>
#include <unistd.h>

namespace Rec::Edit
{
namespace
{
QByteArray fsName(const QString &p)
{
    return QFile::encodeName(p);
}

// A file in the work folder for the new version: "NAME.edit-1a2b.EXT" (the
// extension last, so FFmpeg and TagLib know what it is). Not beside the
// recording: apps may not write hidden files in ~/Music (AppArmor), and the
// work folder is on the same disk, so it is put in place with a rename.
QString workFile(const QString &path, const QString &what)
{
    QDir().mkpath(workFolder());
    const QFileInfo fi(path);
    const QString tag = QString::number(QRandomGenerator::global()->generate() & 0xffffff, 16);
    return workFolder() + u'/' + fi.completeBaseName() + u'.' + what + u'-' + tag + u'.' + fi.suffix();
}

// The muxer for copying this file's packets
const char *copyMuxer(const QString &path)
{
    const QString e = QFileInfo(path).suffix().toLower();
    if (e == QLatin1String("m4a")) return "ipod";
    if (e == QLatin1String("mp4") || e == QLatin1String("aac")) return "mp4";
    if (e == QLatin1String("mp3")) return "mp3";
    if (e == QLatin1String("flac")) return "flac";
    if (e == QLatin1String("wav")) return "wav";
    return "ogg";
}

bool isMp4(const QString &path)
{
    const QString e = QFileInfo(path).suffix().toLower();
    return e == QLatin1String("m4a") || e == QLatin1String("mp4");
}

// The new version in, the old one aside (a hard link in the work folder) and
// then into the Trash as the recording's own path. rename(2) replaces the recording in
// one step, so it is never missing or half-written.
bool swapIn(const QString &path, const QString &fresh, QString *trashed, QString *error)
{
    const QString aside = workFile(path, QStringLiteral("old"));
    if (::link(fsName(path).constData(), fsName(aside).constData()) == 0) {
        if (::rename(fsName(fresh).constData(), fsName(path).constData()) != 0) {
            ::unlink(fsName(aside).constData());
            if (error) *error = QObject::tr("The new version couldn't be put in place.");
            return false;
        }
    } else {
        // No hard links on this disk: move the old one aside first
        if (::rename(fsName(path).constData(), fsName(aside).constData()) != 0
            || ::rename(fsName(fresh).constData(), fsName(path).constData()) != 0) {
            if (!QFileInfo::exists(path)) ::rename(fsName(aside).constData(), fsName(path).constData());
            if (error) *error = QObject::tr("The new version couldn't be put in place.");
            return false;
        }
    }
    QString why;
    const QString inTrash = Trash::move(aside, path, &why);
    if (inTrash.isEmpty()) {
        // Kept beside it rather than lost
        const QFileInfo fi(path);
        const QString keep = uniquePath(fi.absolutePath(), fi.completeBaseName() + QObject::tr(" (before the edit)"), fi.suffix());
        ::rename(fsName(aside).constData(), fsName(keep).constData());
        if (trashed) *trashed = keep;
    } else if (trashed) {
        *trashed = inTrash;
    }
    return true;
}

// A copy with something done to it, then put over the original (tags, markers)
bool rewriteCopy(const QString &path, const std::function<bool(const QString &)> &change, QString *error)
{
    const QString tmp = workFile(path, QStringLiteral("tags"));
    if (!QFile::copy(path, tmp)) {
        if (error) *error = QObject::tr("There's no room for a copy of “%1”.").arg(QFileInfo(path).fileName());
        return false;
    }
    if (!change(tmp)) {
        QFile::remove(tmp);
        return false;
    }
    if (::rename(fsName(tmp).constData(), fsName(path).constData()) != 0) {
        QFile::remove(tmp);
        if (error) *error = QObject::tr("“%1” couldn't be changed.").arg(QFileInfo(path).fileName());
        return false;
    }
    return true;
}

// Tags and chapters onto a newly made file (copied from the old one, with new markers)
bool dress(const QString &fresh, const QVariantMap &tags, const Markers &markers, QString *error)
{
    if (!tags.isEmpty() && !Tags::write(fresh, tags, error)) return false;
    return Tags::writeChapters(fresh, markers, error);
}

// The kept stretches of `path` into a new file in the work folder; `actual` says where they really fell
bool render(const QString &path, const QString &out, const Media::Ranges &keep, const Preset &preset, const Markers &newMarkers,
            double newDuration, Media::Ranges *actual, const Progress &progress, QString *error)
{
    if (cutsByCopy(path)) {
        const Media::CopyResult c = Media::copyPackets(path, out, copyMuxer(path), keep, isMp4(path) ? newMarkers : Markers{}, newDuration,
                                                       Media::probe(path).duration);
        if (!c.ok) {
            QFile::remove(out);
            if (error) *error = c.error;
            return false;
        }
        *actual = c.actual;
        return true;
    }
    Media::TranscodeJob job;
    job.in = path;
    job.out = out;
    job.keep = keep;
    job.writer.preset = &preset;
    job.writer.part = false;
    job.writer.chapters = newMarkers;
    job.writer.duration = newDuration;
    job.progress = progress;
    const Media::TranscodeResult t = Media::transcode(job);
    if (!t.ok) {
        if (error) *error = t.error;
        return false;
    }
    *actual = keep;
    return true;
}

// For lossless files: the preset that keeps them as they are
const Preset &keepingPreset(const QString &path, const Preset &preset)
{
    if (cutsByCopy(path)) return preset;
    const QString e = QFileInfo(path).suffix().toLower();
    if (e == QLatin1String("flac")) return *presetById(QStringLiteral("lossless"));
    if (e == QLatin1String("wav")) return *presetById(QStringLiteral("wav"));
    return preset;
}

Markers markersIn(const Markers &markers, double from, double to, double shift)
{
    Markers out;
    for (const Marker &m : markers)
        if (m.time >= from && m.time < to) out << Marker{m.name, std::max(0.0, m.time - shift)};
    return out;
}
}

bool cutsByCopy(const QString &path)
{
    const QString e = QFileInfo(path).suffix().toLower();
    return e == QLatin1String("opus") || e == QLatin1String("ogg") || e == QLatin1String("oga") || e == QLatin1String("m4a")
           || e == QLatin1String("mp4") || e == QLatin1String("aac") || e == QLatin1String("mp3");
}

QString uniquePath(const QString &folder, const QString &base, const QString &ext)
{
    const QString dot = ext.isEmpty() ? QString() : u'.' + ext;
    QString p = folder + u'/' + base + dot;
    for (int n = 2; QFileInfo::exists(p) || QFileInfo::exists(partPathFor(p)); ++n) p = QStringLiteral("%1/%2 (%3)%4").arg(folder, base).arg(n).arg(dot);
    return p;
}

QString newRecordingName(const QDateTime &when)
{
    return QObject::tr("Recording %1 at %2").arg(when.toString(QStringLiteral("yyyy-MM-dd")), when.toString(QStringLiteral("HH.mm")));
}

Markers moveMarkers(const Markers &markers, const Media::Ranges &kept)
{
    Markers out;
    double offset = 0;
    for (const Media::Range &r : kept) {
        for (const Marker &m : markers)
            if (m.time >= r.from && m.time < r.to) out << Marker{m.name, offset + (m.time - r.from)};
        offset += std::max(0.0, r.to - r.from);
    }
    sortMarkers(out);
    return out;
}

Result finalize(const QString &part, const QString &finalPath, const Preset &preset, const Markers &markers, const QVariantMap &tags,
                double duration)
{
    Result r;
    const QString tmp = workFile(finalPath, QStringLiteral("saving"));
    // AAC's priming isn't written down in the fragmented .part: FFmpeg's encoder puts 1024 samples first
    const bool aac = preset.codec == Preset::Aac;
    const Media::CopyResult c = Media::copyPackets(part, tmp, FileWriter::muxerFor(preset, false), {}, aac ? markers : Markers{},
                                                   duration, duration, aac && Media::probe(part).container.startsWith(QLatin1String("mov")) ? 1024 : 0);
    if (!c.ok) {
        QFile::remove(tmp);
        r.error = c.error;
        return r;
    }
    QString why;
    if (!dress(tmp, tags, markers, &why)) {
        // The sound is safe; the tags missing isn't worth losing it over
        qWarning("zirah-recorder: %s", qPrintable(why));
    }
    QString target = finalPath;
    if (QFileInfo::exists(target)) {
        const QFileInfo fi(finalPath);
        target = uniquePath(fi.absolutePath(), fi.completeBaseName(), fi.suffix());
    }
    if (::rename(fsName(tmp).constData(), fsName(target).constData()) != 0) {
        QFile::remove(tmp);
        r.error = QObject::tr("The recording couldn't be saved as “%1”.").arg(QFileInfo(target).fileName());
        return r;
    }
    QFile::remove(part);
    r.ok = true;
    r.path = target;
    r.markers = markers;
    r.duration = Media::probe(target).duration;
    return r;
}

Result recover(const QString &part, const Preset *preset, const Markers &markers, const QVariantMap &tags)
{
    Result r;
    const Media::Info info = Media::probe(part);
    if (!info.ok) {
        r.error = info.error;
        return r;
    }
    const Preset &p = preset ? *preset : presetForStream(info.codec, info.channels, info.bitrate);
    QString finalPath = finalPathForPart(part);
    const QFileInfo fi(finalPath);
    if (QFileInfo::exists(finalPath)) finalPath = uniquePath(fi.absolutePath(), fi.completeBaseName(), fi.suffix());
    QVariantMap t = tags;
    if (!t.contains("title")) t.insert("title", QFileInfo(finalPath).completeBaseName());
    if (p.lossless()) {
        // A FLAC or WAV header written before the crash says nothing of the
        // length: decoded and written again, losslessly, it's right
        const QString tmp = workFile(finalPath, QStringLiteral("saving"));
        Media::TranscodeJob job;
        job.in = part;
        job.out = tmp;
        job.writer.preset = &p;
        job.writer.part = false;
        const Media::TranscodeResult tr = Media::transcode(job);
        if (!tr.ok) {
            r.error = tr.error;
            return r;
        }
        dress(tmp, t, markers, nullptr);
        if (::rename(fsName(tmp).constData(), fsName(finalPath).constData()) != 0) {
            QFile::remove(tmp);
            r.error = QObject::tr("The recording couldn't be saved.");
            return r;
        }
        QFile::remove(part);
        r.ok = true;
        r.path = finalPath;
        r.markers = markers;
        r.duration = Media::probe(finalPath).duration;
        return r;
    }
    return finalize(part, finalPath, p, markers, t, info.duration);
}

Result trim(const QString &path, double from, double to, const Markers &markers, const Preset &preset, const Progress &progress)
{
    Result r;
    if (!(to > from)) {
        r.error = QObject::tr("Choose a part to keep first.");
        return r;
    }
    const QVariantMap tags = Tags::read(path);
    const QString tmp = workFile(path, QStringLiteral("edit"));
    Media::Ranges actual;
    // Markers for MP4 are written by the muxer, so they're moved by the asked times first
    const Markers guess = moveMarkers(markers, {{from, to}});
    if (!render(path, tmp, {{from, to}}, keepingPreset(path, preset), guess, to - from, &actual, progress, &r.error)) return r;
    // MP4's chapters were written with the asked times: the index keeps the same
    r.markers = isMp4(path) ? guess : moveMarkers(markers, actual);
    if (!dress(tmp, tags, r.markers, &r.error) || !swapIn(path, tmp, &r.trashed, &r.error)) {
        QFile::remove(tmp);
        return r;
    }
    r.ok = true;
    r.path = path;
    r.duration = Media::probe(path).duration;
    return r;
}

Result cut(const QString &path, double from, double to, const Markers &markers, const Preset &preset, const Progress &progress)
{
    Result r;
    const Media::Info info = Media::probe(path);
    if (!info.ok) {
        r.error = info.error;
        return r;
    }
    if (!(to > from)) {
        r.error = QObject::tr("Choose a part to cut out first.");
        return r;
    }
    const double end = std::max(info.duration, to) + 1.0;   // past the end: everything after is kept
    const QVariantMap tags = Tags::read(path);
    const QString tmp = workFile(path, QStringLiteral("edit"));
    const Media::Ranges keep = {{0, from}, {to, end}};
    const Markers guess = moveMarkers(markers, keep);
    Media::Ranges actual;
    if (!render(path, tmp, keep, keepingPreset(path, preset), guess, info.duration - (to - from), &actual, progress, &r.error)) return r;
    r.markers = isMp4(path) ? guess : moveMarkers(markers, actual);
    if (!dress(tmp, tags, r.markers, &r.error) || !swapIn(path, tmp, &r.trashed, &r.error)) {
        QFile::remove(tmp);
        return r;
    }
    r.ok = true;
    r.path = path;
    r.duration = Media::probe(path).duration;
    return r;
}

Result split(const QString &path, double at, const Markers &markers, const Preset &preset, const Progress &progress)
{
    Result r;
    const Media::Info info = Media::probe(path);
    if (!info.ok) {
        r.error = info.error;
        return r;
    }
    if (at <= 0 || at >= info.duration) {
        r.error = QObject::tr("Choose where to split inside the recording.");
        return r;
    }
    const double end = info.duration + 1.0;
    const QVariantMap tags = Tags::read(path);
    const Preset &p = keepingPreset(path, preset);
    const QString tmp1 = workFile(path, QStringLiteral("edit")), tmp2 = workFile(path, QStringLiteral("edit"));
    Media::Ranges actual1, actual2;
    auto half = [&progress](double base) -> Progress {
        if (!progress) return {};
        return [progress, base](double f) { return progress(base + f / 2); };
    };
    if (!render(path, tmp1, {{0, at}}, p, markersIn(markers, 0, at, 0), at, &actual1, half(0), &r.error)) return r;
    if (!render(path, tmp2, {{at, end}}, p, markersIn(markers, at, end, at), info.duration - at, &actual2, half(0.5), &r.error)) {
        QFile::remove(tmp1);
        return r;
    }
    r.markers = isMp4(path) ? markersIn(markers, 0, at, 0) : moveMarkers(markers, actual1);
    r.markers2 = isMp4(path) ? markersIn(markers, at, end, at) : moveMarkers(markers, actual2);
    const QFileInfo fi(path);
    const QString name2 = fi.completeBaseName() + QObject::tr(" (part 2)");
    const QString path2 = uniquePath(fi.absolutePath(), name2, fi.suffix());
    QVariantMap tags2 = tags;
    tags2.insert("title", QFileInfo(path2).completeBaseName());
    if (!dress(tmp1, tags, r.markers, &r.error) || !dress(tmp2, tags2, r.markers2, &r.error)
        || ::rename(fsName(tmp2).constData(), fsName(path2).constData()) != 0) {
        QFile::remove(tmp1);
        QFile::remove(tmp2);
        if (r.error.isEmpty()) r.error = QObject::tr("The second part couldn't be saved.");
        return r;
    }
    if (!swapIn(path, tmp1, &r.trashed, &r.error)) {
        QFile::remove(tmp1);
        QFile::remove(path2);
        return r;
    }
    r.ok = true;
    r.path = path;
    r.path2 = path2;
    r.duration = Media::probe(path).duration;
    r.duration2 = Media::probe(path2).duration;
    return r;
}

Result rename(const QString &path, const QString &newName)
{
    Result r;
    const QString name = newName.trimmed();
    if (name.isEmpty() || name.contains(u'/') || name.startsWith(u'.')) {
        r.error = QObject::tr("A name can't be empty, start with a dot or have a “/” in it.");
        return r;
    }
    const QFileInfo fi(path);
    const QString target = fi.absolutePath() + u'/' + name + u'.' + fi.suffix();
    if (target == fi.absoluteFilePath()) {
        r.ok = true;
        r.path = path;
        return r;
    }
    if (QFileInfo::exists(target)) {
        r.error = QObject::tr("There's already a recording called “%1”.").arg(name);
        return r;
    }
    // A copy with the new title, under the new name; then the old one goes
    const QString tmp = workFile(target, QStringLiteral("rename"));
    if (!QFile::copy(path, tmp)) {
        r.error = QObject::tr("There's no room for a copy of “%1”.").arg(fi.fileName());
        return r;
    }
    if (!Tags::write(tmp, {{"title", name}}, &r.error) || ::link(fsName(tmp).constData(), fsName(target).constData()) != 0) {
        QFile::remove(tmp);
        if (r.error.isEmpty()) r.error = QObject::tr("There's already a recording called “%1”.").arg(name);
        return r;
    }
    QFile::remove(tmp);
    QFile::remove(path);
    r.ok = true;
    r.path = target;
    return r;
}

Result setTags(const QString &path, const QVariantMap &tags)
{
    Result r;
    r.ok = rewriteCopy(path, [&](const QString &tmp) { return Tags::write(tmp, tags, &r.error); }, &r.error);
    r.path = path;
    return r;
}

Result setMarkers(const QString &path, const Markers &markers, double duration)
{
    Result r;
    r.path = path;
    r.markers = markers;
    if (Tags::chaptersInComments(path)) {
        r.ok = rewriteCopy(path, [&](const QString &tmp) { return Tags::writeChapters(tmp, markers, &r.error); }, &r.error);
        return r;
    }
    if (isMp4(path)) {
        // MP4 chapters are part of the file's structure: copied into a new one
        const QVariantMap tags = Tags::read(path);
        const QString tmp = workFile(path, QStringLiteral("markers"));
        const Media::CopyResult c = Media::copyPackets(path, tmp, copyMuxer(path), {}, markers, duration);
        if (!c.ok || !Tags::write(tmp, tags, &r.error) || ::rename(fsName(tmp).constData(), fsName(path).constData()) != 0) {
            QFile::remove(tmp);
            if (r.error.isEmpty()) r.error = c.ok ? QObject::tr("The markers couldn't be saved.") : c.error;
            return r;
        }
    }
    // WAV: only the index keeps them
    r.ok = true;
    return r;
}

Result denoise(const QString &path, const Media::NoiseSettings &noise, const Markers &markers, const Preset &preset, const Progress &progress)
{
    Result r;
    const Media::Info info = Media::probe(path);
    if (!info.ok) {
        r.error = info.error;
        return r;
    }
    const QVariantMap tags = Tags::read(path);
    const QString tmp = workFile(path, QStringLiteral("edit"));
    Media::TranscodeJob job;
    job.in = path;
    job.out = tmp;
    job.writer.preset = &keepingPreset(path, preset);
    job.writer.part = false;
    job.writer.chapters = markers;
    job.writer.duration = info.duration;
    job.denoise = true;
    job.noise = noise;
    job.progress = progress;
    const Media::TranscodeResult t = Media::transcode(job);
    if (!t.ok) {
        r.error = t.error;
        return r;
    }
    if (!dress(tmp, tags, markers, &r.error) || !swapIn(path, tmp, &r.trashed, &r.error)) {
        QFile::remove(tmp);
        return r;
    }
    r.ok = true;
    r.path = path;
    r.markers = markers;
    r.duration = Media::probe(path).duration;
    return r;
}

Result restore(const QString &path, const QString &trashed)
{
    Result r;
    const QFileInfo t(trashed);
    if (!t.isFile()) {
        r.error = QObject::tr("The old version isn't in the Trash any more.");
        return r;
    }
    const QString info = Trash::folder() + QStringLiteral("/info/") + t.fileName() + QStringLiteral(".trashinfo");
    if (QFileInfo::exists(path)) {
        if (!swapIn(path, trashed, &r.trashed, &r.error)) return r;
    } else if (::rename(fsName(trashed).constData(), fsName(path).constData()) != 0) {
        r.error = QObject::tr("The old version couldn't be put back.");
        return r;
    }
    QFile::remove(info);
    r.ok = true;
    r.path = path;
    r.duration = Media::probe(path).duration;
    return r;
}

bool preview(const QString &path, const Media::NoiseSettings &noise, double at, double seconds, const QString &before,
             const QString &after, QString *error)
{
    const Preset *wav = presetById(QStringLiteral("wav"));
    for (int pass = 0; pass < 2; ++pass) {
        Media::TranscodeJob job;
        job.in = path;
        job.out = pass == 0 ? before : after;
        job.writer.preset = wav;
        job.writer.part = false;
        job.from = std::max(0.0, at);
        job.to = job.from + seconds;
        job.denoise = pass == 1;
        job.noise = noise;
        const Media::TranscodeResult t = Media::transcode(job);
        if (!t.ok) {
            if (error) *error = t.error;
            return false;
        }
    }
    return true;
}

Media::Range quietestStretch(const QByteArray &peaks, double seconds)
{
    const int pairs = int(peaks.size() / 2);
    const int w = std::max(1, int(std::lround(seconds / kPeakSeconds)));
    // Not the first and last quarter second (the click of starting and stopping)
    const int edge = int(0.25 / kPeakSeconds);
    if (pairs < w + 2 * edge) {
        if (pairs < w) return {-1, -1};
    }
    const int first = pairs >= w + 2 * edge ? edge : 0, last = pairs >= w + 2 * edge ? pairs - edge - w : pairs - w;
    const auto *p = reinterpret_cast<const qint8 *>(peaks.constData());
    auto span = [p](int i) { return int(p[2 * i + 1]) - int(p[2 * i]); };
    // A sliding sum of each 20 ms stretch's swing; pure digital silence
    // (nothing but zeros) isn't noise to learn from, so it's passed over
    long sum = 0;
    int zeros = 0;
    for (int i = first; i < first + w; ++i) { sum += span(i); zeros += span(i) == 0; }
    long best = std::numeric_limits<long>::max();
    int bestAt = -1;
    for (int i = first;; ++i) {
        if (zeros < w && sum < best) { best = sum; bestAt = i; }
        if (i >= last) break;
        sum += span(i + w) - span(i);
        zeros += (span(i + w) == 0) - (span(i) == 0);
    }
    if (bestAt < 0) return {-1, -1};
    return {bestAt * kPeakSeconds, (bestAt + w) * kPeakSeconds};
}
}
