// SPDX-License-Identifier: GPL-3.0-or-later
#include "scrub.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <pwd.h>
#include <unistd.h>

namespace problems
{
namespace
{
// Names too common to stand for anyone: taking them out would only hide the
// report's own words ("zirah-paint" from a computer called "zirah")
const QSet<QString> &common()
{
    static const QSet<QString> words{
        QStringLiteral("zirah"), QStringLiteral("debian"), QStringLiteral("linux"), QStringLiteral("localhost"),
        QStringLiteral("user"), QStringLiteral("root"), QStringLiteral("admin"), QStringLiteral("home"), QStringLiteral("computer"),
        QStringLiteral("desktop"), QStringLiteral("laptop"), QStringLiteral("test"), QStringLiteral("guest"), QStringLiteral("live"),
        QStringLiteral("wifi"), QStringLiteral("network"), QStringLiteral("default"), QStringLiteral("system"), QStringLiteral("disk"),
        QStringLiteral("data"), QStringLiteral("backup"), QStringLiteral("usb"), QStringLiteral("files")};
    return words;
}

// Folder names that say nothing about anyone: the standard ones stay readable
const QSet<QString> &plainFolders()
{
    static const QSet<QString> names{
        QStringLiteral("Desktop"), QStringLiteral("Documents"), QStringLiteral("Downloads"), QStringLiteral("Music"), QStringLiteral("Pictures"),
        QStringLiteral("Videos"), QStringLiteral("Templates"), QStringLiteral("Public"), QStringLiteral(".cache"), QStringLiteral(".config"),
        QStringLiteral(".local"), QStringLiteral("share"), QStringLiteral("state"), QStringLiteral("Trash"), QStringLiteral("files"),
        QStringLiteral("applications"), QStringLiteral("icons"), QStringLiteral("fonts"), QStringLiteral("Screenshots")};
    return names;
}

void add(QStringList &to, QString name)
{
    name = name.trimmed();
    if (name.size() < 3 || common().contains(name.toLower()) || to.contains(name)) return;
    to << name;
}

// \x20 in udev's names
QString unescape(QString s)
{
    static const QRegularExpression hex(QStringLiteral("\\\\x([0-9a-fA-F]{2})"));
    QString out;
    qsizetype at = 0;
    for (auto it = hex.globalMatch(s); it.hasNext();) {
        const auto m = it.next();
        out += s.mid(at, m.capturedStart() - at);
        out += QChar(m.captured(1).toInt(nullptr, 16));
        at = m.capturedEnd();
    }
    return out + s.mid(at);
}

QString firstLine(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readLine(512)).trimmed() : QString();
}

// Every word of a name, whole: "Amina" in "Amina's" but not in "Aminah"
QRegularExpression wholeWords(QStringList names, bool anyCase)
{
    std::sort(names.begin(), names.end(), [](const QString &a, const QString &b) { return a.size() > b.size(); });
    QStringList parts;
    for (const QString &n : names) parts << QRegularExpression::escape(n);
    QRegularExpression rx(QStringLiteral("(?<![\\p{L}\\p{N}_])(?:") + parts.join(u'|') + QStringLiteral(")(?![\\p{L}\\p{N}_])"),
                          anyCase ? QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption
                                  : QRegularExpression::UseUnicodePropertiesOption);
    return rx;
}

int replaceAll(QString &text, const QRegularExpression &rx, const QString &with)
{
    int n = 0;
    QString out;
    qsizetype at = 0;
    for (auto it = rx.globalMatch(text); it.hasNext();) {
        const auto m = it.next();
        out += text.mid(at, m.capturedStart() - at) + with;
        at = m.capturedEnd();
        ++n;
    }
    if (n) text = out + text.mid(at);
    return n;
}

// The names in a path below a place of the person's: each that isn't a standard folder becomes ‹file›
int cleanPathTail(QString &text, const QRegularExpression &rx)
{
    int n = 0;
    QString out;
    qsizetype at = 0;
    for (auto it = rx.globalMatch(text); it.hasNext();) {
        const auto m = it.next();
        QString tail = m.captured(2);
        QStringList parts = tail.split(u'/');
        for (QString &p : parts) {
            if (p.isEmpty() || p.startsWith(u'‹') || plainFolders().contains(p) || p.startsWith(QLatin1String("zirah")) || p.startsWith(QLatin1String("org.zirah"))) continue;
            p = tag(QStringLiteral("file"));
            ++n;
        }
        out += text.mid(at, m.capturedStart() - at) + m.captured(1) + parts.join(u'/');
        at = m.capturedEnd();
    }
    if (n) text = out + text.mid(at);
    return n;
}
// A systemd unit's name, as journald writes them: "user@1000.service", "dev-hugepages.mount"
// (with what may follow it in a sentence: "user@1000.service: Failed", "'home.mount'")
bool unitName(const QString &token)
{
    static const QRegularExpression rx(QStringLiteral("\\.(?:service|socket|target|timer|mount|automount|path|slice|scope|device|swap)[\"'’”:,;.)]*$"));
    return rx.match(token).hasMatch();
}

// The text without spaces around [start, end): the word, path or name it stands in
QString tokenAt(const QString &text, qsizetype start, qsizetype end)
{
    while (start > 0 && !text.at(start - 1).isSpace()) --start;
    while (end < text.size() && !text.at(end).isSpace()) ++end;
    return text.mid(start, end - start);
}

// Names where they are names: never a part of a system path ("/dev/", "/run/user/1000") or of a
// unit's name ("dev-hugepages.mount"), as they would be for an account called "dev" or "run"
int replaceNames(QString &text, const QRegularExpression &rx, const QString &with)
{
    int n = 0;
    QString out;
    qsizetype at = 0;
    for (auto it = rx.globalMatch(text); it.hasNext();) {
        const auto m = it.next();
        const qsizetype s = m.capturedStart(), e = m.capturedEnd();
        const bool pathPart = (s > 0 && text.at(s - 1) == u'/') || (e < text.size() && text.at(e) == u'/');
        // (but a unit named after a place of the person's, "home-amina.mount" for /home/amina, says the name)
        const QStringView before = QStringView(text).left(s);
        const bool theirPlace = before.endsWith(QLatin1String("home-")) || before.endsWith(QLatin1String("media-"));
        if (pathPart || (unitName(tokenAt(text, s, e)) && !theirPlace)) continue;
        out += text.mid(at, s - at) + with;
        at = e;
        ++n;
    }
    if (n) text = out + text.mid(at);
    return n;
}
}   // namespace

QString tag(const QString &name) { return QStringLiteral("‹") + (name == QLatin1String("taken") ? QStringLiteral("taken out") : name) + QStringLiteral("›"); }

Scrubber Scrubber::forAccount(const QString &login, const QString &realName, const QString &home)
{
    Scrubber s;
    s.home = home;
    add(s.people, login);
    add(s.people, realName);
    for (const QString &w : realName.split(u' ', Qt::SkipEmptyParts)) add(s.people, w);
    add(s.people, QDir(home).dirName());
    return s;
}

Scrubber Scrubber::here()
{
    // The account: its name and real name (and the real name's words)
    QString login, real;
    if (const passwd *pw = ::getpwuid(::getuid())) {
        login = QString::fromLocal8Bit(pw->pw_name);
        real = QString::fromLocal8Bit(pw->pw_gecos).section(u',', 0, 0);
    }
    Scrubber s = forAccount(login, real, QDir::homePath());
    // This computer's names
    char host[256] = {};
    if (::gethostname(host, sizeof host - 1) == 0) add(s.computers, QString::fromLocal8Bit(host));
    add(s.computers, firstLine(QStringLiteral("/etc/hostname")));
    QFile info(QStringLiteral("/etc/machine-info"));
    if (info.open(QIODevice::ReadOnly))
        for (const QByteArray &line : info.readAll().split('\n'))
            if (line.startsWith("PRETTY_HOSTNAME=")) add(s.computers, QString::fromUtf8(line.mid(16)).remove(u'"'));
    // Drives: their labels, and the folders they're opened at
    for (const QString &label : QDir(QStringLiteral("/dev/disk/by-label")).entryList(QDir::System | QDir::Files | QDir::NoDotAndDotDot))
        add(s.drives, unescape(label));
    const QString user = QString::fromLocal8Bit(::getpwuid(::getuid()) ? ::getpwuid(::getuid())->pw_name : "");
    for (const QString &base : {QStringLiteral("/media/"), QStringLiteral("/run/media/")})
        for (const QString &d : QDir(base + user).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) add(s.drives, d);
    // Wi-Fi networks iwd knows or sees (busctl answers in JSON)
    QProcess p;
    p.start(QStringLiteral("busctl"), {QStringLiteral("--system"), QStringLiteral("--json=short"), QStringLiteral("call"), QStringLiteral("net.connman.iwd"),
                                       QStringLiteral("/"), QStringLiteral("org.freedesktop.DBus.ObjectManager"), QStringLiteral("GetManagedObjects")});
    if (p.waitForFinished(3000) && p.exitCode() == 0) {
        const QJsonObject objects = QJsonDocument::fromJson(p.readAllStandardOutput()).object().value(QLatin1String("data")).toArray().first().toObject();
        for (auto it = objects.begin(); it != objects.end(); ++it) {
            const QJsonObject ifaces = it.value().toObject();
            for (const char *kind : {"net.connman.iwd.Network", "net.connman.iwd.KnownNetwork"}) {
                const QJsonObject props = ifaces.value(QLatin1String(kind)).toObject();
                const QString name = props.value(QLatin1String("Name")).toObject().value(QLatin1String("data")).toString();
                if (!name.isEmpty()) add(s.networks, name);
            }
        }
    }
    return s;
}

QString Scrubber::clean(const QString &input, QMap<QString, int> *counts) const
{
    QString text = input;
    QMap<QString, int> found;
    // Hardware, internet and mail addresses, and links (before the paths: a link holds one)
    static const QRegularExpression link(QStringLiteral("\\b(?:https?|ftp|sftp|smb|wss?|file)://[^\\s\"'<>“”]+"));
    static const QRegularExpression mail(QStringLiteral("[\\w.+-]+@[\\w-]+(?:\\.[\\w-]+)+"), QRegularExpression::UseUnicodePropertiesOption);
    static const QRegularExpression mac(QStringLiteral("(?<![0-9A-Fa-f:])[0-9A-Fa-f]{2}(?::[0-9A-Fa-f]{2}){5}(?![0-9A-Fa-f:])"));
    // All eight groups, or fewer with "::" in them: never a clock's "14:31:40", nor "Face::add"
    static const QRegularExpression ip6(QStringLiteral("(?<![\\w:.])(?=[0-9A-Fa-f:]*\\d)(?:(?:[0-9A-Fa-f]{1,4}:){7}[0-9A-Fa-f]{1,4}"
                                                       "|(?:[0-9A-Fa-f]{1,4}(?::[0-9A-Fa-f]{1,4}){0,6})?::(?:[0-9A-Fa-f]{1,4}(?::[0-9A-Fa-f]{1,4}){0,6})?)(?![\\w:.])"));
    static const QRegularExpression ip4(QStringLiteral("(?<![\\w.])((?:25[0-5]|2[0-4]\\d|1?\\d?\\d)(?:\\.(?:25[0-5]|2[0-4]\\d|1?\\d?\\d)){3})(?![\\w.])"));
    // Links to files on this computer are paths, and stay readable below
    {
        QString out;
        qsizetype at = 0;
        int n = 0;
        for (auto it = link.globalMatch(text); it.hasNext();) {
            const auto m = it.next();
            out += text.mid(at, m.capturedStart() - at);
            if (m.captured().startsWith(QLatin1String("file://"))) out += m.captured().mid(7);
            else { out += tag(QStringLiteral("address")); ++n; }
            at = m.capturedEnd();
        }
        text = out + text.mid(at);
        found["address"] += n;
    }
    {
        // (a unit's name looks like a mail address: "user@1000.service" stays)
        QString out;
        qsizetype at = 0;
        int n = 0;
        for (auto it = mail.globalMatch(text); it.hasNext();) {
            const auto m = it.next();
            if (unitName(m.captured())) continue;
            out += text.mid(at, m.capturedStart() - at) + tag(QStringLiteral("address"));
            at = m.capturedEnd();
            ++n;
        }
        if (n) text = out + text.mid(at);
        found["address"] += n;
    }
    found["address"] += replaceAll(text, mac, tag(QStringLiteral("address")));
    found["address"] += replaceAll(text, ip6, tag(QStringLiteral("address")));
    {
        QString out;
        qsizetype at = 0;
        int n = 0;
        for (auto it = ip4.globalMatch(text); it.hasNext();) {
            const auto m = it.next();
            const QString a = m.captured(1);
            const bool plain = a.startsWith(QLatin1String("127.")) || a == QLatin1String("0.0.0.0") || a.startsWith(QLatin1String("255."));
            out += text.mid(at, m.capturedStart() - at) + (plain ? a : tag(QStringLiteral("address")));
            if (!plain) ++n;
            at = m.capturedEnd();
        }
        text = out + text.mid(at);
        found["address"] += n;
    }
    // The home folder, wherever it's written
    if (home.size() > 1) {
        const QRegularExpression homeRx(QRegularExpression::escape(home) + QStringLiteral("(?![\\p{L}\\p{N}_.-])"), QRegularExpression::UseUnicodePropertiesOption);
        found["home"] += replaceAll(text, homeRx, tag(QStringLiteral("home")));
    }
    // The account's folder under /home, by its name, wherever the home folder is
    if (!people.isEmpty()) {
        QStringList names;
        for (const QString &p : people) names << QRegularExpression::escape(p);
        const QRegularExpression byName(QStringLiteral("(?<![\\p{L}\\p{N}_.-])/home/(?:") + names.join(u'|') + QStringLiteral(")(?![\\p{L}\\p{N}_.-])"),
                                        QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);
        found["home"] += replaceAll(text, byName, tag(QStringLiteral("home")));
    }
    // Drives opened in /media/<you>/<drive> (and /run/media)
    // (a drive's name may have spaces: it runs to the next "/", or to where the path ends)
    static const QRegularExpression media(QStringLiteral("(/(?:run/)?media)/([^/\\s\"'“”]+)/([^/\\n\\r\\t\"'“”‘’<>|]+?)(?=/|$|[\\n\\r\\t\"'“”‘’<>|]|[:,;]\\s|\\s\\(|\\.(?:\\s|$))"));
    {
        QString out;
        qsizetype at = 0;
        for (auto it = media.globalMatch(text); it.hasNext();) {
            const auto m = it.next();
            out += text.mid(at, m.capturedStart() - at) + m.captured(1) + '/' + tag(QStringLiteral("you")) + '/' + tag(QStringLiteral("drive"));
            found["you"] += 1;
            found["drive"] += 1;
            at = m.capturedEnd();
        }
        text = out + text.mid(at);
    }
    // Names of the person's files and folders: below the home folder, a drive, /mnt and /tmp
    // (a name ends at a quote, ": ", " (", a full stop, or a file's ending before a space:
    // "receipt.pdf from…" keeps "from…", while "Tax 2026" and "v1.2 final" stay one name)
    // Names may have spaces ("Tax 2026"), so a path runs to a quote, ": ", ", ", "; ", a bracket
    // or the line's end; it may take a word or two after it with it, but never leave a name out
    static const QRegularExpression below(QStringLiteral("((?:‹home›|/media/‹you›/‹drive›|/run/media/‹you›/‹drive›|/mnt|/tmp))((?:/[^/\\n\\r\\t\"'“”‘’<>|]*?)+?)(?=$|[\\n\\r\\t\"'“”‘’<>|]|[:,;]\\s|\\)(?:\\s|$)|\\s\\(|\\.(?:\\s|$)|(?:(?<=\\.[A-Za-z])|(?<=\\.[A-Za-z][A-Za-z0-9])|(?<=\\.[A-Za-z][A-Za-z0-9]{2})|(?<=\\.[A-Za-z][A-Za-z0-9]{3})|(?<=\\.[A-Za-z][A-Za-z0-9]{4}))\\s)"));
    found["file"] += cleanPathTail(text, below);
    // Names, longest first; drives and networks as written, the others in any case
    if (!drives.isEmpty()) found["drive"] += replaceAll(text, wholeWords(drives, false), tag(QStringLiteral("drive")));
    if (!networks.isEmpty()) found["wifi"] += replaceAll(text, wholeWords(networks, false), tag(QStringLiteral("wifi")));
    if (!computers.isEmpty()) found["computer"] += replaceNames(text, wholeWords(computers, true), tag(QStringLiteral("computer")));
    if (!people.isEmpty()) found["you"] += replaceNames(text, wholeWords(people, true), tag(QStringLiteral("you")));
    if (counts)
        for (auto it = found.cbegin(); it != found.cend(); ++it)
            if (it.value()) (*counts)[it.key()] += it.value();
    return text;
}

QString takeOut(const QString &text, const QString &part, int *times)
{
    const QString p = part.trimmed();
    if (p.isEmpty() || p.startsWith(u'‹')) { if (times) *times = 0; return text; }
    QString out = text;
    const int n = int(out.count(p));
    out.replace(p, tag(QStringLiteral("taken")));
    if (times) *times = n;
    return out;
}
}
