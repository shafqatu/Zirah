// zirah-backup: Zirah Backup's background program, without a window (the
// Control Panel's Backup page is its face).
//
//   zirah-backup run [--now]       back up if one is due (the user timer looks
//                                   every 15 minutes), or now; then thin out the
//                                   old backups by the keeping rule
//   zirah-backup run --first       now, the most important folders first (after a
//                                   disk warning): passwords and keys, documents,
//                                   desktop, pictures, mail, each its own backup,
//                                   then everything as usual
//   zirah-backup status            what happened, as JSON
//   zirah-backup init --drive UUID [--folder F] [--existing]
//   zirah-backup init --sftp sftp:user@host:/path [--existing]
//                                   make a new backup there, keeping a new password
//                                   in the keyring and printing it once (to be
//                                   written down); with --existing, use the backup
//                                   that's there, its password read from stdin
//   zirah-backup restic CMD ARGS…  restic on the backup, with its password (for the
//                                   Control Panel: snapshots, ls, find, dump,
//                                   restore, stats, unlock)
//   zirah-backup locker …          Lockers' copies of containers, boxes and VMs
//                                   (zirah-lockers backup, src/lockers/copy), in the
//                                   same backup, tagged zirah-locker:
//     locker put NAME PART COPY KIND --stdin FILE
//                                   one part of a copy from standard input (a box's
//                                   system, saved data, a VM's disk…) as the file
//                                   NAME.FILE
//     locker put NAME PART COPY KIND [--exclude PATTERN]… -- PATH…
//                                   one part from folders in the home folder (a box's
//                                   home, a VM's folder)
//     locker snapshots              the copies' parts, as JSON
//     locker forget [--prune] ID…   parts that go (only Lockers' own)
//   Only these, with names checked: the commands restic runs and the files it
//   reads are never the caller's choice, so no one gets the password by them.
//
// The password goes from the keyring to restic only through RESTIC_PASSWORD
// in restic's own environment: never in its arguments, never in a file.
#include "backupcore.h"
#include "backupsecret.h"
#include "runner.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QJsonArray>
#include <QSet>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <string>
#include <unistd.h>
#include <vector>

using namespace zirah::backup;

namespace
{
QString tr(const char *text) { return QCoreApplication::translate("Backup", text); }

void complain(const QString &words) { std::fprintf(stderr, "%s\n", qPrintable(words)); }

void usage(FILE *to)
{
    std::fputs("Usage:\n"
               "  zirah-backup run [--now] [--first]\n"
               "  zirah-backup status\n"
               "  zirah-backup init (--drive UUID [--folder FOLDER] | --sftp sftp:user@host:/path) [--existing]\n"
               "  zirah-backup restic snapshots|ls|find|dump|restore|stats|unlock [ARGS…]\n"
               "  zirah-backup locker put NAME PART COPY KIND (--stdin FILE | [--exclude PATTERN]… -- PATH…)\n"
               "  zirah-backup locker snapshots\n"
               "  zirah-backup locker forget [--prune] ID…\n",
               to);
}

// 30 characters in groups of five, from 32 that can't be mistaken for each
// other when written down (no 0/O, no 1/I): 150 bits.
QByteArray makePassword()
{
    static const char alphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    QRandomGenerator *random = QRandomGenerator::system();
    QByteArray out;
    for (int i = 0; i < 30; ++i) {
        if (i > 0 && i % 5 == 0) out += '-';
        out += alphabet[random->bounded(32)];
    }
    return out;
}

// A typed password as it was printed: "abcde fghjk…" → "ABCDE-FGHJK-…"
QByteArray asPrinted(const QByteArray &typed)
{
    QByteArray letters;
    for (const char ch : typed)
        if (ch != '-' && ch != ' ') letters += char(std::toupper(static_cast<unsigned char>(ch)));
    if (letters.size() != 30) return {};
    QByteArray out;
    for (int i = 0; i < 30; ++i) {
        if (i > 0 && i % 5 == 0) out += '-';
        out += letters.at(i);
    }
    return out;
}

QString makeId()
{
    QByteArray bytes(16, Qt::Uninitialized);
    QRandomGenerator::system()->fillRange(reinterpret_cast<quint32 *>(bytes.data()), 4);
    return QString::fromLatin1(bytes.toHex());
}

// restic once, waiting for it (init and its checks)
int runRestic(const QStringList &args, const QString &repo, const QByteArray &password, const Config &c, QString *errorText)
{
    QProcess p;
    p.setProcessEnvironment(resticEnvironment(repo, password));
    p.setProcessChannelMode(QProcess::SeparateChannels);
    p.start(resticProgram(), args + extraOptions(c));
    if (!p.waitForStarted(30000)) {
        if (errorText) *errorText = p.errorString();
        return -1;
    }
    p.closeWriteChannel();
    p.waitForFinished(-1);
    if (errorText) *errorText = QString::fromUtf8(p.readAllStandardError());
    return p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1;
}

int init(const QStringList &args)
{
    QString uuid, folder, sftp;
    bool existing = false;
    for (int i = 0; i < args.size(); ++i) {
        const QString &a = args.at(i);
        if (a == QLatin1String("--drive") && i + 1 < args.size()) uuid = args.at(++i);
        else if (a == QLatin1String("--folder") && i + 1 < args.size()) folder = args.at(++i);
        else if (a == QLatin1String("--sftp") && i + 1 < args.size()) sftp = args.at(++i);
        else if (a == QLatin1String("--existing")) existing = true;
        else {
            usage(stderr);
            return 2;
        }
    }
    if (uuid.isEmpty() == sftp.isEmpty()) {
        usage(stderr);
        return 2;
    }
    if (resticProgram().isEmpty()) {
        complain(explain(NoRestic, {}, {}).words);
        return NoRestic;
    }

    // The settings stay (what's left out, how often); where changes
    const Config before = readConfig();
    Config c = before;
    QString repo;
    if (!uuid.isEmpty()) {
        const Drive d = driveByUuid(uuid);
        c.kind = QStringLiteral("drive");
        c.driveUuid = uuid;
        c.driveLabel = d.label;
        if (d.mount.isEmpty()) {
            complain(explain(DriveMissing, {}, c).words);
            return DriveMissing;
        }
        if (d.readOnly) {
            complain(tr("The drive “%1” can only be read, not written to.").arg(d.label));
            return Failed;
        }
        if (folder.isEmpty()) folder = QString::fromLatin1(kDriveFolder) + u'/' + hostFolderName();
        folder = QDir::cleanPath(folder);
        if (folder.startsWith(u'/') || folder.startsWith(QLatin1String("..")) || folder == QLatin1String(".")) {
            complain(tr("That folder isn’t on the drive."));
            return 2;
        }
        c.driveFolder = folder;
        c.driveSize = d.size;
        c.driveUsb = d.usb;
        c.sftp.clear();
        repo = d.mount + u'/' + folder;
    } else {
        if (!sftp.startsWith(QLatin1String("sftp:")) || serverName(sftp).isEmpty()) {
            complain(tr("That isn’t an SSH place (sftp:you@computer:/folder)."));
            return 2;
        }
        c.kind = QStringLiteral("sftp");
        c.sftp = sftp;
        c.driveUuid.clear();
        c.driveFolder.clear();
        c.driveLabel.clear();
        c.driveSize = 0;
        c.driveUsb = false;
        repo = sftp;
    }

    const QString id = makeId();
    const QString label = c.kind == QLatin1String("drive") ? tr("Zirah Backup password (the drive “%1”)").arg(c.driveLabel)
                                                           : tr("Zirah Backup password (%1)").arg(serverName(c.sftp));
    QByteArray password;
    QString why, errorText;
    if (existing) {
        // The person types it; check it opens the backup before keeping it
        std::string line;
        int ch;
        while ((ch = std::getchar()) != EOF && ch != '\n') line.push_back(char(ch));
        QByteArray typed(line.data(), qsizetype(line.size()));
        std::fill(line.begin(), line.end(), '\0');
        if (typed.endsWith('\r')) typed.chop(1);
        if (typed.isEmpty()) {
            complain(tr("Type the backup’s password."));
            return NoPassword;
        }
        QList<QByteArray> tries{typed};
        const QByteArray printed = asPrinted(typed);
        if (!printed.isEmpty() && printed != typed) tries << printed;
        int code = -1;
        for (QByteArray &t : tries) {
            code = runRestic({QStringLiteral("cat"), QStringLiteral("config")}, repo, t, c, &errorText);
            if (code == 0) {
                password = t;
                break;
            }
            if (explain(code, errorText, c).kind != QLatin1String("password")) break;
        }
        for (QByteArray &t : tries) wipe(t);
        wipe(typed);
        if (password.isEmpty()) {
            complain(explain(code, errorText, c).words);
            return code > 0 ? code : Failed;
        }
        if (!storePassword(id, label, password, &why)) {
            wipe(password);
            complain(why);
            return NoPassword;
        }
    } else {
        if (c.kind == QLatin1String("drive") && QFileInfo::exists(repo + QStringLiteral("/config"))) {
            complain(tr("There’s a backup on this drive already: use it, with its password."));
            return Exists;
        }
        password = makePassword();
        // Kept first: a backup whose password got lost would be no use to anyone
        if (!storePassword(id, label, password, &why)) {
            wipe(password);
            complain(why);
            return NoPassword;
        }
        if (c.kind == QLatin1String("drive")) QDir().mkpath(repo);
        const int code = runRestic({QStringLiteral("init")}, repo, password, c, &errorText);
        if (code != 0) {
            clearPassword(id);
            wipe(password);
            complain(explain(code, errorText, c).words);
            return code > 0 ? code : Failed;
        }
    }

    // The old backup's password stays in the keyring: it still opens the old backup
    c.repoId = id;
    c.ready = true;
    if (!writeConfig(c, &why)) {
        wipe(password);
        complain(tr("The settings couldn’t be saved: %1").arg(why));
        return Failed;
    }
    // A new place starts a new history; the same one again (its password
    // typed in again) keeps it
    const bool samePlace = before.ready && before.kind == c.kind && before.driveUuid == c.driveUuid
                        && before.driveFolder == c.driveFolder && before.sftp == c.sftp;
    if (!samePlace) writeStatus({});
    if (!existing) {
        std::fwrite(password.constData(), 1, size_t(password.size()), stdout);
        std::fputc('\n', stdout);
        std::fflush(stdout);
    }
    wipe(password);
    return Ok;
}

// restic in this process's place, on the backup with its password: its
// output, its standard input and its exit code are the caller's
int execRestic(const QList<QByteArray> &args)
{
    const Config c = readConfig();
    int code = Ok;
    const QString repo = repository(c, &code);
    if (repo.isEmpty()) {
        complain(explain(code, {}, c).words);
        return code;
    }
    const QString program = resticProgram();
    if (program.isEmpty()) {
        complain(explain(NoRestic, {}, c).words);
        return NoRestic;
    }
    QString why;
    QByteArray password = readPassword(c.repoId, &why);
    if (password.isEmpty()) {
        complain(why);
        return NoPassword;
    }
    for (const QByteArray &k : foreignVariables()) ::unsetenv(k.constData());
    ::setenv("RESTIC_REPOSITORY", QFile::encodeName(repo).constData(), 1);
    ::setenv("RESTIC_PASSWORD", password.constData(), 1);
    ::setenv("SSH_ASKPASS_REQUIRE", "never", 1);
    // With --json, progress once a second (restic's own pace would be 60 a second)
    ::setenv("RESTIC_PROGRESS_FPS", "1", 1);
    wipe(password);

    std::vector<QByteArray> keep;
    keep.push_back(QFile::encodeName(program));
    keep.push_back(args.value(0));
    for (const QString &o : extraOptions(c)) keep.push_back(o.toLocal8Bit());
    for (qsizetype i = 1; i < args.size(); ++i) keep.push_back(args.at(i));
    std::vector<char *> list;
    for (QByteArray &b : keep) list.push_back(b.data());
    list.push_back(nullptr);
    std::fflush(stdout);
    std::fflush(stderr);
    ::execv(keep.front().constData(), list.data());
    complain(tr("restic couldn’t be started: %1").arg(QString::fromLocal8Bit(std::strerror(errno))));
    return NoRestic;
}

int resticCommand(int argc, char *argv[], int first)
{
    static const QSet<QByteArray> allowed{"snapshots", "ls", "find", "dump", "restore", "stats", "unlock"};
    if (first >= argc || !allowed.contains(QByteArray(argv[first]))) {
        complain(tr("zirah-backup passes on only these restic commands: snapshots, ls, find, dump, restore, stats, unlock."));
        return NotAllowed;
    }
    QList<QByteArray> args;
    for (int i = first; i < argc; ++i) args << QByteArray(argv[i]);
    return execRestic(args);
}

// ---- Lockers' copies --------------------------------------------------------

bool matches(const QString &text, const char *pattern)
{
    return QRegularExpression(QString::fromLatin1(pattern)).match(text).hasMatch();
}

// Container, box and VM names (Podman's rule, which Lockers' VM names keep too)
bool validLocker(const QString &name) { return matches(name, "^[a-zA-Z0-9][a-zA-Z0-9_.-]{0,127}$"); }

int lockerPut(const QStringList &a)
{
    static const QSet<QString> parts{QStringLiteral("settings"), QStringLiteral("system"), QStringLiteral("home"), QStringLiteral("data"),
                                     QStringLiteral("image"), QStringLiteral("files"), QStringLiteral("disk")};
    static const QSet<QString> kinds{QStringLiteral("box"), QStringLiteral("container"), QStringLiteral("project"), QStringLiteral("vm")};
    if (a.size() < 6) {
        usage(stderr);
        return 2;
    }
    const QString name = a.at(0), part = a.at(1), copy = a.at(2), kind = a.at(3);
    if (!validLocker(name) || !parts.contains(part) || !matches(copy, "^[0-9]{8}T[0-9]{6}Z$") || !kinds.contains(kind)) {
        complain(tr("That isn’t one of Lockers’ copies."));
        return NotAllowed;
    }
    QList<QByteArray> args{"backup", "--json", "--tag", kLockerTag};
    for (const QString &t : {QStringLiteral("locker=") + name, QStringLiteral("part=") + part, QStringLiteral("copy=") + copy,
                             QStringLiteral("kind=") + kind})
        args << "--tag" << t.toUtf8();
    if (a.at(4) == QLatin1String("--stdin")) {
        const QString file = a.value(5);
        if (a.size() != 6 || !matches(file, "^[a-zA-Z0-9][a-zA-Z0-9_.-]{0,200}$")) {
            complain(tr("That isn’t one of Lockers’ copies."));
            return NotAllowed;
        }
        args << "--stdin" << "--stdin-filename" << (name + u'.' + file).toUtf8();
        return execRestic(args);
    }
    // Folders: only in the home folder, as they are (no links followed out of it)
    args << "--exclude-caches" << "--one-file-system";
    qsizetype i = 4;
    for (; i + 1 < a.size() && a.at(i) == QLatin1String("--exclude"); i += 2) {
        if (a.at(i + 1).isEmpty() || a.at(i + 1).startsWith(u'-')) {
            complain(tr("That isn’t one of Lockers’ copies."));
            return NotAllowed;
        }
        args << "--exclude" << a.at(i + 1).toUtf8();
    }
    if (i >= a.size() || a.at(i) != QLatin1String("--") || i + 1 >= a.size()) {
        usage(stderr);
        return 2;
    }
    const QString home = QDir::homePath();
    args << "--";
    for (++i; i < a.size(); ++i) {
        const QFileInfo fi(a.at(i));
        const QString real = fi.canonicalFilePath();
        if (!fi.isAbsolute() || real.isEmpty() || !real.startsWith(home + u'/') || real != QDir::cleanPath(a.at(i))) {
            complain(tr("Lockers copies only folders in your home folder."));
            return NotAllowed;
        }
        args << QFile::encodeName(real);
    }
    return execRestic(args);
}

// restic's answer, read here (the ids a forget may name are checked against it)
QByteArray resticOutput(const QStringList &args, int *code)
{
    const Config c = readConfig();
    int where = Ok;
    const QString repo = repository(c, &where);
    if (repo.isEmpty()) {
        *code = where;
        complain(explain(where, {}, c).words);
        return {};
    }
    QString why;
    QByteArray password = readPassword(c.repoId, &why);
    if (password.isEmpty()) {
        *code = NoPassword;
        complain(why);
        return {};
    }
    QProcess p;
    p.setProcessEnvironment(resticEnvironment(repo, password));
    wipe(password);
    p.start(resticProgram(), args + extraOptions(c));
    if (!p.waitForStarted(30000)) {
        *code = NoRestic;
        return {};
    }
    p.closeWriteChannel();
    p.waitForFinished(-1);
    *code = p.exitStatus() == QProcess::NormalExit ? p.exitCode() : Failed;
    if (*code != 0) std::fputs(p.readAllStandardError().constData(), stderr);
    return p.readAllStandardOutput();
}

int lockerForget(const QStringList &a)
{
    QStringList ids = a;
    const bool prune = ids.removeAll(QStringLiteral("--prune")) > 0;
    if (ids.isEmpty()) {
        usage(stderr);
        return 2;
    }
    int code = Ok;
    const QByteArray out = resticOutput({QStringLiteral("snapshots"), QStringLiteral("--json"), QStringLiteral("--tag"), QString::fromLatin1(kLockerTag)}, &code);
    if (code != 0) return code;
    QSet<QString> ours;
    for (const QJsonValue &v : QJsonDocument::fromJson(out).array()) ours.insert(v.toObject().value(QLatin1String("id")).toString());
    QList<QByteArray> args{"forget"};
    for (const QString &id : ids) {
        // Whole ids only, and only Lockers' copies: never a backup of your files
        if (!matches(id, "^[0-9a-f]{64}$") || !ours.contains(id)) {
            complain(tr("%1 isn’t one of Lockers’ copies.").arg(id.left(12)));
            return NotAllowed;
        }
        args << id.toLatin1();
    }
    if (prune) args << "--prune";
    return execRestic(args);
}

int lockerCommand(const QStringList &a)
{
    const QString what = a.value(0);
    if (what == QLatin1String("put")) return lockerPut(a.mid(1));
    if (what == QLatin1String("snapshots") && a.size() == 1)
        return execRestic({"snapshots", "--json", "--tag", kLockerTag});
    if (what == QLatin1String("forget")) return lockerForget(a.mid(1));
    usage(stderr);
    return 2;
}

int status()
{
    QJsonObject s = readStatus();
    const Config c = readConfig();
    s.insert(QStringLiteral("ready"), c.ready);
    s.insert(QStringLiteral("enabled"), c.enabled);
    if (c.ready) {
        const QDateTime last = parseTime(s.value(QLatin1String("lastSuccess")).toString());
        s.insert(QStringLiteral("due"), isDue(last, c.every, QDateTime::currentDateTimeUtc()));
    }
    std::fputs(QJsonDocument(s).toJson(QJsonDocument::Indented).constData(), stdout);
    return Ok;
}
}   // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-backup"));
    const QString command = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QString();
    if (command == QLatin1String("run")) {
        const QStringList rest = app.arguments().mid(2);
        // --first: "Back up now" after a disk warning (the shell's notice, Hardware › Storage):
        // the most important folders first, each its own backup, then everything
        for (const QString &a : rest)
            if (a != QLatin1String("--now") && a != QLatin1String("--first")) {
                usage(stderr);
                return 2;
            }
        const bool first = rest.contains(QStringLiteral("--first"));
        return Runner(rest.contains(QStringLiteral("--now")) || first, first).exec();
    }
    if (command == QLatin1String("status")) return status();
    if (command == QLatin1String("init")) return init(app.arguments().mid(2));
    if (command == QLatin1String("restic")) return resticCommand(argc, argv, 2);
    if (command == QLatin1String("locker")) return lockerCommand(app.arguments().mid(2));
    if (command == QLatin1String("--help") || command == QLatin1String("-h")) {
        usage(stdout);
        return 0;
    }
    usage(stderr);
    return 2;
}
