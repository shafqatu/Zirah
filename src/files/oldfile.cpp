#include "oldfile.h"

#include "officepeek.h"
#include "pdfpreview.h"
#include "thumbnails.h"
#include "versionsclient.h"

#include <QCache>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QLocale>
#include <QMimeDatabase>
#include <QMutex>
#include <QPainter>
#include <QProcess>
#include <QRunnable>
#include <QSet>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QStringDecoder>
#include <QUrl>
#include <QWaitCondition>

#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <sys/sendfile.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>

namespace oldfile
{
namespace
{
constexpr qint64 kTextMost = 3 * 1024 * 1024;   // of a long text; past it only the start is compared

QString tr(const char *text) { return QCoreApplication::translate("OlderVersions", text); }

QString root() { return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QLatin1String("/zirah/versions"); }
QString mine() { return root() + u'/' + QString::number(QCoreApplication::applicationPid()); }

/** One thread makes a thing, others that want it too wait for it. */
struct Turns
{
    QMutex lock;
    QWaitCondition over;
    QSet<QString> making;
    void take(const QString &what)   // (with the lock held)
    {
        while (making.contains(what)) over.wait(&lock);
        making.insert(what);
    }
    void give(const QString &what)
    {
        making.remove(what);
        over.wakeAll();
    }
};

bool copyAll(int from, int to)
{
    struct stat st{};
    if (::fstat(from, &st) != 0) return false;
    off_t done = 0;
    while (done < st.st_size) {
        const ssize_t n = ::copy_file_range(from, &done, to, nullptr, size_t(st.st_size - done), 0);
        if (n > 0) continue;
        if (n == 0) break;
        if (errno == EINTR) continue;
        break;   // (another disk, or a descriptor it can't: the plain way)
    }
    if (done >= st.st_size) return true;
    if (::lseek(from, done, SEEK_SET) < 0) return false;
    QByteArray buffer(1 << 20, Qt::Uninitialized);
    for (;;) {
        const ssize_t n = ::read(from, buffer.data(), size_t(buffer.size()));
        if (n == 0) return true;
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        for (ssize_t at = 0; at < n;) {
            const ssize_t w = ::write(to, buffer.constData() + at, size_t(n - at));
            if (w < 0 && errno == EINTR) continue;
            if (w <= 0) return false;
            at += w;
        }
    }
}

bool privateFolder(const QString &path)
{
    if (!QDir().mkpath(path)) return false;
    QFile::setPermissions(root(), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    return true;
}

/** `fill` writes the bytes to a file that then gets its name: never half a copy. */
QString make(const QString &folder, const QString &name, const std::function<bool(int)> &fill)
{
    const QString path = folder + u'/' + name;
    if (QFileInfo::exists(path)) return path;
    if (!privateFolder(folder)) return {};
    const QByteArray part = QFile::encodeName(folder + QLatin1String("/.part"));
    const int fd = ::open(part.constData(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) return {};
    const bool ok = fill(fd) && ::fchmod(fd, 0400) == 0;
    ::close(fd);
    if (ok && ::rename(part.constData(), QFile::encodeName(path).constData()) == 0) return path;
    ::unlink(part.constData());
    return {};
}

QString decoded(const QByteArray &bytes)
{
    if (const auto marked = QStringConverter::encodingForData(bytes); marked && *marked != QStringConverter::Utf8) return QStringDecoder(*marked)(bytes);
    QStringDecoder utf8(QStringDecoder::Utf8);
    const QString text = utf8(bytes);
    return utf8.hasError() ? QString::fromLatin1(bytes) : text;
}

bool looksLikeText(const QByteArray &head)
{
    if (QStringConverter::encodingForData(head)) return true;
    if (head.contains('\0')) return false;
    const auto odd = std::count_if(head.cbegin(), head.cend(), [](char c) { return uchar(c) < 0x20 && c != '\n' && c != '\r' && c != '\t' && c != '\f'; });
    return odd * 50 <= head.size();
}

Content read(const Source &source)
{
    Content c;
    const QString path = bytesOf(source);
    const QFileInfo info(path);
    if (path.isEmpty() || !info.exists()) {
        c.kind.clear();
        return c;
    }
    c.size = info.size();
    if (!officepeek::kindOf(path).isEmpty()) {
        const officepeek::Result r = officepeek::run(QStringLiteral("words"), path, {}, 30000);
        if (!r.ok || !r.facts.value(QLatin1String("ok")).toBool() || r.facts.value(QLatin1String("locked")).toBool() || r.facts.value(QLatin1String("legacy")).toBool()) return c;
        if (r.facts.value(QLatin1String("kind")).toString() == QLatin1String("sheet")) {
            c.kind = QStringLiteral("sheet");
            for (const QJsonValue &s : r.facts.value(QLatin1String("sheets")).toArray()) {
                versions::Sheet sheet{s[QLatin1String("name")].toString(), {}};
                for (const QJsonValue &row : s[QLatin1String("rows")].toArray()) {
                    QStringList cells;
                    for (const QJsonValue &cell : row.toArray()) cells += cell.toString();
                    sheet.rows += cells;
                }
                c.sheets += sheet;
            }
            return c;
        }
        c.kind = QStringLiteral("text");
        for (const QJsonValue &b : r.facts.value(QLatin1String("blocks")).toArray()) {
            const QString kind = b[QLatin1String("k")].toString();
            if (kind == QLatin1String("picture")) {
                c.blocks += {kind, 1, QString()};
            } else if (kind == QLatin1String("table")) {
                for (const QJsonValue &row : b[QLatin1String("rows")].toArray()) {
                    QStringList cells;
                    for (const QJsonValue &cell : row.toArray()) cells += cell.toString();
                    c.blocks += {QStringLiteral("row"), 1, cells.join(QLatin1String("  ·  "))};
                }
            } else {
                c.blocks += {kind, b[QLatin1String("l")].toInt(1), b[QLatin1String("t")].toString()};
            }
        }
        return c;
    }
    static const QMimeDatabase mimes;
    const QMimeType mime = mimes.mimeTypeForFile(path);
    if (mime.name() == QLatin1String("application/pdf")) {
        const pdfpreview::Info pdf = pdfpreview::info(path);
        if (!pdf.ok || pdf.pages < 1) return c;
        c.kind = QStringLiteral("pdf");
        c.pages = pdf.pages;
        c.small = pdfpreview::page(path, 0, 192, false);
        return c;
    }
    if (mime.name().startsWith(QLatin1String("image/"))) {
        c.small = drawPreview(path, 192);
        if (c.small.isNull()) return c;
        c.kind = QStringLiteral("picture");
        c.small = c.small.convertToFormat(QImage::Format_ARGB32_Premultiplied);
        c.pixels = QImageReader(path).size();   // (the size alone; not valid for the kinds Files doesn't read)
        return c;
    }
    // Zirah's own files (a board, a workflow) are text only to a program
    if (mime.name().startsWith(QLatin1String("application/x-zirah-"))) return c;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return c;
    const QByteArray bytes = f.read(kTextMost);
    if (!mime.inherits(QStringLiteral("text/plain")) && !looksLikeText(bytes.left(8192))) return c;
    if (!looksLikeText(bytes.left(8192))) return c;
    const QString text = decoded(bytes);
    c.cut = info.size() > kTextMost;
    const QString suffix = info.suffix().toLower();
    if (suffix == QLatin1String("csv") || suffix == QLatin1String("tsv")) {
        c.kind = QStringLiteral("sheet");
        const QString first = text.left(text.indexOf(u'\n'));
        const QChar between = suffix == QLatin1String("tsv") ? u'\t' : first.count(u';') > first.count(u',') ? u';' : u',';
        c.sheets += versions::sheetOf(text, between);
        return c;
    }
    c.kind = QStringLiteral("text");
    c.blocks = versions::linesOf(text);
    static const QStringList writing{"txt", "md", "markdown", "text", "log", "rst", ""};
    c.code = !writing.contains(suffix) || suffix == QLatin1String("log");
    return c;
}

QString many(qsizetype n, const char *one, const char *more) { return n == 1 ? tr(one) : tr(more).arg(QLocale().toString(n)); }

QString sizeText(qint64 bytes) { return QLocale().formattedDataSize(bytes, 1, QLocale::DataSizeSIFormat); }

void sayText(Change &c)
{
    const int gone = c.text.gone, came = c.text.came;
    const QString went = many(gone, "1 word that’s gone now", "%1 words that are gone now"), added = many(came, "1 word", "%1 words");
    c.same = c.text.same();
    if (c.same) c.summary = tr("The same words as now.");
    else if (gone && came) c.summary = tr("Has %1. %2 came since.").arg(went, added);
    else if (gone) c.summary = tr("Has %1.").arg(went);
    else c.summary = tr("%1 came since.").arg(added);
    c.brief = gone ? many(gone, "1 word gone since", "%1 words gone since") : came ? tr("Text added since") : tr("The same words");
    if (c.cut) c.summary += u' ' + tr("It’s a long file: only its start is compared.");
}

void saySheets(Change &c)
{
    int changed = 0;
    for (const versions::SheetChange &s : std::as_const(c.sheets)) changed += s.changed;
    c.same = changed == 0;
    c.summary = changed ? many(changed, "1 cell is different now.", "%1 cells are different now.") : tr("The same cells as now.");
    c.brief = changed ? many(changed, "1 cell changed since", "%1 cells changed since") : tr("The same cells");
    if (c.cut) c.summary += u' ' + tr("It’s a long file: only its start is compared.");
}

// How much of a picture looks different, 0 to 1
double differing(const QImage &a, const QImage &b)
{
    const QSize size(96, 96);
    const QImage x = a.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
    const QImage y = b.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
    int n = 0;
    for (int row = 0; row < size.height(); ++row) {
        const QRgb *p = reinterpret_cast<const QRgb *>(x.constScanLine(row)), *q = reinterpret_cast<const QRgb *>(y.constScanLine(row));
        for (int i = 0; i < size.width(); ++i)
            if (std::abs(qRed(p[i]) - qRed(q[i])) + std::abs(qGreen(p[i]) - qGreen(q[i])) + std::abs(qBlue(p[i]) - qBlue(q[i])) > 30) ++n;
    }
    return double(n) / (size.width() * size.height());
}

void sayPicture(Change &c, const Content &then, const Content &now)
{
    const double part = differing(then.small, now.small);
    if (part < 0.0015) c.summary = tr("Looks the same as now."), c.brief = tr("Looks the same");
    else if (part < 0.12) c.summary = tr("A small part of it is different now."), c.brief = tr("A small part changed since");
    else if (part < 0.4) c.summary = tr("Part of it is different now."), c.brief = tr("Part of it changed since");
    else if (part < 0.75) c.summary = tr("About half of it is different now."), c.brief = tr("About half changed since");
    else c.summary = tr("Most of it is different now."), c.brief = tr("Most of it changed since");
    const bool sized = then.pixels.isValid() && now.pixels.isValid() && then.pixels != now.pixels;
    if (sized) {
        c.summary += u' ' + tr("It was %1 × %2 then, and is %3 × %4 now.").arg(then.pixels.width()).arg(then.pixels.height()).arg(now.pixels.width()).arg(now.pixels.height());
        if (part < 0.0015) c.brief = tr("%1 × %2 then").arg(then.pixels.width()).arg(then.pixels.height());
    }
    c.same = part < 0.0015 && !sized;
}

QString sizeSince(qint64 then, qint64 now)
{
    if (then == now) return tr("%1, the same size as now.").arg(sizeText(then));
    return (then > now ? tr("%1, %2 bigger than now.") : tr("%1, %2 smaller than now.")).arg(sizeText(then), sizeText(std::abs(then - now)));
}

class Little : public QQuickImageResponse, public QRunnable
{
  public:
    Little(Source source, double full, bool ink, const QSize &size) : m_source(std::move(source)), m_full(full), m_ink(ink), m_size(size) { setAutoDelete(false); }
    QQuickTextureFactory *textureFactory() const override { return QQuickTextureFactory::textureFactoryForImage(m_image); }
    void run() override;

  private:
    Source m_source;
    double m_full;
    bool m_ink;
    QSize m_size;
    QImage m_image;
};

void Little::run()
{
    const auto c = contentOf(m_source);
    const QSize size = m_size.isValid() && m_size.width() > 4 ? m_size : QSize(96, 120);
    QImage page(size, QImage::Format_ARGB32_Premultiplied);
    page.fill(Qt::transparent);
    QPainter p(&page);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(size.width() / 48.0, size.height() / 60.0);
    const QColor dark = m_ink ? QColor(Qt::black) : QColor(0x1b, 0x2a, 0x44), gray = m_ink ? QColor(0x55, 0x55, 0x55) : QColor(0x6b, 0x76, 0x86);
    if (c->kind == QLatin1String("text")) {
        // A line here for about thirty characters there: the page's shape, as far as it fits
        double y = 7;
        for (const versions::Block &b : c->blocks) {
            if (y > 55) break;
            if (b.kind == QLatin1String("picture")) {
                p.fillRect(QRectF(6, y, 36, 13), m_ink ? QColor(0xc8, 0xc8, 0xc8) : QColor(0xa9, 0xbd, 0xd6));
                y += 15.5;
            } else if (b.text.trimmed().isEmpty()) {
                y += 2.6;
            } else if (b.kind == QLatin1String("title") || b.kind == QLatin1String("head") || (b.kind == QLatin1String("line") && b.text.startsWith(u'#'))) {
                p.fillRect(QRectF(6, y, std::min(36.0, b.text.size() * 1.6), 3.4), dark);
                y += 7.5;
            } else {
                const double in = b.kind == QLatin1String("item") ? 4 : b.kind == QLatin1String("line") ? std::min<double>(16, double(std::find_if(b.text.cbegin(), b.text.cend(), [](QChar ch) { return !ch.isSpace(); }) - b.text.cbegin())) : 0;
                if (b.kind == QLatin1String("item")) p.fillRect(QRectF(6, y, 2, 2), gray);
                for (qsizetype n = b.text.size(); n > 0 && y <= 56; n -= 30) {
                    p.fillRect(QRectF(6 + in, y, std::clamp(double(n) * 1.2, 4.0, 36.0 - in), 2), gray);
                    y += 3.7;
                }
                y += b.kind == QLatin1String("line") ? 0.2 : 1.6;
            }
        }
    } else if (c->kind == QLatin1String("sheet")) {
        const auto rows = c->sheets.isEmpty() ? QList<QStringList>() : c->sheets.first().rows;
        qsizetype cols = 1;
        for (const QStringList &r : rows.mid(0, 6)) cols = std::max(cols, r.size());
        cols = std::clamp<qsizetype>(cols, 1, 5);
        const double wide = 38.0 / double(cols);
        p.fillRect(QRectF(5, 8, 38, 5), m_ink ? dark : QColor(0x3a, 0x6b, 0x52));
        p.setRenderHint(QPainter::Antialiasing, false);
        for (int y = 0; y < 5; ++y)
            for (int x = 0; x < cols; ++x) {
                const QRectF cell(5 + x * wide, 16 + y * 8, wide - 1, 6.4);
                if (!rows.value(y + 1).value(x).isEmpty()) p.fillRect(cell, m_ink ? QColor(0xc8, 0xc8, 0xc8) : QColor(0xa9, 0xcd, 0xb8));
                p.setPen(QPen(m_ink ? gray : QColor(0xa9, 0xb4, 0xbf), 0.7));
                p.drawRect(cell);
            }
    } else if (!c->small.isNull()) {
        const QSizeF s = QSizeF(c->small.size()).scaled(QSizeF(48, 60), Qt::KeepAspectRatioByExpanding);
        p.drawImage(QRectF((48 - s.width()) / 2, c->kind == QLatin1String("pdf") ? 0 : (60 - s.height()) / 2, s.width(), s.height()), c->small);
    } else {
        const double h = std::clamp(m_full, 0.04, 1.0) * 44;
        p.fillRect(QRectF(13, 53 - h, 22, h), m_ink ? gray : QColor(0x8a, 0x94, 0xa6));
    }
    p.end();
    m_image = page;
    emit finished();
}
}

QThreadPool *pool()
{
    static QThreadPool *threads = [] {
        auto *p = new QThreadPool;
        p->setMaxThreadCount(2);
        return p;
    }();
    return threads;
}

QString bytesOf(const Source &source)
{
    if (source.key == QLatin1String("now")) return source.path;
    const QString name = QFileInfo(source.path).fileName();
    // (a backup's number is the same for every file in it)
    const QString folder = mine() + u'/' + source.key + (source.key.startsWith(u'b') ? u'-' + QString::number(qHash(source.path, 0), 16) : QString());
    static Turns turns;
    QMutexLocker lock(&turns.lock);
    turns.take(folder);
    lock.unlock();
    QString path;
    if (source.key.startsWith(u'v')) {
        path = make(folder, name, [&](int to) {
            const int from = VersionsClient::open(source.path, source.key.mid(1).toLongLong());
            if (from < 0) return false;
            struct stat st{};
            const bool room = ::fstat(from, &st) == 0 && QStorageInfo(folder).bytesAvailable() > st.st_size * 2;
            const bool ok = room && copyAll(from, to);
            ::close(from);
            return ok;
        });
    } else if (source.key.startsWith(u'b')) {
        path = make(folder, name, [&](int to) {
            QProcess p;
            p.setStandardErrorFile(QProcess::nullDevice());
            p.start(QStringLiteral("zirah-backup"), {QStringLiteral("restic"), QStringLiteral("dump"), source.key.mid(1), source.path});
            if (!p.waitForStarted(5000)) return false;
            while (p.waitForReadyRead(120000)) {
                const QByteArray part = p.readAll();
                if (::write(to, part.constData(), size_t(part.size())) != part.size()) {
                    p.kill();
                    break;
                }
            }
            if (p.state() != QProcess::NotRunning) p.waitForFinished(5000);
            const QByteArray rest = p.readAll();
            return ::write(to, rest.constData(), size_t(rest.size())) == rest.size() && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
        });
    }
    lock.relock();
    turns.give(folder);
    return path;
}

void clear()
{
    QDir(mine()).removeRecursively();
}

void tidy()
{
    for (const QFileInfo &f : QDir(root()).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        bool number = false;
        const int pid = f.fileName().toInt(&number);
        if (number && (pid == QCoreApplication::applicationPid() || ::kill(pid, 0) != 0)) QDir(f.filePath()).removeRecursively();
        else if (f.fileName() == QLatin1String("look"))
            for (const QFileInfo &one : QDir(f.filePath()).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
                if (one.lastModified().daysTo(QDateTime::currentDateTime()) >= 2) QDir(one.filePath()).removeRecursively();
    }
}

QString lookFolder(const Source &source)
{
    return root() + QLatin1String("/look/") + source.key + u'-' + QString::number(qHash(source.path, 0), 16);
}

std::shared_ptr<const Content> contentOf(const Source &source)
{
    static Turns turns;
    static QCache<QString, std::shared_ptr<const Content>> kept(48 * 1024);   // in KB
    const QString name = source.name();
    QMutexLocker lock(&turns.lock);
    turns.take(name);
    if (const auto *found = kept.object(name)) {
        const auto content = *found;
        turns.give(name);
        return content;
    }
    lock.unlock();
    const auto content = std::make_shared<const Content>(read(source));
    qsizetype weight = 4096 + content->small.sizeInBytes();
    for (const versions::Block &b : content->blocks) weight += 64 + b.text.size() * 2;
    for (const versions::Sheet &s : content->sheets)
        for (const QStringList &r : s.rows)
            for (const QString &cell : r) weight += 32 + cell.size() * 2;
    lock.relock();
    // One that can't be had now may be there later (the drive with the backup)
    if (!content->kind.isEmpty()) kept.insert(name, new std::shared_ptr<const Content>(content), std::max<qsizetype>(1, weight / 1024));
    turns.give(name);
    return content;
}

Change compare(const Source &then, const Source &now)
{
    Change c;
    const auto a = contentOf(then), b = contentOf(now);
    c.thenSize = a->size;
    c.nowSize = b->size;
    if (a->kind.isEmpty()) {
        c.summary = then.key.startsWith(u'b') ? tr("The backup can’t be read right now.") : tr("This one isn’t there any more.");
        return c;
    }
    c.kind = a->kind == b->kind ? a->kind : QStringLiteral("other");
    c.code = a->code;
    c.cut = a->cut || b->cut;
    c.thenPath = bytesOf(then);
    c.nowPath = now.path;
    c.thenPages = a->pages;
    c.nowPages = b->pages;
    if (c.kind == QLatin1String("text")) {
        c.text = versions::compareText(a->blocks, b->blocks);
        sayText(c);
        return c;
    }
    if (c.kind == QLatin1String("sheet")) {
        c.sheets = versions::compareSheets(a->sheets, b->sheets);
        saySheets(c);
        return c;
    }
    if (c.kind == QLatin1String("picture")) {
        sayPicture(c, *a, *b);
        return c;
    }
    c.summary = sizeSince(a->size, b->size);
    c.brief = sizeText(a->size);
    if (c.kind == QLatin1String("pdf") && a->pages != b->pages) {
        c.summary = many(a->pages, "It had 1 page then", "It had %1 pages then") + QLatin1String(", ") + many(b->pages, "and has 1 now.", "and has %1 now.") + u' ' + c.summary;
        c.brief = many(a->pages, "1 page", "%1 pages");
    }
    return c;
}

Change alone(const Source &now)
{
    Change c;
    const auto b = contentOf(now);
    c.kind = b->kind.isEmpty() ? QStringLiteral("other") : b->kind;
    c.same = true;
    c.code = b->code;
    c.cut = b->cut;
    c.nowPath = now.path;
    c.nowPages = b->pages;
    c.nowSize = b->size;
    if (c.kind == QLatin1String("text")) c.text = versions::compareText(b->blocks, b->blocks);
    if (c.kind == QLatin1String("sheet")) c.sheets = versions::compareSheets(b->sheets, b->sheets);
    return c;
}

// ---- Putting one back ------------------------------------------------------

namespace
{
QString reason(int error)
{
    if (error == ENOSPC || error == EDQUOT) return tr("There isn’t enough room on the disk.");
    if (error == EACCES || error == EPERM || error == EROFS) return tr("You can’t change files in this folder.");
    return QString::fromLocal8Bit(std::strerror(error));
}

/** A new file with `from`'s bytes in `folder`, under a hidden name; -1 and errno if not. */
int written(const QString &from, const QByteArray &folder, QByteArray *name)
{
    const int source = ::open(QFile::encodeName(from).constData(), O_RDONLY | O_CLOEXEC);
    if (source < 0) return -1;
    *name = folder + "/.zirah-put-back-XXXXXX";
    const int fd = ::mkostemp(name->data(), O_CLOEXEC);
    if (fd >= 0 && !copyAll(source, fd)) {
        const int error = errno ? errno : EIO;
        ::close(fd);
        ::unlink(name->constData());
        ::close(source);
        errno = error;
        return -1;
    }
    const int error = errno;
    ::close(source);
    errno = error;
    return fd;
}

/** The file's colour tags, and where it was downloaded from: Office shows those from elsewhere behind its walls. */
void keepNotes(const QByteArray &from, int to)
{
    QByteArray names(64 * 1024, '\0');
    const ssize_t n = ::listxattr(from.constData(), names.data(), size_t(names.size()));
    for (const QByteArray &name : names.left(std::max<ssize_t>(n, 0)).split('\0')) {
        if (!name.startsWith("user.")) continue;
        QByteArray value(64 * 1024, '\0');
        const ssize_t v = ::getxattr(from.constData(), name.constData(), value.data(), size_t(value.size()));
        if (v >= 0) ::fsetxattr(to, name.constData(), value.constData(), size_t(v), 0);
    }
}

void setTime(int fd, qint64 ms)
{
    if (ms <= 0) return;
    const struct timespec at[2] = {{0, UTIME_NOW}, {time_t(ms / 1000), long(ms % 1000) * 1000000}};
    ::futimens(fd, at);
}
}

QString putInPlace(const QString &from, const QString &to, qint64 stamp)
{
    const QFileInfo info(to);
    const QString real = info.exists() ? info.canonicalFilePath() : info.absoluteFilePath();   // (a link stays a link)
    const QByteArray path = QFile::encodeName(real), folder = QFile::encodeName(QFileInfo(real).path());
    QByteArray part;
    const int fd = written(from, folder, &part);
    if (fd < 0) return reason(errno);
    struct stat st{};
    if (::stat(path.constData(), &st) == 0) {
        if (st.st_gid != ::getegid()) (void)!::fchown(fd, uid_t(-1), st.st_gid);
        ::fchmod(fd, st.st_mode & 07777);
        keepNotes(path, fd);
    } else {
        ::fchmod(fd, 0644);
    }
    setTime(fd, stamp);
    const bool ok = ::fsync(fd) == 0;
    int error = errno;
    ::close(fd);
    if (ok && ::rename(part.constData(), path.constData()) == 0) return {};
    if (ok) error = errno;
    ::unlink(part.constData());
    return reason(error);
}

QString datedName(const QString &name, const QString &when)
{
    const qsizetype dot = name.lastIndexOf(u'.');
    const bool suffix = dot > 0 && name.size() - dot <= 8;
    return (suffix ? name.left(dot) : name) + QLatin1String(" (") + when + u')' + (suffix ? name.mid(dot) : QString());
}

QString copyToLook(const Source &source, const QString &name)
{
    const QString bytes = bytesOf(source), folder = lookFolder(source), path = folder + u'/' + name;
    if (bytes.isEmpty()) return {};
    if (QFileInfo::exists(path)) return path;
    if (!QDir().mkpath(folder)) return {};
    QByteArray part;
    const int fd = written(bytes, QFile::encodeName(folder), &part);
    if (fd < 0) return {};
    keepNotes(QFile::encodeName(source.path), fd);
    ::fchmod(fd, 0400);
    ::close(fd);
    if (::rename(part.constData(), QFile::encodeName(path).constData()) == 0) return path;
    ::unlink(part.constData());
    return {};
}

QString putBeside(const QString &from, const QString &path, const QString &when, qint64 stamp, QString *why)
{
    const QFileInfo info(path);
    const QByteArray folder = QFile::encodeName(info.absolutePath());
    QByteArray part;
    const int fd = written(from, folder, &part);
    if (fd < 0) {
        *why = reason(errno);
        return {};
    }
    struct stat st{};
    ::fchmod(fd, ::stat(QFile::encodeName(path).constData(), &st) == 0 ? (st.st_mode & 0777) | S_IWUSR : 0644);
    keepNotes(QFile::encodeName(path), fd);
    setTime(fd, stamp);
    ::fsync(fd);
    ::close(fd);
    for (int n = 1; n < 100; ++n) {
        const QString to = info.absolutePath() + u'/' + datedName(info.fileName(), n == 1 ? when : when + QLatin1String(", ") + QString::number(n));
        if (::renameat2(AT_FDCWD, part.constData(), AT_FDCWD, QFile::encodeName(to).constData(), RENAME_NOREPLACE) == 0) return to;
        if (errno != EEXIST) break;
    }
    *why = reason(errno);
    ::unlink(part.constData());
    return {};
}

// ---- The little pages ------------------------------------------------------

QQuickImageResponse *PageProvider::requestImageResponse(const QString &id, const QSize &requestedSize)
{
    const bool ink = id.endsWith(QLatin1String("?ink"));
    const QStringList parts = id.chopped(ink ? 4 : 0).split(u'/');
    Source s;
    s.key = parts.value(0);
    s.stamp = parts.value(1).toLongLong();
    s.path = QUrl::fromPercentEncoding(parts.mid(3).join(u'/').toUtf8());
    auto *page = new Little(s, parts.value(2).toInt() / 100.0, ink, requestedSize);
    pool()->start(page, -1);   // (after what the person waits for)
    return page;
}
}
