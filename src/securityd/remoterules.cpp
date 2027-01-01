// SPDX-License-Identifier: GPL-3.0-or-later
#include "remoterules.h"

#include <openssl/evp.h>
#include <openssl/pem.h>

#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cmath>
#include <cstring>

namespace remoterules {

const QStringList kNames = {QStringLiteral("printing"), QStringLiteral("filesFrom"), QStringLiteral("filesTo"), QStringLiteral("copyFrom"),
                            QStringLiteral("copyTo"), QStringLiteral("sound"), QStringLiteral("microphone"), QStringLiteral("comeBack"),
                            QStringLiteral("endAfter"), QStringLiteral("adminPairs"), QStringLiteral("logTo")};
const QStringList kParts = {QStringLiteral("clipboard"), QStringLiteral("copy-from"), QStringLiteral("copy-to"), QStringLiteral("files"),
                            QStringLiteral("send"), QStringLiteral("print"), QStringLiteral("sound"), QStringLiteral("mic")};
const QString kDir = QStringLiteral("/etc/zirah/remote");

bool Rules::operator==(const Rules &o) const
{
    return printing == o.printing && filesFrom == o.filesFrom && filesTo == o.filesTo && copyFrom == o.copyFrom && copyTo == o.copyTo
        && sound == o.sound && microphone == o.microphone && comeBack == o.comeBack && endAfter == o.endAfter && adminPairs == o.adminPairs && logTo == o.logTo;
}

namespace {
bool *flag(Rules &r, const QString &name)
{
    if (name == QLatin1String("printing")) return &r.printing;
    if (name == QLatin1String("filesFrom")) return &r.filesFrom;
    if (name == QLatin1String("filesTo")) return &r.filesTo;
    if (name == QLatin1String("copyFrom")) return &r.copyFrom;
    if (name == QLatin1String("copyTo")) return &r.copyTo;
    if (name == QLatin1String("sound")) return &r.sound;
    if (name == QLatin1String("microphone")) return &r.microphone;
    if (name == QLatin1String("adminPairs")) return &r.adminPairs;
    return nullptr;
}

// A whole number JSON gave (no fraction, within what a double holds exactly)
bool whole(const QJsonValue &v, qint64 *out)
{
    if (!v.isDouble()) return false;
    const double d = v.toDouble();
    if (!std::isfinite(d) || d != std::floor(d) || std::fabs(d) > 9007199254740991.0) return false;
    *out = qint64(d);
    return true;
}
}   // namespace

QString setOne(Rules &r, const QString &name, const QJsonValue &v)
{
    if (bool *b = flag(r, name)) {
        if (!v.isBool()) return QStringLiteral("%1 is true or false").arg(name);
        *b = v.toBool();
        return {};
    }
    qint64 n = 0;
    if (name == QLatin1String("comeBack")) {
        if (!whole(v, &n) || n < 120 || n > 8 * 3600) return QStringLiteral("comeBack is 120 to 28800 seconds");
        r.comeBack = int(n);
        return {};
    }
    if (name == QLatin1String("endAfter")) {
        if (!whole(v, &n) || (n != 0 && (n < 3600 || n > 24 * 3600))) return QStringLiteral("endAfter is 0 (never) or 3600 to 86400 seconds");
        r.endAfter = int(n);
        return {};
    }
    if (name == QLatin1String("logTo")) {
        if (!v.isString()) return QStringLiteral("logTo is \"\" (off) or host[:port]");
        const QString t = v.toString().trimmed();
        if (!t.isEmpty()) {
            QString host;
            int port = 0;
            if (!logToWhy(t, &host, &port).isEmpty()) return QStringLiteral("logTo isn’t a log server’s address: a name like logs.example.com, numbers, and a port if it isn’t 6514");
            r.logTo = logToText(host, port);
            return {};
        }
        r.logTo.clear();
        return {};
    }
    return QStringLiteral("%1 isn’t a rule this Zirah knows").arg(name);
}

QJsonObject withOldNames(const QJsonObject &in, QString *why)
{
    static const struct {
        const char *name, *one, *other;
    } old[] = {{"clipboard", "copyFrom", "copyTo"}, {"files", "filesFrom", "filesTo"}};
    QJsonObject o = in;
    for (const auto &n : old) {
        const QString name = QLatin1String(n.name);
        if (!o.contains(name)) continue;
        const QJsonValue v = o.take(name);
        // (not true or false: said, and read as off; never failing open)
        if (!v.isBool() && why && why->isEmpty()) *why = QStringLiteral("%1 is true or false").arg(name);
        const bool on = v.isBool() && v.toBool();
        for (const char *w : {n.one, n.other}) {
            const QString way = QLatin1String(w);
            const QJsonValue mine = o.value(way);
            if (!o.contains(way)) o.insert(way, on);
            // (its own name too: off wins; a wrong value is its own rule's to refuse)
            else if (mine.isBool()) o.insert(way, mine.toBool() && on);
        }
    }
    return o;
}

QString fromJson(const QJsonObject &in, Rules *out, QStringList *set, QStringList *unknown)
{
    QString old;
    const QJsonObject o = withOldNames(in, &old);
    if (!old.isEmpty()) return old;
    Rules r = out ? *out : Rules();
    QStringList s, u;
    for (auto it = o.begin(); it != o.end(); ++it) {
        if (!kNames.contains(it.key())) {
            if (u.size() < 32) u << it.key().left(40);
            continue;
        }
        const QString why = setOne(r, it.key(), it.value());
        if (!why.isEmpty()) return why;
        s << it.key();
    }
    QStringList ordered;
    for (const QString &n : kNames) if (s.contains(n)) ordered << n;
    if (out) *out = r;
    if (set) *set = ordered;
    if (unknown) *unknown = u;
    return {};
}

QJsonValue valueOf(const Rules &r, const QString &name)
{
    Rules copy = r;
    if (bool *b = flag(copy, name)) return *b;
    if (name == QLatin1String("comeBack")) return r.comeBack;
    if (name == QLatin1String("endAfter")) return r.endAfter;
    if (name == QLatin1String("logTo")) return r.logTo;
    return {};
}

QJsonObject toJson(const Rules &r)
{
    QJsonObject o;
    for (const QString &n : kNames) o.insert(n, valueOf(r, n));
    return o;
}

bool less(const Rules &from, const Rules &to, const QString &name)
{
    Rules f = from, t = to;
    if (name == QLatin1String("adminPairs")) return !f.adminPairs || t.adminPairs;
    if (bool *a = flag(f, name)) return !*flag(t, name) || *a;
    if (name == QLatin1String("comeBack")) return t.comeBack <= f.comeBack;
    if (name == QLatin1String("endAfter")) return t.endAfter == f.endAfter || (t.endAfter != 0 && (f.endAfter == 0 || t.endAfter < f.endAfter));
    if (name == QLatin1String("logTo")) return t.logTo == f.logTo;
    return false;
}

QStringList offForLine(const Rules &r)
{
    QStringList off;
    // (both ways off: the clipboard's own name, which apps before 0.9.14 know too)
    if (!r.copyFrom && !r.copyTo) off << QStringLiteral("clipboard");
    else if (!r.copyFrom) off << QStringLiteral("copy-from");
    else if (!r.copyTo) off << QStringLiteral("copy-to");
    if (!r.filesTo) off << QStringLiteral("files");
    if (!r.filesFrom) off << QStringLiteral("send");
    if (!r.printing) off << QStringLiteral("print");
    if (!r.sound) off << QStringLiteral("sound");
    if (!r.microphone) off << QStringLiteral("mic");
    return off;
}

Rules desksDefaults()
{
    Rules r;
    r.printing = false;
    r.filesFrom = false;
    return r;
}

// ---- addresses -----------------------------------------------------------------

bool odd(const QHostAddress &a)
{
    // Nowhere another computer is: this computer itself, nowhere, a group,
    // or only the wire it's on; and RFC 6666's discard prefix, where the line
    // keeps the relay's flows ([100::flow]:443)
    if (a.isNull() || a.isLoopback() || a.isMulticast() || a.isLinkLocal() || a.isBroadcast()) return true;
    if (a.protocol() == QAbstractSocket::IPv4Protocol) return (a.toIPv4Address() >> 24) == 0;
    const Q_IPV6ADDR b = a.toIPv6Address();
    bool zero = true;
    for (int i = 0; i < 16; ++i) zero = zero && b[i] == 0;
    if (zero) return true;
    static const quint8 discard[8] = {0x01, 0x00, 0, 0, 0, 0, 0, 0};
    return std::memcmp(b.c, discard, 8) == 0;
}

QHostAddress plainAddress(const QHostAddress &in)
{
    QHostAddress a = in;
    a.setScopeId(QString());
    if (a.protocol() != QAbstractSocket::IPv6Protocol) return a;
    const Q_IPV6ADDR b = a.toIPv6Address();
    bool head = true;
    for (int i = 0; i < 10; ++i) head = head && b[i] == 0;
    if (head && b[10] == 0xff && b[11] == 0xff)
        return QHostAddress(quint32((b[12] << 24) | (b[13] << 16) | (b[14] << 8) | b[15]));
    // (IPv4-compatible, long deprecated: never anyone's; "::" and "::1" stay what they are)
    if (head && b[10] == 0 && b[11] == 0 && b[12] != 0) return QHostAddress();
    return a;
}

QHostAddress literal(const QString &host)
{
    static const QRegularExpression quad(QStringLiteral("^(0|[1-9][0-9]{0,2})\\.(0|[1-9][0-9]{0,2})\\.(0|[1-9][0-9]{0,2})\\.(0|[1-9][0-9]{0,2})\\z"));
    if (host.contains(u':')) {
        QHostAddress a;
        if (!a.setAddress(host) || a.protocol() != QAbstractSocket::IPv6Protocol || !a.scopeId().isEmpty()) return {};
        return a;
    }
    const QRegularExpressionMatch m = quad.match(host);
    if (!m.hasMatch()) return {};
    for (int i = 1; i <= 4; ++i) if (m.captured(i).toInt() > 255) return {};
    return QHostAddress(host);
}

bool weakKey(const QByteArray &k)
{
    if (k.size() != 32) return true;
    static const char *const small[] = {
        "0000000000000000000000000000000000000000000000000000000000000000",   // 0 (order 4)
        "0100000000000000000000000000000000000000000000000000000000000000",   // 1 (order 1)
        "26e8958fc2b227b045c3f489f2ef98f0d5dfac05d3c63339b13802886d53fc05",   // order 8
        "c7176a703d4dd84fba3c0b760d10670f2a2053fa2c39ccc64ec7fd7792ac037a",   // order 8
        "ecffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f",   // p-1 (order 2)
    };
    QByteArray plain = k;
    plain[31] = char(uchar(plain[31]) & 0x7f);
    for (const char *s : small)
        if (plain == QByteArray::fromHex(s)) return true;
    // y >= p = 2^255 - 19: ed..ff ff…ff 7f
    if (uchar(plain[0]) < 0xed || uchar(plain[31]) != 0x7f) return false;
    for (int i = 1; i < 31; ++i)
        if (uchar(plain[i]) != 0xff) return false;
    return true;
}

QString hostWhy(const QString &in, QString *out)
{
    // A name (letters, digits and hyphens, in parts of 1 to 63 between dots,
    // 253 in all) or an address, IPv4 as four numbers or IPv6
    QString host = in.trimmed();
    if (host.isEmpty()) return QStringLiteral("empty");
    if (host.size() > 255) return QStringLiteral("bad");
    if (host.startsWith(u'[') && host.endsWith(u']')) host = host.mid(1, host.size() - 2);
    static const QRegularExpression allowed(QStringLiteral("^[A-Za-z0-9.:-]+\\z"));
    if (!allowed.match(host).hasMatch()) return QStringLiteral("bad");
    host = host.toLower();
    if (host.endsWith(u'.') && !host.contains(u':')) host.chop(1);
    if (host.isEmpty() || host.size() > 253) return QStringLiteral("bad");
    static const QRegularExpression numbers(QStringLiteral("^[0-9.]+\\z"));
    if (host.contains(u':') || numbers.match(host).hasMatch()) {
        const QHostAddress a = plainAddress(literal(host));
        if (a.isNull()) return QStringLiteral("bad");
        if (odd(a)) return QStringLiteral("self");
        host = a.toString();
    } else {
        static const QRegularExpression label(QStringLiteral("^[a-z0-9]([a-z0-9-]{0,61}[a-z0-9])?\\z"));
        static const QRegularExpression digits(QStringLiteral("^[0-9]+\\z"));
        const QStringList labels = host.split(u'.');
        for (const QString &l : labels) if (!label.match(l).hasMatch()) return QStringLiteral("bad");
        if (digits.match(labels.last()).hasMatch()) return QStringLiteral("bad");
        if (host == QLatin1String("localhost") || host.endsWith(QLatin1String(".localhost"))) return QStringLiteral("self");
        // (looked up over DNS alone: a name of one part, or one in .local,
        // would be anyone's on the network to answer, so it isn't one)
        if (labels.size() < 2 || labels.last() == QLatin1String("local")) return QStringLiteral("bad");
    }
    if (out) *out = host;
    return {};
}

QString logToWhy(const QString &in, QString *host, int *port)
{
    const QString t = in.trimmed();
    if (t.isEmpty()) return QStringLiteral("empty");
    // (a web address or someone's login is no log server's: said as that, not as a port)
    if (t.contains(u'/') || t.contains(u'@')) return QStringLiteral("bad");
    QString h = t, p;
    if (t.startsWith(u'[')) {
        const qsizetype close = t.indexOf(u']');
        if (close < 0) return QStringLiteral("bad");
        h = t.left(close + 1);
        const QString rest = t.mid(close + 1);
        if (!rest.isEmpty()) {
            if (!rest.startsWith(u':')) return QStringLiteral("bad");
            p = rest.mid(1);
        }
    } else if (t.count(u':') == 1) {
        h = t.section(u':', 0, 0);
        p = t.section(u':', 1);
    }
    int n = kLogPort;
    if (t.count(u':') == 1 || t.startsWith(u'[')) {
        if (!p.isEmpty() || t.endsWith(u':')) {
            static const QRegularExpression digits(QStringLiteral("^[0-9]{1,5}\\z"));
            if (!digits.match(p).hasMatch()) return QStringLiteral("port");
            n = p.toInt();
            if (n < 1 || n > 65535) return QStringLiteral("port");
        }
    }
    QString plain;
    const QString why = hostWhy(h, &plain);
    if (!why.isEmpty()) return why;
    if (host) *host = plain;
    if (port) *port = n;
    return {};
}

QString logToText(const QString &host, int port)
{
    const QString h = host.contains(u':') ? u'[' + host + u']' : host;
    return port == kLogPort ? h : h + u':' + QString::number(port);
}

// ---- keys and signatures --------------------------------------------------------

QByteArray publicKeyOf(const QByteArray &text)
{
    const QByteArray t = text.trimmed();
    static const QRegularExpression hex(QStringLiteral("^[0-9A-Fa-f]{64}\\z"));
    QByteArray raw;
    if (hex.match(QString::fromLatin1(t)).hasMatch()) {
        raw = QByteArray::fromHex(t);
    } else if (t.startsWith("-----BEGIN PUBLIC KEY-----") && t.size() < 4096) {
        BIO *bio = BIO_new_mem_buf(t.constData(), int(t.size()));
        EVP_PKEY *k = bio ? PEM_read_bio_PUBKEY(bio, nullptr, nullptr, nullptr) : nullptr;
        if (k && EVP_PKEY_get_id(k) == EVP_PKEY_ED25519) {
            unsigned char out[32];
            size_t n = sizeof out;
            if (EVP_PKEY_get_raw_public_key(k, out, &n) == 1 && n == sizeof out) raw = QByteArray(reinterpret_cast<const char *>(out), 32);
        }
        EVP_PKEY_free(k);
        BIO_free(bio);
    }
    if (raw.size() != 32 || weakKey(raw)) return {};
    return raw;
}

QString keyPrint(const QByteArray &raw)
{
    return QString::fromLatin1(QCryptographicHash::hash(raw, QCryptographicHash::Sha256).left(8).toHex());
}

bool verify(const QByteArray &raw, const QByteArray &data, const QByteArray &sig)
{
    if (raw.size() != 32 || sig.size() != 64 || weakKey(raw)) return false;
    EVP_PKEY *k = EVP_PKEY_new_raw_public_key(EVP_PKEY_ED25519, nullptr, reinterpret_cast<const unsigned char *>(raw.constData()), 32);
    if (!k) return false;
    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    const bool ok = ctx && EVP_DigestVerifyInit(ctx, nullptr, nullptr, nullptr, k) == 1
                 && EVP_DigestVerify(ctx, reinterpret_cast<const unsigned char *>(sig.constData()), 64,
                                     reinterpret_cast<const unsigned char *>(data.constData()), size_t(data.size())) == 1;
    EVP_MD_CTX_free(ctx);
    EVP_PKEY_free(k);
    return ok;
}

QString appId(const QString &said)
{
    static const QRegularExpression id(QStringLiteral("^[0-9a-f]{16}\\z")), key(QStringLiteral("^[0-9a-f]{64}\\z"));
    const QString s = said.trimmed().toLower();
    if (id.match(s).hasMatch()) return s;
    if (key.match(s).hasMatch()) return QString::fromLatin1(QCryptographicHash::hash(QByteArray::fromHex(s.toLatin1()), QCryptographicHash::Sha256).left(8).toHex());
    return {};
}

// ---- the company's file ------------------------------------------------------------

QString parse(const QByteArray &json, File *out)
{
    if (json.size() > kMostFile) return QStringLiteral("it’s over 256 KB");
    QJsonParseError e{};
    const QJsonDocument doc = QJsonDocument::fromJson(json, &e);
    if (e.error != QJsonParseError::NoError) return QStringLiteral("it isn’t JSON (%1 at byte %2)").arg(e.errorString()).arg(e.offset);
    if (!doc.isObject()) return QStringLiteral("it isn’t a JSON object");
    const QJsonObject o = doc.object();
    File f;
    static const QStringList top = {QStringLiteral("company"), QStringLiteral("serial"), QStringLiteral("rules"), QStringLiteral("forget")};
    for (auto it = o.begin(); it != o.end(); ++it)
        if (!top.contains(it.key()) && f.unknown.size() < 32) f.unknown << it.key().left(40);
    // The company's name, shown on the page: words, digits and ordinary marks
    const QJsonValue c = o.value(QLatin1String("company"));
    static const QRegularExpression other(QStringLiteral("[^\\p{L}\\p{M}\\p{N} .,&'’()+/-]"));
    QString name = c.toString();
    name.remove(other);
    name = name.simplified();
    if (!c.isString() || name.isEmpty() || name.size() > 80) return QStringLiteral("\"company\" is the company’s name, 1 to 80 letters");
    f.company = name;
    qint64 serial = 0;
    if (!whole(o.value(QLatin1String("serial")), &serial) || serial < 1) return QStringLiteral("\"serial\" is a whole number from 1, higher each time");
    f.serial = serial;
    const QJsonValue rules = o.value(QLatin1String("rules"));
    if (!rules.isUndefined() && !rules.isObject()) return QStringLiteral("\"rules\" is an object of rules");
    QStringList unknown;
    const QString why = fromJson(rules.toObject(), &f.rules, &f.set, &unknown);
    if (!why.isEmpty()) return why;
    for (const QString &u : std::as_const(unknown)) f.unknown << QStringLiteral("rules.") + u;
    const QJsonValue forget = o.value(QLatin1String("forget"));
    if (!forget.isUndefined() && !forget.isArray()) return QStringLiteral("\"forget\" is a list of app key ids");
    const QJsonArray list = forget.toArray();
    if (list.size() > kMostForget) return QStringLiteral("\"forget\" has over %1 keys").arg(kMostForget);
    for (const QJsonValue &v : list) {
        const QString id = v.isString() ? appId(v.toString()) : QString();
        if (id.isEmpty()) return QStringLiteral("\"forget\" has something that isn’t an app key id (16 or 64 hex digits)");
        if (!f.forget.contains(id)) f.forget << id;
    }
    if (out) *out = f;
    return {};
}

Read check(const QByteArray &keyText, const QByteArray &json, const QByteArray &sig, qint64 lastSerial, const QByteArray &lastSha)
{
    Read r;
    r.json = json;
    r.sig = sig;
    r.sha256 = QCryptographicHash::hash(json, QCryptographicHash::Sha256);
    if (keyText.trimmed().isEmpty()) {
        r.state = QStringLiteral("no-key");
        return r;
    }
    r.key = publicKeyOf(keyText);
    if (r.key.isEmpty()) {
        r.state = QStringLiteral("bad-key");
        return r;
    }
    // (the signature first: nothing of a file its key didn't sign is looked at)
    if (sig.isEmpty()) {
        r.state = QStringLiteral("no-signature");
        return r;
    }
    if (!verify(r.key, json, sig)) {
        r.state = QStringLiteral("bad-signature");
        return r;
    }
    r.why = parse(json, &r.file);
    if (!r.why.isEmpty()) {
        r.state = QStringLiteral("broken");
        return r;
    }
    if (r.file.serial < lastSerial) r.state = QStringLiteral("older");
    else if (r.file.serial == lastSerial) r.state = r.sha256 == lastSha ? QStringLiteral("same") : QStringLiteral("reused");
    else r.state = QStringLiteral("ok");
    return r;
}

namespace {
// A file of the administrator's: read whole (up to `most`), root's and
// nobody else's to write when rootOnly; "" with *gone when it isn't there
QByteArray readOwn(const QString &path, qint64 most, bool rootOnly, bool *gone, QString *why)
{
    *gone = false;
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) {
        *gone = errno == ENOENT;
        if (!*gone) *why = QStringLiteral("%1 can’t be read").arg(path);
        return {};
    }
    struct stat st{};
    QByteArray out;
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
        *why = QStringLiteral("%1 isn’t a file").arg(path);
    } else if (rootOnly && (st.st_uid != 0 || (st.st_mode & 022))) {
        *why = QStringLiteral("%1 may be changed by others than root").arg(path);
    } else if (st.st_size > most) {
        *why = QStringLiteral("%1 is too big").arg(path);
    } else {
        out.resize(qsizetype(st.st_size));
        qsizetype got = 0;
        while (got < out.size()) {
            const ssize_t n = ::read(fd, out.data() + got, size_t(out.size() - got));
            if (n <= 0) break;
            got += n;
        }
        out.truncate(got);
    }
    ::close(fd);
    return out;
}
}   // namespace

Read readDir(const QString &dir, qint64 lastSerial, const QByteArray &lastSha, bool rootOnly)
{
    Read r;
    // The folder too: root's, and nobody else may put files in it
    struct stat st{};
    if (::lstat(QFile::encodeName(dir).constData(), &st) != 0) {
        r.state = QStringLiteral("none");
        return r;
    }
    if (!S_ISDIR(st.st_mode) || (rootOnly && (st.st_uid != 0 || (st.st_mode & 022)))) {
        r.state = QStringLiteral("bad-key");
        r.why = QStringLiteral("%1 may be changed by others than root").arg(dir);
        return r;
    }
    bool gone = false;
    QString why;
    const QByteArray json = readOwn(dir + QStringLiteral("/rules.json"), kMostFile, rootOnly, &gone, &why);
    if (gone) {
        r.state = QStringLiteral("none");
        return r;
    }
    if (!why.isEmpty()) {
        r.state = QStringLiteral("broken");
        r.why = why;
        return r;
    }
    const QByteArray key = readOwn(dir + QStringLiteral("/company.pub"), 8192, rootOnly, &gone, &why);
    if (!why.isEmpty()) {
        r.state = QStringLiteral("bad-key");
        r.why = why;
        return r;
    }
    const QByteArray sig = readOwn(dir + QStringLiteral("/rules.json.sig"), 1024, rootOnly, &gone, &why);
    if (!why.isEmpty()) {
        r.state = QStringLiteral("bad-signature");
        r.why = why;
        return r;
    }
    return check(key, json, sig, lastSerial, lastSha);
}

}   // namespace remoterules
