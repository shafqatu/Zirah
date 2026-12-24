#include "doorsrules.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>

namespace lockers::doors
{
namespace
{
QString tr(const char *s) { return QCoreApplication::translate("lockers::doors", s); }

// The kinds of link that are the system's, never a box app's: the web, mail,
// files and network shares, calls and messages, the browser's and the desktop's
// own, remote desktops and Zirah's (zirah*, x-zirah*). A box app asking for one
// of these would take the computer's own app's place.
const QSet<QString> &systemSchemes()
{
    static const QSet<QString> s{
        "http", "https", "ftp", "ftps", "sftp", "ssh", "scp", "telnet", "rsync", "git", "svn",
        "file", "mailto", "news", "nntp", "snews", "message",
        "tel", "sms", "mms", "callto", "sip", "sips", "xmpp", "im", "irc", "ircs", "facetime",
        "data", "javascript", "vbscript", "about", "blob", "view-source", "resource", "chrome", "chrome-extension",
        "moz-extension", "edge", "brave", "opera", "ws", "wss",
        "smb", "cifs", "nfs", "afp", "dav", "davs", "webdav", "webdavs", "webcal", "webcals", "feed", "ldap", "ldaps",
        "rtsp", "rtmp", "geo", "maps", "market", "intent",
        "apt", "appstream", "flatpak", "snap", "trash", "recent", "computer", "network", "burn", "mtp", "gphoto2", "afc",
        "admin", "archive", "help", "ghelp", "man", "info", "x-help",
        "vnc", "rdp", "spice", "otpauth", "otpauth-migration", "fido", "webauthn"};
    return s;
}

// The parameters that name where a sign-in comes back: only these open a port or name a kind of link
const QSet<QString> &returnKeys()
{
    static const QSet<QString> k{"redirect_uri", "redirect_url", "redirecturi", "redirect", "callback", "callback_url",
                                 "return_to", "returnto", "return_url"};
    return k;
}

const QSet<QString> &signInKeys()
{
    static const QSet<QString> k{"redirect_uri", "redirect_url", "redirecturi", "redirect", "callback", "callback_url",
                                 "return_to", "returnto", "return_url", "client_id", "response_type", "code_challenge"};
    return k;
}

// WHATWG's IPv4 parser, as browsers read a host that ends in a number
// ("2130706433", "127.1", "0x7f.0.0.1"): the address, or false when it
// isn't one (a browser then refuses the link)
bool numericIpv4(const QString &host, quint32 *out)
{
    QStringList parts = host.split(u'.');
    if (!parts.isEmpty() && parts.last().isEmpty()) parts.removeLast();
    if (parts.isEmpty() || parts.size() > 4) return false;
    QList<quint64> nums;
    for (const QString &p : parts) {
        if (p.isEmpty()) return false;
        bool ok = false;
        quint64 v = 0;
        if (p.startsWith(QLatin1String("0x"), Qt::CaseInsensitive)) {
            ok = true;
            if (p.size() > 2) v = p.mid(2).toULongLong(&ok, 16);
        } else if (p.size() > 1 && p.startsWith(u'0')) v = p.mid(1).toULongLong(&ok, 8);
        else v = p.toULongLong(&ok, 10);
        if (!ok || p.size() > 40) return false;
        nums << v;
    }
    for (int i = 0; i + 1 < nums.size(); ++i)
        if (nums[i] > 255) return false;
    const int rest = 5 - int(nums.size());
    if (nums.last() >= (quint64(1) << (8 * rest))) return false;
    quint64 v = nums.last();
    for (int i = 0; i + 1 < nums.size(); ++i) v += nums[i] << (8 * (3 - i));
    *out = quint32(v);
    return true;
}

bool endsInNumber(const QString &host)
{
    QStringList parts = host.split(u'.');
    if (!parts.isEmpty() && parts.last().isEmpty()) parts.removeLast();
    if (parts.isEmpty()) return false;
    const QString last = parts.last();
    static const QRegularExpression digits(QStringLiteral("^[0-9]+$")), hex(QStringLiteral("^0[xX][0-9A-Fa-f]*$"));
    return digits.match(last).hasMatch() || hex.match(last).hasMatch();
}

bool loopbackLiteral(const QString &host)
{
    return host == QLatin1String("localhost") || host == QLatin1String("127.0.0.1") || host == QLatin1String("::1");
}

// The desktop entry's string escapes (\s \n \t \r \\)
QString unescapeValue(const QString &v)
{
    QString out;
    out.reserve(v.size());
    for (int i = 0; i < v.size(); ++i) {
        const QChar ch = v.at(i);
        if (ch != u'\\' || i + 1 >= v.size()) { out += ch; continue; }
        const QChar n = v.at(++i);
        out += n == u's' ? QChar(u' ') : n == u'n' ? QChar(u'\n') : n == u't' ? QChar(u'\t') : n == u'r' ? QChar(u'\r') : n;
    }
    return out;
}

// [Desktop Entry]'s keys of a small file, as they are written (no locale lookup)
QHash<QString, QString> readEntry(const QString &path)
{
    QHash<QString, QString> kv;
    QFile f(path);
    if (QFileInfo(path).size() > 256 * 1024 || !f.open(QIODevice::ReadOnly)) return kv;
    bool in = false;
    for (const QByteArray &raw : f.readAll().split('\n')) {
        const QString line = QString::fromUtf8(raw).trimmed();
        if (line.startsWith(u'[')) { in = line == QLatin1String("[Desktop Entry]"); continue; }
        if (!in || line.isEmpty() || line.startsWith(u'#')) continue;
        const int eq = line.indexOf(u'=');
        if (eq <= 0) continue;
        const QString key = line.left(eq).trimmed();
        if (!kv.contains(key)) kv.insert(key, line.mid(eq + 1).trimmed());
    }
    return kv;
}
}

bool isThisComputer(const QString &hostIn, const QStringList &own)
{
    QString host = hostIn.toLower();
    if (host.startsWith(u'[') && host.endsWith(u']')) host = host.mid(1, host.size() - 2);
    while (host.endsWith(u'.')) host.chop(1);
    if (host.isEmpty()) return true;
    if (host == QLatin1String("localhost") || host.endsWith(QLatin1String(".localhost"))) return true;
    // Its own names and addresses on the network (an address without its %zone)
    auto ownAddress = [&own](const QHostAddress &a) {
        for (const QString &o : own) {
            QHostAddress b;
            if (b.setAddress(o.section(u'%', 0, 0)) && b.isEqual(a, QHostAddress::TolerantConversion)) return true;
        }
        return false;
    };
    for (const QString &o : own)
        if (!o.isEmpty() && o.toLower() == host) return true;
    QHostAddress a;
    if (a.setAddress(host.section(u'%', 0, 0))) {
        if (a.isLoopback()) return true;
        if (a == QHostAddress(QHostAddress::AnyIPv4) || a == QHostAddress(QHostAddress::AnyIPv6)) return true;
        bool ok = false;
        const quint32 v4 = a.toIPv4Address(&ok);   // also ::ffff:127.0.0.1
        if (ok && ((v4 >> 24) == 127 || v4 == 0)) return true;
        return ownAddress(a);
    }
    quint32 v4 = 0;
    if (endsInNumber(host) && numericIpv4(host, &v4)) return (v4 >> 24) == 127 || v4 == 0 || ownAddress(QHostAddress(v4));
    return false;
}

LinkOut checkLinkOut(const QString &url, const QStringList &own)
{
    LinkOut r;
    if (url.isEmpty() || url.size() > kMaxUrl) {
        r.why = url.isEmpty() ? tr("There was no link.") : tr("That link is too long.");
        return r;
    }
    for (const QChar ch : url)
        if (ch.unicode() < 0x20 || ch.unicode() == 0x7f || ch.isSpace()) {
            r.why = tr("That isn’t a web link.");
            return r;
        }
    const QUrl u(url, QUrl::StrictMode);
    const QString scheme = u.scheme().toLower();
    if (!u.isValid() || (scheme != QLatin1String("http") && scheme != QLatin1String("https"))) {
        r.why = tr("Only web links (http and https) go out of a box.");
        return r;
    }
    const QString host = u.host(QUrl::FullyDecoded).toLower();
    if (host.isEmpty()) {
        r.why = tr("That isn’t a web link.");
        return r;
    }
    if (endsInNumber(host)) {
        quint32 v4 = 0;
        QHostAddress a;
        if (!a.setAddress(host) && !numericIpv4(host, &v4)) {
            r.why = tr("That isn’t a web link.");
            return r;
        }
    }
    if (isThisComputer(host, own)) {
        r.why = tr("Pages of this computer don’t open from a box.");
        return r;
    }
    r.scheme = scheme;
    r.host = host.size() > 253 ? host.left(253) : host;
    // What it names as where to come back: a query or a fragment's parameters
    // (OAuth's redirect_uri; the implicit flow puts them after #)
    QList<QPair<QString, QString>> items = QUrlQuery(u).queryItems(QUrl::FullyDecoded);
    if (u.hasFragment() && u.fragment().contains(u'=')) items += QUrlQuery(u.fragment(QUrl::FullyEncoded)).queryItems(QUrl::FullyDecoded);
    int looked = 0;
    for (const auto &[key, value] : items) {
        if (++looked > 200) break;
        const QString k = key.toLower();
        if (signInKeys().contains(k)) r.signIn = true;
        if (k == QLatin1String("state") && r.state.isEmpty() && !value.isEmpty() && value.size() <= 256) r.state = value;
        if (!returnKeys().contains(k) || value.size() > 4096 || !value.contains(u':')) continue;
        const QUrl v(value, QUrl::StrictMode);
        const QString s = v.scheme().toLower();
        if (!v.isValid() || s.isEmpty()) continue;
        if (s == QLatin1String("http")) {
            const QString h = v.host(QUrl::FullyDecoded).toLower();
            const int port = v.port(-1);
            if (r.port.port == 0 && loopbackLiteral(h) && port >= 1024 && port <= 65535) {
                r.port = {h, port};
                r.signIn = true;
            }
        } else if (boxScheme(s) && !r.schemes.contains(s) && r.schemes.size() < 8) {
            r.schemes << s;
            r.signIn = true;
        }
    }
    r.ok = true;
    return r;
}

bool boxScheme(const QString &scheme)
{
    static const QRegularExpression plain(QStringLiteral("^[a-z][a-z0-9+.-]{0,63}$"));
    if (!plain.match(scheme).hasMatch()) return false;
    if (systemSchemes().contains(scheme)) return false;
    if (scheme.startsWith(QLatin1String("zirah")) || scheme.startsWith(QLatin1String("x-zirah")) || scheme.startsWith(QLatin1String("ferrix"))
        || scheme.startsWith(QLatin1String("web+")) || scheme.startsWith(QLatin1String("ext+")))
        return false;
    return true;
}

QString documentTypes(const QString &mimeTypes, QStringList *schemes)
{
    QStringList kept;
    for (const QString &raw : mimeTypes.split(u';', Qt::SkipEmptyParts)) {
        const QString t = raw.trimmed();
        if (t.isEmpty()) continue;
        if (t.startsWith(QLatin1String("x-scheme-handler/"), Qt::CaseInsensitive)) {
            const QString s = t.mid(17).toLower();
            if (schemes && boxScheme(s) && !schemes->contains(s)) schemes->append(s);
            continue;
        }
        kept << t;
    }
    return kept.isEmpty() ? QString() : kept.join(u';') + u';';
}

QString chooseBox(const QString &scheme, const QString &state, const QList<SchemeApp> &apps, const QList<Recent> &recent,
                  const QSet<QString> &open, qint64 now, QStringList *ask)
{
    QStringList able;
    for (const SchemeApp &a : apps)
        if (a.scheme == scheme && open.contains(a.box) && !able.contains(a.box)) able << a.box;
    if (ask) ask->clear();
    if (able.size() == 1) return able.first();
    if (able.isEmpty()) return {};
    // Several could: only the state a box sent itself tells (it can't know another box's)
    QStringList sent;
    if (!state.isEmpty())
        for (const Recent &r : recent) {
            if (now - r.at > kRecentMs || r.at > now + 60000 || !able.contains(r.box)) continue;
            if (r.schemes.contains(scheme) && r.states.contains(state) && !sent.contains(r.box)) sent << r.box;
        }
    if (sent.size() == 1) return sent.first();
    if (ask) *ask = able;
    return {};
}

QStringList execWithUrl(const QString &execIn, const QString &box, const QString &url)
{
    const QString exec = unescapeValue(execIn);
    QStringList words;
    QString cur;
    bool inWord = false, quoted = false;
    for (int i = 0; i < exec.size(); ++i) {
        const QChar ch = exec.at(i);
        if (quoted) {
            if (ch == u'\\' && i + 1 < exec.size() && QStringLiteral("\"`$\\").contains(exec.at(i + 1))) cur += exec.at(++i);
            else if (ch == u'"') quoted = false;
            else cur += ch;
        } else if (ch == u'"') {
            quoted = inWord = true;
        } else if (ch == u' ' || ch == u'\t') {
            if (inWord) words << cur;
            cur.clear();
            inWord = false;
        } else {
            cur += ch;
            inWord = true;
        }
    }
    if (quoted) return {};
    if (inWord) words << cur;
    if (words.size() < 4) return {};
    if ((words[0] != QLatin1String("zirah-box") && words[0] != QLatin1String("/usr/bin/zirah-box")) || words[1] != QLatin1String("run")
        || words[2] != box)
        return {};
    QStringList out{QStringLiteral("/usr/bin/zirah-box"), QStringLiteral("run"), box};
    bool placed = false;
    for (int i = 3; i < words.size(); ++i) {
        const QString &w = words[i];
        if (w == QLatin1String("%u") || w == QLatin1String("%U") || w == QLatin1String("%f") || w == QLatin1String("%F")) {
            if (!placed) out << url;
            placed = true;
            continue;
        }
        if (w == QLatin1String("%i") || w == QLatin1String("%c") || w == QLatin1String("%k") || w == QLatin1String("%d")
            || w == QLatin1String("%D") || w == QLatin1String("%n") || w == QLatin1String("%N") || w == QLatin1String("%v")
            || w == QLatin1String("%m"))
            continue;
        QString v;
        for (int k = 0; k < w.size(); ++k) {
            if (w.at(k) != u'%' || k + 1 >= w.size()) { v += w.at(k); continue; }
            const QChar code = w.at(++k);
            if (code == u'%') v += u'%';
            else if (!placed && (code == u'u' || code == u'U' || code == u'f' || code == u'F')) { v += url; placed = true; }
        }
        out << v;
    }
    if (out.size() < 4) return {};
    if (!placed) out << url;
    return out;
}

QString shownLink(const QString &url)
{
    const QUrl u(url, QUrl::TolerantMode);
    const QString scheme = u.scheme().toLower();
    if (scheme.isEmpty()) return QStringLiteral("•••");
    QString out = scheme + QStringLiteral("://") + u.host(QUrl::FullyDecoded).left(80);
    static const QRegularExpression plainPath(QStringLiteral("^(/[A-Za-z0-9_-]{1,24}){0,4}/?$"));
    const QString path = u.path(QUrl::FullyDecoded);
    if (plainPath.match(path).hasMatch()) out += path;
    else if (!path.isEmpty()) out += QStringLiteral("/•••");
    if (u.hasQuery() || u.hasFragment()) {
        const auto items = QUrlQuery(u.hasQuery() ? u.query() : u.fragment()).queryItems();
        static const QRegularExpression plainKey(QStringLiteral("^[A-Za-z_]{1,24}$"));
        const QString key = items.isEmpty() ? QString() : items.first().first;
        out += (u.hasQuery() ? QStringLiteral("?") : QStringLiteral("#"))
             + (plainKey.match(key).hasMatch() ? key + QStringLiteral("=•••••••") : QStringLiteral("•••••••"));
    }
    return out;
}

QList<SchemeApp> schemeApps(const QString &appsDir)
{
    QList<SchemeApp> out;
    const QFileInfoList files = QDir(appsDir).entryInfoList({QStringLiteral("*.desktop")}, QDir::Files, QDir::Name);
    for (const QFileInfo &fi : files) {
        if (fi.completeBaseName() == kRouterId) continue;
        const QHash<QString, QString> kv = readEntry(fi.absoluteFilePath());
        const QString box = kv.value(QStringLiteral("X-Zirah-Box"));
        if (box.isEmpty() || kv.value(QStringLiteral("Hidden")) == QLatin1String("true")) continue;
        for (const QString &raw : kv.value(QStringLiteral("X-Zirah-Box-Schemes")).split(u';', Qt::SkipEmptyParts)) {
            const QString s = raw.trimmed().toLower();
            if (boxScheme(s))
                out << SchemeApp{s, box, fi.completeBaseName(), unescapeValue(kv.value(QStringLiteral("Name"))),
                                 kv.value(QStringLiteral("Exec"))};
        }
    }
    return out;
}

QSet<QString> hostSchemes(const QStringList &dirs)
{
    QSet<QString> out;
    for (const QString &dir : dirs) {
        const QFileInfoList files = QDir(dir).entryInfoList({QStringLiteral("*.desktop")}, QDir::Files, QDir::Name);
        for (const QFileInfo &fi : files) {
            if (fi.completeBaseName() == kRouterId) continue;
            const QHash<QString, QString> kv = readEntry(fi.absoluteFilePath());
            if (!kv.value(QStringLiteral("X-Zirah-Box")).isEmpty() || kv.value(QStringLiteral("Hidden")) == QLatin1String("true")) continue;
            for (const QString &raw : kv.value(QStringLiteral("MimeType")).split(u';', Qt::SkipEmptyParts)) {
                const QString t = raw.trimmed();
                if (t.startsWith(QLatin1String("x-scheme-handler/"), Qt::CaseInsensitive)) out.insert(t.mid(17).toLower());
            }
        }
    }
    return out;
}

QByteArray routerEntry(const QStringList &schemes, const QString &program)
{
    if (schemes.isEmpty()) return {};
    QStringList types;
    for (const QString &s : schemes) types << QStringLiteral("x-scheme-handler/") + s;
    const QString name = tr("Apps in your Linux boxes");
    QStringList lines{QStringLiteral("[Desktop Entry]"), QStringLiteral("Type=Application"),
                      // What the browser names when it asks "Open the quillmate link?"
                      QStringLiteral("Name=") + name,
                      QStringLiteral("Comment=") + tr("Sign-ins and links that apps in your Linux boxes asked for go back to them"),
                      QStringLiteral("Icon=org.zirah.Lockers"), QStringLiteral("Exec=") + program + QStringLiteral(" link %u"),
                      QStringLiteral("TryExec=") + program, QStringLiteral("Terminal=false"), QStringLiteral("NoDisplay=true"),
                      QStringLiteral("MimeType=") + types.join(u';') + u';', QStringLiteral("X-Zirah-Box-Router=true")};
    return (lines.join(u'\n') + u'\n').toUtf8();
}

namespace
{
QByteArray readAll(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.read(1 << 20) : QByteArray();
}

void writeIfChanged(const QString &path, const QByteArray &want)
{
    if (readAll(path) == want && QFileInfo::exists(path)) return;
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (f.open(QIODevice::WriteOnly)) {
        f.write(want);
        f.commit();
    }
}

bool isGroup(const QByteArray &line) { return line.startsWith('[') && line.trimmed().endsWith(']'); }
} // namespace

QSet<QString> defaultsElsewhere(const QByteArray &mimeapps)
{
    QSet<QString> out;
    bool in = false;
    const QByteArray router = kRouterId.toUtf8() + ".desktop";
    for (const QByteArray &raw : mimeapps.split('\n')) {
        const QByteArray line = raw.trimmed();
        if (isGroup(line)) {
            in = line == "[Default Applications]";
            continue;
        }
        if (!in || !line.startsWith("x-scheme-handler/")) continue;
        const qsizetype eq = line.indexOf('=');
        if (eq < 0) continue;
        const QByteArray first = line.mid(eq + 1).split(';').value(0).trimmed();
        if (!first.isEmpty() && first != router) out.insert(QString::fromUtf8(line.mid(17, eq - 17).trimmed()));
    }
    return out;
}

QByteArray routerAssociations(const QByteArray &mimeapps, const QStringList &schemes)
{
    const QByteArray router = kRouterId.toUtf8() + ".desktop";
    QList<QByteArray> lines = mimeapps.isEmpty() ? QList<QByteArray>() : mimeapps.split('\n');
    if (!lines.isEmpty() && lines.constLast().isEmpty()) lines.removeLast();
    QStringList missing = schemes;
    qsizetype groupAt = -1, groupEnd = -1;
    bool in = false;
    for (qsizetype i = 0; i < lines.size(); ++i) {
        const QByteArray line = lines.at(i).trimmed();
        if (isGroup(line)) {
            if (in) groupEnd = i;
            in = line == "[Added Associations]";
            if (in) groupAt = i;
            continue;
        }
        if (!in || !line.startsWith("x-scheme-handler/")) continue;
        const qsizetype eq = line.indexOf('=');
        if (eq < 0) continue;
        const QString scheme = QString::fromUtf8(line.mid(17, eq - 17).trimmed());
        QList<QByteArray> apps;
        bool had = false;
        for (const QByteArray &a : line.mid(eq + 1).split(';')) {
            if (a.trimmed() == router) had = true;
            else if (!a.trimmed().isEmpty()) apps << a.trimmed();
        }
        const bool ours = missing.removeAll(scheme) > 0;
        if (!ours && !had) continue;   // (the person's own line, as it was)
        if (ours) apps.prepend(router);
        if (apps.isEmpty()) {
            lines.removeAt(i--);
            continue;
        }
        lines[i] = "x-scheme-handler/" + scheme.toUtf8() + '=' + apps.join(';') + ';';
    }
    if (in) groupEnd = lines.size();
    QList<QByteArray> add;
    for (const QString &s : missing) add << "x-scheme-handler/" + s.toUtf8() + '=' + router + ';';
    if (!add.isEmpty()) {
        if (groupAt < 0) {
            if (!lines.isEmpty() && !lines.constLast().trimmed().isEmpty()) lines << QByteArray();
            lines << "[Added Associations]";
            groupEnd = lines.size();
        }
        // (after the group's last line that isn't empty)
        qsizetype at = groupEnd;
        while (at > groupAt + 1 && lines.at(at - 1).trimmed().isEmpty()) --at;
        for (qsizetype k = 0; k < add.size(); ++k) lines.insert(at + k, add.at(k));
    }
    return lines.isEmpty() ? QByteArray() : lines.join('\n') + '\n';
}

QStringList updateRouter(const QString &appsDir, const QStringList &hostDirs, const QString &program, const QString &mimeapps)
{
    QString listPath = !mimeapps.isEmpty() ? mimeapps
        : QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/mimeapps.list");
    // (a list kept elsewhere through a link stays there; one too big to read whole is left alone)
    if (const QFileInfo fi(listPath); fi.isSymLink() && !fi.canonicalFilePath().isEmpty()) listPath = fi.canonicalFilePath();
    const bool listable = QFileInfo(listPath).size() <= (1 << 20);
    const QByteArray list = listable ? readAll(listPath) : QByteArray();
    // Not the kinds the computer's own apps take, nor those the person gave to another app
    QSet<QString> host = hostSchemes(QStringList(hostDirs) << appsDir);
    host.unite(defaultsElsewhere(list));
    QStringList schemes;
    for (const SchemeApp &a : schemeApps(appsDir))
        if (!host.contains(a.scheme) && !schemes.contains(a.scheme)) schemes << a.scheme;
    std::sort(schemes.begin(), schemes.end());
    const QString path = appsDir + u'/' + kRouterId + QStringLiteral(".desktop");
    const QByteArray want = routerEntry(schemes, program);
    if (want.isEmpty()) QFile::remove(path);
    else writeIfChanged(path, want);
    // The browser finds it through this list (GIO)
    if (const QByteArray now = routerAssociations(list, schemes); listable && now != list) writeIfChanged(listPath, now);
    return schemes;
}

namespace
{
QByteArray headerValue(const QList<QByteArray> &lines, const QByteArray &name)
{
    for (int i = 1; i < lines.size(); ++i) {
        const int colon = lines[i].indexOf(':');
        if (colon > 0 && lines[i].left(colon).trimmed().toLower() == name) return lines[i].mid(colon + 1).trimmed();
    }
    return {};
}

bool printable(const QByteArray &s)
{
    for (const char c : s)
        if (uchar(c) < 0x20 || uchar(c) > 0x7e) return false;
    return true;
}

// The headers every answer at a return port goes with: no scripts, forms,
// frames or loads from elsewhere; no cookies kept; nothing cached
const QByteArray kGateHeaders = "Content-Security-Policy: sandbox; default-src 'none'; style-src 'unsafe-inline'; img-src data:; "
                                "form-action 'none'; base-uri 'none'; frame-ancestors 'none'\r\n"
                                "X-Content-Type-Options: nosniff\r\n"
                                "Referrer-Policy: no-referrer\r\n"
                                "Cache-Control: no-store\r\n"
                                "Cross-Origin-Resource-Policy: same-origin\r\n"
                                "Connection: close\r\n";

QByteArray reason(int status)
{
    switch (status) {
    case 200: return "OK";
    case 301: return "Moved Permanently";
    case 302: return "Found";
    case 303: return "See Other";
    case 307: return "Temporary Redirect";
    case 308: return "Permanent Redirect";
    case 400: return "Bad Request";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 429: return "Too Many Requests";
    case 502: return "Bad Gateway";
    case 504: return "Gateway Timeout";
    default: return status < 400 ? "OK" : "Error";
    }
}
}

GateVisit gateVisit(const QByteArray &head)
{
    GateVisit v;
    const int end = head.indexOf("\r\n\r\n");
    if (head.size() > kGateRequestMost || end < 0) {
        v.refuse = 400;
        return v;
    }
    const QList<QByteArray> lines = head.left(end).split('\n');
    QList<QByteArray> clean;
    for (const QByteArray &l : lines) clean << (l.endsWith('\r') ? l.chopped(1) : l);
    const QList<QByteArray> first = clean.value(0).split(' ');
    if (first.size() != 3 || !first[2].startsWith("HTTP/1.")) {
        v.refuse = 400;
        return v;
    }
    if (first[0] != "GET") {
        v.refuse = 405;
        return v;
    }
    const QByteArray &target = first[1];
    if (!target.startsWith('/') || target.startsWith("//") || target.size() > 8192 || !printable(target) || target.contains('\\')) {
        v.refuse = 400;
        return v;
    }
    // A browser says what it fetches: only a page it goes to, never one that
    // another page loads, embeds or sends (Sec-Fetch-*; other programs send none)
    const QByteArray mode = headerValue(clean, "sec-fetch-mode").toLower(), dest = headerValue(clean, "sec-fetch-dest").toLower();
    if ((!mode.isEmpty() && mode != "navigate") || (!dest.isEmpty() && dest != "document")) {
        v.refuse = 403;
        return v;
    }
    v.target = target;
    const QByteArray ua = headerValue(clean, "user-agent");
    if (printable(ua)) v.userAgent = ua.left(256);
    return v;
}

QByteArray gateRequest(const GateVisit &visit, const QString &host, int port)
{
    const QByteArray h = (host.contains(u':') ? '[' + host.toLatin1() + ']' : host.toLatin1()) + ':' + QByteArray::number(port);
    QByteArray r = "GET " + visit.target + " HTTP/1.0\r\nHost: " + h + "\r\n";
    if (!visit.userAgent.isEmpty()) r += "User-Agent: " + visit.userAgent + "\r\n";
    r += "Accept: text/html,text/plain;q=0.9,*/*;q=0.5\r\nConnection: close\r\n\r\n";
    return r;
}

QByteArray gateReply(const QByteArray &boxReply, const QString &host, int port, const QStringList &own)
{
    int end = boxReply.indexOf("\r\n\r\n"), skip = 4;
    if (end < 0) {
        end = boxReply.indexOf("\n\n");
        skip = 2;
    }
    if (end < 0 || end > kGateReplyHeadMost) return {};
    QList<QByteArray> lines;
    for (const QByteArray &l : boxReply.left(end).split('\n')) lines << (l.endsWith('\r') ? l.chopped(1) : l);
    const QList<QByteArray> first = lines.value(0).split(' ');
    if (first.size() < 2 || !first[0].startsWith("HTTP/1.")) return {};
    bool ok = false;
    const int status = first[1].toInt(&ok);
    if (!ok || status < 200 || status > 599 || first[1].size() != 3) return {};
    QByteArray body = boxReply.mid(end + skip);
    // (an app that answers in chunks though it was asked as HTTP/1.0: put together)
    if (headerValue(lines, "transfer-encoding").toLower().contains("chunked")) {
        QByteArray whole;
        int at = 0;
        for (;;) {
            const int eol = body.indexOf("\r\n", at);
            if (eol < 0) return {};
            bool hexOk = false;
            const qint64 n = body.mid(at, eol - at).split(';').value(0).trimmed().toLongLong(&hexOk, 16);
            if (!hexOk || n < 0 || n > kGateBodyMost) return {};
            if (n == 0) break;
            whole += body.mid(eol + 2, int(n));
            at = eol + 2 + int(n) + 2;
            if (whole.size() >= kGateBodyMost || at > body.size()) break;
        }
        body = whole;
    }
    bool lenOk = false;
    const qint64 len = headerValue(lines, "content-length").toLongLong(&lenOk);
    if (lenOk && len >= 0 && len < body.size() && !headerValue(lines, "transfer-encoding").toLower().contains("chunked")) body.truncate(int(len));
    if (body.size() > kGateBodyMost) body.truncate(kGateBodyMost);
    // Its type: a page or text, nothing a browser would run or keep
    QByteArray type = "text/plain; charset=utf-8";
    const QByteArray ct = headerValue(lines, "content-type");
    if (ct.toLower().startsWith("text/html")) {
        type = "text/html";
        static const QRegularExpression charset(QStringLiteral("charset=\"?([A-Za-z0-9_-]{1,32})\"?"), QRegularExpression::CaseInsensitiveOption);
        const auto m = charset.match(QString::fromLatin1(ct));
        type += m.hasMatch() ? "; charset=" + m.captured(1).toLatin1() : QByteArray("; charset=utf-8");
    }
    // Where it sends the browser on: this same return port, or a web page a box may open
    QByteArray location;
    if (status >= 300 && status < 400) {
        const QByteArray loc = headerValue(lines, "location");
        if (!loc.isEmpty() && loc.size() <= 8192 && printable(loc) && !loc.contains('\\')) {
            if (loc.startsWith('/') && !loc.startsWith("//")) {
                location = loc;
            } else {
                const QUrl u(QString::fromLatin1(loc), QUrl::StrictMode);
                const QString h = u.host(QUrl::FullyDecoded).toLower();
                const bool here = (h == QLatin1String("localhost") || h == QLatin1String("127.0.0.1") || h == QLatin1String("::1"));
                if (u.isValid() && u.scheme().toLower() == QLatin1String("http") && here && u.port(80) == port) {
                    location = u.path(QUrl::FullyEncoded).toLatin1();
                    if (location.isEmpty()) location = "/";
                    if (u.hasQuery()) location += '?' + u.query(QUrl::FullyEncoded).toLatin1();
                    // (http://localhost:P//127.0.0.1:8384/ would be another computer's page to the browser)
                    if (location.startsWith("//")) location.clear();
                } else if (checkLinkOut(QString::fromLatin1(loc), own).ok) {
                    location = u.toEncoded();
                }
            }
        }
    }
    Q_UNUSED(host);
    QByteArray r = "HTTP/1.1 " + QByteArray::number(status) + ' ' + reason(status) + "\r\nContent-Type: " + type + "\r\n";
    if (!location.isEmpty()) r += "Location: " + location + "\r\n";
    r += kGateHeaders + "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body;
    return r;
}

QByteArray gatePage(int status, const QString &text)
{
    const QByteArray body = "<!doctype html><meta charset=utf-8><title>Zirah</title>"
                            "<body style=\"font:16px sans-serif;margin:3em;max-width:36em;line-height:1.5\"><p>"
                            + text.toHtmlEscaped().toUtf8() + "</p>";
    return "HTTP/1.1 " + QByteArray::number(status) + ' ' + reason(status) + "\r\nContent-Type: text/html; charset=utf-8\r\n" + kGateHeaders
           + "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body;
}

QList<TcpEntry> parseProcNetTcp(const QByteArray &text)
{
    // The kernel prints each 32-bit word of an address as the number it has
    // in memory: the bytes of a little-endian computer's words come reversed
    auto address = [](const QByteArray &hex, bool *ok) -> QHostAddress {
        *ok = false;
        if (hex.size() != 8 && hex.size() != 32) return {};
        QByteArray bytes;
        for (int w = 0; w < hex.size(); w += 8) {
            const QByteArray word = QByteArray::fromHex(hex.mid(w, 8));
            if (word.size() != 4) return {};
#if Q_BYTE_ORDER == Q_LITTLE_ENDIAN
            for (int i = 3; i >= 0; --i) bytes += word.at(i);
#else
            bytes += word;
#endif
        }
        *ok = true;
        if (bytes.size() == 4)
            return QHostAddress((quint32(quint8(bytes[0])) << 24) | (quint32(quint8(bytes[1])) << 16) | (quint32(quint8(bytes[2])) << 8)
                                | quint32(quint8(bytes[3])));
        Q_IPV6ADDR a;
        for (int i = 0; i < 16; ++i) a.c[i] = quint8(bytes[i]);
        return QHostAddress(a);
    };
    QList<TcpEntry> out;
    const QList<QByteArray> lines = text.split('\n');
    for (int n = 1; n < lines.size(); ++n) {
        const QList<QByteArray> f = lines[n].simplified().split(' ');
        if (f.size() < 10) continue;
        const QList<QByteArray> l = f[1].split(':'), rem = f[2].split(':');
        if (l.size() != 2 || rem.size() != 2) continue;
        TcpEntry e;
        bool ok1 = false, ok2 = false, ok3 = false, ok4 = false, ok5 = false, ok6 = false, ok7 = false;
        e.local = address(l[0], &ok1);
        e.localPort = quint16(l[1].toUInt(&ok2, 16));
        e.remote = address(rem[0], &ok3);
        e.remotePort = quint16(rem[1].toUInt(&ok4, 16));
        e.state = f[3].toInt(&ok5, 16);
        e.uid = f[7].toUInt(&ok6);
        e.inode = f[9].toULongLong(&ok7);
        if (ok1 && ok2 && ok3 && ok4 && ok5 && ok6 && ok7) out << e;
    }
    return out;
}
}
