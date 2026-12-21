#include "basics.h"

#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <QStandardPaths>
#include <QVariantMap>

namespace Rec
{
QVariantList markersToVariant(const Markers &markers)
{
    QVariantList out;
    for (const Marker &m : markers) out << QVariantMap{{"name", m.name}, {"time", m.time}};
    return out;
}

Markers markersFromVariant(const QVariantList &list)
{
    Markers out;
    for (const QVariant &v : list) {
        const QVariantMap m = v.toMap();
        if (!m.contains("time")) continue;
        out << Marker{m.value("name").toString(), std::max(0.0, m.value("time").toDouble())};
    }
    sortMarkers(out);
    return out;
}

void sortMarkers(Markers &markers)
{
    std::stable_sort(markers.begin(), markers.end(), [](const Marker &a, const Marker &b) { return a.time < b.time; });
}

QString nextMarkerName(const Markers &markers)
{
    // One more than the highest "Marker N" so far, so names don't repeat after a delete
    int highest = 0;
    const QString word = QObject::tr("Marker");
    for (const Marker &m : markers) {
        if (!m.name.startsWith(word + u' ')) continue;
        bool ok = false;
        const int n = m.name.mid(word.size() + 1).toInt(&ok);
        if (ok) highest = std::max(highest, n);
    }
    return QStringLiteral("%1 %2").arg(word).arg(std::max(highest, int(markers.size())) + 1);
}

void PeakMaker::add(const float *samples, qint64 frames, int channels, QByteArray &out)
{
    for (qint64 i = 0; i < frames; ++i) {
        // Channels together: the waveform shows the recording as one
        float v = 0;
        for (int c = 0; c < channels; ++c) v += samples[i * channels + c];
        v /= float(std::max(1, channels));
        m_min = std::min(m_min, v);
        m_max = std::max(m_max, v);
        if (++m_count == kPeakFrames) {
            out.append(char(peakByte(m_min)));
            out.append(char(peakByte(m_max)));
            reset();
        }
    }
}

void PeakMaker::flush(QByteArray &out)
{
    if (m_count == 0) return;
    out.append(char(peakByte(m_min)));
    out.append(char(peakByte(m_max)));
    reset();
}

QString recordingsFolder()
{
    const QString dev = qEnvironmentVariable("ZIRAH_RECORDER_DIR");
    if (!dev.isEmpty()) return dev;
    QString music = QStandardPaths::writableLocation(QStandardPaths::MusicLocation);
    if (music.isEmpty()) music = QDir::homePath() + QStringLiteral("/Music");
    return music + QStringLiteral("/Recordings");
}

QString indexFolder()
{
    const QString dev = qEnvironmentVariable("ZIRAH_RECORDER_DATA");
    if (!dev.isEmpty()) return dev;
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/zirah/recorder");
}

QString inProgressFolder()
{
    return indexFolder() + QStringLiteral("/recording");
}

QString workFolder()
{
    return indexFolder() + QStringLiteral("/work");
}

QString cacheFolder()
{
    const QString dev = qEnvironmentVariable("ZIRAH_RECORDER_CACHE");
    if (!dev.isEmpty()) return dev;
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/zirah/recorder");
}

QString settingsFile()
{
    const QString dev = qEnvironmentVariable("ZIRAH_RECORDER_DATA");
    if (!dev.isEmpty()) return dev + QStringLiteral("/recorder.json");
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/recorder.json");
}

QString clockText(double s)
{
    if (s < 0 || !std::isfinite(s)) s = 0;
    const qint64 t = qint64(s);
    return t >= 3600 ? QStringLiteral("%1.%2.%3").arg(t / 3600).arg((t / 60) % 60, 2, 10, QLatin1Char('0')).arg(t % 60, 2, 10, QLatin1Char('0'))
                     : QStringLiteral("%1.%2").arg(t / 60, 2, 10, QLatin1Char('0')).arg(t % 60, 2, 10, QLatin1Char('0'));
}

QString chapterTime(double s)
{
    if (s < 0 || !std::isfinite(s)) s = 0;
    const qint64 ms = qint64(std::llround(s * 1000));
    return QStringLiteral("%1:%2:%3.%4")
        .arg(ms / 3600000, 2, 10, QLatin1Char('0'))
        .arg((ms / 60000) % 60, 2, 10, QLatin1Char('0'))
        .arg((ms / 1000) % 60, 2, 10, QLatin1Char('0'))
        .arg(ms % 1000, 3, 10, QLatin1Char('0'));
}

QString sizeText(qint64 bytes)
{
    return QLocale().formattedDataSize(std::max<qint64>(0, bytes), 1, QLocale::DataSizeSIFormat);
}

bool isRecordingFile(const QString &fileName)
{
    if (fileName.startsWith(u'.')) return false;
    const QString ext = QFileInfo(fileName).suffix().toLower();
    static const QStringList known = {"opus", "ogg", "oga", "flac", "m4a", "mp4", "aac", "wav", "mp3"};
    return known.contains(ext);
}

QString partPathFor(const QString &finalPath)
{
    return inProgressFolder() + u'/' + QFileInfo(finalPath).fileName() + QStringLiteral(".part");
}

QString finalPathForPart(const QString &partPath)
{
    QString name = QFileInfo(partPath).fileName();
    if (name.endsWith(QLatin1String(".part"))) name.chop(5);
    return recordingsFolder() + u'/' + name;
}

bool isPartFile(const QString &fileName)
{
    return fileName.endsWith(QLatin1String(".part")) && isRecordingFile(fileName.left(fileName.size() - 5));
}
}
