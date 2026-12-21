#include "quicklook.h"
#include "fileops.h"
#include "pdfpreview.h"
#include "folder.h"
#include "archives.h"
#include "officepeek.h"

#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QImage>
#include <QImageReader>
#include <QCache>
#include <QDateTime>
#include <QLocale>
#include <QMutex>
#include <QMimeDatabase>
#include <QStringDecoder>
#include <QUrl>
#include <QtConcurrent>
#include <memory>

namespace
{
constexpr qint64 kTextLimit = 192 * 1024;   // the start of a long text file

// An office file's pages, drawn from its words by Zirah Office's sealed
// reader (officepeek.h), kept for the last few files looked at
QImage officePage(const QString &path, int number, int width)
{
    static QMutex lock;
    static QCache<QString, QList<QImage>> kept(4);
    const QFileInfo fi(path);
    const QString key = path + u'|' + QString::number(fi.lastModified().toMSecsSinceEpoch());
    {
        QMutexLocker l(&lock);
        if (QList<QImage> *pages = kept.object(key)) return pages->value(number);
    }
    const officepeek::Result r = officepeek::run(QStringLiteral("pages"), path,
                                                 {QStringLiteral("--width"), QString::number(std::clamp(width, 600, 1600)), QStringLiteral("--pages"), QStringLiteral("40")}, 30000);
    QMutexLocker l(&lock);
    kept.insert(key, new QList<QImage>(r.pages));
    return r.pages.value(number);
}

// A PDF's page, from Zirah's safe reader (Files parses no PDF itself)
QImage renderPage(const QString &path, int number, int width)
{
    if (!officepeek::kindOf(path).isEmpty()) return officePage(path, number, width);
    return pdfpreview::page(path, number, width, true);
}

class PageResponse : public QQuickImageResponse
{
  public:
    PageResponse(const QString &path, int page, int width)
    {
        connect(&m_watch, &QFutureWatcher<QImage>::finished, this, [this] {
            m_image = m_watch.result();
            emit finished();
        });
        m_watch.setFuture(QtConcurrent::run([path, page, width] { return renderPage(path, page, width); }));
    }
    QQuickTextureFactory *textureFactory() const override { return QQuickTextureFactory::textureFactoryForImage(m_image); }

  private:
    QFutureWatcher<QImage> m_watch;
    QImage m_image;
};

/** Mostly letters, no NULs: shown as text */
bool looksLikeText(const QByteArray &head)
{
    if (head.isEmpty()) return true;
    if (head.contains('\0')) return false;
    int odd = 0;
    for (const char c : head) {
        const uchar u = uchar(c);
        if (u < 0x20 && c != '\n' && c != '\r' && c != '\t' && c != '\f') ++odd;
    }
    return odd * 50 < head.size();
}
}

QQuickImageResponse *PageProvider::requestImageResponse(const QString &id, const QSize &requestedSize)
{
    const int slash = id.indexOf('/');
    const int page = id.left(slash).toInt();
    const QString path = QUrl::fromPercentEncoding(id.mid(slash + 1).toUtf8());
    const int width = requestedSize.width() > 0 ? std::min(requestedSize.width(), 2400) : 1200;
    return new PageResponse(path, page, width);
}

// Pictures Files doesn't read itself: Quick Look shows them through Zirah
// Pictures' walled reader (image://thumb at 1600 px), never inside Files
static bool walledKind(const QString &mime)
{
    static const QStringList everyday{"image/jpeg", "image/png", "image/gif", "image/bmp", "image/webp", "image/x-icon", "image/vnd.microsoft.icon"};
    return mime.startsWith(QLatin1String("image/")) && !everyday.contains(mime) && mime != QLatin1String("image/svg+xml");
}

QVariantMap FileOps::peek(const QString &path) const
{
    const QFileInfo info(path);
    QVariantMap out{{"path", path}, {"name", info.fileName()}, {"exists", info.exists()}};
    if (!info.exists()) return out;
    static QMimeDatabase mimes;
    const QMimeType mime = mimes.mimeTypeForFile(info);   // by what's inside, not the name alone
    const QString name = mime.name();
    QString kind = "other";
    if (info.isDir()) kind = "folder";
    else if (name.startsWith("image/") && (QImageReader::supportedMimeTypes().contains(name.toUtf8()) || walledKind(name))) kind = "image";
    else if (name == QLatin1String("application/pdf")) kind = "pdf";
    else if (name.startsWith("video/")) kind = "video";
    else if (name.startsWith("audio/")) kind = "audio";
    out.insert("mime", mime.comment());
    out.insert("walled", kind == "image" && walledKind(name));
    out.insert("mtime", info.lastModified().toMSecsSinceEpoch());
    out.insert("modified", QLocale().toString(info.lastModified(), QLocale::ShortFormat));
    out.insert("sizeText", info.isDir() ? QString() : FolderModel::sizeText(info.size()));

    // Word, Excel, PowerPoint and OpenDocument files (zip files inside, but not
    // archives to unpack): what Zirah Office's sealed reader finds, and its pages
    if (kind == "other" && !info.isDir() && !officepeek::kindOf(path).isEmpty()) {
        const officepeek::Result r = officepeek::run(QStringLiteral("facts"), path, {}, 10000);
        if (r.ok && r.facts.value(QLatin1String("ok")).toBool()) {
            kind = "office";
            out.insert("office", r.facts.toVariantMap());
            out.insert("officeKind", officepeek::kindOf(path));
            out.insert("pages", r.facts.value(QLatin1String("pages")).toInt());
            out.insert("editor", QFileInfo::exists(QStringLiteral("/usr/lib/libreoffice/program/soffice")));
        }
    }
    if (kind == "other" && archives::isArchive(path)) {
        kind = "archive";
        out.insert("archive", archives::list(path, 400));
    }
    if (kind == "pdf") {
        const pdfpreview::Info pdf = pdfpreview::info(path);
        out.insert("pages", pdf.pages);
        if (!pdf.ok || pdf.pages < 1) kind = "other";   // locked, damaged, or one that stopped the reader
    }
    // Text: anything that reads as text (a script is shown, never run)
    if (kind == "other" && !info.isDir() && info.isReadable() && info.size() < 64LL * 1024 * 1024) {
        QFile f(path);
        if (f.open(QIODevice::ReadOnly)) {
            const QByteArray head = f.read(kTextLimit);
            if (mime.inherits("text/plain") || looksLikeText(head.left(8192))) {
                kind = "text";
                QStringDecoder utf8(QStringDecoder::Utf8);
                out.insert("text", QString(utf8(head)));
                out.insert("cut", info.size() > kTextLimit);
            }
        }
    }
    out.insert("kind", kind);
    return out;
}
