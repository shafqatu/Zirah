#include "trimsession.h"
#include "ffmpegargs.h"
#include "recorder.h"

#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMimeData>
#include <QStandardPaths>
#include <cmath>

namespace {
// How many thumbnails ffmpeg makes at once
constexpr int kThumbJobs = 3;
constexpr int kThumbHeight = 96;   // the strip is 46 px high: sharp on 2× screens

QString extFor(const QString &format)
{
    return format == QLatin1String("gif") ? QStringLiteral("gif") : (format == QLatin1String("webm") ? QStringLiteral("webm") : QStringLiteral("mp4"));
}

double rate(const QString &fraction)
{
    const QStringList p = fraction.split('/');
    if (p.size() == 2 && p[1].toDouble() > 0) return p[0].toDouble() / p[1].toDouble();
    return fraction.toDouble();
}
}

TrimSession::TrimSession(QObject *parent)
    : QObject(parent)
{
}

TrimSession::~TrimSession()
{
    cancel();
    stopThumbnails();
    if (m_probe) { m_probe->kill(); m_probe->waitForFinished(1000); }
}

void TrimSession::stopThumbnails()
{
    ++m_thumbGeneration;
    for (const QPointer<QProcess> &p : std::as_const(m_thumbJobs)) {
        if (!p) continue;
        p->disconnect(this);
        p->kill();
        p->waitForFinished(1000);
        p->deleteLater();
    }
    m_thumbJobs.clear();
}

void TrimSession::setSource(const QString &source)
{
    const QString path = source.startsWith(QLatin1String("file:")) ? QUrl(source).toLocalFile() : source;
    if (path == m_source) return;
    m_source = path;
    emit sourceChanged();
    probe();
}

QString TrimSession::title() const
{
    return QFileInfo(m_source).completeBaseName();
}

QString TrimSession::formatNow() const
{
    return QFileInfo(m_source).suffix().toLower();
}

QString TrimSession::folderLabel() const
{
    return tr("Videos › Screen recordings");
}

void TrimSession::setThumbnailCount(int n)
{
    n = qBound(1, n, 40);
    if (n == m_thumbCount) return;
    m_thumbCount = n;
    if (m_ready) makeThumbnails();
    else emit thumbnailsChanged();
}

// ---- facts ------------------------------------------------------------------------

void TrimSession::probe()
{
    m_ready = false;
    m_problem.clear();
    m_thumbs.clear();
    if (m_probe) m_probe->kill();
    emit infoChanged();
    emit thumbnailsChanged();
    if (m_source.isEmpty()) return;

    const QVariantMap sound = Recorder::soundInfo(m_source);
    m_soundKnown = sound.value("known").toBool();
    m_mic = sound.value("mic").toBool();
    m_app = sound.value("app").toBool();
    m_stems = sound.value("stems").toString();

    auto *p = new QProcess(this);
    m_probe = p;
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus) {
        p->deleteLater();
        if (m_probe != p) return;
        const QJsonObject root = QJsonDocument::fromJson(p->readAllStandardOutput()).object();
        if (code != 0 || root.isEmpty()) {
            m_problem = tr("This file can't be read as a video.");
            emit infoChanged();
            return;
        }
        const QJsonObject format = root.value("format").toObject();
        m_duration = format.value("duration").toString().toDouble();
        m_fileSize = format.value("size").toString().toLongLong();
        m_hasAudio = false;
        m_videoSize = QSize();
        for (const QJsonValue &v : root.value("streams").toArray()) {
            const QJsonObject s = v.toObject();
            const QString type = s.value("codec_type").toString();
            if (type == QLatin1String("video") && m_videoSize.isEmpty()) {
                m_videoSize = QSize(s.value("width").toInt(), s.value("height").toInt());
                m_fps = rate(s.value("avg_frame_rate").toString());
                if (m_fps <= 0) m_fps = rate(s.value("r_frame_rate").toString());
            } else if (type == QLatin1String("audio")) {
                m_hasAudio = true;
            }
        }
        if (m_videoSize.isEmpty() || m_duration <= 0) {
            m_problem = tr("This file has no picture to show.");
            emit infoChanged();
            return;
        }
        m_ready = true;
        emit infoChanged();
        makeThumbnails();
    });
    p->start(QStringLiteral("ffprobe"), rec::ffmpeg::probe(m_source));
}

// ---- the frame strip ----------------------------------------------------------------

void TrimSession::makeThumbnails()
{
    stopThumbnails();
    m_thumbDir = std::make_unique<QTemporaryDir>(QDir::tempPath() + QStringLiteral("/zirah-trim-XXXXXX"));
    m_thumbs = QStringList(m_thumbCount, QString());
    m_thumbNext = 0;
    m_thumbRunning = 0;
    emit thumbnailsChanged();
    if (!m_thumbDir->isValid()) return;
    for (int i = 0; i < kThumbJobs; ++i) nextThumbnail();
}

void TrimSession::nextThumbnail()
{
    if (m_thumbNext >= m_thumbCount || !m_thumbDir) return;
    const int index = m_thumbNext++;
    // The middle of each slice of the recording
    const double at = (index + 0.5) * m_duration / m_thumbCount;
    const QString file = m_thumbDir->filePath(QStringLiteral("%1.jpg").arg(index, 2, 10, QLatin1Char('0')));
    const quint64 generation = m_thumbGeneration;
    auto *p = new QProcess(this);
    m_thumbJobs << p;
    ++m_thumbRunning;
    connect(p, &QProcess::finished, this, [this, p, index, file, generation](int code, QProcess::ExitStatus) {
        p->deleteLater();
        if (generation != m_thumbGeneration) return;
        m_thumbJobs.removeAll(p);
        --m_thumbRunning;
        if (code == 0 && QFileInfo::exists(file) && index < m_thumbs.size()) {
            m_thumbs[index] = QUrl::fromLocalFile(file).toString();
            emit thumbnailsChanged();
        }
        nextThumbnail();
    });
    p->start(QStringLiteral("ffmpeg"), rec::ffmpeg::thumbnail(m_source, at, kThumbHeight, file));
}

// ---- choices ------------------------------------------------------------------------

int TrimSession::soundFor(const QVariantMap &o) const
{
    using E = rec::ffmpeg::Export;
    if (!m_hasAudio || o.value("format").toString() == QLatin1String("gif")) return E::NoSound;
    const bool mic = o.value("mic", true).toBool(), app = o.value("app", true).toBool();
    if (separate()) {
        if (mic && app) return E::Recorded;
        if (mic) return E::MicOnly;
        if (app) return E::AppOnly;
        return E::NoSound;
    }
    // One track: it goes or stays as a whole, by the switch for what's in it.
    bool keep;
    if (m_soundKnown && (m_mic || m_app)) keep = (m_mic && mic) || (m_app && app);
    else keep = mic || app;
    return keep ? E::Recorded : E::NoSound;
}

bool TrimSession::unchanged(const QVariantMap &o) const
{
    if (!m_ready) return false;
    const double start = o.value("start", 0).toDouble(), end = o.value("end", m_duration).toDouble();
    const QString format = o.value("format", "mp4").toString();
    const bool sameFormat = extFor(format) == formatNow();
    const int sound = soundFor(o);
    const bool sameSound = m_hasAudio ? sound == rec::ffmpeg::Export::Recorded : true;
    return start < 0.05 && end > m_duration - 0.05 && sameFormat && sameSound
        && o.value("quality", "balanced").toString() == QLatin1String("balanced");
}

double TrimSession::estimate(const QVariantMap &o) const
{
    if (!m_ready || m_duration <= 0) return 0;
    const double start = o.value("start", 0).toDouble(), end = o.value("end", m_duration).toDouble();
    const double kept = qMax(0.0, end - start);
    const QString format = o.value("format", "mp4").toString();
    const QString quality = o.value("quality", "balanced").toString();
    if (unchanged(o)) return m_fileSize;
    if (format == QLatin1String("gif")) {
        // Roughly what palette GIFs of screen content come to per pixel and frame.
        static const QMap<QString, QPair<int, int>> look{{"smaller", {10, 640}}, {"balanced", {15, 960}}, {"best", {20, 1280}}};
        const auto [gifFps, gifWidth] = look.value(quality, {15, 960});
        const double scale = qMin(1.0, double(gifWidth) / qMax(1, m_videoSize.width()));
        const double pixels = m_videoSize.width() * scale * m_videoSize.height() * scale;
        return pixels * gifFps * kept * 0.035;
    }
    // The recording's own bytes per second, then the choice's share of it.
    const double audioRate = m_hasAudio ? 160000.0 / 8 : 0;
    double videoRate = qMax(0.0, m_fileSize / m_duration - audioRate);
    if (formatNow() == QLatin1String("webm") && format == QLatin1String("mp4")) videoRate /= 0.85;
    if (formatNow() != QLatin1String("webm") && format == QLatin1String("webm")) videoRate *= 0.85;
    const double q = quality == QLatin1String("smaller") ? 0.55 : (quality == QLatin1String("best") ? 1.9 : 1.0);
    const double a = soundFor(o) == rec::ffmpeg::Export::NoSound ? 0 : (format == QLatin1String("webm") ? 128000.0 / 8 : audioRate);
    return (videoRate * q + a) * kept;
}

// ---- save, copy, delete ---------------------------------------------------------------

void TrimSession::save(const QVariantMap &o)
{
    if (busy() || !m_ready) return;
    const QString folder = Recorder::recordingsFolder();
    QDir().mkpath(folder);
    if (unchanged(o) && QFileInfo(m_source).absolutePath() == QFileInfo(folder).absoluteFilePath()) {
        // It is already there, as it is.
        Recorder::dropStems(m_source);
        emit saved(m_source);
        return;
    }
    const QString ext = extFor(o.value("format").toString());
    QString out = folder + '/' + title() + '.' + ext;
    for (int n = 2; QFileInfo::exists(out) && QFileInfo(out).canonicalFilePath() != QFileInfo(m_source).canonicalFilePath(); ++n)
        out = folder + '/' + title() + QStringLiteral(" (%1).").arg(n) + ext;
    runExport(o, out, QStringLiteral("save"));
}

void TrimSession::copy(const QVariantMap &o)
{
    if (busy() || !m_ready) return;
    if (unchanged(o)) {
        putOnClipboard(m_source);
        emit copied(m_source);
        return;
    }
    // The edited copy lives in the cache until something else replaces it.
    const QString folder = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation)
                           + QStringLiteral("/zirah/screenshot/clips");
    QDir().mkpath(folder);
    runExport(o, folder + '/' + title() + '.' + extFor(o.value("format").toString()), QStringLiteral("copy"));
}

bool TrimSession::remove()
{
    if (busy()) cancel();
    if (!QFile::moveToTrash(m_source) && QFileInfo::exists(m_source)) {
        emit failed(tr("The recording couldn't be moved to the Trash."));
        return false;
    }
    Recorder::dropStems(m_source);
    emit removed();
    return true;
}

void TrimSession::cancel()
{
    if (!m_job) return;
    QProcess *p = m_job;
    m_job = nullptr;
    p->disconnect(this);
    p->kill();
    p->waitForFinished(2000);
    p->deleteLater();
    QFile::remove(m_jobTemp);
    m_jobKind.clear();
    emit busyChanged();
}

void TrimSession::runExport(const QVariantMap &o, const QString &output, const QString &kind)
{
    rec::ffmpeg::Export e;
    e.input = m_source;
    e.stems = m_stems;
    e.start = qBound(0.0, o.value("start", 0).toDouble(), m_duration);
    e.end = qBound(e.start, o.value("end", m_duration).toDouble(), m_duration);
    e.format = extFor(o.value("format").toString());
    e.quality = o.value("quality", "balanced").toString();
    e.sound = rec::ffmpeg::Export::Sound(soundFor(o));
    // Written under a hidden name first, so a failed or cancelled save
    // leaves nothing half-made behind.
    const QFileInfo fi(output);
    m_jobTemp = fi.absolutePath() + QStringLiteral("/.") + fi.completeBaseName() + QStringLiteral(".saving.") + fi.suffix();
    e.output = m_jobTemp;
    m_jobOutput = output;
    m_jobKind = kind;
    m_jobOptions = o;
    m_jobLength = qMax(0.1, e.end - e.start);
    m_progress = 0;

    m_job = new QProcess(this);
    QProcess *p = m_job;
    connect(p, &QProcess::readyReadStandardOutput, this, [this, p] {
        while (p->canReadLine()) {
            const QByteArray line = p->readLine().trimmed();
            bool ok = false;
            const double us = line.startsWith("out_time_us=") ? line.mid(12).toDouble(&ok) : 0;
            // Early lines say N/A; the bar only ever moves forward.
            if (ok && us > 0 && us / 1e6 / m_jobLength > m_progress) {
                m_progress = qMin(1.0, us / 1e6 / m_jobLength);
                emit progressChanged();
            }
        }
    });
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus status) {
        if (m_job != p) return;
        exportDone(status == QProcess::NormalExit && code == 0);
    });
    emit busyChanged();
    emit progressChanged();
    p->start(QStringLiteral("ffmpeg"), rec::ffmpeg::exportVideo(e));
}

void TrimSession::exportDone(bool ok)
{
    QProcess *p = m_job;
    m_job = nullptr;
    const QString err = QString::fromUtf8(p->readAllStandardError()).trimmed().split('\n').last();
    p->deleteLater();
    const QString kind = m_jobKind;
    m_jobKind.clear();
    emit busyChanged();
    if (!ok || QFileInfo(m_jobTemp).size() == 0) {
        QFile::remove(m_jobTemp);
        emit failed(err.isEmpty() ? tr("The video couldn't be made.") : tr("The video couldn't be made: %1").arg(err));
        return;
    }
    m_progress = 1;
    emit progressChanged();
    if (kind == QLatin1String("copy")) {
        QFile::remove(m_jobOutput);
        QFile::rename(m_jobTemp, m_jobOutput);
        putOnClipboard(m_jobOutput);
        emit copied(m_jobOutput);
        return;
    }
    // Save: the recording as it was goes to the Trash, the new file takes its place.
    const QString recordings = QFileInfo(Recorder::recordingsFolder()).absoluteFilePath();
    const QString original = m_source;
    if (QFileInfo(original).absolutePath() == recordings) QFile::moveToTrash(original);
    QFile::remove(m_jobOutput);
    if (!QFile::rename(m_jobTemp, m_jobOutput)) {
        emit failed(tr("The video couldn't be saved in %1.").arg(folderLabel()));
        return;
    }
    Recorder::dropStems(original);
    emit saved(m_jobOutput);
}

void TrimSession::putOnClipboard(const QString &path)
{
    // Like Files' Copy: a file list, and the form other file managers read.
    const QUrl url = QUrl::fromLocalFile(QFileInfo(path).absoluteFilePath());
    auto *data = new QMimeData;
    data->setUrls({url});
    data->setData(QStringLiteral("x-special/gnome-copied-files"), QByteArray("copy\n") + url.toEncoded());
    QGuiApplication::clipboard()->setMimeData(data);
}

// ---- text -------------------------------------------------------------------------------

QString TrimSession::clock(double seconds) const
{
    const int s = qMax(0, int(std::floor(seconds + 0.0001)));
    if (s >= 3600) return QStringLiteral("%1:%2:%3").arg(s / 3600).arg(s / 60 % 60, 2, 10, QLatin1Char('0')).arg(s % 60, 2, 10, QLatin1Char('0'));
    return QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
}

QString TrimSession::sizeText(double bytes) const
{
    if (bytes < 1e6) return tr("%1 KB").arg(qMax(1, int(std::round(bytes / 1e3))));
    if (bytes < 1e9) return tr("%1 MB").arg(bytes < 1e7 ? QString::number(bytes / 1e6, 'f', 1) : QString::number(int(std::round(bytes / 1e6))));
    return tr("%1 GB").arg(QString::number(bytes / 1e9, 'f', 1));
}
