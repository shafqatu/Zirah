#include "fetch.h"

#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>

#include <algorithm>
#include <cerrno>

#include <unistd.h>

namespace {
constexpr int kMaxTries = 2000;             // requests in all (each one that brings bytes brings the end nearer)
constexpr qint64 kRehashStep = 4 << 20;     // what's there already, read a few MB at a time
}   // namespace

FileFetch::FileFetch(QNetworkAccessManager *net, const QUrl &url, const QString &dest, const QString &sha256Hex, qint64 size, QObject *parent)
    : QObject(parent), m_net(net), m_url(url), m_dest(dest), m_part(dest + QStringLiteral(".part")),
      m_want(QByteArray::fromHex(sha256Hex.toLatin1())), m_expected(size)
{
    m_wait.setSingleShot(true);
    connect(&m_wait, &QTimer::timeout, this, [this] { request(); });
}

FileFetch::~FileFetch() { stop(); }

void FileFetch::start()
{
    if (m_running) return;
    m_running = true;
    m_failures = 0;
    const int gen = ++m_gen;
    m_file.setFileName(m_part);
    if (!m_file.open(QIODevice::ReadWrite | QIODevice::Unbuffered)) {
        qWarning("zirah-updated: can't write %s: %s", qPrintable(m_part), qPrintable(m_file.errorString()));
        QTimer::singleShot(0, this, [this, gen] { if (gen == m_gen) finish(QStringLiteral("local")); });
        return;
    }
    m_have = m_file.size();
    if (m_expected >= 0 && m_have > m_expected) {
        m_file.resize(0);
        m_have = 0;
    }
    m_carried = m_have > 0;
    m_hash.reset();
    m_file.seek(0);
    if (m_carried)
        qInfo("zirah-updated: %s: %lld KB already here; carrying on", qPrintable(QFileInfo(m_dest).fileName()), m_have >> 10);
    rehash(gen);
}

// The bytes already in DEST.part, for the SHA-256 so far (a few MB a turn of
// the event loop: a large add-on doesn't hold the service up)
void FileFetch::rehash(int gen)
{
    if (gen != m_gen || !m_running) return;
    const qint64 at = m_file.pos();
    if (at < m_have) {
        const QByteArray d = m_file.read(std::min(kRehashStep, m_have - at));
        if (d.isEmpty()) {
            // (shorter than it said: from what could be read)
            m_have = at;
            m_file.resize(at);
        } else {
            m_hash.addData(d);
        }
        QTimer::singleShot(0, this, [this, gen] { rehash(gen); });
        return;
    }
    m_file.seek(m_have);
    request();
}

void FileFetch::request()
{
    if (!m_running) return;
    const qint64 whole = m_size >= 0 ? m_size : m_expected;
    if (whole > 0 && m_have == whole) {
        // (all of it came before: only the check is left)
        complete();
        return;
    }
    QNetworkRequest req(m_url);
    if (m_have > 0) req.setRawHeader("Range", QStringLiteral("bytes=%1-").arg(m_have).toLatin1());
    req.setRawHeader("User-Agent", "Zirah-updates");
    // (the bytes as they are on the server: a body Qt unpacked wouldn't match a range)
    req.setRawHeader("Accept-Encoding", "identity");
    // (GitHub's signed address: followed each try, never from https to http)
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(60 * 1000);
    m_status = 0;
    m_taking = m_odd = false;
    m_rangeTotal = -1;
    m_writeTrouble.clear();
    ++m_tries;
    m_reply = m_net->get(req);
    QNetworkReply *reply = m_reply;
    connect(reply, &QNetworkReply::readyRead, this, [this, reply] { readReply(reply); });
    connect(reply, &QNetworkReply::finished, this, [this, reply] { replyDone(reply); });
}

void FileFetch::readReply(QNetworkReply *reply)
{
    if (reply != m_reply || m_odd || !m_writeTrouble.isEmpty()) {
        if (reply->isOpen()) reply->readAll();   // (not kept; an aborted one has nothing)
        return;
    }
    if (!m_taking) {
        m_status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (m_status == 0) return;   // (no answer yet)
        static const QRegularExpression range(QStringLiteral("^bytes (\\d+)-(\\d+)/(\\d+|\\*)$"));
        static const QRegularExpression unsatisfied(QStringLiteral("^bytes \\*/(\\d+)$"));
        const QString cr = QString::fromLatin1(reply->rawHeader("Content-Range")).trimmed();
        if (m_status == 206) {
            const auto m = range.match(cr);
            if (!m.hasMatch() || m.captured(1).toLongLong() != m_have) {
                // (not the rest that was asked for)
                qWarning("zirah-updated: %s: the server answered bytes=%lld- with \"%s\"", qPrintable(QFileInfo(m_dest).fileName()), m_have,
                         qPrintable(cr));
                m_odd = true;
                reply->readAll();
                QMetaObject::invokeMethod(reply, &QNetworkReply::abort, Qt::QueuedConnection);
                return;
            }
            if (m.captured(3) != QLatin1String("*")) m_size = m.captured(3).toLongLong();
        } else if (m_status == 200) {
            // The whole file: from the start (a server without ranges, or the first try)
            if (m_have > 0 && !fromStart()) return;
            const QVariant len = reply->header(QNetworkRequest::ContentLengthHeader);
            if (len.isValid()) m_size = len.toLongLong();
        } else {
            if (m_status == 416) {
                const auto m = unsatisfied.match(cr);
                if (m.hasMatch()) m_rangeTotal = m.captured(1).toLongLong();
            }
            reply->readAll();   // (an error page: nothing of the file)
            return;
        }
        if (m_expected >= 0 && m_size > m_expected) {
            qWarning("zirah-updated: %s: the server has %lld bytes, the signed list says %lld", qPrintable(QFileInfo(m_dest).fileName()), m_size,
                     m_expected);
            m_odd = true;
            reply->readAll();
            QMetaObject::invokeMethod(reply, &QNetworkReply::abort, Qt::QueuedConnection);
            return;
        }
        m_taking = true;
    }
    const QByteArray d = reply->readAll();
    if (d.isEmpty()) return;
    const qint64 limit = m_expected >= 0 ? m_expected : m_size;
    if (limit >= 0 && m_have + d.size() > limit) {
        // (more than the file: none of it is kept, so a server can't fill the disk)
        m_odd = true;
        QMetaObject::invokeMethod(reply, &QNetworkReply::abort, Qt::QueuedConnection);
        return;
    }
    const qint64 n = m_file.write(d);
    if (n != d.size()) {
        const int e = errno;
        m_writeTrouble = e == ENOSPC || e == EDQUOT ? QStringLiteral("space") : QStringLiteral("local");
        qWarning("zirah-updated: can't write %s: %s", qPrintable(m_part), qPrintable(m_file.errorString()));
        if (n > 0) m_file.resize(m_have);   // (only whole answers' bytes count)
        m_file.seek(m_have);
        QMetaObject::invokeMethod(reply, &QNetworkReply::abort, Qt::QueuedConnection);
        return;
    }
    m_hash.addData(d);
    m_have += n;
    m_fetched += n;
    m_everGot = true;
    emit progress();
}

void FileFetch::replyDone(QNetworkReply *reply)
{
    if (reply != m_reply) {
        reply->deleteLater();
        return;
    }
    readReply(reply);
    m_reply = nullptr;
    reply->deleteLater();
    if (!m_running) return;
    const auto error = reply->error();
    if (!m_writeTrouble.isEmpty()) {
        finish(m_writeTrouble);
        return;
    }
    if (m_odd) {
        // Not the file the list describes, or not the part asked for: once
        // more from the start, then it doesn't check out
        if (m_again || !fromStart()) {
            if (m_running) finish(QStringLiteral("mismatch"));
            return;
        }
        m_again = true;
        m_best = 0;
        tryAgain(false, false);
        return;
    }
    if (m_status == 416) {
        // Asked for what comes after the end: either all of it is here, or
        // DEST.part is from something else
        if (m_rangeTotal >= 0 && m_rangeTotal == m_have) {
            m_size = m_have;
            complete();
        } else if (fromStart()) {
            tryAgain(false, false);
        }
        return;
    }
    if (error == QNetworkReply::NoError && (m_status == 200 || m_status == 206) && (m_size < 0 || m_have == m_size)) {
        complete();
        return;
    }
    // Broke off, came short, or an answer that isn't the file
    const bool connection = error == QNetworkReply::ConnectionRefusedError || error == QNetworkReply::HostNotFoundError
                         || error == QNetworkReply::TemporaryNetworkFailureError || error == QNetworkReply::NetworkSessionFailedError
                         || error == QNetworkReply::UnknownNetworkError || error == QNetworkReply::ProxyConnectionRefusedError;
    qWarning("zirah-updated: %s broke off at %lld of %lld KB (%s, %d)", qPrintable(QFileInfo(m_dest).fileName()), m_have >> 10,
             m_size >= 0 ? m_size >> 10 : -1, qPrintable(error != QNetworkReply::NoError ? reply->errorString() : QStringLiteral("came short")),
             m_status);
    // (a try counts as getting somewhere only past the furthest one: a
    // server that ignores ranges and breaks off each time doesn't go on for ever)
    const bool further = m_have > m_best;
    m_best = std::max(m_best, m_have);
    tryAgain(further, connection);
}

void FileFetch::tryAgain(bool progressed, bool connection)
{
    if (!m_running) return;
    m_failures = progressed ? 0 : m_failures + 1;
    if (m_failures > m_waits.size() || m_tries >= kMaxTries) {
        finish(!m_everGot && connection ? QStringLiteral("unreachable") : QStringLiteral("brokeOff"));
        return;
    }
    m_wait.start(m_failures == 0 ? 250 : m_waits[m_failures - 1]);
}

// DEST.part emptied: the next try starts at the first byte
bool FileFetch::fromStart()
{
    if (!m_file.resize(0) || !m_file.seek(0)) {
        finish(QStringLiteral("local"));
        return false;
    }
    m_have = 0;
    m_hash.reset();
    m_carried = false;
    return true;
}

void FileFetch::complete()
{
    if (m_hash.result() != m_want) {
        qWarning("zirah-updated: %s doesn't match SHA256SUMS%s", qPrintable(QFileInfo(m_dest).fileName()),
                 !m_again ? "; once more from the start" : "");
        if (!m_again && fromStart()) {
            // (what came in an earlier try may not have been this file's)
            m_again = true;
            m_best = 0;
            tryAgain(false, false);
        } else if (m_running) {
            m_file.remove();
            finish(QStringLiteral("mismatch"));
        }
        return;
    }
    ::fdatasync(m_file.handle());
    m_file.close();
    QFile::remove(m_dest);
    if (!QFile::rename(m_part, m_dest)) {
        finish(QStringLiteral("local"));
        return;
    }
    finish(QString());
}

void FileFetch::stop()
{
    ++m_gen;
    m_wait.stop();
    if (m_reply) {
        QNetworkReply *r = m_reply;
        m_reply = nullptr;
        r->disconnect(this);
        r->abort();
        r->deleteLater();
    }
    if (m_file.isOpen()) m_file.close();
    m_running = false;
}

void FileFetch::finish(const QString &result)
{
    if (!m_running) return;
    stop();
    emit finished(result);
}
