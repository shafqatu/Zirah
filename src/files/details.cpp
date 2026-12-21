#include "details.h"

#include "folder.h"
#include "origin.h"
#include "opener.h"
#include "pdfpreview.h"
#include "cloudsclient.h"
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QImageReader>
#include <QLocale>
#include <QMimeDatabase>
#include <QProcess>
#include <QStandardPaths>
#include <QThreadPool>
#include <QtConcurrent/QtConcurrentRun>

namespace
{
// Measuring a folder gives up past these (and says "more than")
constexpr int kMaxEntries = 300000;
constexpr int kMaxMs = 6000;

QThreadPool *measurers()
{
    static QThreadPool *pool = [] {
        auto *p = new QThreadPool;
        p->setMaxThreadCount(1);
        return p;
    }();
    return pool;
}

QString capitalized(QString s)
{
    if (!s.isEmpty()) s[0] = s.at(0).toUpper();
    return s;
}

// Where something is, as people say it: "Home › Documents › Work"
QString displayDir(const QString &dir)
{
    const QString home = QDir::homePath();
    const QString sep = QStringLiteral(" › ");
    if (dir == home) return ItemDetails::tr("Home");
    if (dir.startsWith(home + "/")) return ItemDetails::tr("Home") + sep + dir.mid(home.size() + 1).split('/').join(sep);
    if (dir == QDir::cleanPath(FolderModel::trashFilesPath())) return ItemDetails::tr("Trash");
    if (dir == "/") return ItemDetails::tr("Computer");
    const QString user = qEnvironmentVariable("USER");
    for (const QString &media : {QString("/media/") + user, QString("/run/media/") + user}) {
        if (user.isEmpty()) continue;
        if (dir == media) return ItemDetails::tr("Drives");
        if (dir.startsWith(media + "/")) return dir.mid(media.size() + 1).split('/').join(sep);
    }
    return dir;
}

ItemDetails::Measured measure(const QString &path, bool isDir, std::shared_ptr<std::atomic_bool> cancel)
{
    ItemDetails::Measured m;
    if (!isDir) {
        static QMimeDatabase mimes;
        const QString mime = mimes.mimeTypeForFile(path, QMimeDatabase::MatchExtension).name();
        if (mime.startsWith("image/")) {
            // Files reads only the everyday kinds itself; the rest (HEIC, raw, PSD, EXR …) are
            // measured by Zirah Pictures behind its AppArmor walls, as their previews are
            static const QStringList everyday{"image/jpeg", "image/png", "image/gif", "image/bmp", "image/webp", "image/x-icon", "image/vnd.microsoft.icon"};
            QSize size;
            if (everyday.contains(mime)) {
                QImageReader reader(path);
                size = reader.size();
                if (size.isValid() && (reader.transformation() & QImageIOHandler::TransformationRotate90)) size.transpose();
            } else if (const QString walled = QStandardPaths::findExecutable(QStringLiteral("zirah-pictures")); !walled.isEmpty()) {
                QProcess p;
                p.start(walled, {QStringLiteral("--size"), path});
                if (p.waitForFinished(10000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0) {
                    const QStringList wh = QString::fromLatin1(p.readAllStandardOutput()).simplified().split(u' ');
                    if (wh.size() == 2) size = QSize(wh.at(0).toInt(), wh.at(1).toInt());
                } else {
                    p.kill();
                    p.waitForFinished(1000);
                }
            }
            if (size.isValid())
                m.extra = ItemDetails::tr("%1 × %2 pixels").arg(QLocale().toString(size.width()), QLocale().toString(size.height()));
        }
        else if (mime == QLatin1String("application/pdf")) {
            // Counted by Zirah's safe reader (Files parses no PDF itself)
            const pdfpreview::Info pdf = pdfpreview::info(path);
            if (pdf.ok) {
                const int n = pdf.pages;
                m.extra = n == 1 ? ItemDetails::tr("1 page") : ItemDetails::tr("%1 pages").arg(QLocale().toString(n));
            } else if (pdf.locked) {
                m.extra = ItemDetails::tr("Locked with a password");
            }
        }
        return m;
    }
    QElapsedTimer clock;
    clock.start();
    QDirIterator it(path, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
    int n = 0;
    while (it.hasNext()) {
        it.next();
        const QFileInfo fi = it.fileInfo();
        if (fi.isDir() && !fi.isSymLink()) ++m.folders;
        else {
            ++m.files;
            if (!fi.isSymLink()) m.bytes += fi.size();
        }
        if (++n % 512 == 0 && (cancel->load() || n > kMaxEntries || clock.elapsed() > kMaxMs)) {
            m.complete = false;
            break;
        }
    }
    return m;
}
}

ItemDetails::ItemDetails(QObject *parent) : QObject(parent) {}

ItemDetails::~ItemDetails()
{
    cancel();
}

void ItemDetails::cancel()
{
    ++m_generation;
    if (m_cancel) m_cancel->store(true);
    m_cancel.reset();
}

void ItemDetails::setPath(const QString &path)
{
    if (path == m_path) return;
    m_path = path;
    emit pathChanged();
    reload();
}

QString ItemDetails::longWhen(const QDateTime &when)
{
    if (!when.isValid()) return {};
    const QDate today = QDate::currentDate();
    const QString time = when.toString("HH:mm");
    if (when.date() == today) return tr("Today, %1").arg(time);
    if (when.date() == today.addDays(-1)) return tr("Yesterday, %1").arg(time);
    return QLocale().toString(when.date(), "d MMMM yyyy") + ", " + time;
}

void ItemDetails::reload()
{
    cancel();
    QVariantMap info;
    const QFileInfo fi(m_path);
    const bool real = !m_path.isEmpty() && m_path.startsWith('/') && (fi.exists() || fi.isSymLink());
    info.insert("exists", real);
    m_contentsText.clear();
    m_contentsSize.clear();
    m_extraText.clear();
    if (!real) {
        m_info = info;
        m_measuring = false;
        emit infoChanged();
        emit measuredChanged();
        return;
    }
    static QMimeDatabase mimes;
    const bool isDir = fi.isDir();
    const QMimeType mime = isDir ? QMimeType() : mimes.mimeTypeForFile(fi, QMimeDatabase::MatchExtension);
    info.insert("name", fi.fileName().isEmpty() ? tr("Computer") : fi.fileName());
    info.insert("isDir", isDir);
    info.insert("kindLabel", isDir ? tr("Folder") : capitalized(mime.isValid() && !mime.isDefault() ? mime.comment() : tr("Document")));
    info.insert("mime", mime.name());
    if (!isDir) {
        info.insert("bytes", double(fi.size()));
        info.insert("sizeText", FolderModel::sizeText(fi.size()));
        const QString app = zirah::defaultAppFor(m_path);
        if (!app.isEmpty()) info.insert("opensWith", zirah::appName(app));
    } else {
        const int n = QDir(m_path).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).size();
        info.insert("items", n);
        info.insert("itemsText", n == 0 ? tr("Empty") : (n == 1 ? tr("1 item") : tr("%1 items").arg(QLocale().toString(n))));
    }
    info.insert("modified", longWhen(fi.lastModified()));
    const QDateTime born = fi.birthTime();
    if (born.isValid() && born.secsTo(fi.lastModified()) > 60) info.insert("created", longWhen(born));
    if (!isDir) info.insert("arrived", longWhen(origin::Facts::of(m_path).mark.when.toLocalTime()));
    const QString parent = fi.absolutePath();
    info.insert("whereDir", parent);
    info.insert("where", m_path == "/" ? QString() : displayDir(parent));
    info.insert("readOnly", !fi.isWritable());
    if (fi.isSymLink()) info.insert("linksTo", fi.symLinkTarget());
    m_info = info;
    emit infoChanged();

    // The slow parts, off the window's thread: a folder's contents, a
    // picture's size, a PDF's pages. Not the whole computer.
    bool worth = isDir ? (m_path != "/" && !m_path.startsWith("/proc") && !m_path.startsWith("/sys"))
                       : (mime.name().startsWith("image/") || mime.name() == QLatin1String("application/pdf"));
    // Cloud drives (src/clouds): nothing is read from a file that's only at
    // the service (that would fetch it), and a whole drive isn't walked
    if (CloudsClient *c = CloudsClient::instance(); c && worth && c->isCloud(m_path)) {
        const QString state = c->stateOf(m_path, fi.size(), isDir);
        if ((!isDir && (state == QLatin1String("online") || state == QLatin1String("fetching"))) || c->isDriveTop(m_path)) worth = false;
    }
    m_measuring = worth;
    emit measuredChanged();
    if (!worth) return;
    const int generation = m_generation;
    m_cancel = std::make_shared<std::atomic_bool>(false);
    auto *watcher = new QFutureWatcher<Measured>(this);
    connect(watcher, &QFutureWatcher<Measured>::finished, this, [this, watcher, generation, isDir] {
        watcher->deleteLater();
        if (generation != m_generation) return;
        const Measured m = watcher->result();
        m_measuring = false;
        const QLocale locale;
        if (isDir) {
            const QString files = m.files == 1 ? tr("1 file") : tr("%1 files").arg(locale.toString(m.files));
            if (m.files == 0 && m.folders == 0) m_contentsText = tr("Nothing inside");
            else if (m.folders == 0) m_contentsText = files;
            else m_contentsText = tr("%1 in %2").arg(files, m.folders == 1 ? tr("1 folder") : tr("%1 folders").arg(locale.toString(m.folders)));
            m_contentsSize = m.complete ? FolderModel::sizeText(m.bytes) : tr("More than %1").arg(FolderModel::sizeText(m.bytes));
            if (!m.complete) m_contentsText = tr("At least %1").arg(m_contentsText);
        }
        m_extraText = m.extra;
        emit measuredChanged();
    });
    watcher->setFuture(QtConcurrent::run(measurers(), measure, m_path, isDir, m_cancel));
}
