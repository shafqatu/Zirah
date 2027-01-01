#include "remotefiles.h"
#include "drivemounts.h"
#include "notifications.h"
#include "remotechecks.h"
#include "remotefonts.h"
#include "shell.h"
#include "typing.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRandomGenerator>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <QTimer>

#include <csignal>
#include <ctime>
#include <dirent.h>
#include <fcntl.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <string>
#include <thread>
#include <vector>

namespace
{
const QString kKeeper = QStringLiteral("/usr/libexec/zirah/zirah-remote-files");

// Hidden parts no keeper finishes any more: a keeper or a shell that ended
// badly (killed, a crash, the power) left them, emptied or half full of what
// came from the other computer, where nobody sees them. Taken away once a day
// has gone by: in Downloads' own folders (From <computer>, in whatever
// language it was then), never in one that's another drive (mounted there:
// a server that's gone never answers), only the keeper's own names, only the
// person's own regular files, each through its folder's descriptor. In a
// thread of its own: never the shell's
void sweepParts(const QByteArray &downloads)
{
    const QStringList mounts = zirah::mountsBelow(zirah::mountTable(), {QFile::decodeName(downloads)});
    const int down = ::open(downloads.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (down < 0) return;
    std::vector<std::string> folders;
    const int listed = ::dup(down);
    if (DIR *d = listed >= 0 ? ::fdopendir(listed) : nullptr) {
        while (const dirent *e = ::readdir(d)) {
            const QByteArray name(e->d_name);
            if (name.startsWith('.') || (e->d_type != DT_DIR && e->d_type != DT_UNKNOWN)) continue;
            const QString path = QFile::decodeName(downloads + '/' + name);
            bool mounted = false;
            for (const QString &m : mounts) mounted = mounted || m == path || m.startsWith(path + u'/');
            if (!mounted && folders.size() < 4096) folders.push_back(name.toStdString());
        }
        ::closedir(d);
    } else if (listed >= 0) {
        ::close(listed);
    }
    const uid_t me = ::getuid();
    const time_t now = ::time(nullptr);
    int gone = 0;
    for (const std::string &folder : folders) {
        const int dir = ::openat(down, folder.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        struct stat st{};
        if (dir < 0 || ::fstat(dir, &st) != 0 || st.st_uid != me) {
            if (dir >= 0) ::close(dir);
            continue;
        }
        DIR *d = ::fdopendir(dir);
        if (!d) {
            ::close(dir);
            continue;
        }
        std::vector<std::string> parts;
        while (const dirent *e = ::readdir(d))
            if (zirah::remote::isPartName(e->d_name) && parts.size() < 100000) parts.push_back(e->d_name);
        for (const std::string &part : parts)
            if (::fstatat(dir, part.c_str(), &st, AT_SYMLINK_NOFOLLOW) == 0 && zirah::remote::isLeftBehind(st, me, now)
                && ::unlinkat(dir, part.c_str(), 0) == 0)
                ++gone;
        ::closedir(d);
    }
    ::close(down);
    if (gone) qInfo("zirah-shell: remote desktop: took away %d hidden part(s) of dropped files a connection that ended badly left in Downloads", gone);
}
}

RemoteFiles *RemoteFiles::instance()
{
    static RemoteFiles *s = new RemoteFiles(QCoreApplication::instance());
    return s;
}

QString RemoteFiles::plainComputer(const QString &computer)
{
    // The computer's name as the app gave it (the line keeps only letters, digits
    // and a few marks): a name, never a path; empty when it gave none
    QString c;
    for (const QChar ch : computer) c += (ch == u'/' || ch == u'\\' || ch.category() == QChar::Other_Control || ch.isNull()) ? QChar(u' ') : ch;
    c = c.simplified();
    while (c.startsWith(u'.')) c.remove(0, 1);
    return c.trimmed().left(64).trimmed();
}

QString RemoteFiles::sizeText(qint64 bytes)
{
    // (one decimal only between 1 and 10 of a unit, as uninstall.cpp and Files do)
    const bool decimal = (bytes >= 1'000'000 && bytes < 10'000'000) || (bytes >= 1'000'000'000 && bytes < 10'000'000'000);
    return QLocale().formattedDataSize(bytes, decimal ? 1 : 0, QLocale::DataSizeSIFormat);
}

QString RemoteFiles::folderName(const QString &computer)
{
    const QString c = plainComputer(computer);
    QString name = c.isEmpty() ? tr("From another computer", "a folder in Downloads: files dropped on the Zirah Remote app on a computer that gave no name")
                               : tr("From %1", "a folder in Downloads: files dropped on the Zirah Remote app on that computer").arg(c);
    name.replace(u'/', u' ');
    while (name.startsWith(u'.')) name.remove(0, 1);
    return name.trimmed().isEmpty() ? QStringLiteral("Zirah Remote") : name.trimmed();
}

bool RemoteFiles::start(const QString &id, int fd, const QString &computer)
{
    if (fd < 0) return false;
    if (m_keepers.contains(id)) {
        ::close(fd);
        return false;
    }
    auto fail = [&](const char *why) {
        qWarning("zirah-shell: remote desktop: no dropped files for this connection (%s)", why);
        ::close(fd);
        return false;
    };
    // Downloads (made if it isn't there), then its folder for this computer, by
    // descriptor all the way: never through a link someone left there
    const QString downloads = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    if (downloads.isEmpty() || QDir::cleanPath(downloads) == QDir::cleanPath(QDir::homePath()) || !QDir().mkpath(downloads)) return fail("no Downloads");
    const int down = ::open(QFile::encodeName(downloads).constData(), O_PATH | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (down < 0) return fail("no Downloads");
    if (!m_swept) {
        m_swept = true;
        std::thread([where = QFile::encodeName(downloads)] { sweepParts(where); }).detach();
    }
    const QString name = folderName(computer);
    const QByteArray nameBytes = QFile::encodeName(name);
    bool made = ::mkdirat(down, nameBytes.constData(), 0755) == 0;
    if (!made && errno != EEXIST) {
        ::close(down);
        return fail("its folder");
    }
    const int folder = ::openat(down, nameBytes.constData(), O_PATH | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    struct stat st{};
    if (folder < 0 || ::fstat(folder, &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != ::getuid()) {
        if (folder >= 0) ::close(folder);
        if (made) ::unlinkat(down, nameBytes.constData(), AT_REMOVEDIR);
        ::close(down);
        return fail("its folder");
    }
    int ctl[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0, ctl) != 0) {
        ::close(folder);
        ::close(down);
        return fail("socket");
    }
    // Above 5, so moving them to 3, 4 and 5 in the keeper can't overwrite one with another
    const int theirLine = fcntl(fd, F_DUPFD_CLOEXEC, 10), theirShell = fcntl(ctl[1], F_DUPFD_CLOEXEC, 10),
              theirFolder = fcntl(folder, F_DUPFD_CLOEXEC, 10);
    ::close(fd);
    ::close(ctl[1]);
    if (theirLine < 0 || theirShell < 0 || theirFolder < 0) {
        for (int f : {theirLine, theirShell, theirFolder, folder, down}) if (f >= 0) ::close(f);
        ::close(ctl[0]);
        qWarning("zirah-shell: remote desktop: no dropped files for this connection (descriptors)");
        return false;
    }
    Keeper k;
    k.control = ctl[0];
    k.computer = computer;
    k.folder = QDir(downloads).filePath(name);
    k.down = down;
    k.dir = folder;
    k.name = nameBytes;
    k.tag = QByteArray::number(QRandomGenerator::system()->generate64(), 16);
    k.folderKey = QStringLiteral("%1:%2").arg(quint64(st.st_dev)).arg(quint64(st.st_ino));
    Folder &f = m_folders[k.folderKey];
    ++f.users;
    f.made = f.made || made;
    k.process = new QProcess(this);
    k.process->setProcessChannelMode(QProcess::ForwardedChannels);   // (its messages go to the journal with the shell's)
    k.process->setStandardInputFile(QProcess::nullDevice());
    k.process->setChildProcessModifier([us = ::getpid(), theirLine, theirShell, theirFolder] {
        ::prctl(PR_SET_PDEATHSIG, SIGTERM);
        if (::getppid() != us) ::_exit(127);
        if (::dup2(theirLine, 3) != 3 || ::dup2(theirShell, 4) != 4 || ::dup2(theirFolder, 5) != 5) ::_exit(126);
    });
    // Nothing else of the shell's (Qt closes the rest after the modifier ran)
    QProcess::UnixProcessParameters params;
    params.flags = QProcess::UnixProcessFlag::CloseFileDescriptors | QProcess::UnixProcessFlag::ResetSignalHandlers;
    params.lowestFileDescriptorToClose = 6;
    k.process->setUnixProcessParameters(params);
    connect(k.process, &QProcess::finished, this, [this, id] { gone(id, QStringLiteral("ended")); });
    connect(k.process, &QProcess::errorOccurred, this, [this, id](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        qWarning("zirah-shell: remote desktop: %s isn't there: no dropped files", qPrintable(kKeeper));
        QTimer::singleShot(0, this, [this, id] { gone(id, QStringLiteral("missing")); });
    });
    k.notifier = new QSocketNotifier(qintptr(k.control), QSocketNotifier::Read, this);
    connect(k.notifier, &QSocketNotifier::activated, this, [this, id] { fromKeeper(id); });
    QProcess *p = k.process;
    m_keepers.insert(id, k);
    // (the computer's name in its environment, never in its arguments: every
    // account here may read a program's arguments, only this one its environment)
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("ZIRAH_REMOTE_FROM"), computer.left(128));
    p->setProcessEnvironment(env);
    p->start(kKeeper, {QStringLiteral("--tag"), QString::fromLatin1(k.tag)});
    for (int f : {theirLine, theirShell, theirFolder}) ::close(f);
    return true;
}

void RemoteFiles::send(Keeper &k, const char *kind, const QJsonObject &body)
{
    if (k.control < 0) return;
    const QByteArray m = QByteArray(kind) + ' ' + QJsonDocument(body).toJson(QJsonDocument::Compact);
    ::send(k.control, m.constData(), size_t(m.size()), MSG_NOSIGNAL | MSG_DONTWAIT);
}

void RemoteFiles::fromKeeper(const QString &id)
{
    for (;;) {
        auto it = m_keepers.find(id);
        if (it == m_keepers.end() || it->control < 0) return;
        char buf[1024];
        const ssize_t n = ::recv(it->control, buf, sizeof buf, MSG_DONTWAIT);
        if (n == 0) {
            it->notifier->setEnabled(false);
            return;
        }
        if (n < 0) return;
        const QByteArray packet(buf, int(n));
        const int sp = packet.indexOf(' ');
        const QByteArray kind = sp < 0 ? packet : packet.left(sp);
        const QJsonObject body = QJsonDocument::fromJson(sp < 0 ? QByteArray() : packet.mid(sp + 1)).object();
        Keeper &k = *it;
        const qint64 number = body.value(QLatin1String("n")).toInteger(-1);
        if (kind == "may") {
            // The shell decides: never while this Zirah is locked (whoever is
            // here then can't see what comes)
            if (number <= 0 || Typing::locked()) {
                send(k, "no", QJsonObject{{QStringLiteral("n"), number}, {QStringLiteral("why"), QStringLiteral("locked")}});
            } else {
                k.busy = number;
                k.cancelled = false;
                send(k, "ok", QJsonObject{{QStringLiteral("n"), number}});
                watchLock();
            }
        } else if (kind == "drop") {
            // Its hidden file that didn't come whole (emptied): taken away
            // here, by the folder's descriptor, and only one of its own
            const QByteArray part = body.value(QLatin1String("part")).toString().toUtf8();
            const QByteArray mine = ".zirah-remote-" + k.tag + '-';
            if (part.size() < 96 && part.startsWith(mine) && part.endsWith(".part") && !part.contains('/')) ::unlinkat(k.dir, part.constData(), 0);
            if (number == k.busy) k.busy = 0;
        } else if (kind == "got") {
            if (number == k.busy) k.busy = 0;
            const QString name = body.value(QLatin1String("name")).toString().left(255);
            if (name.isEmpty()) continue;
            RemoteFonts::instance()->came(id, name);   // (letters with no font here: offered once)
            const qint64 size = qint64(qBound(0.0, body.value(QLatin1String("size")).toDouble(), 1e15));
            if (k.gotCount == 0) k.since.start();
            if (k.gotNames.size() < 3) k.gotNames.append(name);
            ++k.gotCount;
            k.gotBytes += size;
            qInfo("zirah-shell: remote desktop: a file came from the other computer (%lld bytes)", size);
            // One notification for what comes together (and one at least
            // every ten seconds while they keep coming)
            if (!k.tell) {
                k.tell = new QTimer(this);
                k.tell->setSingleShot(true);
                k.tell->setInterval(1500);
                connect(k.tell, &QTimer::timeout, this, [this, id] { notify(id); });
            }
            if (k.since.elapsed() > 10000) {
                k.tell->stop();
                notify(id);
            } else {
                k.tell->start();
            }
        } else if (kind == "bye") {
            qInfo("zirah-shell: remote desktop: dropped files end (%s)", qPrintable(body.value(QLatin1String("why")).toString().left(16)));
        }
    }
}

void RemoteFiles::notify(const QString &id)
{
    auto it = m_keepers.find(id);
    if (it == m_keepers.end() || it->gotCount == 0) return;
    QStringList shown = it->gotNames;
    const int count = it->gotCount;
    const QString folder = it->folder;
    const QString computer = it->computer;
    const qint64 bytes = it->gotBytes;
    it->gotNames.clear();
    it->gotCount = 0;
    it->gotBytes = 0;
    emit came(id, count, bytes);
    NotificationServer *n = NotificationServer::instance();
    if (!n) return;
    const QString from = plainComputer(computer);
    const QString summary = from.isEmpty() ? tr("%n file(s) from another computer", "dropped on the Zirah Remote app on a computer that gave no name", count)
                                           : tr("%n file(s) from %1", "dropped on the Zirah Remote app on that computer", count).arg(from);
    if (count > shown.size()) shown.append(tr("%n more", "", int(count - shown.size())));
    const QString body = tr("%1 (%2), in Downloads › %3").arg(shown.join(QStringLiteral(", ")), sizeText(bytes), QDir(folder).dirName());
    if (!m_listening) {
        m_listening = true;
        connect(n, &NotificationServer::actionInvoked, this, [this](uint which, const QString &) {
            const QString folder = m_notes.take(which);
            if (!folder.isEmpty()) ShellController::instance()->openFolder(folder);
        });
        connect(n, &NotificationServer::closed, this, [this](uint which, uint) { m_notes.remove(which); });
    }
    const uint note = n->notify(tr("Remote desktop"), 0, QStringLiteral("org.zirah.Files"), summary, body, {QStringLiteral("default"), tr("Open folder")},
                                {{QStringLiteral("category"), QStringLiteral("transfer.complete")}}, -1);   // a banner for a moment, then in the list
    if (note) m_notes.insert(note, folder);
}

void RemoteFiles::gone(const QString &id, const QString &why)
{
    auto it = m_keepers.find(id);
    if (it == m_keepers.end()) return;
    if (it->tell && it->tell->isActive()) {
        it->tell->stop();
        notify(id);
        it = m_keepers.find(id);
        if (it == m_keepers.end()) return;
    }
    Keeper k = *it;
    m_keepers.erase(it);
    if (k.tell) k.tell->deleteLater();
    if (k.notifier) k.notifier->deleteLater();
    if (k.control >= 0) ::close(k.control);
    watchLock();
    // Once the keeper ended: its hidden files that didn't come whole, and the
    // folder if it was made for a connection, nothing's in it and no other
    // connection from that computer has it
    Folder &f = m_folders[k.folderKey];
    const bool lastOne = --f.users <= 0;
    const bool made = f.made;
    if (lastOne) m_folders.remove(k.folderKey);
    auto tidy = [k, lastOne, made] { RemoteFiles::tidy(k, lastOne, made); };
    if (k.process) {
        k.process->disconnect(this);
        if (k.process->state() != QProcess::NotRunning) {
            // (its line closed: it ends by itself; else in two seconds)
            QProcess *p = k.process;
            QTimer::singleShot(2000, p, [p] { p->kill(); });
            connect(p, &QProcess::finished, p, tidy);
            connect(p, &QProcess::finished, p, &QObject::deleteLater);
        } else {
            k.process->deleteLater();
            tidy();
        }
    } else {
        tidy();
    }
    if (why != QLatin1String("stop")) qInfo("zirah-shell: remote desktop: no more dropped files for this connection (%s)", qPrintable(why));
}

void RemoteFiles::tidy(Keeper k, bool lastOne, bool made)
{
    if (k.dir >= 0) {
        // (read through its own descriptor: the folder it was, never a link put there since)
        const int list = ::openat(k.dir, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (DIR *d = list >= 0 ? ::fdopendir(list) : nullptr) {
            const QByteArray mine = ".zirah-remote-" + k.tag + '-';
            QList<QByteArray> parts;
            while (dirent *e = ::readdir(d)) {
                const QByteArray name(e->d_name);
                if (name.startsWith(mine) && name.endsWith(".part")) parts.append(name);
            }
            for (const QByteArray &name : std::as_const(parts)) ::unlinkat(k.dir, name.constData(), 0);
            ::closedir(d);
        } else if (list >= 0) {
            ::close(list);
        }
    }
    if (lastOne && made && k.down >= 0 && k.dir >= 0) {
        // Only that folder, still there under its name, and only if empty
        struct stat was{}, now{};
        if (::fstat(k.dir, &was) == 0 && ::fstatat(k.down, k.name.constData(), &now, AT_SYMLINK_NOFOLLOW) == 0 && S_ISDIR(now.st_mode)
            && now.st_dev == was.st_dev && now.st_ino == was.st_ino)
            ::unlinkat(k.down, k.name.constData(), AT_REMOVEDIR);
    }
    if (k.dir >= 0) ::close(k.dir);
    if (k.down >= 0) ::close(k.down);
}

void RemoteFiles::watchLock()
{
    // While a file comes: the Zirah locking stops it (as typing stops)
    bool busy = false;
    for (const Keeper &k : std::as_const(m_keepers)) busy = busy || (k.busy > 0 && !k.cancelled);
    if (!busy) {
        if (m_lock) m_lock->stop();
        return;
    }
    if (!m_lock) {
        m_lock = new QTimer(this);
        m_lock->setInterval(1000);
        connect(m_lock, &QTimer::timeout, this, [this] {
            if (Typing::locked()) {
                for (auto it = m_keepers.begin(); it != m_keepers.end(); ++it) {
                    if (it->busy <= 0 || it->cancelled) continue;
                    it->cancelled = true;
                    send(*it, "cancel", QJsonObject{{QStringLiteral("n"), it->busy}, {QStringLiteral("why"), QStringLiteral("locked")}});
                }
            }
            watchLock();
        });
    }
    if (!m_lock->isActive()) m_lock->start();
}

void RemoteFiles::ended(const QString &id)
{
    auto it = m_keepers.find(id);
    if (it == m_keepers.end()) return;
    send(*it, "stop", {});
    gone(id, QStringLiteral("stop"));
}
