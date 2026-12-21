#include "server.h"
#include "qpdfops.h"
#include "wire.h"

#include <QCborArray>
#include <QCborStreamWriter>
#include <QCborValue>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>

#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace
{
QElapsedTimer &uptime()
{
    static QElapsedTimer c = [] { QElapsedTimer t; t.start(); return t; }();
    return c;
}

QList<int> intList(const QCborValue &v)
{
    QList<int> out;
    for (const QCborValue &i : v.toArray()) out << int(i.toInteger());
    return out;
}

QCborMap pictureOf(const QImage &image, bool gray)
{
    const int bpp = gray ? 1 : 4;
    const qsizetype row = qsizetype(image.width()) * bpp;
    QByteArray px;
    if (image.bytesPerLine() == row) {
        // Rows already tightly packed (always for rgb32): no copy before CBOR's own
        px = QByteArray::fromRawData(reinterpret_cast<const char *>(image.constBits()), row * image.height());
    } else {
        px.reserve(row * image.height());
        for (int y = 0; y < image.height(); ++y) px.append(reinterpret_cast<const char *>(image.constScanLine(y)), row);
    }
    return QCborMap{{QLatin1String("w"), image.width()}, {QLatin1String("h"), image.height()},
                    {QLatin1String("format"), gray ? QLatin1String("gray8") : QLatin1String("rgb32")}, {QLatin1String("pixels"), px}};
}

// A stamp's picture, sent by Zirah Reader (trusted: it's the one asking)
QImage stampOf(const QCborValue &v)
{
    const QCborMap m = v.toMap();
    const int w = int(m.value(QLatin1String("w")).toInteger()), h = int(m.value(QLatin1String("h")).toInteger());
    const QByteArray px = m.value(QLatin1String("pixels")).toByteArray();
    if (w < 1 || h < 1 || w > pdfrender::kMaxSide || h > pdfrender::kMaxSide || px.size() != qint64(w) * h * 4) return {};
    QImage img(w, h, QImage::Format_ARGB32);
    for (int y = 0; y < h; ++y) std::memcpy(img.scanLine(y), px.constData() + qint64(y) * w * 4, size_t(w) * 4);
    return img;
}

QCborMap pdfResult(const QByteArray &pdf) { return QCborMap{{QLatin1String("pdf"), pdf}}; }

// For tests: what this process uses, from /proc/self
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

Server::Server(int fd, qint64 maxRequest, bool testOps) : m_fd(fd), m_maxRequest(maxRequest), m_testOps(testOps) {}

int Server::run()
{
    for (;;) {
        QCborMap request;
        if (!readRequest(&request)) return 0;   // Zirah Reader or Files closed the socket: done
        handle(request);
    }
}

// One whole frame from what has been read, if it's all here
bool Server::takeFrame(QByteArray *frame)
{
    if (m_in.size() < 4) return false;
    const qint64 length = pdfrender::wire::length(m_in.constData());
    if (length < 1 || length > m_maxRequest) _exit(5);   // the client never sends that
    if (m_in.size() < 4 + length) {
        m_in.reserve(4 + length);
        return false;
    }
    if (m_in.size() == 4 + length) {
        *frame = std::move(m_in);
        frame->remove(0, 4);
        m_in = QByteArray();
    } else {
        *frame = m_in.mid(4, length);
        m_in.remove(0, 4 + length);
    }
    return true;
}

bool Server::readRequest(QCborMap *request)
{
    for (;;) {
        QByteArray frame;
        if (!m_queued.isEmpty()) {
            frame = m_queued.takeFirst();
        } else if (!takeFrame(&frame)) {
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
        if (m.value(QLatin1String("op")).toString() == QLatin1String("cancel")) continue;   // for a request already answered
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

// A page's picture: { id, ok, result: { w, h, format, pixels } } in that
// order, the pixels written from the picture itself (no copies on the way:
// a 300% page is 18 MB)
void Server::replyPicture(const QImage &image, bool gray)
{
    m_replied = true;
    const int bpp = gray ? 1 : 4;
    const qsizetype row = qsizetype(image.width()) * bpp;
    const quint32 n = quint32(row * image.height());   // at most kMaxPixels × 4
    QByteArray head;
    {
        QCborStreamWriter w(&head);
        w.startMap(3);
        w.append(QLatin1String("id"));
        w.append(m_id);
        w.append(QLatin1String("ok"));
        w.append(true);
        w.append(QLatin1String("result"));
        w.startMap(4);
        w.append(QLatin1String("w"));
        w.append(qint64(image.width()));
        w.append(QLatin1String("h"));
        w.append(qint64(image.height()));
        w.append(QLatin1String("format"));
        w.append(gray ? QLatin1String("gray8") : QLatin1String("rgb32"));
        w.append(QLatin1String("pixels"));
    }
    // The byte string's own header: major type 2, a 4-byte length
    head += char(0x5a);
    head += pdfrender::wire::header(n);
    auto write = [&](const char *p, qint64 len) {
        while (len > 0) {
            const ssize_t w = ::send(m_fd, p, size_t(qMin<qint64>(len, 8 << 20)), MSG_NOSIGNAL);
            if (w < 0 && errno == EINTR) continue;
            if (w <= 0) _exit(0);   // nobody is listening any more
            p += w;
            len -= w;
        }
    };
    const QByteArray frame = pdfrender::wire::header(head.size() + qint64(n)) + head;
    write(frame.constData(), frame.size());
    if (image.bytesPerLine() == row) {
        write(reinterpret_cast<const char *>(image.constBits()), n);
    } else {
        for (int y = 0; y < image.height(); ++y) write(reinterpret_cast<const char *>(image.constScanLine(y)), row);
    }
}

void Server::fail(const QString &code, const QString &detail)
{
    m_replied = true;
    QCborMap m{{QLatin1String("id"), m_id}, {QLatin1String("ok"), false}, {QLatin1String("error"), code}};
    if (!detail.isEmpty()) m.insert(QLatin1String("detail"), detail.left(1000));
    send(m);
}

// Called by Poppler while it draws: a cancel for this request? (Looked at
// every 25 ms at most; other requests that come meanwhile wait their turn.)
bool Server::checkCancel()
{
    if (m_cancelled) return true;
    const qint64 now = uptime().elapsed();
    if (now - m_lastPoll < 25) return false;
    m_lastPoll = now;
    pollfd pfd{m_fd, POLLIN, 0};
    if (::poll(&pfd, 1, 0) <= 0) return false;
    if (pfd.revents & (POLLHUP | POLLERR | POLLNVAL)) _exit(0);   // the app has gone
    char buf[64 * 1024];
    const ssize_t got = ::recv(m_fd, buf, sizeof buf, MSG_DONTWAIT);
    if (got == 0) _exit(0);
    if (got < 0) return false;
    m_in.append(buf, got);
    QByteArray frame;
    while (takeFrame(&frame)) {
        const QCborMap m = QCborValue::fromCbor(frame).toMap();
        if (m.value(QLatin1String("op")).toString() == QLatin1String("cancel")) {
            if (m.value(QLatin1String("target")).toInteger() == m_id) m_cancelled = true;
        } else {
            m_queued << frame;
        }
    }
    return m_cancelled;
}

bool Server::shouldAbort(const QVariant &closure)
{
    auto *self = static_cast<Server *>(closure.value<void *>());
    return self && self->checkCancel();
}

void Server::handle(const QCborMap &request)
{
    m_id = request.value(QLatin1String("id")).toInteger();
    m_replied = false;
    m_cancelled = false;
    // Its own alarm: past this, the default action of SIGALRM ends the reader,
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

void Server::renderPage(const QCborMap &a)
{
    QString error;
    const bool gray = a.value(QLatin1String("gray")).toBool();
    const QImage img = m_doc.render(int(a.value(QLatin1String("page")).toInteger(-1)), a.value(QLatin1String("scale")).toDouble(),
                                    int(a.value(QLatin1String("x")).toInteger()), int(a.value(QLatin1String("y")).toInteger()),
                                    int(a.value(QLatin1String("w")).toInteger()), int(a.value(QLatin1String("h")).toInteger()), gray,
                                    &Server::shouldAbort, QVariant::fromValue(static_cast<void *>(this)), &error);
    if (img.isNull()) fail(error);
    else replyPicture(img, gray);
}

// Files: a PDF's page count and a page, fitted in a box (thumbnails) or to a width (Quick Look)
QCborMap Server::preview(const QCborMap &a)
{
    const QString key = a.value(QLatin1String("key")).toString();
    if (key.isEmpty() || key != m_previewKey || !m_preview) {
        if (!a.contains(QLatin1String("pdf"))) {
            fail(QStringLiteral("need-bytes"));
            return {};
        }
        m_preview.reset();
        m_previewKey.clear();
        m_preview = Poppler::Document::loadFromData(a.value(QLatin1String("pdf")).toByteArray());
        if (!m_preview) return QCborMap{{QLatin1String("status"), QLatin1String("error")}, {QLatin1String("pages"), 0}};
        m_preview->setRenderHint(Poppler::Document::Antialiasing);
        m_preview->setRenderHint(Poppler::Document::TextAntialiasing);
        m_preview->setPaperColor(Qt::white);
        m_previewKey = key;
    }
    if (m_preview->isLocked()) return QCborMap{{QLatin1String("status"), QLatin1String("password")}, {QLatin1String("pages"), 0}};
    const int pages = m_preview->numPages();
    QCborMap out{{QLatin1String("status"), QLatin1String("ok")}, {QLatin1String("pages"), pages}};
    const int page = int(a.value(QLatin1String("page")).toInteger(-1));
    if (page < 0 || page >= pages) return out;
    std::unique_ptr<Poppler::Page> p = m_preview->page(page);
    if (!p) return out;
    const QSizeF pt = p->pageSizeF();
    if (!(pt.width() > 0 && pt.height() > 0)) return out;
    const int size = int(qBound(qint64(16), a.value(QLatin1String("size")).toInteger(256), qint64(4096)));
    double dpi = a.value(QLatin1String("fit")).toString() == QLatin1String("width") ? qMin(300.0, 72.0 * size / pt.width())
                                                                                    : 72.0 * size / qMax(pt.width(), pt.height());
    // A page so long that the width fits but the picture wouldn't: smaller
    dpi = qMin(dpi, 72.0 * pdfrender::kMaxSide / qMax(pt.width(), pt.height()));
    dpi = qMin(dpi, 72.0 * std::sqrt(double(pdfrender::kMaxPixels) / (pt.width() * pt.height())));
    const int w = qBound(1, int(pt.width() * dpi / 72.0 + 0.5), pdfrender::kMaxSide);
    const int h = qBound(1, int(pt.height() * dpi / 72.0 + 0.5), pdfrender::kMaxSide);
    QString error;
    const QImage img = PopplerDoc::draw(p.get(), dpi / 72.0, 0, 0, w, h, false, &Server::shouldAbort,
                                        QVariant::fromValue(static_cast<void *>(this)), &error);
    if (!img.isNull()) out.insert(QLatin1String("image"), pictureOf(img, false));
    return out;
}

void Server::dispatch(const QString &op, const QCborMap &a)
{
    auto arg = [&](const char *key) { return a.value(QLatin1String(key)); };
    auto page = [&] { return int(arg("page").toInteger(-1)); };
    auto pdf = [&] { return arg("pdf").toByteArray(); };
    auto password = [&] { return arg("password").toByteArray(); };
    auto result = [&](const qpdfops::Result &r) {
        if (r.ok()) reply(pdfResult(r.bytes));
        else fail(r.code, r.detail);
    };

    // ---- the document ----
    if (op == QLatin1String("open") || op == QLatin1String("unlock")) {
        const QString status = op == QLatin1String("open") ? m_doc.open(pdf(), password()) : m_doc.unlock(password());
        QCborMap r = status == QLatin1String("ok") ? m_doc.layout() : QCborMap();
        r.insert(QLatin1String("status"), status);
        reply(r);
    } else if (op == QLatin1String("close")) {
        m_doc.close();
        reply(QCborMap());
    } else if (op == QLatin1String("render")) {
        renderPage(a);
    } else if (op == QLatin1String("words")) {
        reply(QCborMap{{QLatin1String("words"), m_doc.words(page())}});
    } else if (op == QLatin1String("links")) {
        reply(QCborMap{{QLatin1String("links"), m_doc.links(page())}});
    } else if (op == QLatin1String("annotations")) {
        reply(QCborMap{{QLatin1String("annotations"), m_doc.annotations(page())}});
    } else if (op == QLatin1String("formFields")) {
        reply(QCborMap{{QLatin1String("fields"), m_doc.formFields(page())}});
    } else if (op == QLatin1String("text")) {
        reply(QCborMap{{QLatin1String("text"), m_doc.text(page())}});
    } else if (op == QLatin1String("textIn")) {
        const QRectF r(arg("x").toDouble(), arg("y").toDouble(), arg("w").toDouble(), arg("h").toDouble());
        reply(QCborMap{{QLatin1String("text"), m_doc.textIn(page(), r)}});
    } else if (op == QLatin1String("search")) {
        reply(QCborMap{{QLatin1String("matches"), m_doc.search(int(arg("from").toInteger()), int(arg("to").toInteger()), arg("text").toString(),
                                                                arg("matchCase").toBool(), arg("wholeWords").toBool())}});
    } else if (op == QLatin1String("textless")) {
        reply(QCborMap{{QLatin1String("pages"), m_doc.textless()}});
    } else if (op == QLatin1String("addAnnotation")) {
        if (m_doc.addAnnotation(page(), arg("spec").toMap().toVariantMap(), stampOf(arg("stamp")))) reply(QCborMap());
        else fail(QStringLiteral("failed"));
    } else if (op == QLatin1String("changeAnnotation")) {
        if (m_doc.changeAnnotation(page(), arg("id").toString(), arg("spec").toMap().toVariantMap())) reply(QCborMap());
        else fail(QStringLiteral("no-annotation"));
    } else if (op == QLatin1String("removeAnnotation")) {
        if (m_doc.removeAnnotation(page(), arg("id").toString())) reply(QCborMap());
        else fail(QStringLiteral("no-annotation"));
    } else if (op == QLatin1String("setField")) {
        const QCborValue before = m_doc.setField(page(), int(arg("field").toInteger(-1)), arg("value"));
        if (before.isUndefined()) fail(QStringLiteral("no-field"));
        else reply(QCborMap{{QLatin1String("before"), before}});
    } else if (op == QLatin1String("appearances")) {
        m_doc.drawAppearances(intList(arg("pages")));
        reply(QCborMap());
    } else if (op == QLatin1String("bytes")) {
        const QByteArray bytes = m_doc.bytes();
        if (bytes.isEmpty()) fail(QStringLiteral("failed"));
        else reply(pdfResult(bytes));
    } else if (op == QLatin1String("redact")) {
        QString code, detail;
        int failed = -1;
        const QByteArray bytes = m_doc.redacted(&code, &detail, &failed);
        if (!code.isEmpty()) fail(code, failed >= 0 ? QString::number(failed) : detail);
        else reply(pdfResult(bytes));
    } else if (op == QLatin1String("describe")) {
        reply(QCborMap{{QLatin1String("text"), m_doc.describe()}});

    // ---- bytes in, bytes out ----
    } else if (op == QLatin1String("rotate")) {
        result(qpdfops::rotate(pdf(), password(), intList(arg("pages")), int(arg("degrees").toInteger())));
    } else if (op == QLatin1String("reorder")) {
        result(qpdfops::reorder(pdf(), password(), intList(arg("order"))));
    } else if (op == QLatin1String("insert")) {
        result(qpdfops::insert(pdf(), password(), arg("other").toByteArray(), int(arg("at").toInteger())));
    } else if (op == QLatin1String("straighten")) {
        result(qpdfops::straighten(pdf(), password(), page(), arg("degrees").toDouble(), arg("fill").toBool()));
    } else if (op == QLatin1String("extract")) {
        result(qpdfops::extract(pdf(), password(), intList(arg("pages"))));
    } else if (op == QLatin1String("combine")) {
        QList<QByteArray> pdfs;
        for (const QCborValue &v : arg("pdfs").toArray()) pdfs << v.toByteArray();
        result(qpdfops::combine(pdfs));
    } else if (op == QLatin1String("assemble")) {
        QList<qpdfops::Part> parts;
        for (const QCborValue &v : arg("parts").toArray()) {
            const QCborMap m = v.toMap();
            qpdfops::Part part;
            part.pdf = m.value(QLatin1String("pdf")).toByteArray();
            part.title = m.value(QLatin1String("title")).toString();
            part.fileName = m.value(QLatin1String("fileName")).toString();
            for (const QCborValue &h : m.value(QLatin1String("headings")).toArray())
                part.headings << qMakePair(h.toArray().at(0).toString(), int(h.toArray().at(1).toInteger()));
            parts << part;
        }
        result(qpdfops::assemble(parts));
    } else if (op == QLatin1String("addAppearances")) {
        result(qpdfops::addAppearances(pdf(), password()));
    } else if (op == QLatin1String("finalize")) {
        qpdfops::FinalizeOptions o;
        o.flatten = arg("flatten").toBool();
        o.removeHiddenData = arg("strip").toBool();
        o.appendPdf = arg("append").toByteArray();
        o.newPassword = arg("newPassword").toString();
        result(qpdfops::finalize(pdf(), password(), o));
    } else if (op == QLatin1String("withTextLayer")) {
        result(qpdfops::withTextLayer(pdf(), arg("text").toByteArray()));
    } else if (op == QLatin1String("pageCount")) {
        qpdfops::Result why;
        const int n = qpdfops::pageCount(pdf(), password(), &why);
        if (n < 0) fail(why.code, why.detail);
        else reply(QCborMap{{QLatin1String("pages"), n}});

    // ---- Files ----
    } else if (op == QLatin1String("preview")) {
        const QCborMap r = preview(a);
        if (!m_replied) reply(r);

    // ---- tests ----
    } else if (m_testOps && op == QLatin1String("sleep")) {
        const qint64 until = uptime().elapsed() + arg("ms").toInteger();
        while (uptime().elapsed() < until) ::usleep(10000);
        reply(QCborMap());
    } else if (m_testOps && op == QLatin1String("alloc")) {
        const qint64 mb = arg("mb").toInteger();
        std::vector<char> block(size_t(mb) << 20, 1);   // touched: really used
        reply(QCborMap{{QLatin1String("mb"), qint64(block.size() >> 20)}});
    } else if (m_testOps && op == QLatin1String("crash")) {
        std::abort();
    } else if (m_testOps && op == QLatin1String("stats")) {
        reply(stats());
    }
}
