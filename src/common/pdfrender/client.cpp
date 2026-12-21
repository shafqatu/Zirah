#include "client.h"

#include <QCborStreamReader>
#include <QCborStreamWriter>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QList>

#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace
{
QString tr(const char *text) { return QCoreApplication::translate("pdfrender", text); }

// What the reader gets from this process's environment: where fonts and their
// caches are, and the language. Not the display, the session bus or the
// runtime folder: it has no use for them.
const char *const kKeptEnvironment[] = {"HOME", "LANG", "LANGUAGE", "LC_ALL", "LC_CTYPE", "TZ",
                                        "XDG_CACHE_HOME", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_DATA_DIRS",
                                        "FONTCONFIG_FILE", "FONTCONFIG_PATH", "ZIRAH_PDF_RENDER_STDERR"};

using Clock = QElapsedTimer;

enum class Io { Ok, Closed, Timeout };

// Write all of it before the deadline (the socket doesn't block; a reader
// that stops reading is caught by the deadline, not waited for forever)
Io sendAll(int fd, const char *p, qint64 n, const Clock &clock, int timeoutMs)
{
    while (n > 0) {
        const ssize_t w = ::send(fd, p, size_t(qMin<qint64>(n, 4 << 20)), MSG_NOSIGNAL);
        if (w > 0) {
            p += w;
            n -= w;
            continue;
        }
        if (w < 0 && errno == EINTR) continue;
        if (w < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            const int left = timeoutMs - int(clock.elapsed());
            if (left <= 0) return Io::Timeout;
            pollfd pfd{fd, POLLOUT, 0};
            if (::poll(&pfd, 1, left) < 0 && errno != EINTR) return Io::Closed;
            if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) return Io::Closed;
            continue;
        }
        return Io::Closed;
    }
    return Io::Ok;
}
}

namespace pdfrender
{
Client::Client() = default;

Client::~Client()
{
    QMutexLocker l(&m_mutex);
    dieLocked(QString(), false);
}

QString Client::diedMessage()
{
    return tr("This PDF stopped Zirah's safe reader. It may be damaged, or made to attack PDF readers.");
}

QString Client::program()
{
    const QString env = qEnvironmentVariable("ZIRAH_PDF_RENDER");
    if (!env.isEmpty()) return env;
    const QString installed = QStringLiteral("/usr/libexec/zirah-pdf-render");
    if (QFileInfo(installed).isExecutable()) return installed;
#if defined(ZIRAH_PDF_RENDER_DEV) && defined(ZIRAH_BUILD_DIR)
    // A program running from a build tree uses that tree's reader. Only then:
    // an installed Zirah PDF never runs something from a build folder
    // (/var/tmp is anyone's to write in).
    const QString self = QCoreApplication::applicationFilePath();
    const QString tree = QStringLiteral(ZIRAH_BUILD_DIR) + u'/';
    if (!self.isEmpty() && self.startsWith(tree)) return QStringLiteral(ZIRAH_PDF_RENDER_DEV);
#endif
    return installed;
}

void Client::setOnDeath(std::function<void(int)> callback)
{
    QMutexLocker l(&m_mutex);
    m_onDeath = std::move(callback);
}

int Client::generation() const { return m_generation.load(); }

qint64 Client::pid() const { return m_pid.load(); }

bool Client::alive() const { return m_alive.load(); }

void Client::setTestOps(bool on)
{
    QMutexLocker l(&m_mutex);
    m_testOps = on;
}

void Client::setProgram(const QString &path)
{
    QMutexLocker l(&m_mutex);
    m_program = path;
}

// The reader never speaks unasked: anything to read between requests means it
// has gone (crashed, killed by someone, out of memory)
bool Client::goneLocked()
{
    if (m_fd < 0) return true;
    pollfd pfd{m_fd, POLLIN, 0};
    if (::poll(&pfd, 1, 0) == 0) return false;
    dieLocked(QStringLiteral("it had stopped by itself"), true);
    return true;
}

bool Client::ensure(qint64 documentBytes)
{
    std::function<void(int)> callback;
    int dead = 0;
    bool ok = false;
    {
        QMutexLocker l(&m_mutex);
        const qint64 want = dataLimitMB(documentBytes);
        dead = m_generation;
        if (m_fd >= 0 && goneLocked()) callback = m_onDeath;
        if (m_fd >= 0 && m_limitMB >= want) return true;
        if (m_fd >= 0) dieLocked(QString(), false);   // too small: a new one with room
        // A little more than asked, so a document that grows a bit doesn't need another
        ok = startLocked(want + want / 4);
    }
    if (callback) callback(dead);
    return ok;
}

bool Client::startLocked(qint64 limitMB)
{
    int sv[2];
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sv) != 0) return false;
    // The child's end well above 0–3, so placing it at 3 can't clash with anything
    int child = ::fcntl(sv[1], F_DUPFD_CLOEXEC, 10);
    ::close(sv[1]);
    if (child < 0) {
        ::close(sv[0]);
        return false;
    }
    const QByteArray prog = QFile::encodeName(m_program.isEmpty() ? program() : m_program);
    QList<QByteArray> args{prog, "--serve", "--data-mb", QByteArray::number(limitMB)};
    if (m_testOps) args << "--test-ops";
    std::vector<char *> argv;
    for (QByteArray &a : args) argv.push_back(a.data());
    argv.push_back(nullptr);
    QList<QByteArray> env;
    for (const char *name : kKeptEnvironment)
        if (const char *v = ::getenv(name)) env << QByteArray(name) + '=' + v;
    std::vector<char *> envp;
    for (QByteArray &e : env) envp.push_back(e.data());
    envp.push_back(nullptr);

    // stdin, stdout (and stderr, unless asked for) are /dev/null; the socket is
    // fd 3; everything else this process has open is closed in the child
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&fa, 1, "/dev/null", O_WRONLY, 0);
    if (qEnvironmentVariableIsEmpty("ZIRAH_PDF_RENDER_STDERR")) posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_adddup2(&fa, child, 3);
    posix_spawn_file_actions_addclosefrom_np(&fa, 4);
    // Default signal handling, nothing blocked, and a session of its own (no
    // terminal to type into, out of this program's process group)
    posix_spawnattr_t attr;
    posix_spawnattr_init(&attr);
    sigset_t none, all;
    sigemptyset(&none);
    sigfillset(&all);
    posix_spawnattr_setsigmask(&attr, &none);
    posix_spawnattr_setsigdefault(&attr, &all);
    posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF | POSIX_SPAWN_SETSID);
    pid_t pid = -1;
    const int rc = ::posix_spawn(&pid, prog.constData(), &fa, &attr, argv.data(), envp.data());
    posix_spawn_file_actions_destroy(&fa);
    posix_spawnattr_destroy(&attr);
    ::close(child);
    if (rc != 0) {
        ::close(sv[0]);
        qWarning("zirah-pdf-render couldn't start (%s): %s", prog.constData(), strerror(rc));
        return false;
    }
    ::fcntl(sv[0], F_SETFL, ::fcntl(sv[0], F_GETFL) | O_NONBLOCK);
    m_fd = sv[0];
    m_pid = pid;
    m_limitMB = limitMB;
    m_why.clear();
    ++m_generation;
    m_alive = true;
    return true;
}

void Client::dieLocked(const QString &why, bool killIt)
{
    if (m_fd >= 0) ::close(m_fd);   // a reader waiting for a request ends at this
    m_fd = -1;
    m_alive = false;
    if (m_pid > 0) {
        const pid_t pid = pid_t(m_pid.load());
        if (killIt) ::kill(pid, SIGKILL);
        // Reaped on a thread of its own: one that doesn't end by itself at once
        // ends at its own alarm (if AppArmor stops this program's kill)
        std::thread([pid] {
            while (::waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {
            }
        }).detach();
    }
    m_pid = -1;
    m_limitMB = 0;
    if (!why.isEmpty()) {
        m_why = why;
        qWarning("zirah-pdf-render: %s", qPrintable(why));
    }
}

void Client::stop()
{
    QMutexLocker l(&m_mutex);
    dieLocked(QString(), false);
}

void Client::kill(const QString &why)
{
    std::function<void(int)> callback;
    int dead = 0;
    {
        QMutexLocker l(&m_mutex);
        if (m_fd < 0) return;
        dieLocked(why, true);
        callback = m_onDeath;
        dead = m_generation;
    }
    if (callback) callback(dead);
}

Reply Client::call(const QString &op, QCborMap args, int timeoutMs, qint64 maxReply, const std::atomic<bool> *cancel)
{
    return exchange(op, std::move(args), timeoutMs, maxReply, cancel, nullptr);
}

Reply Client::render(const QCborMap &args, int w, int h, bool gray, QImage *picture, const std::atomic<bool> *cancel, int timeoutMs)
{
    Picture sink{w, h, gray, QImage()};
    const qint64 maxReply = qint64(w) * h * (gray ? 1 : 4) + 4096;
    Reply r = exchange(QStringLiteral("render"), args, timeoutMs, maxReply, cancel, &sink);
    *picture = sink.image;
    return r;
}

namespace
{
// A picture reply read where it lies: its layout checked by Qt's CBOR reader,
// the pixels copied once, straight into the picture. 1: done; 0: not a
// picture (an error reply: read it the usual way); -1: something wrong.
int readPicture(const QByteArray &body, quint64 id, int w, int h, bool gray, QImage *out)
{
    QCborStreamReader rd(body);
    if (!rd.isMap() || !rd.enterContainer()) return -1;
    bool idSeen = false, okSeen = false;
    while (rd.hasNext()) {
        if (!rd.isString()) return -1;
        const QString key = rd.readAllString();
        if (key == QLatin1String("id")) {
            if (!rd.isInteger() || rd.toInteger() != qint64(id)) return -1;
            rd.next();
            idSeen = true;
        } else if (key == QLatin1String("ok")) {
            if (!rd.isBool()) return -1;
            if (!rd.toBool()) return 0;
            rd.next();
            okSeen = true;
        } else if (key == QLatin1String("result") && idSeen && okSeen) {
            if (!rd.isMap() || !rd.enterContainer()) return -1;
            qint64 rw = -1, rh = -1;
            QString format;
            while (rd.hasNext()) {
                if (!rd.isString()) return -1;
                const QString k = rd.readAllString();
                if (k == QLatin1String("w") || k == QLatin1String("h")) {
                    if (!rd.isInteger()) return -1;
                    (k == QLatin1String("w") ? rw : rh) = rd.toInteger();
                    rd.next();
                } else if (k == QLatin1String("format")) {
                    if (!rd.isString()) return -1;
                    format = rd.readAllString();
                } else if (k == QLatin1String("pixels") && out->isNull()) {
                    const int bpp = gray ? 1 : 4;
                    if (rw != w || rh != h || format != (gray ? QLatin1String("gray8") : QLatin1String("rgb32"))) return -1;
                    if (!rd.isByteArray() || !rd.isLengthKnown() || qint64(rd.length()) != qint64(w) * h * bpp) return -1;
                    const qint64 at = rd.currentOffset();
                    const uchar lead = at >= 0 && at < body.size() ? uchar(body.at(at)) : 0;
                    const int skip = lead == 0x5a ? 5 : lead == 0x5b ? 9 : lead == 0x59 ? 3 : lead == 0x58 ? 2 : (lead >= 0x40 && lead < 0x58) ? 1 : -1;
                    if (skip < 0 || at + skip + qint64(w) * h * bpp > body.size()) return -1;
                    QImage image(w, h, gray ? QImage::Format_Grayscale8 : QImage::Format_RGB32);
                    if (image.isNull()) return -1;
                    const char *src = body.constData() + at + skip;
                    const qsizetype row = qsizetype(w) * bpp;
                    for (int y = 0; y < h; ++y) {
                        uchar *line = image.scanLine(y);
                        std::memcpy(line, src + qsizetype(y) * row, size_t(row));
                        if (!gray) {
                            auto *p = reinterpret_cast<quint32 *>(line);
                            for (int x = 0; x < w; ++x) p[x] |= 0xff000000u;   // opaque, as RGB32 must be
                        }
                    }
                    *out = image;
                    if (!rd.next()) return -1;
                } else {
                    return -1;
                }
            }
            if (!rd.leaveContainer()) return -1;
        } else {
            return -1;
        }
    }
    if (!rd.leaveContainer() || rd.lastError() != QCborError::NoError) return -1;
    return out->isNull() ? -1 : 1;
}
}

Reply Client::exchange(const QString &op, QCborMap args, int timeoutMs, qint64 maxReply, const std::atomic<bool> *cancel, Picture *picture)
{
    Reply r;
    std::function<void(int)> callback;
    int generation = 0;
    {
        QMutexLocker l(&m_mutex);
        generation = m_generation;
        if (m_fd < 0) {
            r.died = true;
            r.error = QStringLiteral("not-running");
            return r;
        }
        if (goneLocked()) {
            // Died while nobody was asking it anything: not this request's doing
            r.died = true;
            r.error = QStringLiteral("gone");
            callback = m_onDeath;
            l.unlock();
            if (callback) callback(generation);
            return r;
        }
        auto die = [&](const QString &code, const QString &why) {
            r = Reply();
            r.died = true;
            r.error = code;
            dieLocked(why, true);
            callback = m_onDeath;
        };
        const quint64 id = ++m_nextId;
        args.insert(QLatin1String("id"), qint64(id));
        args.insert(QLatin1String("op"), op);
        // The reader's own alarm, a little after this side gives up: it ends
        // by itself even if it can't be killed from here
        if (!args.contains(QLatin1String("limit"))) args.insert(QLatin1String("limit"), timeoutMs / 1000 + 5);
        const QByteArray body = args.toCborValue().toCbor();
        Clock clock;
        clock.start();
        Io io = sendAll(m_fd, wire::header(body.size()).constData(), 4, clock, timeoutMs);
        if (io == Io::Ok) io = sendAll(m_fd, body.constData(), body.size(), clock, timeoutMs);
        if (io != Io::Ok) {
            die(io == Io::Timeout ? QStringLiteral("timeout") : QStringLiteral("died"),
                io == Io::Timeout ? QStringLiteral("%1: no answer in time").arg(op) : QStringLiteral("%1: it had gone").arg(op));
        } else {
            bool cancelSent = false;
            // Exactly n bytes, before the deadline, asking it to stop if cancelled
            auto readExact = [&](char *into, qint64 n) -> Io {
                while (n > 0) {
                    const ssize_t got = ::recv(m_fd, into, size_t(qMin<qint64>(n, 4 << 20)), 0);
                    if (got > 0) {
                        into += got;
                        n -= got;
                        continue;
                    }
                    if (got == 0) return Io::Closed;
                    if (errno == EINTR) continue;
                    if (errno != EAGAIN && errno != EWOULDBLOCK) return Io::Closed;
                    const int left = timeoutMs - int(clock.elapsed());
                    if (left <= 0) return Io::Timeout;
                    if (cancel && !cancelSent && cancel->load()) {
                        cancelSent = true;
                        QCborMap c{{QLatin1String("op"), QLatin1String("cancel")}, {QLatin1String("target"), qint64(id)}};
                        const QByteArray cb = c.toCborValue().toCbor();
                        Clock now;
                        now.start();
                        if (sendAll(m_fd, (wire::header(cb.size()) + cb).constData(), cb.size() + 4, now, 1000) != Io::Ok) return Io::Closed;
                    }
                    pollfd pfd{m_fd, POLLIN, 0};
                    const int slice = cancel && !cancelSent ? qMin(left, 40) : left;
                    if (::poll(&pfd, 1, slice) < 0 && errno != EINTR) return Io::Closed;
                }
                return Io::Ok;
            };
            char head[4];
            io = readExact(head, 4);
            const qint64 length = io == Io::Ok ? qint64(wire::length(head)) : 0;
            QByteArray reply;
            if (io == Io::Ok && (length < 1 || length > maxReply)) {
                die(QStringLiteral("protocol"), QStringLiteral("%1: a reply of %2 bytes").arg(op).arg(length));
            } else if (io == Io::Ok) {
                reply.resize(length);
                io = readExact(reply.data(), length);
            }
            if (r.died) {
            } else if (io == Io::Timeout) {
                die(QStringLiteral("timeout"), QStringLiteral("%1: no answer in %2 s").arg(op).arg(timeoutMs / 1000.0));
            } else if (io == Io::Closed) {
                die(QStringLiteral("died"), QStringLiteral("%1: it stopped").arg(op));
            } else if (const int got = picture ? readPicture(reply, id, picture->w, picture->h, picture->gray, &picture->image) : 0; got != 0) {
                if (got > 0) r.ok = true;
                else {
                    picture->image = QImage();
                    die(QStringLiteral("protocol"), QStringLiteral("%1: a picture that isn't the one asked for").arg(op));
                }
            } else {
                QCborParserError perr;
                QCborValue v = QCborValue::fromCbor(reply, &perr);
                reply = QByteArray();
                const QCborMap m = v.toMap();
                const QCborValue rid = m.value(QLatin1String("id")), okv = m.value(QLatin1String("ok"));
                if (perr.error != QCborError::NoError || !v.isMap() || !rid.isInteger() || rid.toInteger() != qint64(id) || !okv.isBool()) {
                    die(QStringLiteral("protocol"), QStringLiteral("%1: an answer that isn't one").arg(op));
                } else if (okv.toBool()) {
                    r.ok = true;
                    r.result = m.value(QLatin1String("result"));
                } else {
                    QString code;
                    if (!Reader::textOf(m.value(QLatin1String("error")), 40, &code) || code.isEmpty()) {
                        die(QStringLiteral("protocol"), QStringLiteral("%1: an error without a code").arg(op));
                    } else {
                        r.error = code;
                        QString detail;
                        Reader::textOf(m.value(QLatin1String("detail")), 4000, &detail);
                        r.detail = cleanText(detail, 400);
                        r.cancelled = code == QLatin1String("cancelled");
                    }
                }
            }
        }
    }
    if (callback) callback(generation);
    return r;
}

// ---- checking replies -------------------------------------------------------------

Reader::Reader(const QCborValue &value) : m_map(value.toMap()), m_ok(value.isMap()) {}

bool Reader::has(const char *key) const { return m_map.contains(QLatin1String(key)); }

bool Reader::integerOf(const QCborValue &v, qint64 lo, qint64 hi, qint64 *out)
{
    if (!v.isInteger()) return false;
    const qint64 n = v.toInteger();
    if (n < lo || n > hi) return false;
    *out = n;
    return true;
}

bool Reader::realOf(const QCborValue &v, double lo, double hi, double *out)
{
    double d;
    if (v.isInteger()) d = double(v.toInteger());
    else if (v.isDouble()) d = v.toDouble();
    else return false;
    if (!std::isfinite(d) || d < lo || d > hi) return false;
    *out = d;
    return true;
}

bool Reader::textOf(const QCborValue &v, int maxLength, QString *out)
{
    if (!v.isString()) return false;
    const QString s = v.toString();
    if (s.size() > maxLength) return false;
    *out = s;
    return true;
}

qint64 Reader::integer(const char *key, qint64 lo, qint64 hi, qint64 fallback, bool optional)
{
    const QCborValue v = m_map.value(QLatin1String(key));
    if (optional && v.isUndefined()) return fallback;
    qint64 n = fallback;
    if (!integerOf(v, lo, hi, &n)) {
        m_ok = false;
        return fallback;
    }
    return n;
}

double Reader::real(const char *key, double lo, double hi, double fallback, bool optional)
{
    const QCborValue v = m_map.value(QLatin1String(key));
    if (optional && v.isUndefined()) return fallback;
    double d = fallback;
    if (!realOf(v, lo, hi, &d)) {
        m_ok = false;
        return fallback;
    }
    return d;
}

bool Reader::boolean(const char *key, bool fallback, bool optional)
{
    const QCborValue v = m_map.value(QLatin1String(key));
    if (optional && v.isUndefined()) return fallback;
    if (!v.isBool()) {
        m_ok = false;
        return fallback;
    }
    return v.toBool();
}

QString Reader::text(const char *key, int maxLength, bool optional)
{
    const QCborValue v = m_map.value(QLatin1String(key));
    if (optional && v.isUndefined()) return {};
    QString s;
    if (!textOf(v, maxLength, &s)) m_ok = false;
    return s;
}

QByteArray Reader::bytes(const char *key, qint64 maxLength, bool optional)
{
    const QCborValue v = m_map.value(QLatin1String(key));
    if (optional && v.isUndefined()) return {};
    if (!v.isByteArray()) {
        m_ok = false;
        return {};
    }
    QByteArray b = v.toByteArray();
    if (b.size() > maxLength) {
        m_ok = false;
        return {};
    }
    return b;
}

QCborArray Reader::array(const char *key, qsizetype maxItems, bool optional)
{
    const QCborValue v = m_map.value(QLatin1String(key));
    if (optional && v.isUndefined()) return {};
    if (!v.isArray() || v.toArray().size() > maxItems) {
        m_ok = false;
        return {};
    }
    return v.toArray();
}

QCborMap Reader::object(const char *key, bool optional)
{
    const QCborValue v = m_map.value(QLatin1String(key));
    if (optional && v.isUndefined()) return {};
    if (!v.isMap()) {
        m_ok = false;
        return {};
    }
    return v.toMap();
}

QImage imageFrom(const QCborValue &value, int w0, int h0, bool exact, bool gray)
{
    Reader r(value);
    const int w = int(r.integer("w", 1, kMaxSide));
    const int h = int(r.integer("h", 1, kMaxSide));
    const QString format = r.text("format", 16);
    if (!r.ok() || format != (gray ? QLatin1String("gray8") : QLatin1String("rgb32"))) return {};
    if (exact ? (w != w0 || h != h0) : (w > w0 || h > h0)) return {};
    if (qint64(w) * h > kMaxPixels) return {};
    const int bpp = gray ? 1 : 4;
    const QByteArray px = r.bytes("pixels", kMaxPixels * 4);
    if (!r.ok() || px.size() != qint64(w) * h * bpp) return {};
    QImage image(w, h, gray ? QImage::Format_Grayscale8 : QImage::Format_RGB32);
    if (image.isNull()) return {};
    const qsizetype row = qsizetype(w) * bpp;
    for (int y = 0; y < h; ++y) {
        uchar *line = image.scanLine(y);
        std::memcpy(line, px.constData() + qsizetype(y) * row, size_t(row));
        if (!gray) {
            // Opaque, as RGB32 must be
            auto *p = reinterpret_cast<quint32 *>(line);
            for (int x = 0; x < w; ++x) p[x] |= 0xff000000u;
        }
    }
    return image;
}

QCborMap imageMap(const QImage &image)
{
    const QImage img = image.convertToFormat(QImage::Format_ARGB32);
    QByteArray px;
    px.reserve(qsizetype(img.width()) * img.height() * 4);
    for (int y = 0; y < img.height(); ++y) px.append(reinterpret_cast<const char *>(img.constScanLine(y)), qsizetype(img.width()) * 4);
    return QCborMap{{QLatin1String("w"), img.width()}, {QLatin1String("h"), img.height()},
                    {QLatin1String("format"), QLatin1String("argb32")}, {QLatin1String("pixels"), px}};
}

QString cleanText(const QString &text, int maxLength)
{
    QString out;
    out.reserve(qMin<qsizetype>(text.size(), maxLength));
    for (const QChar c : text) {
        if (out.size() >= maxLength) break;
        const char16_t u = c.unicode();
        if ((u < 0x20 && u != u'\n' && u != u'\t') || (u >= 0x7f && u < 0xa0)) continue;
        // No turning text round (bidi overrides) to disguise what it says
        if ((u >= 0x202a && u <= 0x202e) || (u >= 0x2066 && u <= 0x2069)) continue;
        out += c;
    }
    return out;
}
}
