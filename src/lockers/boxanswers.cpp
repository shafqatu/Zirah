#include "boxanswers.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>

#include <algorithm>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace lockers::answers
{
namespace
{
QString homeDir(const QString &given)
{
    const QString h = given.isEmpty() ? QDir::homePath() : given;
    const QString real = QFileInfo(h).canonicalFilePath();
    return real.isEmpty() ? QDir::cleanPath(h) : real;
}
QString configDir()
{
    const QString c = qEnvironmentVariable("XDG_CONFIG_HOME");
    return (c.isEmpty() ? QDir::homePath() + QStringLiteral("/.config") : c) + QStringLiteral("/zirah/lockers");
}

// One writer at a time, whoever it is (Lockers, Terminal, two commands at once)
class Turn
{
  public:
    explicit Turn(const char *name)
    {
        const QString file = runtimeDir() + QStringLiteral("/") + QString::fromLatin1(name) + QStringLiteral(".turn");
        m_fd = open(QFile::encodeName(file).constData(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
        if (m_fd >= 0)
            while (flock(m_fd, LOCK_EX) != 0 && errno == EINTR) {}
    }
    ~Turn() { if (m_fd >= 0) close(m_fd); }
    Turn(const Turn &) = delete;

  private:
    int m_fd;
};

QByteArray slurp(const QString &path, qint64 most = 32 << 20)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.read(most) : QByteArray();
}
bool save(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(data);
    return f.commit();
}
QStringList strings(const QJsonValue &v)
{
    QStringList out;
    for (const QJsonValue &x : v.toArray())
        if (x.isString()) out << x.toString();
    return out;
}
bool below(const QString &path, const QString &folder) { return path.startsWith(folder + QLatin1Char('/')); }
bool in(const QString &path, const QString &folder) { return path == folder || below(path, folder); }

const QRegularExpression &commandName()
{
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9_+][A-Za-z0-9_.+-]*$"));
    return re;
}
QString localBin() { return QDir::homePath() + QStringLiteral("/.local/bin"); }
const QString kChangedMark = QStringLiteral("# zirah-box answers\n");

/** A small script of Lockers' own in ~/.local/bin: its text, or "" */
QString lockersScript(const QFileInfo &fi)
{
    if (fi.size() > 4096 || fi.isSymLink() || !fi.isFile()) return {};
    const QString text = QString::fromUtf8(slurp(fi.filePath(), 4096));
    return text.contains(QLatin1String("\n# zirah-box ")) ? text : QString();
}
}   // namespace

// ------------------------------------------------------------ where things are kept

QString settingsFile() { return configDir() + QStringLiteral("/box-commands.json"); }
QString promptFile() { return configDir() + QStringLiteral("/box-folders"); }
QString indexDir()
{
    const QString c = qEnvironmentVariable("XDG_CACHE_HOME");
    return (c.isEmpty() ? QDir::homePath() + QStringLiteral("/.cache") : c) + QStringLiteral("/zirah/lockers/commands");
}
QString linksDir() { return QDir::homePath() + QStringLiteral("/.local/share/zirah/box-commands"); }
QString runtimeDir()
{
    QString r = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (r.isEmpty()) r = QStringLiteral("/run/user/%1").arg(getuid());
    r += QStringLiteral("/zirah-lockers");
    QDir().mkpath(r);
    return r;
}

Tile tileFor(const QString &nameIn)
{
    // The image's own name (nginx for docker.io/library/nginx:alpine), its first letter and a colour from it
    QString name = nameIn.section('/', -1).section(':', 0, 0).section('@', 0, 0);
    if (name.isEmpty()) name = nameIn;
    static const QHash<QString, QString> known{
        {"postgres", "#2563EB"}, {"nginx", "#16A34A"}, {"valkey", "#DC2626"}, {"redis", "#DC2626"}, {"ubuntu", "#E95420"},
        {"fedora", "#3C6EB4"}, {"debian", "#A80030"}, {"arch", "#1793D1"}, {"alpine", "#0D597F"}, {"opensuse", "#4D9A2A"},
        {"rocky", "#0F9D76"}, {"mariadb", "#0E7490"}, {"mysql", "#0E7490"}, {"httpd", "#B91C1C"}, {"node", "#15803D"},
        {"python", "#2563EB"}, {"golang", "#0891B2"}, {"rust", "#B45309"}, {"jupyter", "#D97706"}, {"minimal-notebook", "#D97706"}};
    static const QStringList palette{"#2563EB", "#7C3AED", "#DB2777", "#DC2626", "#EA580C", "#16A34A", "#0D9488", "#0891B2", "#4F46E5", "#B45309"};
    QString hue;
    for (auto it = known.begin(); it != known.end(); ++it)
        if (name.startsWith(it.key())) { hue = it.value(); break; }
    if (hue.isEmpty()) {
        uint h = 0;
        for (const QChar ch : name) h = h * 31 + ch.unicode();
        hue = palette.at(h % palette.size());
    }
    QString letter = name.left(1).toUpper();
    if (letter.isEmpty() || !letter.at(0).isLetterOrNumber()) letter = QStringLiteral("?");
    return {letter, hue};
}

// ------------------------------------------------------------ what each box has

namespace
{
Box fromJson(const QByteArray &data)
{
    const QJsonObject o = QJsonDocument::fromJson(data).object();
    Box b;
    if (o.value("v").toInt() != 1) return b;
    b.name = o.value("box").toString();
    b.id = o.value("id").toString();
    b.system = o.value("system").toString();
    b.letter = o.value("letter").toString();
    b.hue = o.value("hue").toString();
    b.pm = o.value("pm").toString();
    b.home = o.value("home").toString();
    b.libc = o.value("libc").toString();
    b.stamp = o.value("stamp").toString();
    b.details = o.value("details").toBool();
    const QJsonObject commands = o.value("commands").toObject();
    b.commands.reserve(commands.size());
    for (auto it = commands.begin(); it != commands.end(); ++it) {
        const QJsonArray a = it.value().toArray();
        b.commands.insert(it.key(), {a.at(0).toString(), a.at(1).toString(), a.at(2).toString()});
    }
    return b;
}
QByteArray toJson(const Box &b)
{
    QJsonObject commands;
    for (auto it = b.commands.begin(); it != b.commands.end(); ++it) {
        const Command &c = it.value();
        commands.insert(it.key(), c.package.isEmpty() ? QJsonArray() : QJsonArray{c.package, c.version, c.about});
    }
    return QJsonDocument(QJsonObject{{"v", 1}, {"box", b.name}, {"id", b.id}, {"system", b.system}, {"letter", b.letter}, {"hue", b.hue}, {"pm", b.pm},
                                     {"home", b.home}, {"libc", b.libc}, {"stamp", b.stamp}, {"details", b.details}, {"commands", commands}})
        .toJson(QJsonDocument::Compact);
}
QString zirahFile() { return QFileInfo(indexDir()).path() + QStringLiteral("/zirah-commands.json"); }
}   // namespace

QList<Box> readBoxes()
{
    QList<Box> out;
    const QDir dir(indexDir());
    for (const QFileInfo &fi : dir.entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Name)) {
        Box b = fromJson(slurp(fi.filePath()));
        if (b.name.isEmpty() || b.name + QStringLiteral(".json") != fi.fileName()) continue;
        // Used last: its lock file is touched each time something opens in it
        struct stat st;
        if (stat(QFile::encodeName(runtimeDir() + '/' + b.name + QStringLiteral(".lock")).constData(), &st) == 0) b.used = st.st_mtim.tv_sec;
        out << b;
    }
    std::stable_sort(out.begin(), out.end(), [](const Box &a, const Box &b) { return a.used > b.used; });
    return out;
}

bool writeBox(const Box &b)
{
    if (b.name.isEmpty() || b.name.contains('/') || b.name.startsWith('.')) return false;
    return save(indexDir() + '/' + b.name + QStringLiteral(".json"), toJson(b));
}

Box readZirah() { return fromJson(slurp(zirahFile())); }
bool writeZirah(const Box &zirah) { return save(zirahFile(), toJson(zirah)); }

bool keepOnly(const QStringList &names)
{
    QStringList gone;
    const QDir dir(indexDir());
    for (const QFileInfo &fi : dir.entryInfoList({QStringLiteral("*.json")}, QDir::Files)) {
        const QString name = fi.fileName().chopped(5);
        if (names.contains(name)) continue;
        QFile::remove(fi.filePath());
        gone << name;
    }
    const Settings s = Settings::read();
    for (const Choice &c : s.commands)
        if (!names.contains(c.box) && !gone.contains(c.box)) gone << c.box;
    for (const Folder &f : s.folders)
        if (!f.box.isEmpty() && !names.contains(f.box) && !gone.contains(f.box)) gone << f.box;
    if (gone.isEmpty()) return false;
    Settings::change([&gone](Settings &now) { for (const QString &g : std::as_const(gone)) now.forgetBox(g); });
    return true;
}

int writeLinks(const QList<Box> &boxes)
{
    const Turn turn("links");
    QSet<QString> want;
    for (const Box &b : boxes)
        for (auto it = b.commands.keyBegin(); it != b.commands.keyEnd(); ++it) want.insert(*it);
    // Zirah's own stay Zirah's, also those only root uses (/usr/sbin)
    const QStringList own{"/usr/local/bin", "/usr/bin", "/bin", "/usr/games", "/usr/local/sbin", "/usr/sbin", "/sbin"};
    for (auto it = want.begin(); it != want.end();) {
        bool skip = zirahOnly(*it) || !commandName().match(*it).hasMatch();
        for (int i = 0; !skip && i < own.size(); ++i) skip = access(QFile::encodeName(own.at(i) + '/' + *it).constData(), X_OK) == 0;
        it = skip ? want.erase(it) : std::next(it);
    }
    const QString dir = linksDir();
    const QByteArray target = QFile::encodeName(kProgram);
    QSet<QString> have;
    for (const QString &name : QDir(dir).entryList(QDir::Files | QDir::System | QDir::Hidden | QDir::NoDotAndDotDot)) {
        // (only links: nothing else belongs here, and nothing else is touched)
        char to[512];
        const ssize_t n = readlink(QFile::encodeName(dir + '/' + name).constData(), to, sizeof to);
        if (n <= 0) continue;
        if (want.contains(name) && QByteArray(to, int(n)) == target) have.insert(name);
        else unlink(QFile::encodeName(dir + '/' + name).constData());
    }
    if (want.isEmpty()) { QDir().rmdir(dir); return 0; }
    QDir().mkpath(dir);
    for (const QString &name : std::as_const(want))
        if (!have.contains(name) && symlink(target.constData(), QFile::encodeName(dir + '/' + name).constData()) != 0 && errno != EEXIST) break;
    return int(want.size());
}

QString shortVersion(const QString &packageVersion)
{
    QString v = packageVersion;
    if (const qsizetype epoch = v.indexOf(':'); epoch > 0) v = v.mid(epoch + 1);
    const qsizetype cut = v.indexOf(QRegularExpression(QStringLiteral("[^0-9A-Za-z.]")));
    if (cut > 0) v = v.left(cut);
    return v.section('.', 0, 1);
}

// ------------------------------------------------------------ the person's choices and folders

Settings Settings::read()
{
    Settings s;
    const QJsonObject o = QJsonDocument::fromJson(slurp(settingsFile())).object();
    s.adopted = o.value("adopted").toBool();
    const QJsonObject commands = o.value("commands").toObject();
    for (auto it = commands.begin(); it != commands.end(); ++it) {
        const QJsonObject c = it.value().toObject();
        const QString box = c.value("box").toString();
        if (!box.isEmpty() && commandName().match(it.key()).hasMatch()) s.commands.insert(it.key(), {box, c.value("since").toInteger()});
    }
    const QJsonObject folders = o.value("folders").toObject();
    for (auto it = folders.begin(); it != folders.end(); ++it) {
        if (!it.key().startsWith('/')) continue;
        const QJsonObject f = it.value().toObject();
        Folder x;
        x.box = f.value("box").toString();
        x.sees = strings(f.value("sees"));
        x.told = strings(f.value("told"));
        x.commands = strings(f.value("commands"));
        x.lastBox = f.value("lastBox").toString();
        x.lastUsed = f.value("lastUsed").toInteger();
        s.folders.insert(it.key(), x);
    }
    return s;
}

bool Settings::change(const std::function<void(Settings &)> &with)
{
    const Turn turn("settings");
    Settings s = read();
    with(s);
    return s.write();
}

bool Settings::write() const
{
    QJsonObject c, f;
    for (auto it = commands.begin(); it != commands.end(); ++it) c.insert(it.key(), QJsonObject{{"box", it.value().box}, {"since", it.value().since}});
    QByteArray prompt;
    for (auto it = folders.begin(); it != folders.end(); ++it) {
        const Folder &x = it.value();
        if (x.empty()) continue;
        QJsonObject o;
        if (!x.box.isEmpty()) o.insert("box", x.box);
        if (!x.sees.isEmpty()) o.insert("sees", QJsonArray::fromStringList(x.sees));
        if (!x.told.isEmpty()) o.insert("told", QJsonArray::fromStringList(x.told));
        if (!x.commands.isEmpty()) o.insert("commands", QJsonArray::fromStringList(x.commands));
        if (!x.lastBox.isEmpty()) o.insert("lastBox", x.lastBox);
        if (x.lastUsed) o.insert("lastUsed", x.lastUsed);
        f.insert(it.key(), o);
        // For the prompt, which can't read JSON: letter, colour, box, folder
        if (!x.box.isEmpty() && !it.key().contains('\n') && !it.key().contains('\t')) {
            Tile t = tileFor(x.box);
            const QJsonObject b = QJsonDocument::fromJson(slurp(indexDir() + '/' + x.box + QStringLiteral(".json"))).object();
            if (!b.isEmpty()) t = {b.value("letter").toString(), b.value("hue").toString()};
            prompt += (t.letter + '\t' + t.hue + '\t' + x.box + '\t' + it.key() + '\n').toUtf8();
        }
    }
    if (prompt.isEmpty()) QFile::remove(promptFile());
    else save(promptFile(), prompt);
    QJsonObject o{{"v", 1}, {"commands", c}, {"folders", f}};
    if (adopted) o.insert("adopted", true);
    return save(settingsFile(), QJsonDocument(o).toJson());
}

QString Settings::folderWithBox(const QString &path) const
{
    QString best;
    for (auto it = folders.begin(); it != folders.end(); ++it)
        if (!it.value().box.isEmpty() && in(path, it.key()) && it.key().size() > best.size()) best = it.key();
    return best;
}

QString Settings::boxOf(const QString &path) const
{
    const QString f = folderWithBox(path);
    return f.isEmpty() ? QString() : folders.value(f).box;
}

void Settings::choose(const QString &command, const QString &box)
{
    if (!commandName().match(command).hasMatch() || zirahOnly(command)) return;
    if (box.isEmpty()) commands.remove(command);
    else commands.insert(command, {box, QDateTime::currentSecsSinceEpoch()});
}

void Settings::forgetBox(const QString &box)
{
    commands.removeIf([&box](const QMap<QString, Choice>::iterator &it) { return it.value().box == box; });
    for (Folder &f : folders) {
        if (f.box == box) f.box.clear();
        f.told.removeAll(box);
        if (f.lastBox == box) { f.lastBox.clear(); f.lastUsed = 0; f.commands.clear(); }
    }
    folders.removeIf([](const QMap<QString, Folder>::iterator &it) { return it.value().box.isEmpty() && it.value().lastUsed == 0; });
}

void writeChanged(const Settings &settings)
{
    const Turn turn("links");
    const QString dir = localBin();
    QSet<QString> want;
    for (auto it = settings.commands.begin(); it != settings.commands.end(); ++it)
        if (!zirahProgram(it.key(), QStringLiteral("/usr/local/bin:/usr/bin:/bin:/usr/games")).isEmpty()) want.insert(it.key());
    for (const QFileInfo &fi : QDir(dir).entryInfoList(QDir::Files)) {
        const QString text = lockersScript(fi);
        if (!text.contains(kChangedMark)) continue;
        if (!want.remove(fi.fileName())) QFile::remove(fi.filePath());
    }
    for (const QString &name : std::as_const(want)) {
        const QString path = dir + '/' + name;
        if (QFileInfo::exists(path) || QFileInfo(path).isSymLink()) continue;   // the person's own program goes first
        if (!save(path, QStringLiteral("#!/bin/sh\n%1# %2 comes from a Linux box: you changed it in Lockers › Terminal commands\nexec zirah-box cmd %2 \"$@\"\n")
                            .arg(kChangedMark, name).toUtf8())) continue;
        QFile::setPermissions(path, QFile::permissions(path) | QFile::ExeOwner | QFile::ExeGroup | QFile::ExeOther);
    }
}

void adoptOldScripts(const QList<Box> &boxes)
{
    static const QRegularExpression old(QStringLiteral("\\A#!/bin/sh\n# zirah-box ([^\n]+)\n# [^\n]*\n((?:# app [^\n]+\n)*)exec zirah-box run \\1 ([^ \n]+) \"\\$@\"\n\\z"));
    QMap<QString, QString> mine;
    QStringList done;
    for (const QFileInfo &fi : QDir(localBin()).entryInfoList(QDir::Files)) {
        const auto m = old.match(lockersScript(fi));
        if (!m.hasMatch() || m.captured(3) != fi.fileName()) continue;
        const Box *box = nullptr;
        bool others = false;
        for (const Box &b : boxes) {
            if (b.name == m.captured(1)) box = &b;
            else if (b.has(fi.fileName())) others = true;
        }
        // The Installer's boxes keep theirs: those aren't looked through (appsbox.cpp)
        if (!box || !box->has(fi.fileName()) || zirahOnly(fi.fileName())) continue;
        // One that came with an app was nobody's choice, so it's asked about if another box has it too
        if (m.captured(2).isEmpty() || others) mine.insert(fi.fileName(), box->name);
        done << fi.filePath();
    }
    Settings::change([&mine](Settings &s) {
        for (auto it = mine.begin(); it != mine.end(); ++it)
            if (!s.commands.contains(it.key())) s.choose(it.key(), it.value());
        s.adopted = true;
    });
    for (const QString &path : std::as_const(done)) QFile::remove(path);
}

// ------------------------------------------------------------ who answers

bool zirahOnly(const QString &command)
{
    static const QSet<QString> only{
        // passwords, keys and becoming somebody else
        "sudo", "sudoedit", "visudo", "su", "doas", "run0", "pkexec", "pkttyagent", "runuser", "login", "passwd", "chpasswd", "chage", "chsh", "chfn", "gpasswd",
        "ssh", "scp", "sftp", "ssh-add", "ssh-agent", "ssh-keygen", "ssh-copy-id", "ssh-keyscan", "ssh-askpass", "sshfs",
        "gpg", "gpg2", "gpgv", "gpgsm", "gpgconf", "gpg-agent", "gpg-connect-agent", "pass", "secret-tool", "age", "age-keygen",
        "cryptsetup", "systemd-cryptenroll", "systemd-creds", "tpm2", "fido2-token", "ykman",
        // the shells and what every script starts with: one from a box would break Zirah's own scripts
        "sh", "bash", "dash", "zsh", "env", "ls", "cat", "cp", "mv", "rm", "ln", "mkdir", "rmdir", "touch", "chmod", "chown", "echo", "printf", "test", "true", "false",
        "head", "tail", "cut", "tr", "sort", "uniq", "wc", "sed", "awk", "grep", "find", "xargs", "tee", "id", "stat", "readlink", "realpath", "dirname", "basename",
        "date", "sleep", "kill", "ps", "mount", "umount", "timeout", "nohup", "mktemp", "seq", "uname", "hostname", "which", "command", "exec", "cd",
        // Zirah itself
        "box", "podman", "docker", "docker-compose", "podman-compose", "systemctl", "systemd-run", "loginctl", "journalctl", "busctl", "nsenter", "unshare",
        "reboot", "poweroff", "shutdown", "halt", "xdg-open", "dbus-run-session", "dbus-daemon", "dbus-send", "dbus-launch"};
    return only.contains(command) || command.startsWith(QLatin1String("zirah-")) || command.startsWith(QLatin1String("pinentry"))
        || command.startsWith(QLatin1String("systemd-")) || command.startsWith(QLatin1String("podman-")) || !commandName().match(command).hasMatch();
}

QString zirahProgram(const QString &command, const QString &searchPath)
{
    if (command.isEmpty() || command.contains('/')) return {};
    QString path = searchPath;
    if (path.isEmpty()) path = qEnvironmentVariable("PATH");
    if (path.isEmpty()) path = QStringLiteral("/usr/local/bin:/usr/bin:/bin:/usr/games");
    const QString links = linksDir();
    for (const QString &dir : path.split(':', Qt::SkipEmptyParts)) {
        if (!dir.startsWith('/') || QDir::cleanPath(dir) == links) continue;
        const QFileInfo fi(dir + '/' + command);
        if (!fi.isFile() || !fi.isExecutable()) continue;
        if (fi.canonicalFilePath() == kProgram) continue;                   // a link of ours, wherever it is
        if (QDir::cleanPath(dir) == localBin() && !lockersScript(fi).isEmpty()) continue;
        return fi.filePath();
    }
    return {};
}

QString familyOf(const QString &commandIn)
{
    static const QHash<QString, QString> families = [] {
        QHash<QString, QString> h;
        auto add = [&h](const char *family, const char *commands) {
            for (const QString &c : QString::fromLatin1(commands).split(' ')) h.insert(c, QString::fromLatin1(family));
        };
        add("c", "gcc g++ cc c++ cpp c89 c99 gcc-ar gcc-nm gcc-ranlib gcov gfortran as ld ld.bfd ld.gold gold ar nm ranlib strip objdump objcopy readelf size strings "
                 "addr2line c++filt make gmake cmake ccmake ctest cpack ninja ninja-build meson autoconf autoheader autom4te automake autoreconf autoscan autoupdate "
                 "aclocal libtool libtoolize m4 bison yacc flex lex pkg-config pkgconf gdb gdbserver valgrind ccache distcc patchelf clang clang++ clang-cpp clangd "
                 "clang-format clang-tidy clang-check lld ld.lld lldb llvm-ar llvm-nm llvm-strip llvm-config scan-build bear cppcheck nasm yasm");
        add("js", "node nodejs npm npx yarn yarnpkg pnpm corepack tsc");
        add("python", "python pip pipx pydoc idle virtualenv uv uvx poetry pytest ipython jupyter black ruff mypy");
        add("rust", "cargo rustc rustdoc rustup rustfmt cargo-fmt cargo-clippy clippy-driver rust-gdb rust-lldb rust-analyzer");
        add("go", "go gofmt gopls golangci-lint dlv");
        add("java", "java javac jar javadoc javap jshell jdb jlink jpackage keytool mvn gradle ant kotlin kotlinc scala sbt");
        add("ruby", "ruby gem irb bundle bundler rake erb ri rdoc rails");
        add("php", "php php-cgi phpize php-config composer pecl pear");
        add("tex", "tex latex pdftex pdflatex xetex xelatex luatex lualatex bibtex biber latexmk dvips dvipdfmx kpsewhich makeindex tlmgr mktexlsr");
        add("haskell", "ghc ghci runghc cabal stack haddock");
        add("dotnet", "dotnet mono mcs csc");
        add("fpga", "yosys nextpnr-ice40 nextpnr-ecp5 nextpnr-gowin icepack iceprog icetime ecppack openFPGALoader iverilog vvp verilator ghdl gtkwave gowin_pack");
        add("avr", "avr-gcc avr-g++ avr-objcopy avr-size avrdude");
        add("arm", "arm-none-eabi-gcc arm-none-eabi-g++ arm-none-eabi-objcopy arm-none-eabi-size arm-none-eabi-gdb openocd");
        return h;
    }();
    if (auto it = families.constFind(commandIn); it != families.constEnd()) return *it;
    QString c = commandIn;
    // x86_64-linux-gnu-gcc-15, gcc-15, python3, python3.14
    static const QRegularExpression machine(QStringLiteral("^[a-z0-9_]+(-[a-z0-9]+)?-linux-(gnu|musl)[a-z0-9]*-"));
    static const QRegularExpression number(QStringLiteral("-?[0-9]+(\\.[0-9]+)*$"));
    c.remove(machine);
    if (auto it = families.constFind(c); it != families.constEnd()) return *it;
    c.remove(number);
    return families.value(c);
}

Answer decide(const QString &command, const QString &folderBox, const Settings &settings, const QList<Box> &boxes, bool zirahHas)
{
    auto has = [&boxes, &command](const QString &box) {
        return std::any_of(boxes.begin(), boxes.end(), [&](const Box &b) { return b.name == box && b.has(command); });
    };
    const QString chosen = settings.commands.value(command).box;
    if (zirahOnly(command)) return {zirahHas ? Answer::Zirah : Answer::Nobody, Answer::Own, {}, {}};
    if (zirahHas && (chosen.isEmpty() || !has(chosen))) return {Answer::Zirah, Answer::Own, {}, {}};
    if (!folderBox.isEmpty() && has(folderBox)) return {Answer::Box, Answer::FolderBox, folderBox, {}};
    if (has(chosen)) return {Answer::Box, Answer::Chosen, chosen, {}};
    QStringList having;
    for (const Box &b : boxes)
        if (b.has(command)) having << b.name;
    if (having.isEmpty()) return {};
    if (having.size() == 1) return {Answer::Box, Answer::Only, having.first(), {}};
    // Chosen for one it belongs with: the newest choice counts
    if (const QString family = familyOf(command); !family.isEmpty()) {
        QString with;
        qint64 newest = -1;
        for (auto it = settings.commands.begin(); it != settings.commands.end(); ++it)
            if (it.value().since > newest && familyOf(it.key()) == family && having.contains(it.value().box)) { with = it.value().box; newest = it.value().since; }
        if (!with.isEmpty()) return {Answer::Box, Answer::With, with, {}};
    }
    return {Answer::Ask, Answer::Own, {}, having};
}

QString packageFor(const QString &command, const QString &pm)
{
    // { command, { apt, dnf, pacman, zypper, apk } }: "-" where that Linux has none by a name of its own
    struct Row { const char *command, *apt, *dnf, *pacman, *zypper, *apk; };
    static const Row rows[] = {
        {"gcc", "gcc", "gcc", "gcc", "gcc", "gcc"},
        {"cc", "gcc", "gcc", "gcc", "gcc", "gcc"},
        {"g++", "g++", "gcc-c++", "gcc", "gcc-c++", "g++"},
        {"c++", "g++", "gcc-c++", "gcc", "gcc-c++", "g++"},
        {"gfortran", "gfortran", "gcc-gfortran", "gcc-fortran", "gcc-fortran", "gfortran"},
        {"make", "make", "make", "make", "make", "make"},
        {"cmake", "cmake", "cmake", "cmake", "cmake", "cmake"},
        {"ninja", "ninja-build", "ninja-build", "ninja", "ninja", "ninja-build"},
        {"meson", "meson", "meson", "meson", "meson", "meson"},
        {"autoconf", "autoconf", "autoconf", "autoconf", "autoconf", "autoconf"},
        {"automake", "automake", "automake", "automake", "automake", "automake"},
        {"pkg-config", "pkg-config", "pkgconf-pkg-config", "pkgconf", "pkg-config", "pkgconf"},
        {"gdb", "gdb", "gdb", "gdb", "gdb", "gdb"},
        {"valgrind", "valgrind", "valgrind", "valgrind", "valgrind", "valgrind"},
        {"clang", "clang", "clang", "clang", "clang", "clang"},
        {"clang++", "clang", "clang", "clang", "clang", "clang"},
        {"clang-format", "clang-format", "clang-tools-extra", "clang", "clang-tools", "clang-extra-tools"},
        {"bison", "bison", "bison", "bison", "bison", "bison"},
        {"flex", "flex", "flex", "flex", "flex", "flex"},
        {"nasm", "nasm", "nasm", "nasm", "nasm", "nasm"},
        {"node", "nodejs", "nodejs", "nodejs", "nodejs-default", "nodejs"},
        {"npm", "npm", "nodejs-npm", "npm", "npm-default", "npm"},
        {"npx", "npm", "nodejs-npm", "npm", "npm-default", "npm"},
        {"yarn", "yarnpkg", "yarnpkg", "yarn", "yarn", "yarn"},
        {"python", "python-is-python3", "python-unversioned-command", "python", "-", "python3"},
        {"python3", "python3", "python3", "python", "python3", "python3"},
        {"pip", "python3-pip", "python3-pip", "python-pip", "python3-pip", "py3-pip"},
        {"pip3", "python3-pip", "python3-pip", "python-pip", "python3-pip", "py3-pip"},
        {"pipx", "pipx", "pipx", "python-pipx", "python3-pipx", "pipx"},
        {"cargo", "cargo", "cargo", "rust", "cargo", "cargo"},
        {"rustc", "rustc", "rust", "rust", "rust", "rust"},
        {"go", "golang-go", "golang", "go", "go", "go"},
        {"gofmt", "golang-go", "golang", "go", "go", "go"},
        {"java", "default-jre", "java-latest-openjdk", "jre-openjdk", "java-25-openjdk", "openjdk21-jre"},
        {"javac", "default-jdk", "java-latest-openjdk-devel", "jdk-openjdk", "java-25-openjdk-devel", "openjdk21-jdk"},
        {"mvn", "maven", "maven", "maven", "maven", "maven"},
        {"gradle", "gradle", "-", "gradle", "-", "gradle"},
        {"ant", "ant", "ant", "ant", "ant", "apache-ant"},
        {"ruby", "ruby", "ruby", "ruby", "ruby", "ruby"},
        {"gem", "ruby", "rubygems", "rubygems", "ruby", "ruby"},
        {"php", "php-cli", "php-cli", "php", "php-cli", "php84"},
        {"composer", "composer", "composer", "composer", "php-composer2", "composer"},
        {"lua", "lua5.4", "lua", "lua", "lua54", "lua5.4"},
        {"ghc", "ghc", "ghc", "ghc", "ghc", "ghc"},
        {"R", "r-base-core", "R-core", "r", "R-base", "R"},
        {"octave", "octave", "octave", "octave", "octave", "octave"},
        {"pdflatex", "texlive-latex-base", "texlive-latex", "texlive-latex", "texlive-latex", "texlive"},
        {"latexmk", "latexmk", "latexmk", "texlive-binextra", "texlive-latexmk", "texlive"},
        {"pandoc", "pandoc", "pandoc-cli", "pandoc-cli", "pandoc-cli", "pandoc"},
        {"ffmpeg", "ffmpeg", "ffmpeg-free", "ffmpeg", "ffmpeg", "ffmpeg"},
        {"convert", "imagemagick", "ImageMagick", "imagemagick", "ImageMagick", "imagemagick"},
        {"magick", "imagemagick", "ImageMagick", "imagemagick", "ImageMagick", "imagemagick"},
        {"dot", "graphviz", "graphviz", "graphviz", "graphviz", "graphviz"},
        {"git", "git", "git", "git", "git", "git"},
        {"hg", "mercurial", "mercurial", "mercurial", "mercurial", "mercurial"},
        {"svn", "subversion", "subversion", "subversion", "subversion", "subversion"},
        {"vim", "vim", "vim-enhanced", "vim", "vim", "vim"},
        {"nvim", "neovim", "neovim", "neovim", "neovim", "neovim"},
        {"emacs", "emacs", "emacs", "emacs", "emacs", "emacs"},
        {"tmux", "tmux", "tmux", "tmux", "tmux", "tmux"},
        {"htop", "htop", "htop", "htop", "htop", "htop"},
        {"jq", "jq", "jq", "jq", "jq", "jq"},
        {"rg", "ripgrep", "ripgrep", "ripgrep", "ripgrep", "ripgrep"},
        {"tree", "tree", "tree", "tree", "tree", "tree"},
        {"strace", "strace", "strace", "strace", "strace", "strace"},
        {"sqlite3", "sqlite3", "sqlite", "sqlite", "sqlite3", "sqlite"},
        {"shellcheck", "shellcheck", "ShellCheck", "shellcheck", "ShellCheck", "shellcheck"},
        {"yosys", "yosys", "yosys", "yosys", "yosys", "-"},
        {"iverilog", "iverilog", "iverilog", "iverilog", "iverilog", "iverilog"},
        {"verilator", "verilator", "verilator", "verilator", "verilator", "verilator"},
        {"openocd", "openocd", "openocd", "openocd", "openocd", "openocd"},
        {"avrdude", "avrdude", "avrdude", "avrdude", "avrdude", "avrdude"},
        {"avr-gcc", "gcc-avr", "avr-gcc", "avr-gcc", "cross-avr-gcc14", "gcc-avr"},
        {"arm-none-eabi-gcc", "gcc-arm-none-eabi", "arm-none-eabi-gcc-cs", "arm-none-eabi-gcc", "cross-arm-none-gcc14", "gcc-arm-none-eabi"},
    };
    for (const Row &r : rows) {
        if (command != QLatin1String(r.command)) continue;
        const char *p = pm == "apt-get" ? r.apt : pm == "dnf" ? r.dnf : pm == "pacman" ? r.pacman : pm == "zypper" ? r.zypper : pm == "apk" ? r.apk : "-";
        return p[0] == '-' ? QString() : QString::fromLatin1(p);
    }
    return {};
}

// ------------------------------------------------------------ which folders a box may open

Place allowed(const QString &path, const QString &homeIn)
{
    const QString home = homeDir(homeIn);
    const QFileInfo fi(path);
    if (!path.startsWith('/') || !fi.isDir()) return Place::Missing;
    if (path == QLatin1String("/")) return Place::System;
    if (in(home, path)) return Place::Home;
    QString rest;
    if (below(path, home)) {
        rest = path.mid(home.size() + 1);
        if (in(rest, QStringLiteral("Linux files"))) return Place::BoxHomes;
    } else {
        const QString me = QFileInfo(home).fileName();
        for (const QString &drives : {QStringLiteral("/run/media/") + me, QStringLiteral("/media/") + me}) {
            if (!below(path, drives)) continue;
            rest = path.mid(drives.size() + 1).section('/', 1);   // without the drive's name
            if (rest.isEmpty()) return Place::Drive;
        }
        if (rest.isEmpty()) return Place::System;
    }
    const QStringList parts = rest.split('/');
    for (const QString &p : parts)
        if (p.startsWith('.')) return Place::Hidden;
    if (parts.contains(QStringLiteral("Zirah Backup"))) return Place::Backup;
    if (fi.ownerId() != getuid()) return Place::Others;
    return Place::Open;
}

QString projectFolder(const QString &cwd, const Settings &settings, Place *why, const QString &homeIn)
{
    const Place here = allowed(cwd, homeIn);
    if (why) *why = here;
    if (here != Place::Open) return {};
    const QString marked = settings.folderWithBox(cwd);
    // Up from here, as long as a box may see it: never as far as the home folder
    for (QString d = cwd; allowed(d, homeIn) == Place::Open; d = QFileInfo(d).path()) {
        if (d == marked || QFileInfo::exists(d + QStringLiteral("/.git"))) return d;
    }
    return cwd;
}

Outside outsideOf(const QStringList &arguments, const QString &cwd, const QString &folder, const QStringList &sees, const QString &homeIn)
{
    Outside out;
    const QString home = homeDir(homeIn);
    const QString me = QFileInfo(home).fileName();
    for (const QString &arg : arguments) {
        QString p = arg;
        if (p.startsWith(QLatin1String("--"))) {
            if (!p.contains('=')) continue;
            p = p.section('=', 1);
        } else if (p.startsWith('-')) {
            // -I../include, -L../lib
            static const QRegularExpression glued(QStringLiteral("^-[ILBFo](?=[./~])"));
            const auto m = glued.match(p);
            if (!m.hasMatch()) continue;
            p = p.mid(2);
        } else if (p.startsWith('@')) {
            p = p.mid(1);
        }
        if (p != QLatin1String("..") && !p.contains('/')) continue;
        const QFileInfo fi(QDir(cwd), p);
        const QString real = fi.canonicalFilePath();
        if (real.isEmpty()) continue;                                   // isn't there: the command says so itself
        // Only the person's things: a box has an /etc and a /usr of its own
        if (!below(real, home) && !below(real, QStringLiteral("/run/media/") + me) && !below(real, QStringLiteral("/media/") + me)) continue;
        const QString dir = QFileInfo(real).isDir() ? real : QFileInfo(real).path();
        if (!folder.isEmpty() && in(dir, folder)) continue;
        if (std::any_of(sees.begin(), sees.end(), [&dir](const QString &s) { return in(dir, s); })) continue;
        if (allowed(dir, homeIn) == Place::Open) {
            if (std::none_of(out.folders.begin(), out.folders.end(), [&dir](const QString &s) { return in(dir, s); })) {
                out.folders.removeIf([&dir](const QString &s) { return below(s, dir); });
                out.folders << dir;
            }
        } else if (!out.never.contains(real)) {
            out.never << real;
        }
    }
    return out;
}

QString fileHere(const QStringList &arguments, const QString &cwd)
{
    for (const QString &a : arguments) {
        if (a.isEmpty() || a.startsWith('-') || a.startsWith('/') || a == QLatin1String(".") || a == QLatin1String("..")) continue;
        const QFileInfo fi(QDir(cwd), a);
        if (fi.exists()) return a;
    }
    return {};
}

QString shown(const QString &path, const QString &homeIn)
{
    const QString home = homeDir(homeIn);
    if (path == home) return QStringLiteral("~");
    return below(path, home) ? '~' + path.mid(home.size()) : path;
}

QString boxNamed(const QString &part, const QStringList &names, QStringList *several)
{
    if (names.contains(part)) return part;
    if (part.isEmpty()) return {};
    QStringList starts, anywhere;
    for (const QString &n : names) {
        if (n.startsWith(part, Qt::CaseInsensitive)) starts << n;
        else if (n.contains(part, Qt::CaseInsensitive)) anywhere << n;
    }
    const QStringList &fit = starts.isEmpty() ? anywhere : starts;
    if (fit.size() == 1) return fit.first();
    if (several) *several = fit;
    return {};
}
}
