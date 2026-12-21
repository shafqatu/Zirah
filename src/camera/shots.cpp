#include "shots.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswscale/swscale.h>
}

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QImageReader>
#include <QLocale>
#include <QMutex>
#include <QStandardPaths>
#include <QUrl>

namespace Cam
{
namespace
{
QString folderOf(const char *env, QStandardPaths::StandardLocation where)
{
    if (const QString dev = qEnvironmentVariable(env); !dev.isEmpty()) return dev;
    return QStandardPaths::writableLocation(where) + QStringLiteral("/Camera");
}

QString lengthText(double s)
{
    const int t = int(s + 0.5);
    return t >= 3600 ? QStringLiteral("%1:%2:%3").arg(t / 3600).arg(t / 60 % 60, 2, 10, QLatin1Char('0')).arg(t % 60, 2, 10, QLatin1Char('0'))
                     : QStringLiteral("%1:%2").arg(t / 60).arg(t % 60, 2, 10, QLatin1Char('0'));
}

// Films' lengths, read once
QMutex g_lengthLock;
QHash<QString, QPair<qint64, double>> g_lengths;   // path → (modified, seconds)

double filmLength(const QFileInfo &f)
{
    {
        QMutexLocker l(&g_lengthLock);
        const auto it = g_lengths.constFind(f.filePath());
        if (it != g_lengths.cend() && it->first == f.lastModified().toMSecsSinceEpoch()) return it->second;
    }
    double s = 0;
    AVFormatContext *fmt = nullptr;
    if (avformat_open_input(&fmt, f.filePath().toLocal8Bit().constData(), nullptr, nullptr) == 0) {
        if (fmt->duration <= 0) avformat_find_stream_info(fmt, nullptr);
        if (fmt->duration > 0) s = double(fmt->duration) / AV_TIME_BASE;
        avformat_close_input(&fmt);
    }
    QMutexLocker l(&g_lengthLock);
    g_lengths.insert(f.filePath(), {f.lastModified().toMSecsSinceEpoch(), s});
    return s;
}
}

QString photosFolder() { return folderOf("ZIRAH_CAMERA_PICTURES", QStandardPaths::PicturesLocation); }
QString filmsFolder() { return folderOf("ZIRAH_CAMERA_VIDEOS", QStandardPaths::MoviesLocation); }
QString postersFolder()
{
    if (const QString dev = qEnvironmentVariable("ZIRAH_CAMERA_CACHE"); !dev.isEmpty()) return dev + QStringLiteral("/posters");
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/zirah-camera/posters");
}

QString newShotPath(bool film)
{
    const QString dir = film ? filmsFolder() : photosFolder();
    QDir().mkpath(dir);
    const QString stem = (film ? QStringLiteral("Video ") : QStringLiteral("Photo ")) + QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH.mm.ss"));
    const QString ext = film ? QStringLiteral(".webm") : QStringLiteral(".jpg");
    QString path = dir + u'/' + stem + ext;
    for (int n = 2; QFileInfo::exists(path); ++n) path = dir + u'/' + stem + QStringLiteral(" (%1)").arg(n) + ext;
    return path;
}

QImage filmPicture(const QString &path, double *seconds)
{
    QImage out;
    AVFormatContext *fmt = nullptr;
    if (avformat_open_input(&fmt, path.toLocal8Bit().constData(), nullptr, nullptr) != 0) return out;
    avformat_find_stream_info(fmt, nullptr);
    if (seconds) *seconds = fmt->duration > 0 ? double(fmt->duration) / AV_TIME_BASE : 0;
    const AVCodec *codec = nullptr;
    const int idx = av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, &codec, 0);
    if (idx >= 0 && codec) {
        AVCodecContext *dec = avcodec_alloc_context3(codec);
        avcodec_parameters_to_context(dec, fmt->streams[idx]->codecpar);
        if (avcodec_open2(dec, codec, nullptr) == 0) {
            AVPacket *pkt = av_packet_alloc();
            AVFrame *frame = av_frame_alloc();
            bool got = false;
            for (int n = 0; !got && n < 200 && av_read_frame(fmt, pkt) >= 0; ++n) {
                if (pkt->stream_index == idx && avcodec_send_packet(dec, pkt) == 0) got = avcodec_receive_frame(dec, frame) == 0;
                av_packet_unref(pkt);
            }
            if (!got && avcodec_send_packet(dec, nullptr) == 0) got = avcodec_receive_frame(dec, frame) == 0;
            if (got && frame->width > 0) {
                out = QImage(frame->width, frame->height, QImage::Format_RGB32);
                SwsContext *sws = sws_getContext(frame->width, frame->height, AVPixelFormat(frame->format), frame->width, frame->height,
                                                 AV_PIX_FMT_BGRA, SWS_BILINEAR, nullptr, nullptr, nullptr);
                uint8_t *dst[4] = {out.bits(), nullptr, nullptr, nullptr};
                int stride[4] = {int(out.bytesPerLine()), 0, 0, 0};
                if (sws) sws_scale(sws, frame->data, frame->linesize, 0, frame->height, dst, stride);
                else out = QImage();
                sws_freeContext(sws);
            }
            av_frame_free(&frame);
            av_packet_free(&pkt);
        }
        avcodec_free_context(&dec);
    }
    avformat_close_input(&fmt);
    return out;
}

Shots::Shots(QObject *parent) : QObject(parent)
{
    QDir().mkpath(photosFolder());
    QDir().mkpath(filmsFolder());
    m_watch.addPaths({photosFolder(), filmsFolder()});
    connect(&m_watch, &QFileSystemWatcher::directoryChanged, this, &Shots::refresh);
    refresh();
}

void Shots::setDemo(const QVariantList &today, const QVariantMap &last)
{
    m_demo = true;
    m_today = today;
    m_last = last;
    m_photos = m_films = 0;
    for (const QVariant &v : today) (v.toMap().value("video").toBool() ? m_films : m_photos)++;
    emit changed();
}

void Shots::refresh()
{
    if (m_demo) return;
    QFileInfoList all = QDir(photosFolder()).entryInfoList({QStringLiteral("*.jpg"), QStringLiteral("*.jpeg"), QStringLiteral("*.png")}, QDir::Files);
    all += QDir(filmsFolder()).entryInfoList({QStringLiteral("*.webm"), QStringLiteral("*.mkv")}, QDir::Files);
    std::sort(all.begin(), all.end(), [](const QFileInfo &a, const QFileInfo &b) { return a.lastModified() > b.lastModified(); });
    const QDate today = QDate::currentDate();
    QVariantList list;
    int photos = 0, films = 0;
    QVariantMap last;
    for (const QFileInfo &f : std::as_const(all)) {
        const bool video = f.suffix().compare(QLatin1String("webm"), Qt::CaseInsensitive) == 0 || f.suffix().compare(QLatin1String("mkv"), Qt::CaseInsensitive) == 0;
        const QDateTime when = f.lastModified();
        QVariantMap shot{{"path", f.filePath()}, {"name", f.fileName()}, {"video", video},
                         {"url", QStringLiteral("image://shots/") + QString::fromLatin1(QUrl::toPercentEncoding(f.filePath())) + QStringLiteral("?") + QString::number(when.toSecsSinceEpoch())},
                         {"time", QLocale().toString(when.time(), QLocale::ShortFormat)},
                         {"length", video ? lengthText(filmLength(f)) : QString()}};
        if (last.isEmpty()) {
            last = shot;
            last.insert("when", when.date() == today ? QLocale().toString(when.time(), QLocale::ShortFormat)
                                : when.date() == today.addDays(-1) ? tr("Yesterday") : QLocale().toString(when.date(), QLocale::ShortFormat));
        }
        if (when.date() != today) continue;
        (video ? films : photos)++;
        if (list.size() < 24) list << shot;
    }
    if (list != m_today || last != m_last || photos != m_photos || films != m_films) {
        m_today = list;
        m_last = last;
        m_photos = photos;
        m_films = films;
        emit changed();
    }
}

QImage ShotPictures::requestImage(const QString &id, QSize *size, const QSize &requested)
{
    const QString path = QUrl::fromPercentEncoding(id.section(u'?', 0, 0).toUtf8());
    const QSize want = requested.isValid() && !requested.isEmpty() ? requested : QSize(320, 180);
    QImage img;
    if (path.endsWith(QLatin1String(".webm"), Qt::CaseInsensitive) || path.endsWith(QLatin1String(".mkv"), Qt::CaseInsensitive)) {
        const QString poster = postersFolder() + u'/' + QFileInfo(path).completeBaseName() + QStringLiteral(".jpg");
        img = QImage(poster);
        if (img.isNull()) {
            img = filmPicture(path);
            if (!img.isNull()) {
                QDir().mkpath(postersFolder());
                img.scaled(640, 360, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation).save(poster, "JPEG", 85);
            }
        }
    } else {
        QImageReader r(path);
        r.setAutoTransform(true);
        const QSize full = r.size();
        if (full.isValid()) r.setScaledSize(full.scaled(want, Qt::KeepAspectRatioByExpanding));
        img = r.read();
    }
    if (!img.isNull()) img = img.scaled(want, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    if (size) *size = img.size();
    return img;
}
}
