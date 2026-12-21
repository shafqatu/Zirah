#include "bridge.h"
#include "imageversion.h"
#include "once.h"

#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDateTime>
#include <QTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QUrl>

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

// The version the add-on is told: read from os-release, not compiled in
// (imageversion.h); "0" where there is none
static QString versionForAddOn()
{
    const QString v = zirahImageVersion();
    return v.isEmpty() ? QStringLiteral("0") : v;
}

namespace zirah::downloads
{
namespace
{
const QString kService = QStringLiteral("org.zirah.Downloads");
const QString kPath = QStringLiteral("/org/zirah/Downloads");
const QString kInterface = QStringLiteral("org.zirah.Downloads");

constexpr qsizetype kMaxUrl = 16 * 1024;
constexpr qsizetype kMaxCookies = 200;
constexpr qsizetype kMaxCookieText = 4096;
constexpr qsizetype kMaxPath = 4096;
constexpr time_t kJustWritten = 5 * 60;   // a download that finished is marked at once; older files are none of the add-on's business
constexpr double kMaxWhole = 9007199254740991.0;   // 2^53 − 1, what JavaScript counts exactly

// ---- what a request may hold --------------------------------------------------------------------
enum class Kind { Url, OptionalUrl, FileName, Path, Size, Mime, UserAgent, Cookies, Checksum, Download };
struct Field
{
    const char *name;
    Kind kind;
    bool required;
};

const QHash<QString, QList<Field>> &requestTypes()
{
    static const QHash<QString, QList<Field>> types{
        {"hello", {}},
        {"settings", {}},
        {"handOver",
         {{"url", Kind::Url, true},
          {"finalUrl", Kind::OptionalUrl, false},
          {"filename", Kind::FileName, true},
          {"size", Kind::Size, true},
          {"mime", Kind::Mime, false},
          {"referrer", Kind::OptionalUrl, false},
          {"page", Kind::OptionalUrl, false},
          {"userAgent", Kind::UserAgent, false},
          {"cookies", Kind::Cookies, false},
          {"checksum", Kind::Checksum, false}}},
        {"takeBack", {{"download", Kind::Download, true}}},
        {"show", {}},
        {"mark", {{"path", Kind::Path, true}, {"url", Kind::OptionalUrl, false}, {"page", Kind::OptionalUrl, false}}},
    };
    return types;
}

/** Only characters from first to '~' (no controls, nothing outside ASCII). */
bool asciiFrom(const QString &s, char16_t first)
{
    return std::all_of(s.cbegin(), s.cend(), [first](QChar c) { return c.unicode() >= first && c.unicode() <= u'~'; });
}

bool isControl(char16_t u) { return u < 0x20 || (u >= 0x7F && u < 0xA0); }
/** Characters that turn text around ("gpj.exe" shown as "exe.jpg"). */
bool isBidi(char16_t u) { return (u >= 0x202A && u <= 0x202E) || (u >= 0x2066 && u <= 0x2069) || u == 0x200E || u == 0x200F || u == 0x061C; }

/** An http(s) address as the browser writes it: ASCII, no spaces, no user name or password in it. */
bool validUrl(const QString &s)
{
    if (s.isEmpty() || s.size() > kMaxUrl || !asciiFrom(s, u'!')) return false;
    if (!s.startsWith(QLatin1String("http://")) && !s.startsWith(QLatin1String("https://"))) return false;
    const QUrl url(s, QUrl::TolerantMode);
    return url.isValid() && (url.scheme() == QLatin1String("http") || url.scheme() == QLatin1String("https")) && !url.host().isEmpty()
           && url.userInfo().isEmpty();
}

/** One file name: no folders, no controls, no text-direction tricks, at most 255 bytes. */
bool validFileName(const QString &s)
{
    if (s.isEmpty() || s == QLatin1String(".") || s == QLatin1String("..") || s.toUtf8().size() > 255) return false;
    return std::none_of(s.cbegin(), s.cend(), [](QChar c) { return c == u'/' || isControl(c.unicode()) || isBidi(c.unicode()); });
}

/** A whole path to a file. Which file it may be is markable()'s to say. */
bool validPath(const QString &s)
{
    return s.startsWith(u'/') && !s.endsWith(u'/') && s.toUtf8().size() <= kMaxPath
           && std::none_of(s.cbegin(), s.cend(), [](QChar c) { return isControl(c.unicode()); });
}

bool validWhole(const QJsonValue &v, double min)
{
    if (!v.isDouble()) return false;
    const double d = v.toDouble();
    return std::isfinite(d) && std::floor(d) == d && d >= min && d <= kMaxWhole;
}

bool validDownloadId(const QString &s) { return !s.isEmpty() && s.size() <= 256 && asciiFrom(s, u'!'); }

/** Cookie text: no controls and no ';' (it would end the cookie in a header). */
bool cookieText(const QJsonValue &v, qsizetype min, qsizetype max, bool name)
{
    if (!v.isString()) return false;
    const QString s = v.toString();
    if (s.size() < min || s.size() > max) return false;
    return std::none_of(s.cbegin(), s.cend(), [name](QChar c) { return isControl(c.unicode()) || c == u';' || (name && c == u'='); });
}

bool validCookie(const QJsonValue &v)
{
    static const QRegularExpression domain(QStringLiteral("^\\.?[A-Za-z0-9_.:\\[\\]-]{1,254}$"));
    static const QStringList keys{"name", "value", "domain", "path", "secure", "httpOnly", "hostOnly", "expires"};
    if (!v.isObject()) return false;
    const QJsonObject c = v.toObject();
    if (c.size() != keys.size()) return false;
    for (const QString &k : keys)
        if (!c.contains(k)) return false;
    const QString path = c.value("path").toString();
    return cookieText(c.value("name"), 0, kMaxCookieText, true) && cookieText(c.value("value"), 0, kMaxCookieText, false)
           && c.value("domain").isString() && domain.match(c.value("domain").toString()).hasMatch()
           && cookieText(c.value("path"), 1, 1024, false) && path.startsWith(u'/') && c.value("secure").isBool()
           && c.value("httpOnly").isBool() && c.value("hostOnly").isBool() && validWhole(c.value("expires"), 0);
}

bool validField(const Field &f, const QJsonValue &v)
{
    static const QRegularExpression checksum(QStringLiteral("^(sha256:[0-9a-f]{64}|sha512:[0-9a-f]{128})$"));
    switch (f.kind) {
    case Kind::Url: return v.isString() && validUrl(v.toString());
    case Kind::OptionalUrl: return v.isString() && (v.toString().isEmpty() || validUrl(v.toString()));
    case Kind::FileName: return v.isString() && validFileName(v.toString());
    case Kind::Path: return v.isString() && validPath(v.toString());
    case Kind::Size: return validWhole(v, -1);
    case Kind::Mime: return v.isString() && v.toString().size() <= 255 && asciiFrom(v.toString(), u' ');
    case Kind::UserAgent: return v.isString() && v.toString().size() <= 1024 && asciiFrom(v.toString(), u' ');
    case Kind::Checksum: return v.isString() && (v.toString().isEmpty() || checksum.match(v.toString()).hasMatch());
    case Kind::Download: return v.isString() && validDownloadId(v.toString());
    case Kind::Cookies: {
        if (!v.isArray()) return false;
        const QJsonArray a = v.toArray();
        return a.size() <= kMaxCookies && std::all_of(a.begin(), a.end(), [](const QJsonValue &c) { return validCookie(c); });
    }
    }
    return false;
}

/** A request id: a whole number from 1 to 2^53 − 1. */
qint64 requestId(const QJsonValue &v) { return validWhole(v, 1) ? qint64(v.toDouble()) : 0; }

QString codeOf(const QString &errorName)
{
    // Downloads isn't on the bus, couldn't be started, or didn't answer in time.
    static const QStringList gone{"org.freedesktop.DBus.Error.ServiceUnknown", "org.freedesktop.DBus.Error.NameHasNoOwner",
                                  "org.freedesktop.DBus.Error.NoReply",        "org.freedesktop.DBus.Error.Timeout",
                                  "org.freedesktop.DBus.Error.TimedOut",       "org.freedesktop.DBus.Error.Disconnected",
                                  "org.freedesktop.DBus.Error.NoServer",       "org.freedesktop.DBus.Error.NoNetwork"};
    if (gone.contains(errorName) || errorName.startsWith(QLatin1String("org.freedesktop.DBus.Error.Spawn."))) return QStringLiteral("unavailable");
    return QStringLiteral("failed");
}

/** A whole number from a D-Bus variant of any integer type. */
bool wholeOf(const QVariant &v, qint64 &out)
{
    switch (v.metaType().id()) {
    case QMetaType::Int:
    case QMetaType::UInt:
    case QMetaType::LongLong:
    case QMetaType::Short:
    case QMetaType::UShort:
    case QMetaType::UChar: out = v.toLongLong(); return true;
    case QMetaType::ULongLong:
        if (v.toULongLong() > quint64(kMaxWhole)) return false;
        out = qint64(v.toULongLong());
        return true;
    default: return false;
    }
}

/**
 * A download that may be marked, opened (the caller closes it), or -1: a
 * regular file of the person's own, written in the last few minutes, whose
 * real place is inside their home and in no hidden folder. The checks are
 * made on the open file, so it can't be swapped for another afterwards.
 */
int markable(const QString &path)
{
    char home[PATH_MAX], target[PATH_MAX];
    if (!::realpath(QFile::encodeName(QDir::homePath()).constData(), home)) return -1;
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return -1;
    struct stat st{};
    const time_t now = ::time(nullptr);
    const ssize_t n = ::readlink(QByteArray("/proc/self/fd/" + QByteArray::number(fd)).constData(), target, sizeof target);
    const QByteArray real(target, n > 0 ? n : 0), inside = QByteArray(home) + '/';
    const bool good = ::fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == ::getuid() && st.st_nlink == 1
                      && st.st_mtime >= now - kJustWritten && st.st_mtime <= now + 60
                      && n > 0 && n < ssize_t(sizeof target) && real.startsWith(inside) && !real.mid(inside.size() - 1).contains("/.");
    if (good) return fd;
    ::close(fd);
    return -1;
}
}

Bridge::Bridge(Framing &io, zirah::passwords::LookWatcher &look, int timeoutMs, int startWaitMs, QObject *parent)
    : QObject(parent), m_io(io), m_look(look), m_timeoutMs(timeoutMs), m_startWaitMs(qMax(startWaitMs, timeoutMs)),
      m_bus(QDBusConnection::sessionBus())
{
    qDBusRegisterMetaType<QList<QVariantMap>>();   // the cookies: aa{sv}
}

// ---- answers ----------------------------------------------------------------------------------------------
void Bridge::write(const QJsonObject &message)
{
    QByteArray json = QJsonDocument(message).toJson(QJsonDocument::Compact);
    m_io.send(json);
}

void Bridge::ok(qint64 id, const QJsonObject &result)
{
    m_open.remove(id);
    QJsonObject m = result;
    m.insert("v", kProtocol);
    m.insert("id", id);
    m.insert("ok", true);
    write(m);
}

void Bridge::fail(qint64 id, const QString &code)
{
    m_open.remove(id);
    reject(id, code);
}

void Bridge::reject(qint64 id, const QString &code) { write({{"v", kProtocol}, {"id", id}, {"ok", false}, {"error", code}}); }

void Bridge::lookChanged() { write({{"v", kProtocol}, {"event", "theme"}, {"look", m_look.look().toJson()}}); }

void Bridge::oversized(quint32) { reject(0, QStringLiteral("tooLarge")); }

// ---- reading a request --------------------------------------------------------------------------------
void Bridge::handle(QByteArray &json)
{
    QJsonParseError error{};
    QJsonDocument doc = QJsonDocument::fromJson(json, &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject()) {
        reject(0, QStringLiteral("badRequest"));
        return;
    }
    QJsonObject o = doc.object();
    doc = QJsonDocument();
    const qint64 id = requestId(o.value("id"));
    if (id == 0) {
        reject(0, QStringLiteral("badRequest"));
        return;
    }
    const QJsonValue v = o.value("v");
    if (!v.isDouble() || v.toDouble() != kProtocol) {
        reject(id, QStringLiteral("badVersion"));
        return;
    }
    const QJsonValue typeValue = o.value("type");
    if (!typeValue.isString()) {
        reject(id, QStringLiteral("badRequest"));
        return;
    }
    const QString type = typeValue.toString();
    const auto &types = requestTypes();
    const auto spec = types.constFind(type);
    if (spec == types.constEnd()) {
        reject(id, QStringLiteral("unknownType"));
        return;
    }
    // Every key must be expected, and every expected value well-formed.
    bool valid = true;
    for (auto it = o.constBegin(); it != o.constEnd() && valid; ++it) {
        const QString key = it.key();
        if (key == "v" || key == "id" || key == "type") continue;
        const auto f = std::find_if(spec->cbegin(), spec->cend(), [&key](const Field &f) { return key == QLatin1String(f.name); });
        valid = f != spec->cend() && validField(*f, it.value());
    }
    for (const Field &f : *spec)
        if (f.required && !o.contains(QLatin1String(f.name))) valid = false;
    if (!valid) {
        reject(id, QStringLiteral("badRequest"));
        return;
    }
    if (m_open.contains(id)) {
        reject(id, QStringLiteral("badRequest"));   // that id is still being answered
        return;
    }
    if (m_open.size() >= kMaxPending) {
        reject(id, QStringLiteral("busy"));
        return;
    }
    m_open.insert(id);

    if (type == "hello") ok(id, {{"protocol", kProtocol}, {"version", versionForAddOn()}, {"look", m_look.look().toJson()}});
    else if (type == "settings") settings(id);
    else if (type == "handOver") handOver(id, o);
    else if (type == "takeBack") takeBack(id, o.value("download").toString());
    else if (type == "show") show(id);
    else if (type == "mark") mark(id, o);
    o = QJsonObject();   // drop the parsed copy (with the cookies) as early as possible
}

// ---- Downloads ------------------------------------------------------------------------------------------
void Bridge::call(qint64 id, const QString &method, std::function<QVariantList(qint64 deadline)> args,
                  std::function<void(const QDBusMessage &)> then)
{
    if (!m_bus.isConnected()) {
        fail(id, QStringLiteral("unavailable"));
        return;
    }
    attempt(id, method, std::make_shared<std::function<QVariantList(qint64)>>(std::move(args)),
            std::make_shared<std::function<void(const QDBusMessage &)>>(std::move(then)), QDateTime::currentMSecsSinceEpoch() + m_startWaitMs);
}

void Bridge::attempt(qint64 id, const QString &method, const std::shared_ptr<std::function<QVariantList(qint64)>> &args,
                     const std::shared_ptr<std::function<void(const QDBusMessage &)>> &then, qint64 until)
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const int timeout = int(qMin<qint64>(m_timeoutMs, qMax<qint64>(1000, until - now)));
    if (m_speaker.isValid()) {
        // Just before the call, on the same connection (so it arrives first,
        // also to a Downloads that started again meanwhile)
        QDBusMessage speak = QDBusMessage::createMethodCall(kService, kPath, kInterface, QStringLiteral("SpeakFor"));
        speak.setArguments({QVariant::fromValue(m_speaker)});
        m_bus.asyncCall(speak, timeout);
    }
    QDBusMessage message = QDBusMessage::createMethodCall(kService, kPath, kInterface, method);
    // Downloads must answer by then; a call it gets later is one the bridge gave up on
    message.setArguments((*args)(now + timeout - qMin(2000, timeout / 4)));
    // Auto-start stays on: D-Bus activation starts Downloads if it isn't running.
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(message, timeout), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, id, method, args, then, until, watcher] {
        watcher->deleteLater();
        const QDBusMessage reply = watcher->reply();
        if (reply.type() == QDBusMessage::ReplyMessage) {
            (*then)(reply);
            return;
        }
        // Not answered in time: Downloads may still be starting (D-Bus gives up on
        // starting a program after about 25 s; systemd carries on)
        static const QStringList late{"org.freedesktop.DBus.Error.NoReply", "org.freedesktop.DBus.Error.Timeout",
                                      "org.freedesktop.DBus.Error.TimedOut"};
        if (late.contains(reply.errorName()) && QDateTime::currentMSecsSinceEpoch() + 1000 < until) {
            waitForDownloads(id, method, args, then, until);
            return;
        }
        fail(id, codeOf(reply.errorName()));
    });
}

// Until Downloads is on the bus (then the call is made again), or the wait is over
void Bridge::waitForDownloads(qint64 id, const QString &method, const std::shared_ptr<std::function<QVariantList(qint64)>> &args,
                              const std::shared_ptr<std::function<void(const QDBusMessage &)>> &then, qint64 until)
{
    if (QDateTime::currentMSecsSinceEpoch() + 1000 >= until || !m_bus.isConnected()) {
        fail(id, QStringLiteral("unavailable"));
        return;
    }
    QDBusMessage has = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
                                                      QStringLiteral("org.freedesktop.DBus"), QStringLiteral("NameHasOwner"));
    has.setArguments({kService});
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(has, 2000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, id, method, args, then, until, watcher] {
        watcher->deleteLater();
        const QDBusMessage reply = watcher->reply();
        if (reply.type() == QDBusMessage::ReplyMessage && reply.arguments().value(0).toBool()) {
            attempt(id, method, args, then, until);
            return;
        }
        QTimer::singleShot(500, this, [this, id, method, args, then, until] { waitForDownloads(id, method, args, then, until); });
    });
}

void Bridge::settings(qint64 id)
{
    call(id, QStringLiteral("FirefoxSettings"), [](qint64) { return QVariantList(); }, [this, id](const QDBusMessage &reply) {
        if (reply.signature() != QLatin1String("a{sv}")) {
            fail(id, QStringLiteral("failed"));
            return;
        }
        const QVariant arg = reply.arguments().value(0);
        const QVariantMap map = arg.canConvert<QDBusArgument>() ? qdbus_cast<QVariantMap>(arg.value<QDBusArgument>()) : arg.toMap();
        const QVariant enabled = map.value("enabled");
        qint64 minBytes = -1;
        if (enabled.metaType() != QMetaType::fromType<bool>() || !wholeOf(map.value("minBytes"), minBytes) || minBytes < 0
            || minBytes > qint64(kMaxWhole)) {
            fail(id, QStringLiteral("failed"));
            return;
        }
        ok(id, {{"enabled", enabled.toBool()}, {"minBytes", double(minBytes)}});
    });
}

void Bridge::handOver(qint64 id, const QJsonObject &request)
{
    // Every key is sent, with "" (or -1, or no cookies) for what the add-on left out.
    QList<QVariantMap> cookies;
    for (const QJsonValue v : request.value("cookies").toArray()) {
        const QJsonObject c = v.toObject();
        cookies.append(QVariantMap{{"name", c.value("name").toString()},
                                   {"value", c.value("value").toString()},
                                   {"domain", c.value("domain").toString()},
                                   {"path", c.value("path").toString()},
                                   {"secure", c.value("secure").toBool()},
                                   {"httpOnly", c.value("httpOnly").toBool()},
                                   {"hostOnly", c.value("hostOnly").toBool()},
                                   {"expires", qlonglong(c.value("expires").toDouble())}});
    }
    const QString checksum = request.value("checksum").toString();
    QVariantMap item{
        {"url", request.value("url").toString()},
        {"finalUrl", request.value("finalUrl").toString()},
        {"filename", request.value("filename").toString()},
        {"size", qlonglong(request.value("size").toDouble())},
        {"mime", request.value("mime").toString()},
        {"referrer", request.value("referrer").toString()},
        {"page", request.value("page").toString()},
        {"userAgent", request.value("userAgent").toString()},
        {"cookies", QVariant::fromValue(cookies)},
        {"checksum", checksum},
        {"checksumSource", checksum.isEmpty() ? QString() : QStringLiteral("page")},
    };
    // Each attempt says when it must be answered by: Downloads declines one
    // it gets later (the bridge gave up, and Firefox kept its own copy)
    auto args = [item](qint64 deadline) mutable {
        item.insert(QStringLiteral("deadline"), deadline);
        return QVariantList{item};
    };
    call(id, QStringLiteral("HandOver"), args, [this, id](const QDBusMessage &reply) {
        const QVariantList a = reply.arguments();
        if (reply.signature() != QLatin1String("ss") || a.size() != 2) {
            fail(id, QStringLiteral("failed"));
            return;
        }
        const QString status = a.at(0).toString(), download = a.at(1).toString();
        if (status == QLatin1String("accepted") && validDownloadId(download)) ok(id, {{"status", status}, {"download", download}});
        else if (status == QLatin1String("declined")) ok(id, {{"status", status}});
        else fail(id, QStringLiteral("failed"));   // "error", or an answer we don't know
    });
}

void Bridge::takeBack(qint64 id, const QString &download)
{
    call(id, QStringLiteral("TakeBack"), [download](qint64) { return QVariantList{download}; }, [this, id](const QDBusMessage &reply) {
        if (reply.signature() != QLatin1String("b")) {
            fail(id, QStringLiteral("failed"));
            return;
        }
        ok(id, {{"taken", reply.arguments().value(0).toBool()}});
    });
}

// A download the browser kept is finished: where it came from is written on
// the file itself, for Files and for the question before it's opened
void Bridge::mark(qint64 id, const QJsonObject &request)
{
    const int fd = markable(request.value("path").toString());
    if (fd >= 0) {
        // (by the open file, not its name)
        zirah::once::markDownloaded(QStringLiteral("/proc/self/fd/%1").arg(fd), request.value("url").toString(),
                                     request.value("page").toString(), m_browser);
        const bool kept = zirah::once::readMark(QStringLiteral("/proc/self/fd/%1").arg(fd), zirah::once::kMarkSavedBy) == m_browser;
        ::close(fd);
        ok(id, {{"marked", kept}});   // (false on a disk that can't keep them)
        return;
    }
    ok(id, {{"marked", false}});
}

void Bridge::speakFor(int socketFd)
{
    m_speaker = QDBusUnixFileDescriptor(socketFd);
}

void Bridge::show(qint64 id)
{
    call(id, QStringLiteral("Show"), [](qint64) { return QVariantList(); }, [this, id](const QDBusMessage &) { ok(id); });
}
}
