#include "library.h"

#include "askopener.h"
#include "edits.h"
#include "media.h"
#include "opener.h"
#include "presets.h"
#include "tags.h"
#include "trash.h"

#include <QCollator>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QRegularExpression>
#include <QSaveFile>
#include <QUuid>
#include <QtConcurrent/QtConcurrentRun>

namespace Rec
{
namespace
{
constexpr int kThumbPairs = 120;

QByteArray thumbOf(const QByteArray &peaks)
{
    // The list's small waveform: each of 120 stretches by its peak and its average
    const int pairs = int(peaks.size() / 2);
    if (pairs == 0) return {};
    QByteArray out(kThumbPairs * 2, 0);
    const auto *p = reinterpret_cast<const qint8 *>(peaks.constData());
    for (int b = 0; b < kThumbPairs; ++b) {
        const int from = int(qint64(b) * pairs / kThumbPairs), to = std::max(from + 1, int(qint64(b + 1) * pairs / kThumbPairs));
        int hi = 0, n = 0;
        long sum = 0;
        for (int i = from; i < to && i < pairs; ++i) {
            const int v = std::max(std::abs(int(p[2 * i])), std::abs(int(p[2 * i + 1])));
            hi = std::max(hi, v);
            sum += v;
            ++n;
        }
        const int level = n > 0 ? int((0.4 * hi + 0.6 * double(sum) / n)) : 0;
        out[2 * b] = char(-level);
        out[2 * b + 1] = char(level);
    }
    return out;
}

// "Recording 2026-12-03 at 14.22" says when it was made
QDateTime dateFromName(const QString &name)
{
    static const QRegularExpression re(QStringLiteral("(\\d{4}-\\d{2}-\\d{2}) at (\\d{2})\\.(\\d{2})"));
    const auto m = re.match(name);
    if (!m.hasMatch()) return {};
    return QDateTime(QDate::fromString(m.captured(1), QStringLiteral("yyyy-MM-dd")), QTime(m.captured(2).toInt(), m.captured(3).toInt()));
}

QJsonObject toJson(const Entry &e)
{
    QJsonArray markers;
    for (const Marker &m : e.markers) markers.append(QJsonObject{{"name", m.name}, {"time", m.time}});
    return QJsonObject{{"size", e.size}, {"mtime", e.mtime}, {"recorded", e.recorded.toString(Qt::ISODate)},
                       {"duration", e.duration}, {"codec", e.codec}, {"channels", e.channels}, {"bits", e.bits},
                       {"bitrate", e.bitrate}, {"preset", e.preset}, {"markers", markers},
                       {"tags", QJsonObject::fromVariantMap(e.tags)}, {"peaks", e.peaksId}};
}

Entry fromJson(const QString &folder, const QString &fileName, const QJsonObject &o)
{
    Entry e;
    e.fileName = fileName;
    e.path = folder + u'/' + fileName;
    e.name = QFileInfo(fileName).completeBaseName();
    e.size = o.value("size").toInteger();
    e.mtime = o.value("mtime").toInteger();
    e.recorded = QDateTime::fromString(o.value("recorded").toString(), Qt::ISODate);
    e.duration = o.value("duration").toDouble();
    e.codec = o.value("codec").toString();
    e.channels = o.value("channels").toInt();
    e.bits = o.value("bits").toInt(16);
    e.bitrate = o.value("bitrate").toInteger();
    e.preset = o.value("preset").toString();
    for (const QJsonValue &v : o.value("markers").toArray())
        e.markers << Marker{v.toObject().value("name").toString(), v.toObject().value("time").toDouble()};
    e.tags = o.value("tags").toObject().toVariantMap();
    e.peaksId = o.value("peaks").toString();
    return e;
}
}

Recordings::Recordings(QObject *parent) : QAbstractListModel(parent)
{
    m_save.setSingleShot(true);
    m_save.setInterval(400);
    connect(&m_save, &QTimer::timeout, this, &Recordings::saveNow);
    loadIndex();
    rebuild();
}

Recordings *Recordings::instance()
{
    static Recordings *one = new Recordings;
    return one;
}

Recordings *Recordings::create(QQmlEngine *, QJSEngine *)
{
    QJSEngine::setObjectOwnership(instance(), QJSEngine::CppOwnership);
    return instance();
}

QString Recordings::folder() const
{
    return recordingsFolder();
}

QString Recordings::peaksFile(const QString &id) const
{
    return indexFolder() + QStringLiteral("/peaks/") + id + QStringLiteral(".bin");
}

void Recordings::loadIndex()
{
    QFile f(indexFolder() + QStringLiteral("/index.json"));
    if (!f.open(QIODevice::ReadOnly)) return;
    const QJsonObject all = QJsonDocument::fromJson(f.readAll()).object().value("recordings").toObject();
    const QString dir = recordingsFolder();
    for (auto it = all.begin(); it != all.end(); ++it) m_all.insert(it.key(), fromJson(dir, it.key(), it.value().toObject()));
}

void Recordings::scheduleSave()
{
    m_save.start();
}

void Recordings::saveNow()
{
    m_save.stop();
    if (m_demo) return;
    QDir().mkpath(indexFolder());
    QJsonObject all;
    for (const Entry &e : std::as_const(m_all)) all.insert(e.fileName, toJson(e));
    QSaveFile f(indexFolder() + QStringLiteral("/index.json"));
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(QJsonObject{{"version", 1}, {"recordings", all}}).toJson(QJsonDocument::Compact));
    f.commit();
}

void Recordings::storePeaks(Entry &e, const QByteArray &peaks)
{
    if (peaks.isEmpty()) return;
    if (m_demo) {
        m_demoPeaks.insert(e.fileName, peaks);
        m_thumbs.insert(e.fileName, thumbOf(peaks));
        return;
    }
    if (e.peaksId.isEmpty()) e.peaksId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QDir().mkpath(indexFolder() + QStringLiteral("/peaks"));
    QSaveFile f(peaksFile(e.peaksId));
    if (f.open(QIODevice::WriteOnly)) {
        f.write(qCompress(peaks, 9));
        f.commit();
    }
    m_thumbs.insert(e.fileName, thumbOf(peaks));
}

QByteArray Recordings::peaksOf(const QString &path) const
{
    if (m_demo) return m_demoPeaks.value(QFileInfo(path).fileName());
    const auto it = m_all.constFind(QFileInfo(path).fileName());
    if (it == m_all.cend() || it->peaksId.isEmpty()) return {};
    QFile f(peaksFile(it->peaksId));
    if (!f.open(QIODevice::ReadOnly)) return {};
    return qUncompress(f.readAll());
}

QByteArray Recordings::peaks(const QString &path) const
{
    return peaksOf(path);
}

Entry Recordings::readFile(const QString &path, QByteArray *peaks)
{
    const QFileInfo fi(path);
    Entry e;
    e.path = fi.absoluteFilePath();
    e.fileName = fi.fileName();
    e.name = fi.completeBaseName();
    e.size = fi.size();
    e.mtime = fi.lastModified().toMSecsSinceEpoch();
    const Media::Info info = Media::probe(path);
    e.duration = info.duration;
    e.codec = info.codec;
    e.channels = info.channels;
    e.bits = info.bits;
    e.bitrate = info.bitrate;
    e.markers = info.chapters;
    e.preset = presetForStream(info.codec, info.channels, info.bitrate).id;
    e.tags = Tags::read(path);
    e.recorded = dateFromName(e.name);
    if (!e.recorded.isValid()) {
        const QDateTime born = fi.birthTime();
        e.recorded = born.isValid() ? born : fi.lastModified();
    }
    if (peaks) {
        double decoded = 0;
        *peaks = Media::peaksOf(path, &decoded);
        if (decoded > 0) e.duration = decoded;
    }
    return e;
}

QStringList Recordings::scanFolder(bool *changed)
{
    // The folder's recordings against the index: gone ones dropped, new or
    // changed ones returned to be read
    const QString dir = recordingsFolder();
    QStringList toRead;
    QSet<QString> present;
    for (const QFileInfo &fi : QDir(dir).entryInfoList(QDir::Files | QDir::NoDotAndDotDot)) {
        if (!isRecordingFile(fi.fileName())) continue;
        present.insert(fi.fileName());
        const auto it = m_all.constFind(fi.fileName());
        if (it == m_all.cend() || it->size != fi.size() || it->mtime != fi.lastModified().toMSecsSinceEpoch()) toRead << fi.absoluteFilePath();
    }
    for (auto it = m_all.begin(); it != m_all.end();) {
        if (present.contains(it.key())) {
            ++it;
            continue;
        }
        if (!it->peaksId.isEmpty()) QFile::remove(peaksFile(it->peaksId));
        m_thumbs.remove(it.key());
        it = m_all.erase(it);
        *changed = true;
    }
    return toRead;
}

void Recordings::refresh()
{
    if (m_demo) return;
    bool changed = false;
    const QStringList toRead = scanFolder(&changed);
    if (changed) {
        rebuild();
        scheduleSave();
    }
    if (!toRead.isEmpty()) readInBackground(toRead);
}

void Recordings::refreshNow()
{
    bool changed = false;
    const QStringList toRead = scanFolder(&changed);
    for (const QString &p : toRead) {
        QByteArray peaks;
        took(readFile(p, &peaks), peaks);
    }
    rebuild();
    saveNow();
}

void Recordings::readInBackground(const QStringList &paths)
{
    if (++m_busy == 1) emit busyChanged();
    (void)QtConcurrent::run([this, paths] {
        for (const QString &p : paths) {
            QByteArray peaks;
            Entry e = readFile(p, &peaks);
            QMetaObject::invokeMethod(this, [this, e, peaks] { took(e, peaks); }, Qt::QueuedConnection);
        }
        QMetaObject::invokeMethod(this, [this] {
            if (--m_busy == 0) emit busyChanged();
        }, Qt::QueuedConnection);
    });
}

void Recordings::took(const Entry &read, const QByteArray &peaks)
{
    const QFileInfo fi(read.path);
    if (!fi.exists()) return;
    Entry e = read;
    // Markers and the preset the app knew stay (a copied-in file has none)
    if (const auto it = m_all.constFind(e.fileName); it != m_all.cend()) {
        if (e.markers.isEmpty()) e.markers = it->markers;
        if (!it->preset.isEmpty()) e.preset = it->preset;
        e.peaksId = it->peaksId;
        if (it->recorded.isValid()) e.recorded = it->recorded;
    }
    storePeaks(e, peaks);
    m_all.insert(e.fileName, e);
    rebuild();
    scheduleSave();
}

void Recordings::put(const Entry &given, const QByteArray &peaks)
{
    Entry e = given;
    const QFileInfo fi(e.path);
    e.fileName = fi.fileName();
    e.name = fi.completeBaseName();
    e.size = fi.size();
    e.mtime = fi.lastModified().toMSecsSinceEpoch();
    if (const auto it = m_all.constFind(e.fileName); it != m_all.cend() && e.peaksId.isEmpty()) e.peaksId = it->peaksId;
    if (!e.recorded.isValid()) e.recorded = dateFromName(e.name);
    if (!e.recorded.isValid()) e.recorded = fi.lastModified();
    if (peaks.isEmpty() && e.peaksId.isEmpty()) {
        QByteArray fresh = Media::peaksOf(e.path);
        storePeaks(e, fresh);
    } else {
        storePeaks(e, peaks);
    }
    m_all.insert(e.fileName, e);
    rebuild();
    scheduleSave();
}

void Recordings::forget(const QString &path)
{
    const QString name = QFileInfo(path).fileName();
    const auto it = m_all.find(name);
    if (it == m_all.end()) return;
    if (!it->peaksId.isEmpty()) QFile::remove(peaksFile(it->peaksId));
    m_thumbs.remove(name);
    m_all.erase(it);
    rebuild();
    scheduleSave();
}

void Recordings::moved(const QString &from, const Entry &entry)
{
    const QString old = QFileInfo(from).fileName();
    Entry e = entry;
    if (const auto it = m_all.constFind(old); it != m_all.cend()) {
        if (e.peaksId.isEmpty()) e.peaksId = it->peaksId;
        m_all.remove(old);
    }
    m_thumbs.remove(old);
    put(e, {});
}

std::optional<Entry> Recordings::entry(const QString &path) const
{
    const auto it = m_all.constFind(QFileInfo(path).fileName());
    if (it == m_all.cend()) return std::nullopt;
    return *it;
}

// ---- the list ------------------------------------------------------------------------------------

bool Recordings::matches(const Entry &e, const QStringList &words) const
{
    // Every word somewhere: the name, a tag or a marker's name
    QString hay = e.name;
    for (const QVariant &v : e.tags) hay += u'\n' + v.toString();
    for (const Marker &m : e.markers) hay += u'\n' + m.name;
    for (const QString &w : words)
        if (!hay.contains(w, Qt::CaseInsensitive)) return false;
    return true;
}

void Recordings::rebuild()
{
    const QStringList words = m_search.split(u' ', Qt::SkipEmptyParts);
    QList<const Entry *> shown;
    for (const Entry &e : std::as_const(m_all))
        if (words.isEmpty() || matches(e, words)) shown << &e;
    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    const QString by = m_sortBy;
    const bool up = m_ascending;
    std::stable_sort(shown.begin(), shown.end(), [&](const Entry *a, const Entry *b) {
        int c = 0;
        if (by == QLatin1String("name")) c = collator.compare(a->name, b->name);
        else if (by == QLatin1String("length")) c = a->duration < b->duration ? -1 : a->duration > b->duration ? 1 : 0;
        else if (by == QLatin1String("size")) c = a->size < b->size ? -1 : a->size > b->size ? 1 : 0;
        else c = a->recorded < b->recorded ? -1 : a->recorded > b->recorded ? 1 : 0;
        if (c == 0) c = collator.compare(a->name, b->name);
        return up ? c < 0 : c > 0;
    });
    const int before = count();
    beginResetModel();
    m_view.clear();
    for (const Entry *e : shown) m_view << e->fileName;
    endResetModel();
    if (count() != before) emit countChanged();
    emit changed();
}

QStringList Recordings::visiblePaths() const
{
    QStringList out;
    for (const QString &n : m_view) out << m_all.value(n).path;
    return out;
}

void Recordings::setSearch(const QString &s)
{
    if (s == m_search) return;
    m_search = s;
    rebuild();
    emit searchChanged();
}

void Recordings::setSortBy(const QString &s)
{
    static const QStringList ways = {"date", "name", "length", "size"};
    if (s == m_sortBy || !ways.contains(s)) return;
    m_sortBy = s;
    rebuild();
    emit sortChanged();
}

void Recordings::setAscending(bool on)
{
    if (on == m_ascending) return;
    m_ascending = on;
    rebuild();
    emit sortChanged();
}

qint64 Recordings::totalBytes() const
{
    qint64 sum = 0;
    for (const Entry &e : m_all) sum += e.size;
    return sum;
}

QString Recordings::totalText() const
{
    return sizeText(totalBytes());
}

double Recordings::totalSeconds() const
{
    double sum = 0;
    for (const Entry &e : m_all) sum += e.duration;
    return sum;
}

void Recordings::setDemo(const QList<Entry> &entries, const QList<QByteArray> &peaks)
{
    m_demo = true;
    m_all.clear();
    m_thumbs.clear();
    for (int i = 0; i < entries.size(); ++i) {
        Entry e = entries[i];
        if (e.fileName.isEmpty()) e.fileName = QFileInfo(e.path).fileName();
        if (e.name.isEmpty()) e.name = QFileInfo(e.path).completeBaseName();
        storePeaks(e, peaks.value(i));
        m_all.insert(e.fileName, e);
    }
    rebuild();
}

QString Recordings::groupLabel(const QDate &day)
{
    const QDate today = QDate::currentDate();
    if (day == today) return tr("Today");
    if (day == today.addDays(-1)) return tr("Yesterday");
    if (day > today.addDays(-8)) return tr("Last week");
    return QLocale().toString(day, QStringLiteral("MMMM yyyy"));
}

QString Recordings::dayLabel(const QDate &day)
{
    const QDate today = QDate::currentDate();
    if (day == today) return tr("Today");
    if (day == today.addDays(-1)) return tr("Yesterday");
    const QLocale l;
    return day.year() == today.year() ? l.toString(day, QStringLiteral("dddd d MMMM")) : l.toString(day, QStringLiteral("d MMMM yyyy"));
}

int Recordings::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : count();
}

QHash<int, QByteArray> Recordings::roleNames() const
{
    return {{PathRole, "path"}, {FileNameRole, "fileName"}, {NameRole, "name"}, {SizeRole, "size"}, {SizeTextRole, "sizeText"},
            {DurationRole, "duration"}, {DurationTextRole, "durationText"}, {RecordedRole, "recorded"}, {DayRole, "day"},
            {DayLabelRole, "dayLabel"}, {TimeTextRole, "timeText"}, {FormatRole, "format"}, {PresetRole, "preset"},
            {ChannelsRole, "channels"}, {MarkersRole, "markers"}, {MarkerCountRole, "markerCount"}, {TagsRole, "tags"},
            {ThumbRole, "thumb"}, {GroupRole, "group"}, {PresetNameRole, "presetName"}};
}

QVariant Recordings::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= count()) return {};
    const Entry &e = m_all[m_view.at(index.row())];
    switch (role) {
    case PathRole: return e.path;
    case FileNameRole: return e.fileName;
    case NameRole: return e.name;
    case SizeRole: return e.size;
    case SizeTextRole: return sizeText(e.size);
    case DurationRole: return e.duration;
    case DurationTextRole: return clockText(e.duration);
    case RecordedRole: return e.recorded;
    case DayRole: return e.recorded.date().toString(Qt::ISODate);
    case DayLabelRole: return dayLabel(e.recorded.date());
    case TimeTextRole: return QLocale().toString(e.recorded.time(), QLocale::ShortFormat);
    case FormatRole: return Media::formatLabel(e.codec);
    case PresetRole: return e.preset;
    case ChannelsRole: return e.channels;
    case MarkersRole: return markersToVariant(e.markers);
    case MarkerCountRole: return int(e.markers.size());
    case TagsRole: return e.tags;
    case GroupRole: return groupLabel(e.recorded.date());
    case PresetNameRole: {
        const Preset *p = presetById(e.preset);
        return p ? p->name : Media::formatLabel(e.codec);
    }
    case ThumbRole:
        if (!m_thumbs.contains(e.fileName)) m_thumbs.insert(e.fileName, thumbOf(peaksOf(e.path)));
        return m_thumbs.value(e.fileName);
    }
    return {};
}

QVariantMap Recordings::get(const QString &path) const
{
    const auto e = entry(path);
    if (!e) return {};
    return {{"path", e->path}, {"name", e->name}, {"fileName", e->fileName}, {"size", e->size}, {"duration", e->duration},
            {"recorded", e->recorded}, {"format", Media::formatLabel(e->codec)}, {"codec", e->codec}, {"channels", e->channels},
            {"preset", e->preset}, {"markers", markersToVariant(e->markers)}, {"tags", e->tags},
            {"group", groupLabel(e->recorded.date())}, {"dayLabel", dayLabel(e->recorded.date())}};
}

QVariantMap Recordings::at(int row) const
{
    if (row < 0 || row >= count()) return {};
    return get(m_all.value(m_view.at(row)).path);
}

int Recordings::indexOf(const QString &path) const
{
    return int(m_view.indexOf(QFileInfo(path).fileName()));
}

// ---- what the list does --------------------------------------------------------------------------

bool Recordings::remove(const QString &path)
{
    QString why;
    if (Trash::move(path, {}, &why).isEmpty()) {
        emit errorOccurred(why);
        return false;
    }
    forget(path);
    return true;
}

bool Recordings::share(const QStringList &paths)
{
    // Nearby Share takes the file and asks who to send it to. Through
    // zirah-open (its "share"): the recorder's AppArmor profile lets it start
    // nothing else. One file at a time, as the app shares one recording.
    if (paths.isEmpty()) return false;
    for (const QString &p : paths) {
        const QString why = zirah::askOpener({QStringLiteral("share"), p});
        if (!why.isEmpty()) {
            emit errorOccurred(why);
            return false;
        }
    }
    return true;
}

void Recordings::showInFiles(const QString &path)
{
    const QFileInfo info(path);
    const QString why = zirah::askOpener({QStringLiteral("folder"), info.absolutePath(), info.fileName()});
    if (!why.isEmpty()) emit errorOccurred(why);
}

bool Recordings::setMarkers(const QString &path, const QVariantList &list)
{
    auto e = entry(path);
    if (!e) return false;
    const Markers markers = markersFromVariant(list);
    const Edit::Result r = Edit::setMarkers(path, markers, e->duration);
    if (!r.ok) {
        emit errorOccurred(r.error);
        return false;
    }
    e->markers = markers;
    put(*e, {});
    return true;
}

bool Recordings::addMarker(const QString &path, double time, const QString &name)
{
    auto e = entry(path);
    if (!e) return false;
    QVariantList list = markersToVariant(e->markers);
    list << QVariantMap{{"name", name.isEmpty() ? nextMarkerName(e->markers) : name}, {"time", time}};
    return setMarkers(path, list);
}
}
