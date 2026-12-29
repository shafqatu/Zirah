#include "desktop.h"
#include "drivemounts.h"
#include "onstick.h"
#include "launchtoken.h"
#include "packagekind.h"
#include "shell.h"

#include <QCollator>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QProcess>
#include <QStandardPaths>
#include <QRegularExpression>
#include <QSocketNotifier>
#include <QStorageInfo>

#include <fcntl.h>
#include <unistd.h>

namespace
{
QString kindFor(const QFileInfo &info)
{
    if (info.isDir()) return "folder";
    static QMimeDatabase mimes;
    const QString name = mimes.mimeTypeForFile(info).name();
    if (name.startsWith("image/")) return "image";
    static const QStringList packages{"application/vnd.debian.binary-package", "application/x-deb",
                                      "application/x-rpm", "application/x-redhat-package-manager"};
    if (packages.contains(name)) return "pkg";
    // Windows programs (installers, programs, shortcuts) open in the Installer too; known by
    // their bytes as well, since a library (.dll) or an EFI program isn't one people start
    static const QStringList windows{"application/x-msdownload", "application/x-ms-dos-executable",
                                     "application/vnd.microsoft.portable-executable", "application/x-dosexec",
                                     "application/x-ms-ne-executable", "application/x-msi", "application/x-ms-shortcut",
                                     "application/x-win-lnk", "application/x-bat", "application/bat", "application/msix",
                                     "application/appx"};
    if (windows.contains(name) && !zirah::windowsProgramKind(info.absoluteFilePath()).isEmpty()) return "pkg";
    return "doc";
}

QString trashFiles()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/Trash/files";
}

// ---- workflows' icons (src/workflows/core/starters.cpp writes them) ----

/** A workflow's id as Zirah Workflows makes them; nothing else reaches its command line. */
// Try Zirah's guest (zirah-welcome-helper guest), on the install stick:
// Install Zirah waits on its desktop, first of all
const QString kInstallIcon = QStringLiteral("zirah:install-zirah");
using zirah::tryingFromStick;   // src/common/onstick.h

bool validWorkflowId(const QString &id)
{
    static const QRegularExpression re(QStringLiteral("^[a-z0-9][a-z0-9-]{0,47}$"));
    return re.match(id).hasMatch();
}

/** A desktop entry's string value: \s \n \t \r \\ undone, control characters out */
QString desktopString(const QString &raw)
{
    QString out;
    for (int i = 0; i < raw.size(); ++i) {
        QChar c = raw.at(i);
        if (c == u'\\' && i + 1 < raw.size()) {
            const QChar n = raw.at(++i);
            c = n == u's' || n == u'n' || n == u't' || n == u'r' ? QChar(u' ') : n;
        }
        if (!c.isNonCharacter() && c.category() != QChar::Other_Control) out += c;
    }
    return out.simplified().left(120);
}

/** A zirah-workflow-*.desktop file with a valid X-Zirah-Workflow id fills in
 *  the icon's id, name and what it takes; anything else is left as it is. */
bool readWorkflowIcon(const QFileInfo &info, DesktopModel::Entry &e)
{
    const QString file = info.fileName();
    if (!file.startsWith(QLatin1String("zirah-workflow-")) || !file.endsWith(QLatin1String(".desktop"))) return false;
    if (!info.isFile()) return false;   // never a FIFO or a device behind the name
    QFile f(info.absoluteFilePath());
    if (!f.open(QIODevice::ReadOnly)) return false;
    const QByteArray data = f.read(64 * 1024);
    bool inEntry = false;
    QHash<QString, QString> kv;
    for (const QByteArray &raw : data.split('\n')) {
        const QString line = QString::fromUtf8(raw).trimmed();
        if (line.startsWith(u'[')) { inEntry = line == QLatin1String("[Desktop Entry]"); continue; }
        if (!inEntry || line.isEmpty() || line.startsWith(u'#')) continue;
        const int eq = line.indexOf(u'=');
        const QString key = eq > 0 ? line.left(eq).trimmed() : QString();
        if (!key.isEmpty() && !kv.contains(key)) kv.insert(key, line.mid(eq + 1).trimmed());
    }
    const QString id = kv.value(QStringLiteral("X-Zirah-Workflow"));
    if (!validWorkflowId(id)) return false;
    static const QStringList kinds{QStringLiteral("pictures"), QStringLiteral("pdf"), QStringLiteral("text")};
    const QString takes = kv.value(QStringLiteral("X-Zirah-Takes"));
    const QString name = desktopString(kv.value(QStringLiteral("Name")));
    e.workflow = id;
    e.takes = kinds.contains(takes) ? takes : QStringLiteral("files");   // files: any file
    e.name = name.isEmpty() ? id : name;
    e.kind = QStringLiteral("workflow");
    return true;
}

/** What a workflow would call a file (as src/workflows/core/flow.cpp kindOfFile) */
QString droppedKind(const QString &path)
{
    static const QStringList pictures{"jpg", "jpeg", "png", "webp", "heic", "heif", "avif", "jxl", "tif", "tiff", "bmp", "gif",
                                      "dng", "cr2", "cr3", "nef", "arw", "orf", "rw2", "raf"};
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (pictures.contains(suffix)) return QStringLiteral("pictures");
    if (suffix == QLatin1String("pdf")) return QStringLiteral("pdf");
    if (suffix == QLatin1String("txt")) return QStringLiteral("text");
    static QMimeDatabase mimes;
    const QString mime = mimes.mimeTypeForFile(path, QMimeDatabase::MatchExtension).name();
    if (mime.startsWith(QLatin1String("image/"))) return QStringLiteral("pictures");
    if (mime == QLatin1String("application/pdf")) return QStringLiteral("pdf");
    return QStringLiteral("files");
}

/** A dropped file as an absolute path, or "" for a folder, a missing file or a non-local URL */
QString droppedFile(const QString &path)
{
    const QFileInfo info(path);
    if (path.isEmpty() || !info.isAbsolute() || !info.exists() || info.isDir()) return {};
    return QDir::cleanPath(info.absoluteFilePath());
}

/** Zirah Workflows with these arguments, started on its own: no shell, never a file's Exec= */
QString startWorkflows(const QStringList &args)
{
    QString exe = QStringLiteral("/usr/bin/zirah-workflows");
    if (!QFileInfo(exe).isExecutable()) exe = QStandardPaths::findExecutable(QStringLiteral("zirah-workflows"));
    if (exe.isEmpty()) return QObject::tr("Zirah Workflows isn’t installed.");
    QProcess p;
    p.setProgram(exe);
    p.setArguments(args);
    // The person's drop or double-click: its window comes forward (activation.h)
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.remove(QStringLiteral("XDG_ACTIVATION_TOKEN"));
    const QString token = zirah::launchToken();
    if (!token.isEmpty()) env.insert(QStringLiteral("XDG_ACTIVATION_TOKEN"), token);
    p.setProcessEnvironment(env);
    return p.startDetached() ? QString() : QObject::tr("Zirah Workflows couldn’t be started.");
}
}

DesktopModel::DesktopModel(QObject *parent) : QAbstractListModel(parent)
{
    m_refresh.setSingleShot(true);
    m_refresh.setInterval(250);
    connect(&m_refresh, &QTimer::timeout, this, &DesktopModel::refresh);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString &path) {
        // The home folder is watched only for its Desktop folder coming or
        // going: anything else there (zsh's history lock, every few seconds
        // while a terminal is open) isn't the desktop's business
        if (path == QDir::homePath() && path != folder()
            && QFileInfo(folder()).isDir() == m_watcher.directories().contains(folder()))
            return;
        m_refresh.start();
    });
    // Drives come and go under /media/NAME (udisks2): the kernel says when the
    // mount table changes (POLLPRI on /proc/self/mounts); a poll every few
    // seconds only if that can't be opened
    m_drivePoll.setInterval(3000);
    connect(&m_drivePoll, &QTimer::timeout, this, &DesktopModel::refresh);
    m_mountsFd = ::open("/proc/self/mounts", O_RDONLY | O_CLOEXEC);
    if (m_mountsFd >= 0) {
        m_mounts = new QSocketNotifier(m_mountsFd, QSocketNotifier::Exception, this);
        m_mounts->setEnabled(false);
        connect(m_mounts, &QSocketNotifier::activated, &m_refresh, qOverload<>(&QTimer::start));
    }
    refresh();
}

QString DesktopModel::folder() const
{
    const QString home = QDir::homePath();
    const QString desktop = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
    // Without xdg-user-dirs the "desktop" is the home folder itself; use ~/Desktop instead.
    return desktop.isEmpty() || desktop == home ? home + "/Desktop" : desktop;
}

int DesktopModel::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : m_entries.size(); }

QVariant DesktopModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_entries.size()) return {};
    const Entry &e = m_entries.at(index.row());
    switch (role) {
    case NameRole: return e.name;
    case PathRole: return e.path;
    case KindRole: return e.kind;
    case SpecialRole: return e.special;
    case WorkflowRole: return e.workflow;
    case TakesRole: return e.takes;
    }
    return {};
}

QHash<int, QByteArray> DesktopModel::roleNames() const
{
    return {{NameRole, "name"}, {PathRole, "path"}, {KindRole, "kind"}, {SpecialRole, "special"},
            {WorkflowRole, "workflow"}, {TakesRole, "takes"}};
}

void DesktopModel::watch()
{
    const QStringList want{QDir::homePath(), folder()};
    for (const QString &p : want)
        if (QFileInfo(p).isDir() && !m_watcher.directories().contains(p)) m_watcher.addPath(p);
}

void DesktopModel::refresh()
{
    QList<Entry> list;
    if (tryingFromStick()) list << Entry{tr("Install Zirah"), kInstallIcon, "install", "install", {}};
    if (m_showHome) list << Entry{tr("Home"), QDir::homePath(), "home", "home", {}};
    if (m_showTrash) list << Entry{tr("Trash"), trashFiles(), "trash", "trash", {}};
    // Drives that are plugged in: what udisks2 mounted for this person
    if (m_showDrives) {
        QList<Entry> drives;
        for (const QStorageInfo &v : zirah::drivesBelow(zirah::driveFolders(qEnvironmentVariable("USER")))) {
            const QString root = v.rootPath();
            const QString name = v.name().isEmpty() ? QFileInfo(root).fileName() : v.name();
            drives << Entry{name, root, "drive", "drive", QString::fromUtf8(v.device())};
        }
        std::sort(drives.begin(), drives.end(), [](const Entry &a, const Entry &b) { return a.name < b.name; });
        list += drives;
    }
    if (m_mounts) m_mounts->setEnabled(m_showDrives);
    else if (m_showDrives != m_drivePoll.isActive()) { if (m_showDrives) m_drivePoll.start(); else m_drivePoll.stop(); }

    QList<Entry> items;
    const QFileInfoList infos = m_showFiles ? QDir(folder()).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot, QDir::NoSort) : QFileInfoList();
    for (const QFileInfo &info : infos) {
        const QString kind = kindFor(info);
        // A software package shows the app's name, never its file name
        items << Entry{kind == "pkg" ? zirah::guessAppName(info.fileName()) : info.fileName(), info.absoluteFilePath(), kind, QString(), {}};
        // A workflow's icon shows the workflow's name
        readWorkflowIcon(info, items.last());
    }
    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(items.begin(), items.end(), [&](const Entry &a, const Entry &b) {
        if ((a.kind == "folder") != (b.kind == "folder")) return a.kind == "folder";
        return collator.compare(a.name, b.name) < 0;
    });
    list += items;
    watch();
    if (list == m_entries) return;
    beginResetModel();
    m_entries = list;
    endResetModel();
    emit countChanged();
}

bool DesktopModel::trying() const
{
    return tryingFromStick();
}

QString DesktopModel::medium() const
{
    return zirah::readOnlyStart();
}

int DesktopModel::indexOfPath(const QString &path) const
{
    for (int i = 0; i < m_entries.size(); ++i)
        if (m_entries.at(i).path == path) return i;
    return -1;
}

QString DesktopModel::open(const QString &path) const
{
    // A workflow's icon opens the workflow, never its file (or the file's Exec=)
    const int i = indexOfPath(path);
    if (i >= 0 && !m_entries.at(i).workflow.isEmpty()) {
        const QString id = m_entries.at(i).workflow;
        return validWorkflowId(id) ? startWorkflows({QStringLiteral("--open"), id}) : QString();
    }
    ShellController *shell = ShellController::instance();
    if (!shell) return {};
    if (path == kInstallIcon) return shell->launch(QStringLiteral("org.zirah.InstallZirah")) ? QString() : tr("Install Zirah couldn’t start.");
    // The guest card's "Check this computer…": Zirah Doctor's "Will Zirah work on this computer?" (board PcCheck, door B)
    if (path == QLatin1String("zirah:check-computer"))
        return shell->launchArgs(QStringLiteral("org.zirah.Doctor"), {QStringLiteral("--page"), QStringLiteral("computer"), QStringLiteral("--check")})
                   ? QString() : tr("Zirah Doctor couldn’t start.");
    if (path == trashFiles()) { shell->openTrash(); return {}; }
    if (QFileInfo(path).isDir()) { shell->openFolder(path); return {}; }
    return shell->openFile(path);
}

QString DesktopModel::moveToTrash(const QStringList &paths)
{
    QStringList failed;
    for (const QString &p : paths) {
        // Only things on the desktop itself; never Home or the Trash.
        if (QFileInfo(p).path() != folder()) continue;
        if (!QFile::moveToTrash(p)) failed << QFileInfo(p).fileName();
    }
    refresh();
    return failed.isEmpty() ? QString() : tr("Couldn't move %1 to the Trash.").arg(failed.join(", "));
}

QString DesktopModel::newFolder()
{
    QDir dir(folder());
    if (!dir.exists() && !QDir().mkpath(folder())) return {};
    QString name = tr("New Folder");
    for (int n = 2; dir.exists(name); ++n) name = tr("New Folder %1").arg(n);
    if (!dir.mkdir(name)) return {};
    refresh();
    return dir.filePath(name);
}

QString DesktopModel::rename(const QString &path, const QString &newName)
{
    const QString name = newName.trimmed();
    const QFileInfo info(path);
    if (info.path() != folder()) return tr("Only things on the desktop can be renamed here.");
    if (name.isEmpty() || name == info.fileName()) return {};
    if (name == "." || name == ".." || name.contains('/')) return tr("“%1” can't be used as a name.").arg(name);
    QDir dir(folder());
    if (dir.exists(name)) return tr("There's already something called “%1” on the desktop.").arg(name);
    if (!dir.rename(info.fileName(), name)) return tr("Couldn't rename “%1”.").arg(info.fileName());
    refresh();
    return {};
}

bool DesktopModel::isSpecial(const QString &path) const
{
    const int i = indexOfPath(path);
    return i >= 0 && !m_entries.at(i).special.isEmpty();
}

bool DesktopModel::isWorkflow(const QString &path) const
{
    const int i = indexOfPath(path);
    return i >= 0 && !m_entries.at(i).workflow.isEmpty();
}

QVariantMap DesktopModel::sortDropped(const QList<QUrl> &urls) const
{
    QStringList pictures, pdf, text, files;
    for (const QUrl &url : urls) {
        const QString path = url.isLocalFile() ? droppedFile(url.toLocalFile()) : QString();
        if (path.isEmpty()) continue;
        const QString kind = droppedKind(path);
        if (kind == QLatin1String("pictures")) pictures << path;
        else if (kind == QLatin1String("pdf")) pdf << path;
        else if (kind == QLatin1String("text")) text << path;
        files << path;
    }
    return {{QStringLiteral("pictures"), pictures}, {QStringLiteral("pdf"), pdf}, {QStringLiteral("text"), text}, {QStringLiteral("files"), files}};
}

QString DesktopModel::runWorkflow(const QString &path, const QStringList &files) const
{
    const int i = indexOfPath(path);
    if (i < 0 || m_entries.at(i).workflow.isEmpty()) return tr("That isn’t a workflow any more.");
    const Entry &e = m_entries.at(i);
    if (!validWorkflowId(e.workflow)) return {};
    // Only what it takes, each an absolute path (so never mistaken for an option)
    QStringList args{QStringLiteral("--run"), e.workflow, QStringLiteral("--by"), QStringLiteral("drop")};
    int taken = 0;
    for (const QString &f : files) {
        const QString file = droppedFile(f);
        if (file.isEmpty() || !file.startsWith(u'/')) continue;
        if (e.takes != QLatin1String("files") && droppedKind(file) != e.takes) continue;
        args << file;
        ++taken;
    }
    if (!taken) return tr("“%1” didn’t take any of those files.").arg(e.name);
    return startWorkflows(args);
}

QString DesktopModel::eject(const QString &path)
{
    const int i = indexOfPath(path);
    if (i < 0 || m_entries.at(i).special != "drive") return tr("That isn’t a drive.");
    const QString device = m_entries.at(i).device;
    QProcess un;
    un.start("udisksctl", {"unmount", "--block-device", device, "--no-user-interaction"});
    if (!un.waitForFinished(20000) || un.exitCode() != 0) {
        const QString why = QString::fromUtf8(un.readAllStandardError());
        return why.contains("busy", Qt::CaseInsensitive) ? tr("An app is still using the drive. Close it, then try again.")
                                                          : tr("The drive couldn’t be ejected.");
    }
    // The whole disk (sdb for sdb1): powered off, so it can be pulled out
    QString disk = device;
    disk.remove(QRegularExpression("(?<=[a-z])[0-9]+$|(?<=[0-9])p[0-9]+$"));
    QProcess::execute("udisksctl", {"power-off", "--block-device", disk, "--no-user-interaction"});
    refresh();
    return {};
}
