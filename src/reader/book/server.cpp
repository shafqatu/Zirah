#include "server.h"
#include "wire.h"

#include <QCborArray>
#include <QCborStreamWriter>
#include <QCborValue>
#include <QDir>
#include <QFile>
#include <QThread>

#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace
{
QCborMap pictureOf(const QByteArray &pixels, int w, int h)
{
    return QCborMap{{QLatin1String("w"), w}, {QLatin1String("h"), h}, {QLatin1String("format"), QLatin1String("rgb32")},
                    {QLatin1String("pixels"), pixels}};
}

// For tests: what this process uses, from /proc/self (read whole: /proc files have no size)
QCborMap stats()
{
    QCborMap out;
    QFile f(QStringLiteral("/proc/self/status"));
    if (f.open(QIODevice::ReadOnly)) {
        for (const QByteArray &line : f.readAll().split('\n')) {
            for (const char *key : {"VmPeak", "VmData", "VmHWM", "VmRSS", "Threads", "Seccomp", "NoNewPrivs"}) {
                if (!line.startsWith(QByteArray(key) + ':')) continue;
                out.insert(QLatin1String(key), QString::fromLatin1(line.mid(qstrlen(key) + 1).trimmed()));
            }
        }
    }
    out.insert(QLatin1String("fds"), int(QDir(QStringLiteral("/proc/self/fd")).entryList(QDir::NoDotAndDotDot | QDir::AllEntries | QDir::System).size()));
    return out;
}
}

Server::Server(int fd, qint64 maxRequest, bool testOps, BookDoc *doc) : m_fd(fd), m_maxRequest(maxRequest), m_testOps(testOps), m_doc(doc) {}

int Server::run()
{
    for (;;) {
        QCborMap request;
        if (!readRequest(&request)) return 0;   // Zirah Reader closed the socket: done
        handle(request);
    }
}

bool Server::takeFrame(QByteArray *frame)
{
    if (m_in.size() < 4) return false;
    const qint64 length = pdfrender::wire::length(m_in.constData());
    if (length < 1 || length > m_maxRequest) _exit(5);   // the client never sends that
    if (m_in.size() < 4 + length) {
        m_in.reserve(4 + length);
        return false;
    }
    *frame = m_in.mid(4, length);
    m_in.remove(0, 4 + length);
    return true;
}

bool Server::readRequest(QCborMap *request)
{
    for (;;) {
        QByteArray frame;
        if (!takeFrame(&frame)) {
            const qint64 want = m_in.size() >= 4 ? qMin<qint64>(4 + pdfrender::wire::length(m_in.constData()) - m_in.size(), 8 << 20) : 64 * 1024;
            const qsizetype old = m_in.size();
            m_in.resize(old + want);
            const ssize_t got = ::recv(m_fd, m_in.data() + old, size_t(want), 0);
            m_in.resize(old + qMax<ssize_t>(0, got));
            if (got == 0) return false;
            if (got < 0 && errno != EINTR) return false;
            continue;
        }
        QCborParserError error;
        const QCborValue v = QCborValue::fromCbor(frame, &error);
        if (error.error != QCborError::NoError || !v.isMap()) _exit(5);
        const QCborMap m = v.toMap();
        // Pages are drawn quickly and whole: nothing to stop part way
        if (m.value(QLatin1String("op")).toString() == QLatin1String("cancel")) continue;
        *request = m;
        return true;
    }
}

void Server::send(const QCborMap &message)
{
    const QByteArray body = message.toCborValue().toCbor();
    const QByteArray head = pdfrender::wire::header(body.size());
    for (const QByteArray *part : {&head, &body}) {
        const char *p = part->constData();
        qint64 n = part->size();
        while (n > 0) {
            const ssize_t w = ::send(m_fd, p, size_t(qMin<qint64>(n, 8 << 20)), MSG_NOSIGNAL);
            if (w < 0 && errno == EINTR) continue;
            if (w <= 0) _exit(0);   // nobody is listening any more
            p += w;
            n -= w;
        }
    }
}

void Server::reply(const QCborValue &result)
{
    m_replied = true;
    send(QCborMap{{QLatin1String("id"), m_id}, {QLatin1String("ok"), true}, {QLatin1String("result"), result}});
}

// A page's picture, laid out on the wire as the PDF reader lays its own
// ({id, ok, result: {w, h, format, pixels}}, in that order), so the client's
// render() reads it straight into a picture
void Server::replyPixels(const QByteArray &pixels, int w, int h)
{
    m_replied = true;
    const quint32 n = quint32(pixels.size());
    QByteArray head;
    {
        QCborStreamWriter wr(&head);
        wr.startMap(3);
        wr.append(QLatin1String("id"));
        wr.append(m_id);
        wr.append(QLatin1String("ok"));
        wr.append(true);
        wr.append(QLatin1String("result"));
        wr.startMap(4);
        wr.append(QLatin1String("w"));
        wr.append(qint64(w));
        wr.append(QLatin1String("h"));
        wr.append(qint64(h));
        wr.append(QLatin1String("format"));
        wr.append(QLatin1String("rgb32"));
        wr.append(QLatin1String("pixels"));
    }
    head += char(0x5a);   // a byte string with a 4-byte length
    head += pdfrender::wire::header(n);
    const QByteArray frame = pdfrender::wire::header(head.size() + qint64(n)) + head;
    for (const QByteArray *part : {&frame, &pixels}) {
        const char *p = part->constData();
        qint64 len = part->size();
        while (len > 0) {
            const ssize_t wr = ::send(m_fd, p, size_t(qMin<qint64>(len, 8 << 20)), MSG_NOSIGNAL);
            if (wr < 0 && errno == EINTR) continue;
            if (wr <= 0) _exit(0);
            p += wr;
            len -= wr;
        }
    }
}

void Server::fail(const QString &code, const QString &detail)
{
    m_replied = true;
    QCborMap m{{QLatin1String("id"), m_id}, {QLatin1String("ok"), false}, {QLatin1String("error"), code}};
    if (!detail.isEmpty()) m.insert(QLatin1String("detail"), detail.left(1000));
    send(m);
}

void Server::handle(const QCborMap &request)
{
    m_id = request.value(QLatin1String("id")).toInteger();
    m_replied = false;
    // Its own alarm: past this, SIGALRM's default action ends the reader,
    // whether or not the app can kill it
    ::alarm(unsigned(qBound(qint64(1), request.value(QLatin1String("limit")).toInteger(60), qint64(900))));
    const QString op = request.value(QLatin1String("op")).toString();
    try {
        dispatch(op, request);
    } catch (const std::bad_alloc &) {
        if (!m_replied) fail(QStringLiteral("memory"));
    } catch (const std::exception &e) {
        if (!m_replied) fail(QStringLiteral("internal"), QString::fromLocal8Bit(e.what()));
    }
    if (!m_replied) fail(QStringLiteral("unknown-op"), op);
    ::alarm(0);
}

void Server::dispatch(const QString &op, const QCborMap &a)
{
    QString error;
    auto chapter = [&] { return int(a.value(QLatin1String("chapter")).toInteger(-1)); };
    auto page = [&] { return int(a.value(QLatin1String("page")).toInteger(-1)); };
    if (op == QLatin1String("open")) {
        reply(m_doc->open(a.value(QLatin1String("epub")).toByteArray()));
    } else if (op == QLatin1String("layout")) {
        const QCborMap r = m_doc->layout(a, &error);
        if (r.isEmpty()) fail(error);
        else reply(r);
    } else if (op == QLatin1String("render")) {
        QByteArray px;
        int w = 0, h = 0;
        if (m_doc->render(a, &px, &w, &h, &error)) replyPixels(px, w, h);
        else fail(error);
    } else if (op == QLatin1String("words")) {
        const QCborMap r = m_doc->words(chapter(), page(), &error);
        if (r.isEmpty()) fail(error);
        else reply(r);
    } else if (op == QLatin1String("locate")) {
        const QCborMap r = m_doc->locate(chapter(), a.value(QLatin1String("char")).toInteger(), &error);
        if (r.isEmpty()) fail(error);
        else reply(r);
    } else if (op == QLatin1String("links")) {
        const QCborArray r = m_doc->links(chapter(), page(), &error);
        if (!error.isEmpty()) fail(error);
        else reply(r);
    } else if (op == QLatin1String("search")) {
        const QCborMap r = m_doc->search(a.value(QLatin1String("text")).toString().left(400),
                                         int(qBound(qint64(1), a.value(QLatin1String("max")).toInteger(500), qint64(5000))), &error);
        if (r.isEmpty()) fail(error);
        else reply(r);
    } else if (op == QLatin1String("cover") || op == QLatin1String("scan")) {
        QCborMap out;
        if (op == QLatin1String("scan")) out = m_doc->open(a.value(QLatin1String("epub")).toByteArray());
        QByteArray px;
        int w = 0, h = 0;
        if (m_doc->cover(int(a.value(QLatin1String("w")).toInteger(240)), int(a.value(QLatin1String("h")).toInteger(360)), &px, &w, &h, &error))
            out.insert(QLatin1String("image"), pictureOf(px, w, h));
        if (op == QLatin1String("scan")) m_doc->close();
        reply(out);
    } else if (op == QLatin1String("close")) {
        m_doc->close();
        reply(true);
    } else if (m_testOps && op == QLatin1String("sleep")) {
        QThread::msleep(ulong(qBound(qint64(0), a.value(QLatin1String("ms")).toInteger(), qint64(600000))));
        reply(true);
    } else if (m_testOps && op == QLatin1String("alloc")) {
        const qint64 mb = qBound(qint64(1), a.value(QLatin1String("mb")).toInteger(), qint64(1 << 20));
        QByteArray big(mb << 20, 'x');   // bad_alloc past the limit
        reply(int(big.at(big.size() - 1)));
    } else if (m_testOps && op == QLatin1String("crash")) {
        ::abort();
    } else if (m_testOps && op == QLatin1String("stats")) {
        reply(stats());
    }
}
