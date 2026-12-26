// "Set up in the box's AI apps" (aiapps.h).
#include "aiapps.h"

#include <QCoreApplication>
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QRegularExpression>

#include <cerrno>
#include <cstring>
#include <climits>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace lockers::aiapps
{
namespace
{

constexpr qint64 kFileMost = 32 * 1024 * 1024;   // Claude Code's .claude.json keeps its history: it grows
const QString kTomlMark = QStringLiteral("# Zirah's Calculator (Lockers, the box's doors). Untick it there to take it out.");

// ---- JSON, as text ------------------------------------------------------------------------------------

qsizetype skipWs(const QByteArray &t, qsizetype i)
{
    while (i < t.size() && (t[i] == ' ' || t[i] == '\t' || t[i] == '\n' || t[i] == '\r')) ++i;
    return i;
}

// i at a '"': just past its closing quote, or -1
qsizetype skipString(const QByteArray &t, qsizetype i)
{
    for (++i; i < t.size(); ++i) {
        if (t[i] == '\\') ++i;
        else if (t[i] == '"') return i + 1;
    }
    return -1;
}

// i at a value: just past it, or -1
qsizetype skipValue(const QByteArray &t, qsizetype i)
{
    if (i >= t.size()) return -1;
    if (t[i] == '"') return skipString(t, i);
    if (t[i] == '{' || t[i] == '[') {
        int depth = 0;
        for (; i < t.size(); ++i) {
            const char c = t[i];
            if (c == '"') {
                i = skipString(t, i);
                if (i < 0) return -1;
                --i;
            } else if (c == '{' || c == '[') {
                if (++depth > 512) return -1;
            } else if (c == '}' || c == ']') {
                if (--depth == 0) return i + 1;
            }
        }
        return -1;
    }
    // A number, true, false, null
    while (i < t.size() && !strchr(" \t\r\n,}]", t[i])) ++i;
    return i;
}

struct Member
{
    QByteArray key;              // as written, without its quotes
    qsizetype keyAt = 0, valueAt = 0, valueEnd = 0;
};

// The object whose '{' is at `open`: its members, and where its '}' is
bool members(const QByteArray &t, qsizetype open, QList<Member> *out, qsizetype *close)
{
    qsizetype i = skipWs(t, open + 1);
    if (i < t.size() && t[i] == '}') { *close = i; return true; }
    for (;;) {
        if (i >= t.size() || t[i] != '"') return false;
        Member m;
        m.keyAt = i;
        const qsizetype k = skipString(t, i);
        if (k < 0) return false;
        m.key = t.mid(i + 1, k - i - 2);
        i = skipWs(t, k);
        if (i >= t.size() || t[i] != ':') return false;
        m.valueAt = skipWs(t, i + 1);
        m.valueEnd = skipValue(t, m.valueAt);
        if (m.valueEnd < 0) return false;
        out->append(m);
        i = skipWs(t, m.valueEnd);
        if (i < t.size() && t[i] == ',') { i = skipWs(t, i + 1); continue; }
        if (i < t.size() && t[i] == '}') { *close = i; return true; }
        return false;
    }
}

// How the file indents (the first member's line), and whether it is all on one line
QByteArray indentOf(const QByteArray &t, qsizetype open, const QList<Member> &m, bool *compact)
{
    *compact = false;
    if (m.isEmpty()) return "  ";
    const QByteArray between = t.mid(open + 1, m.first().keyAt - open - 1);
    const qsizetype nl = between.lastIndexOf('\n');
    if (nl < 0) { *compact = true; return {}; }
    const QByteArray ind = between.mid(nl + 1);
    return ind.isEmpty() ? QByteArray("  ") : ind;
}

QByteArray quoted(const QString &s) { return QJsonDocument(QJsonArray{s}).toJson(QJsonDocument::Compact).mid(1).chopped(1); }

QByteArray valueText(const QJsonObject &v)
{
    // One line, with spaces, the way people write a server's entry
    QByteArray out = "{";
    bool first = true;
    for (const QString &k : {QStringLiteral("type"), QStringLiteral("command"), QStringLiteral("args"), QStringLiteral("env")}) {
        if (!v.contains(k)) continue;
        if (!first) out += ", ";
        first = false;
        out += quoted(k) + ": ";
        const QJsonValue x = v.value(k);
        if (x.isString()) out += quoted(x.toString());
        else if (x.isArray()) out += QJsonDocument(x.toArray()).toJson(QJsonDocument::Compact);
        else out += QJsonDocument(x.toObject()).toJson(QJsonDocument::Compact);
    }
    for (auto it = v.begin(); it != v.end(); ++it) {
        if (QStringList{"type", "command", "args", "env"}.contains(it.key())) continue;
        out += ", " + quoted(it.key()) + ": "
               + (it->isString() ? quoted(it->toString())
                  : it->isBool() ? QByteArray(it->toBool() ? "true" : "false")
                  : it->isArray() ? QJsonDocument(it->toArray()).toJson(QJsonDocument::Compact)
                                  : QJsonDocument(it->toObject()).toJson(QJsonDocument::Compact));
    }
    return out + "}";
}

// `member: value` into the object at `open` (its first member), indented for its depth
QByteArray insertMember(const QByteArray &t, qsizetype open, const QList<Member> &m, qsizetype close, int depth, const QByteArray &member)
{
    bool compact = false;
    const QByteArray ind = indentOf(t, open, m, &compact);
    QByteArray out = t;
    if (m.isEmpty()) {
        QByteArray unit = ind;
        QByteArray inner = "\n", outer = "\n";
        for (int i = 0; i <= depth; ++i) inner += unit;
        for (int i = 0; i < depth; ++i) outer += unit;
        out.replace(open + 1, close - open - 1, inner + member + outer);
        return out;
    }
    if (compact) out.insert(open + 1, member + ",");
    else out.insert(open + 1, "\n" + ind + member + ",");
    return out;
}

QByteArray removeMember(const QByteArray &t, qsizetype open, const QList<Member> &m, qsizetype close, int i)
{
    QByteArray out = t;
    if (m.size() == 1) out.replace(open + 1, close - open - 1, QByteArray());
    else if (i < m.size() - 1) out.remove(m[i].keyAt, m[i + 1].keyAt - m[i].keyAt);
    else out.remove(m[i - 1].valueEnd, m[i].valueEnd - m[i - 1].valueEnd);
    return out;
}

int find(const QList<Member> &m, const QString &key)
{
    const QByteArray k = key.toUtf8();
    for (int i = 0; i < m.size(); ++i)
        if (m[i].key == k) return i;
    return -1;
}

// ---- TOML (Codex's config.toml), as lines ----------------------------------------------------------------

// A dotted key's parts: bare keys and quoted ones ("a"."b c".d)
QStringList keyParts(const QString &key, bool *ok)
{
    QStringList parts;
    QString cur;
    *ok = true;
    for (qsizetype i = 0; i < key.size(); ++i) {
        const QChar c = key[i];
        if (c == u'"' || c == u'\'') {
            const qsizetype end = key.indexOf(c, i + 1);
            if (end < 0) { *ok = false; return {}; }
            cur += key.mid(i + 1, end - i - 1);
            i = end;
        } else if (c == u'.') {
            parts << cur.trimmed();
            cur.clear();
        } else if (!c.isSpace()) {
            cur += c;
        }
    }
    parts << cur.trimmed();
    return parts;
}

struct TomlLine
{
    qsizetype start = 0, end = 0;   // [start, end) with its new line
    bool header = false;            // [table] or [[array of tables]]
    QStringList table;              // a header's key
    QStringList key;                // a key = value line's key
};

// [ and ] outside strings: how much deeper the line leaves a value that spans lines
int bracketDepth(const QString &s)
{
    static const QRegularExpression strings(QStringLiteral(R"("(?:[^"\\]|\\.)*"|'[^']*')"));
    QString bare = s;
    bare.remove(strings);
    const qsizetype hash = bare.indexOf(u'#');
    if (hash >= 0) bare.truncate(hash);
    return int(bare.count(u'[') + bare.count(u'{')) - int(bare.count(u']') + bare.count(u'}'));
}

QList<TomlLine> tomlLines(const QByteArray &bytes)
{
    static const QRegularExpression header(QStringLiteral(R"(^\s*\[\[?\s*([^\]]+?)\s*\]\]?\s*(#.*)?$)"));
    static const QRegularExpression keyValue(QStringLiteral(R"(^\s*((?:[A-Za-z0-9_-]+|"[^"]*"|'[^']*')(?:\s*\.\s*(?:[A-Za-z0-9_-]+|"[^"]*"|'[^']*'))*)\s*=)"));
    QList<TomlLine> out;
    QString inMulti;   // """ or ''' while inside a multi-line string
    int depth = 0;     // inside an array or inline table that spans lines
    qsizetype at = 0;
    const QList<QByteArray> lines = bytes.split('\n');
    for (int n = 0; n < lines.size(); ++n) {
        const QByteArray &raw = lines[n];
        TomlLine l;
        l.start = at;
        l.end = at + raw.size() + (n < lines.size() - 1 ? 1 : 0);
        at = l.end;
        const QString line = QString::fromUtf8(raw);
        if (!inMulti.isEmpty()) {
            if (line.contains(inMulti)) inMulti.clear();
            out << l;
            continue;
        }
        if (depth > 0) {
            depth = qMax(0, depth + bracketDepth(line));
            out << l;
            continue;
        }
        if (const auto m = header.match(line); m.hasMatch() && !line.trimmed().startsWith(u'#')) {
            bool ok = false;
            l.header = true;
            l.table = keyParts(m.captured(1), &ok);
            if (!ok) l.table = QStringList{m.captured(1)};
        } else if (const auto k = keyValue.match(line); k.hasMatch()) {
            bool ok = false;
            l.key = keyParts(k.captured(1), &ok);
            // A multi-line string starts here (and doesn't end on the same line)?
            const QString rest = line.mid(k.capturedEnd());
            for (const QString &q : {QStringLiteral("\"\"\""), QStringLiteral("'''")}) {
                const qsizetype a = rest.indexOf(q);
                if (a >= 0 && rest.indexOf(q, a + 3) < 0 && !rest.left(a).contains(u'#')) { inMulti = q; break; }
            }
            if (inMulti.isEmpty()) depth = qMax(0, bracketDepth(rest));
        }
        out << l;
    }
    return out;
}

bool ours(const QStringList &table)
{
    return table.size() >= 2 && table[0] == QLatin1String("mcp_servers") && table[1] == QLatin1String(kEntry);
}

// ---- files in the box's home, never through its links ----------------------------------------------------

struct Dir
{
    int fd = -1;
    ~Dir() { if (fd >= 0) ::close(fd); }
};

// The folder home/parts…, made (0700) where it's missing when `make`; -1 (errno) when it isn't a plain folder
int openDir(int homeFd, const QStringList &parts, bool make)
{
    int fd = ::fcntl(homeFd, F_DUPFD_CLOEXEC, 3);
    for (const QString &p : parts) {
        const QByteArray name = QFile::encodeName(p);
        int next = ::openat(fd, name.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (next < 0 && errno == ENOENT && make) {
            if (::mkdirat(fd, name.constData(), 0700) != 0 && errno != EEXIST) { const int e = errno; ::close(fd); errno = e; return -1; }
            next = ::openat(fd, name.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        }
        const int e = errno;
        ::close(fd);
        if (next < 0) { errno = e; return -1; }
        struct stat st{};
        if (::fstat(next, &st) != 0 || st.st_uid != ::getuid()) { ::close(next); errno = EPERM; return -1; }
        fd = next;
    }
    return fd;
}

struct Read
{
    bool ok = false, exists = false;
    QByteArray data;
    mode_t mode = 0600;
    dev_t dev = 0;
    ino_t ino = 0;
    timespec mtime{};
    off_t size = 0;
    QString why;
};

Read readAt(int dirFd, const char *name, const QString &app)
{
    Read r;
    const int fd = ::openat(dirFd, name, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK | O_NOCTTY);
    if (fd < 0) {
        if (errno == ENOENT) { r.ok = true; return r; }
        r.why = errno == ELOOP ? QCoreApplication::translate("AiApps", "%1’s settings in the box are a link, so Zirah left them alone.").arg(app)
                               : QCoreApplication::translate("AiApps", "%1’s settings in the box couldn’t be read (%2).").arg(app, QString::fromLocal8Bit(strerror(errno)));
        return r;
    }
    struct stat st{};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_nlink != 1 || st.st_uid != ::getuid() || st.st_size > kFileMost) {
        ::close(fd);
        r.why = QCoreApplication::translate("AiApps", "%1’s settings in the box aren’t a plain file of yours, so Zirah left them alone.").arg(app);
        return r;
    }
    r.exists = true;
    r.mode = st.st_mode & 0777;
    r.dev = st.st_dev;
    r.ino = st.st_ino;
    r.mtime = st.st_mtim;
    r.size = st.st_size;
    r.data.resize(qsizetype(st.st_size));
    qsizetype got = 0;
    while (got < r.data.size()) {
        const ssize_t n = ::read(fd, r.data.data() + got, size_t(r.data.size() - got));
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        got += n;
    }
    ::close(fd);
    r.data.truncate(got);
    r.ok = got == st.st_size;
    if (!r.ok) r.why = QCoreApplication::translate("AiApps", "%1’s settings in the box couldn’t be read (%2).").arg(app, QCoreApplication::translate("AiApps", "it changed while being read"));
    return r;
}

// Still the file that was read (an app may have saved it meanwhile)?
bool unchanged(int dirFd, const char *name, const Read &was)
{
    struct stat st{};
    if (::fstatat(dirFd, name, &st, AT_SYMLINK_NOFOLLOW) != 0) return !was.exists && errno == ENOENT;
    return was.exists && S_ISREG(st.st_mode) && st.st_dev == was.dev && st.st_ino == was.ino && st.st_size == was.size
           && st.st_mtim.tv_sec == was.mtime.tv_sec && st.st_mtim.tv_nsec == was.mtime.tv_nsec;
}

// A new file beside it, then in its place
bool writeAt(int dirFd, const char *name, const QByteArray &data, mode_t mode, QString *why, const QString &app)
{
    const QByteArray tmp = QByteArray(".") + name + ".zirah-" + QByteArray::number(QRandomGenerator::global()->generate(), 16);
    const int fd = ::openat(dirFd, tmp.constData(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, mode & 0700 ? mode : 0600);
    auto fail = [&](int e) {
        *why = QCoreApplication::translate("AiApps", "%1’s settings in the box couldn’t be written (%2).").arg(app, QString::fromLocal8Bit(strerror(e)));
        return false;
    };
    if (fd < 0) return fail(errno);
    qsizetype put = 0;
    while (put < data.size()) {
        const ssize_t n = ::write(fd, data.constData() + put, size_t(data.size() - put));
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) {
            const int e = errno;
            ::close(fd);
            ::unlinkat(dirFd, tmp.constData(), 0);
            return fail(e ? e : EIO);
        }
        put += n;
    }
    ::fchmod(fd, mode);
    if (::fsync(fd) != 0 || ::close(fd) != 0 || ::renameat(dirFd, tmp.constData(), dirFd, name) != 0) {
        const int e = errno;
        ::unlinkat(dirFd, tmp.constData(), 0);
        return fail(e);
    }
    return true;
}

// One settings file: read, changed, written back (once more if the app saved it meanwhile)
template<typename Change>
bool changeFile(int homeFd, const QStringList &folder, const char *name, bool on, const QString &app, Change change, QStringList *problems)
{
    const int dirFd = openDir(homeFd, folder, on);
    if (dirFd < 0) {
        if (!on && errno == ENOENT) return true;   // nothing there, nothing to take out
        *problems << QCoreApplication::translate("AiApps", "%1’s settings folder in the box isn’t a plain folder, so Zirah left it alone.").arg(app);
        return false;
    }
    Dir dir{dirFd};
    for (int round = 0; round < 3; ++round) {
        const Read r = readAt(dirFd, name, app);
        if (!r.ok) {
            *problems << r.why;
            return false;
        }
        if (!r.exists && !on) return true;
        QString why;
        const QByteArray next = change(r.data, &why);
        if (next.isNull()) {
            *problems << why;
            return false;
        }
        if (r.exists && next == r.data) return true;
        if (!unchanged(dirFd, name, r)) continue;
        if (!writeAt(dirFd, name, next, r.exists ? r.mode : 0600, &why, app)) {
            *problems << why;
            return false;
        }
        return true;
    }
    *problems << QCoreApplication::translate("AiApps", "%1 kept changing its settings, so Zirah left them alone. Close it and try again.").arg(app);
    return false;
}

// The skill: folder/zirah-calculator/SKILL.md, a link to the box's own copy (only ours is ever taken away)
bool setSkill(int homeFd, const QStringList &folder, bool on, const QString &app, QStringList *problems)
{
    const int dirFd = openDir(homeFd, QStringList(folder) << QString::fromLatin1(kEntry), on);
    if (dirFd < 0) {
        if (!on && errno == ENOENT) return true;
        *problems << QCoreApplication::translate("AiApps", "%1’s skills folder in the box isn’t a plain folder, so Zirah left it alone.").arg(app);
        return false;
    }
    Dir dir{dirFd};
    char target[PATH_MAX];
    const ssize_t n = ::readlinkat(dirFd, "SKILL.md", target, sizeof target - 1);
    const bool mine = n > 0 && QByteArray(target, int(n)) == kSkillTarget;
    if (on) {
        if (mine) return true;
        struct stat st{};
        // Something of the person's own there: theirs
        if (::fstatat(dirFd, "SKILL.md", &st, AT_SYMLINK_NOFOLLOW) == 0) return true;
        if (::symlinkat(kSkillTarget, dirFd, "SKILL.md") != 0) {
            *problems << QCoreApplication::translate("AiApps", "%1’s skill couldn’t be added (%2).").arg(app, QString::fromLocal8Bit(strerror(errno)));
            return false;
        }
        return true;
    }
    if (mine) ::unlinkat(dirFd, "SKILL.md", 0);
    // The folder too, when nothing else is in it
    const int parent = openDir(homeFd, folder, false);
    if (parent >= 0) {
        ::unlinkat(parent, kEntry, AT_REMOVEDIR);
        ::close(parent);
    }
    return true;
}

QJsonObject entry(bool claudeCode)
{
    QJsonObject o{{"command", QString::fromLatin1(kCommand)}, {"args", QJsonArray{}}, {"env", QJsonObject{}}};
    if (claudeCode) o.insert(QStringLiteral("type"), QStringLiteral("stdio"));
    return o;
}

// The settings files, by app
struct Place
{
    QStringList folder;
    const char *name;
};
const Place kDesktop{{QStringLiteral(".config"), QStringLiteral("Claude")}, "claude_desktop_config.json"};
const Place kClaudeCode{{}, ".claude.json"};
const Place kCodex{{QStringLiteral(".codex")}, "config.toml"};
const Place kKiro{{QStringLiteral(".kiro"), QStringLiteral("settings")}, "mcp.json"};

// Whether a settings file has Zirah's entry; read again only when it changed
// (Claude Code's file grows to megabytes, and the doors are looked at often)
template<typename Has>
bool peek(int homeFd, const QString &home, const Place &p, Has has)
{
    static QHash<QString, QPair<QByteArray, bool>> seen;
    const int dirFd = openDir(homeFd, p.folder, false);
    if (dirFd < 0) return false;
    Dir dir{dirFd};
    struct stat st{};
    if (::fstatat(dirFd, p.name, &st, AT_SYMLINK_NOFOLLOW) != 0 || !S_ISREG(st.st_mode)) return false;
    const QByteArray key = QByteArray::number(qulonglong(st.st_dev)) + ':' + QByteArray::number(qulonglong(st.st_ino)) + ':'
                           + QByteArray::number(qlonglong(st.st_size)) + ':' + QByteArray::number(qlonglong(st.st_mtim.tv_sec)) + '.'
                           + QByteArray::number(qlonglong(st.st_mtim.tv_nsec));
    const QString where = home + u'/' + p.folder.join(u'/') + u'/' + QString::fromLatin1(p.name);
    if (const auto it = seen.constFind(where); it != seen.constEnd() && it->first == key) return it->second;
    const Read r = readAt(dirFd, p.name, QString());
    const bool there = r.ok && has(r.data);
    if (seen.size() > 64) seen.clear();
    seen.insert(where, {key, there});
    return there;
}

int openHome(const QString &home)
{
    const int fd = ::open(QFile::encodeName(home).constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return -1;
    struct stat st{};
    if (::fstat(fd, &st) != 0 || st.st_uid != ::getuid()) {
        ::close(fd);
        return -1;
    }
    return fd;
}
} // namespace

// ---- JSON -----------------------------------------------------------------------------------------------

bool hasJsonEntry(const QByteArray &text, const QString &servers, const QString &name)
{
    const QJsonObject o = QJsonDocument::fromJson(text).object();
    return o.value(servers).toObject().contains(name);
}

QByteArray spliceJson(const QByteArray &text, const QString &servers, const QString &name, const QJsonObject &value, bool on, QString *why)
{
    const QByteArray member = quoted(name) + ": " + valueText(value);
    const QByteArray serversKey = quoted(servers);
    if (text.trimmed().isEmpty()) {
        if (!on) return text;
        return "{\n  " + serversKey + ": {\n    " + member + "\n  }\n}\n";
    }
    QJsonParseError pe{};
    const QJsonDocument doc = QJsonDocument::fromJson(text, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        *why = QStringLiteral("not a JSON object");
        return {};
    }
    // What it must be afterwards: the same, but for Zirah's entry
    QJsonObject expect = doc.object();
    if (!on && !expect.value(servers).toObject().contains(name)) return text;
    if (expect.contains(servers) && !expect.value(servers).isObject()) {
        *why = QStringLiteral("its %1 isn't an object").arg(servers);
        return {};
    }
    {
        QJsonObject s = expect.value(servers).toObject();
        if (on) s.insert(name, value);
        else s.remove(name);
        expect.insert(servers, s);
    }
    const qsizetype open = skipWs(text, 0);
    QList<Member> top;
    qsizetype close = -1;
    if (open >= text.size() || text[open] != '{' || !members(text, open, &top, &close)) {
        *why = QStringLiteral("unreadable");
        return {};
    }
    QByteArray out;
    const int at = find(top, servers);
    bool compact = false;
    const QByteArray unit = indentOf(text, open, top, &compact);
    if (at < 0) {
        out = insertMember(text, open, top, close, 0,
                           compact ? serversKey + ":{" + member + "}" : serversKey + ": {\n" + unit + unit + member + "\n" + unit + "}");
    } else {
        const Member &s = top[at];
        if (text[s.valueAt] != '{') {
            *why = QStringLiteral("its %1 isn't an object").arg(servers);
            return {};
        }
        QList<Member> inner;
        qsizetype innerClose = -1;
        if (!members(text, s.valueAt, &inner, &innerClose)) {
            *why = QStringLiteral("unreadable");
            return {};
        }
        const int mine = find(inner, name);
        if (on && mine >= 0) {
            out = text;
            out.replace(inner[mine].valueAt, inner[mine].valueEnd - inner[mine].valueAt, valueText(value));
        } else if (on) {
            // Indented one deeper than the file's own unit
            if (inner.isEmpty()) {
                out = text;
                const QByteArray in = compact ? QByteArray() : "\n" + unit + unit, outer = compact ? QByteArray() : "\n" + unit;
                out.replace(s.valueAt + 1, innerClose - s.valueAt - 1, in + member + outer);
            } else {
                out = insertMember(text, s.valueAt, inner, innerClose, 1, member);
            }
        } else if (mine >= 0) {
            out = removeMember(text, s.valueAt, inner, innerClose, mine);
        } else {
            return text;
        }
    }
    // Checked: exactly the change, nothing else (and still JSON)
    QJsonParseError pe2{};
    const QJsonDocument after = QJsonDocument::fromJson(out, &pe2);
    if (pe2.error != QJsonParseError::NoError || after.object() != expect) {
        *why = QStringLiteral("couldn't be changed safely");
        return {};
    }
    return out;
}

// ---- TOML -----------------------------------------------------------------------------------------------

bool hasTomlEntry(const QByteArray &text)
{
    for (const TomlLine &l : tomlLines(text))
        if (l.header && ours(l.table) && l.table.size() == 2) return true;
    return false;
}

QByteArray spliceToml(const QByteArray &text, bool on, QString *why)
{
    const QList<TomlLine> lines = tomlLines(text);
    // Take out Zirah's tables (and the note above them), and see whether it has the Calculator some other way
    QList<QPair<qsizetype, qsizetype>> cut;
    QStringList table;
    bool inOurs = false;
    for (int i = 0; i < lines.size(); ++i) {
        const TomlLine &l = lines[i];
        if (l.header) {
            table = l.table;
            inOurs = ours(l.table);
            if (inOurs) {
                qsizetype from = l.start;
                // The note Zirah writes above it, and the empty line before that
                if (i > 0 && text.mid(lines[i - 1].start, lines[i - 1].end - lines[i - 1].start).trimmed() == kTomlMark.toUtf8()) {
                    from = lines[i - 1].start;
                    if (i > 1 && text.mid(lines[i - 2].start, lines[i - 2].end - lines[i - 2].start).trimmed().isEmpty()) from = lines[i - 2].start;
                }
                qsizetype to = text.size();
                for (int j = i + 1; j < lines.size(); ++j)
                    if (lines[j].header) { to = lines[j].start; break; }
                cut.append({from, to});
            }
            continue;
        }
        if (l.key.isEmpty() || inOurs) continue;
        const QStringList full = QStringList(table) << l.key;
        if (full.value(0) == QLatin1String("mcp_servers") && (full.size() == 1 || (full.size() >= 2 && full[1] == QLatin1String(kEntry)))) {
            // mcp_servers = {…} or zirah-calculator = {…} (or its keys) written some other way
            if (full.size() == 1 && !on) continue;
            *why = QStringLiteral("has the Calculator, or its servers, set up its own way");
            return {};
        }
    }
    QByteArray out = text;
    for (int i = int(cut.size()) - 1; i >= 0; --i) out.remove(cut[i].first, cut[i].second - cut[i].first);
    if (!on) return out;
    if (!out.isEmpty() && !out.endsWith('\n')) out += '\n';
    if (!out.isEmpty()) out += '\n';
    out += kTomlMark.toUtf8() + "\n[mcp_servers." + kEntry + "]\ncommand = \"" + kCommand + "\"\nargs = []\n";
    return out;
}

// ---- the apps -------------------------------------------------------------------------------------------

QVariantMap look(const QString &home)
{
    const int homeFd = openHome(home);
    if (homeFd < 0) return {};
    Dir h{homeFd};
    const auto json = [](const QByteArray &t) { return hasJsonEntry(t, QStringLiteral("mcpServers"), QString::fromLatin1(kEntry)); };
    const auto toml = [](const QByteArray &t) { return hasTomlEntry(t); };
    const bool desktop = peek(homeFd, home, kDesktop, json);
    const bool code = peek(homeFd, home, kClaudeCode, json);
    return {{"claude", desktop || code}, {"codex", peek(homeFd, home, kCodex, toml)}, {"kiro", peek(homeFd, home, kKiro, json)}};
}

QVariantMap found(const QString &home)
{
    const int homeFd = openHome(home);
    if (homeFd < 0) return {};
    Dir h{homeFd};
    const auto folder = [homeFd](const QStringList &parts) {
        const int fd = openDir(homeFd, parts, false);
        if (fd < 0) return false;
        ::close(fd);
        return true;
    };
    const auto file = [homeFd](const char *name) {
        struct stat st{};
        return ::fstatat(homeFd, name, &st, AT_SYMLINK_NOFOLLOW) == 0 && S_ISREG(st.st_mode) && st.st_uid == ::getuid();
    };
    return {{"claude", folder({QStringLiteral(".config"), QStringLiteral("Claude")}) || folder({QStringLiteral(".claude")}) || file(kClaudeCode.name)},
            {"codex", folder({QStringLiteral(".codex")})},
            {"kiro", folder({QStringLiteral(".kiro")})}};
}

QStringList apply(const QString &home, const QVariantMap &ticks)
{
    QStringList problems;
    const int homeFd = openHome(home);
    if (homeFd < 0) return {QCoreApplication::translate("AiApps", "The box’s home folder isn’t there.")};
    Dir h{homeFd};
    const QString servers = QStringLiteral("mcpServers"), name = QString::fromLatin1(kEntry);
    auto json = [&](const Place &p, bool on, bool claudeCode, const QString &app) {
        changeFile(homeFd, p.folder, p.name, on, app, [&](const QByteArray &text, QString *why) {
            QString detail;
            const QByteArray next = spliceJson(text, servers, name, entry(claudeCode), on, &detail);
            if (next.isNull()) *why = QCoreApplication::translate("AiApps", "%1’s settings in the box aren’t plain JSON Zirah can change safely, so they were left as they were.").arg(app);
            return next;
        }, &problems);
    };
    if (ticks.contains(QStringLiteral("claude"))) {
        const bool on = ticks.value(QStringLiteral("claude")).toBool();
        json(kDesktop, on, false, QCoreApplication::translate("AiApps", "Claude"));
        json(kClaudeCode, on, true, QCoreApplication::translate("AiApps", "Claude Code"));
        setSkill(homeFd, {QStringLiteral(".claude"), QStringLiteral("skills")}, on, QCoreApplication::translate("AiApps", "Claude Code"), &problems);
    }
    if (ticks.contains(QStringLiteral("codex"))) {
        const bool on = ticks.value(QStringLiteral("codex")).toBool();
        changeFile(homeFd, kCodex.folder, kCodex.name, on, QCoreApplication::translate("AiApps", "Codex"), [&](const QByteArray &text, QString *why) {
            QString detail;
            const QByteArray next = spliceToml(text, on, &detail);
            if (next.isNull()) *why = QCoreApplication::translate("AiApps", "%1 has the Calculator set up its own way in its settings, so they were left as they were.").arg(QCoreApplication::translate("AiApps", "Codex"));
            return next;
        }, &problems);
        setSkill(homeFd, {QStringLiteral(".agents"), QStringLiteral("skills")}, on, QCoreApplication::translate("AiApps", "Codex"), &problems);
    }
    if (ticks.contains(QStringLiteral("kiro"))) {
        const bool on = ticks.value(QStringLiteral("kiro")).toBool();
        json(kKiro, on, false, QCoreApplication::translate("AiApps", "Kiro"));
        setSkill(homeFd, {QStringLiteral(".kiro"), QStringLiteral("skills")}, on, QCoreApplication::translate("AiApps", "Kiro"), &problems);
    }
    return problems;
}
} // namespace lockers::aiapps
