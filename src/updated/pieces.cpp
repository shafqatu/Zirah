#include "pieces.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QSaveFile>

#include <algorithm>
#include <cstring>
#include <vector>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
constexpr qint64 kPiece = 4096;
// scripts/pieces.py: magic, format, sizes, SHA-256; 56 bytes in format 1,
// 64 in format 2 (which adds the whole file's size: zeros after the part listed)
// Missing pieces this close together come in one request (16 KiB): measured
// on 0.22.1 → 0.22.2, 69.7 MB in 949 requests (64 KiB: 81.5 MB in 628; none:
// 64.8 MB in 1571). scripts/pieces.py's estimate groups them the same way.
constexpr qint64 kJoin = 4;
constexpr qint64 kRunMax = 1024;       // at most 4 MiB a request
constexpr int kParallel = 4;           // requests at once (one while the address is being found)

quint64 le64(const char *p)
{
    quint64 v = 0;
    for (int i = 7; i >= 0; --i) v = (v << 8) | quint8(p[i]);
    return v;
}
quint32 le32(const char *p)
{
    return quint32(quint8(p[0])) | quint32(quint8(p[1])) << 8 | quint32(quint8(p[2])) << 16 | quint32(quint8(p[3])) << 24;
}

// A fingerprint as two numbers, for sorting and looking up
struct Key {
    quint64 a, b;
    bool operator<(const Key &o) const { return a != o.a ? a < o.a : b < o.b; }
    bool operator==(const Key &o) const { return a == o.a && b == o.b; }
};
Key keyOf(const char *fp)
{
    Key k;
    std::memcpy(&k.a, fp, 8);
    std::memcpy(&k.b, fp + 8, 8);
    return k;
}
}   // namespace

PieceJob::PieceJob(QNetworkAccessManager *net, const QString &dir, const QString &name, const QString &url, QObject *parent)
    : QObject(parent), m_net(net), m_dir(dir), m_name(name), m_url(url)
{
    m_saveTimer.setInterval(3000);
    connect(&m_saveTimer, &QTimer::timeout, this, [this] { saveState(); });
}

PieceJob::~PieceJob()
{
    stop();
    if (m_fd >= 0) ::close(m_fd);
}

QString PieceJob::path() const { return m_dir + QLatin1Char('/') + m_name; }
// The list and what was done, in lists/ beside the file: systemd-sysupdate reads
// the folder itself, and its patterns (zirah_@v.efi) take zirah_V.efi.pieces too
QString PieceJob::aux(const char *ext) const { return m_dir + QStringLiteral("/lists/") + m_name + QLatin1String(ext); }

qint64 PieceJob::pieceLen(qint64 i) const { return std::min(kPiece, m_size - i * kPiece); }

bool PieceJob::load(const QString &sha256Hex)
{
    QFile lf(aux(".pieces"));
    if (!lf.open(QIODevice::ReadOnly)) return false;
    m_list = lf.readAll();
    const int format = m_list.size() > 8 ? quint8(m_list[8]) : 0;
    m_head = format == 1 ? 56 : format == 2 ? 64 : 0;
    if (!m_head || m_list.size() < m_head || !m_list.startsWith("FXPIECES") || quint8(m_list[9]) != 16
        || le32(m_list.constData() + 12) != kPiece)
        return false;
    m_size = qint64(le64(m_list.constData() + 16));
    m_total = format == 2 ? qint64(le64(m_list.constData() + 24)) : m_size;
    m_sha = m_list.mid(m_head - 32, 32);
    // (a size within a piece of the largest number overflowed m_size + kPiece,
    // undefined, found by fuzz-updated-pieces-list on 25 Dec 2026: no more
    // than the pieces the list has room for, checked first)
    if (m_size <= 0 || m_size > (m_list.size() - m_head) / 16 * kPiece) return false;
    m_pieces = (m_size + kPiece - 1) / kPiece;
    if (m_size <= 0 || m_total < m_size || m_list.size() != m_head + m_pieces * 16) return false;
    if (QString::fromLatin1(m_sha.toHex()) != sha256Hex.toLower()) return false;

    // What was done before (the same file: its SHA-256 in the meta file)
    const QString shaHex = QString::fromLatin1(m_sha.toHex());
    QFile mf(aux(".meta")), sf(aux(".state"));
    QJsonObject meta;
    if (mf.open(QIODevice::ReadOnly)) meta = QJsonDocument::fromJson(mf.readAll()).object();
    m_state = QByteArray(m_pieces, '\0');
    if (meta.value(QLatin1String("sha")).toString() == shaHex && sf.open(QIODevice::ReadOnly)) {
        const QByteArray st = sf.readAll();
        if (st.size() == m_pieces) {
            m_state = st;
            m_compared = meta.value(QLatin1String("compared")).toBool();
            m_fetched = qint64(meta.value(QLatin1String("fetched")).toDouble());
        }
    }
    m_fd = ::open(QFile::encodeName(path()).constData(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (m_fd < 0) return false;
    struct stat st{};
    if (::fstat(m_fd, &st) != 0) return false;
    if (st.st_size == m_total && m_total != m_size) {
        // (put together before, its zeros added: back to the part listed)
        if (::ftruncate(m_fd, m_size) != 0) return false;
    } else if (st.st_size != m_size) {
        // (a different or broken file: start it again)
        if (::ftruncate(m_fd, 0) != 0 || ::ftruncate(m_fd, m_size) != 0) return false;
        m_state.fill('\0');
        m_compared = false;
        m_fetched = 0;
    }
    m_bytesA = m_bytesB = 0;
    for (qint64 i = 0; i < m_pieces; ++i) {
        if (m_state[i] == 'a') m_bytesA += pieceLen(i);
        else if (m_state[i] == 'b') m_bytesB += pieceLen(i);
    }
    return true;
}

int PieceJob::comparePct() const
{
    return m_scanTotal > 0 ? int(std::min<qint64>(100, m_scanned * 100 / m_scanTotal)) : 0;
}

QByteArray PieceJob::map(int cells) const
{
    if (m_phase == QLatin1String("comparing") || m_pieces == 0 || cells <= 0) return {};
    QByteArray out(cells, 'n');
    for (int c = 0; c < cells; ++c) {
        const qint64 from = m_pieces * c / cells, to = std::max(from + 1, m_pieces * (c + 1) / cells);
        bool missing = false, dl = false, b = false;
        for (qint64 i = from; i < to && i < m_pieces; ++i) {
            const char s = m_state[i];
            if (s == 0) missing = true;
            else if (s == 'd') dl = true;
            else if (s == 'b') b = true;
        }
        out[c] = missing ? 'n' : dl ? 'd' : b ? 'b' : 'a';
    }
    return out;
}

void PieceJob::start()
{
    if (m_running || m_fd < 0) return;
    ++m_gen;
    m_running = true;
    m_cancel = false;
    m_failures = 0;
    if (!m_compared) compare();
    else {
        planRuns();
        pump();
    }
}

void PieceJob::stop()
{
    m_cancel = true;
    if (m_worker.joinable()) m_worker.join();
    const QList<Request *> active = m_active;
    m_active.clear();
    for (Request *r : active) {
        r->reply->disconnect(this);
        r->reply->abort();
        r->reply->deleteLater();
        delete r;
    }
    m_queue.clear();
    m_saveTimer.stop();
    // (the thread has stopped: what it copied so far is kept too)
    if (m_running) saveState();
    m_running = false;
    ++m_gen;
}

// ---- Comparing with what this computer has -------------------------------------
// In a thread of its own: reads every source once, 1 MiB at a time, and
// copies each 4 KiB piece whose fingerprint the new file wants. Only this
// thread touches the pieces' state until it's done.

void PieceJob::compare()
{
    m_phase = QStringLiteral("comparing");
    m_scanned = 0;
    m_scanTotal = 0;
    QList<QPair<QString, qint64>> srcs;
    QList<char> kinds;
    for (const Source &s : m_sources) {
        QFileInfo fi(s.path);
        if (!fi.exists()) continue;
        qint64 len = s.length;
        if (len < 0) {
            const int fd = ::open(QFile::encodeName(s.path).constData(), O_RDONLY | O_CLOEXEC);
            if (fd < 0) continue;
            len = ::lseek(fd, 0, SEEK_END);
            ::close(fd);
        }
        if (len <= 0) continue;
        srcs.append({s.path, len});
        kinds.append(s.kind);
        m_scanTotal += len;
    }
    emit changed();
    const int gen = m_gen;
    m_worker = std::thread([this, srcs, kinds, gen] {
        // The pieces still missing, by fingerprint (a short last piece can't
        // come from a source's 4 KiB pieces)
        struct Ix { Key k; qint64 idx; };
        std::vector<Ix> ix;
        ix.reserve(size_t(m_pieces));
        for (qint64 i = 0; i < m_pieces; ++i)
            if (m_state[i] == 0 && pieceLen(i) == kPiece) ix.push_back({keyOf(m_list.constData() + m_head + i * 16), i});
        std::sort(ix.begin(), ix.end(), [](const Ix &x, const Ix &y) { return x.k < y.k; });
        QCryptographicHash h(QCryptographicHash::Sha256);
        std::vector<char> buf(1 << 20);
        for (int s = 0; s < srcs.size() && !ix.empty(); ++s) {
            const int fd = ::open(QFile::encodeName(srcs[s].first).constData(), O_RDONLY | O_CLOEXEC);
            if (fd < 0) continue;
            ::posix_fadvise(fd, 0, 0, POSIX_FADV_SEQUENTIAL);
            const qint64 len = srcs[s].second;
            for (qint64 off = 0; off < len && !m_cancel; off += qint64(buf.size())) {
                const ssize_t n = ::pread(fd, buf.data(), size_t(std::min<qint64>(qint64(buf.size()), len - off)), off);
                if (n <= 0) break;
                for (ssize_t p = 0; p + kPiece <= n; p += kPiece) {
                    h.reset();
                    h.addData(QByteArrayView(buf.data() + p, kPiece));
                    const QByteArrayView fp = h.resultView();
                    const Key k = keyOf(fp.constData());
                    auto it = std::lower_bound(ix.begin(), ix.end(), k, [](const Ix &x, const Key &key) { return x.k < key; });
                    for (; it != ix.end() && it->k == k; ++it) {
                        if (m_state[it->idx] != 0) continue;
                        if (::pwrite(m_fd, buf.data() + p, kPiece, it->idx * kPiece) == kPiece) m_state[it->idx] = kinds[s];
                    }
                }
                m_scanned += n;
            }
            ::posix_fadvise(fd, 0, 0, POSIX_FADV_DONTNEED);
            ::close(fd);
        }
        QMetaObject::invokeMethod(this, [this, gen] { if (gen == m_gen) compared(); }, Qt::QueuedConnection);
    });
}

void PieceJob::compared()
{
    if (m_worker.joinable()) m_worker.join();
    if (m_cancel || !m_running) return;
    m_compared = true;
    m_bytesA = m_bytesB = 0;
    for (qint64 i = 0; i < m_pieces; ++i) {
        if (m_state[i] == 'a') m_bytesA += pieceLen(i);
        else if (m_state[i] == 'b') m_bytesB += pieceLen(i);
    }
    m_phase = QStringLiteral("downloading");
    saveState();
    planRuns();
    emit changed();
    pump();
}

// ---- Downloading the rest ------------------------------------------------------------

void PieceJob::planRuns()
{
    m_phase = QStringLiteral("downloading");
    m_queue.clear();
    m_remaining = 0;
    qint64 i = 0;
    while (i < m_pieces) {
        if (m_state[i] != 0) {
            ++i;
            continue;
        }
        // From this missing piece: take in the next missing ones while the
        // gap is at most kJoin pieces, up to 4 MiB
        qint64 last = i;
        for (qint64 j = i + 1; j < m_pieces && j - i < kRunMax; ++j) {
            if (m_state[j] == 0) last = j;
            else if (j - last > kJoin) break;
        }
        Run r;
        r.first = i;
        r.count = last - i + 1;
        m_queue.push_back(r);
        m_remaining += std::min(m_size, (last + 1) * kPiece) - i * kPiece;
        i = last + 1;
    }
    m_saveTimer.start();
}

QUrl PieceJob::target() const { return m_resolved.isValid() ? m_resolved : m_url; }

void PieceJob::pump()
{
    if (!m_running) return;
    while (!m_queue.empty() && m_active.size() < (m_resolved.isValid() && !m_whole ? kParallel : 1)) {
        const Run r = m_queue.front();
        m_queue.pop_front();
        startRequest(r);
    }
    if (m_queue.empty() && m_active.isEmpty()) verifyAll();
}

void PieceJob::startRequest(Run run)
{
    const QUrl asked = target();
    QNetworkRequest req(asked);
    const qint64 from = run.first * kPiece, to = std::min(m_size, (run.first + run.count) * kPiece) - 1;
    req.setRawHeader("Range", QStringLiteral("bytes=%1-%2").arg(from).arg(to).toLatin1());
    req.setRawHeader("User-Agent", "Zirah-updates");
    // (GitHub sends its downloads on to a signed address: followed, never
    // from https to http, and remembered for the next requests)
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(60 * 1000);
    auto *r = new Request;
    r->run = run;
    r->next = run.first;
    r->asked = asked;
    r->reply = m_net->get(req);
    m_active.append(r);
    QNetworkReply *reply = r->reply;
    connect(reply, &QNetworkReply::readyRead, this, [this, r] { readReply(r, false); });
    connect(reply, &QNetworkReply::finished, this, [this, reply] { replyDone(reply); });
}

void PieceJob::readReply(Request *r, bool last)
{
    QNetworkReply *reply = r->reply;
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status == 200 && !m_wholeAllowed) {
        // The whole file for a byte range: this server doesn't do pieces
        reply->readAll();
        QTimer::singleShot(0, this, [this] { finish(QStringLiteral("noRanges")); });
        return;
    }
    if (status == 200 && r->buf.isEmpty() && r->next == r->run.first) {
        // The whole file for a byte range (allowed): read from its first
        // piece, each checked as ever; the pieces already here are skipped.
        // From now on one request at a time, and none of the planned ones.
        if (!m_whole) {
            qInfo("zirah-updated: %s: the server sends the whole file; taking it whole", qPrintable(m_name));
            m_whole = true;
            m_queue.clear();
            m_remaining = m_size;
        }
        r->run.first = 0;
        r->run.count = m_pieces;
        r->next = 0;
    }
    if (status != 206 && status != 200) {
        reply->readAll();
        return;
    }
    if (status == 206 && r->buf.isEmpty() && r->next == r->run.first && !m_resolved.isValid()) {
        // Where the pieces really come from (after any redirect): ask there
        // from now on, a few at once
        m_resolved = reply->url();
        QTimer::singleShot(0, this, [this] { pump(); });
    }
    const QByteArray got = reply->readAll();
    m_fetched += got.size();
    m_remaining = std::max<qint64>(0, m_remaining - got.size());
    r->buf += got;
    const qint64 end = r->run.first + r->run.count;
    qint64 used = 0;
    QCryptographicHash h(QCryptographicHash::Sha256);
    while (r->next < end) {
        const qint64 len = pieceLen(r->next);
        if (r->buf.size() - used < len) break;
        if (m_state[r->next] == 0) {
            h.reset();
            h.addData(QByteArrayView(r->buf.constData() + used, len));
            if (std::memcmp(h.resultView().constData(), m_list.constData() + m_head + r->next * 16, 16) == 0) {
                if (::pwrite(m_fd, r->buf.constData() + used, size_t(len), r->next * kPiece) == len) {
                    m_state[r->next] = 'd';
                    r->progressed = true;
                }
            } else {
                r->bad = true;
            }
        }
        used += len;
        ++r->next;
    }
    r->buf.remove(0, used);
    if (r->next >= end && !r->buf.isEmpty()) {
        // More than was asked for (0.9.8): a server that answers a range with
        // the whole file, or never stops. What's past the run is no piece of
        // it and isn't kept, so the server can't fill root's memory; the
        // reply is stopped once this handler is done with it.
        r->buf.clear();
        if (!last) QMetaObject::invokeMethod(reply, &QNetworkReply::abort, Qt::QueuedConnection);
    }
    if (!last && !got.isEmpty()) emit changed();
}

void PieceJob::replyDone(QNetworkReply *reply)
{
    Request *r = nullptr;
    for (Request *x : m_active)
        if (x->reply == reply) r = x;
    if (!r) return;
    readReply(r, true);
    m_active.removeAll(r);
    reply->deleteLater();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const qint64 end = r->run.first + r->run.count;
    const Run run = r->run;
    const bool bad = r->bad, progressed = r->progressed;
    const qint64 next = r->next;
    const qint64 buffered = r->buf.size();
    const auto error = reply->error();
    const QUrl asked = r->asked;
    delete r;
    if (!m_running || (status == 200 && !m_whole)) return;

    if (bad) {
        // A piece didn't match its fingerprint: once more, then it's the
        // whole download (the caller's)
        if (run.second) {
            qWarning("zirah-updated: %s: pieces from %lld didn't check out twice", qPrintable(m_name), run.first);
            finish(QStringLiteral("mismatch"));
            return;
        }
        Run again = run;
        again.second = true;
        m_remaining += std::min(m_size, (again.first + again.count) * kPiece) - again.first * kPiece;
        m_queue.push_front(again);
    } else if (next < end) {
        // Broke off part-way (or refused): the rest again
        Run rest = run;
        rest.first = next;
        rest.count = end - next;
        m_remaining += buffered;
        m_queue.push_front(rest);
        if ((status == 401 || status == 403 || status == 404 || status == 410) && asked != m_url) {
            // The signed address ran out: find it again. Every request
            // already sent there gets the same answer; none of them is a
            // failure, and only the first asks again (one sent to an older
            // address leaves the newer one alone).
            if (m_resolved == asked) {
                qInfo("zirah-updated: %s: the download address answered %d; asking for it again", qPrintable(m_name), status);
                m_resolved.clear();
            }
        } else {
            m_failures = progressed ? 0 : m_failures + 1;
            qWarning("zirah-updated: %s: a request broke off (%s, %d)", qPrintable(m_name), qPrintable(reply->errorString()), status);
        }
        if (m_failures >= 3) {
            finish(m_fetched > 0 || error == QNetworkReply::RemoteHostClosedError || error == QNetworkReply::TimeoutError
                       || error == QNetworkReply::OperationCanceledError
                       ? QStringLiteral("brokeOff")
                       : QStringLiteral("unreachable"));
            return;
        }
        QTimer::singleShot(m_failures ? 2000 * m_failures : 0, this, [this] { pump(); });
        emit changed();
        return;
    } else {
        m_failures = 0;
    }
    emit changed();
    pump();
}

// ---- Checking the whole file ---------------------------------------------------------

void PieceJob::verifyAll()
{
    if (m_worker.joinable() || m_phase == QLatin1String("checking")) return;
    m_saveTimer.stop();
    saveState();
    m_phase = QStringLiteral("checking");
    emit changed();
    const int gen = m_gen;
    m_worker = std::thread([this, gen] {
        QCryptographicHash whole(QCryptographicHash::Sha256), h(QCryptographicHash::Sha256);
        std::vector<char> buf(1 << 20);
        QList<qint64> bad;
        for (qint64 off = 0; off < m_size && !m_cancel; off += qint64(buf.size())) {
            const ssize_t n = ::pread(m_fd, buf.data(), size_t(std::min<qint64>(qint64(buf.size()), m_size - off)), off);
            if (n <= 0) {
                bad.append(off / kPiece);
                break;
            }
            whole.addData(QByteArrayView(buf.data(), n));
            for (ssize_t p = 0; p < n; p += kPiece) {
                const qint64 i = (off + p) / kPiece;
                h.reset();
                h.addData(QByteArrayView(buf.data() + p, std::min<qint64>(kPiece, n - p)));
                if (std::memcmp(h.resultView().constData(), m_list.constData() + m_head + i * 16, 16) != 0) bad.append(i);
            }
        }
        const bool ok = !m_cancel && whole.result() == m_sha;
        QMetaObject::invokeMethod(this, [this, ok, bad, gen] { if (gen == m_gen) verified(ok, bad); }, Qt::QueuedConnection);
    });
}

void PieceJob::verified(bool whole, const QList<qint64> &bad)
{
    if (m_worker.joinable()) m_worker.join();
    if (m_cancel || !m_running) return;
    if (whole && bad.isEmpty()) {
        // The zeros after the part listed (a /usr partition's end), as holes:
        // the file is now byte for byte what the .xz holds
        if (m_total > m_size && ::ftruncate(m_fd, m_total) != 0) {
            finish(QStringLiteral("local"));
            return;
        }
        ::fdatasync(m_fd);
        m_phase = QStringLiteral("done");
        finish(QString());
        return;
    }
    // Pieces that aren't right on the disk (a restart at a bad moment):
    // downloaded again, once
    qWarning("zirah-updated: %s: %lld pieces aren't right after putting it together", qPrintable(m_name), qint64(bad.size()));
    if (bad.isEmpty() || ++m_verifyRounds > 1) {
        finish(QStringLiteral("mismatch"));
        return;
    }
    for (qint64 i : bad) m_state[i] = 0;
    planRuns();
    emit changed();
    pump();
}

void PieceJob::saveState()
{
    if (m_fd < 0 || m_state.isEmpty() || m_worker.joinable()) return;
    // The pieces first, then the note that they're there
    ::fdatasync(m_fd);
    QSaveFile sf(aux(".state"));
    if (sf.open(QIODevice::WriteOnly)) {
        sf.write(m_state);
        sf.commit();
    }
    QSaveFile mf(aux(".meta"));
    if (mf.open(QIODevice::WriteOnly)) {
        mf.write(QJsonDocument(QJsonObject{{"sha", QString::fromLatin1(m_sha.toHex())}, {"compared", m_compared}, {"fetched", double(m_fetched)}})
                     .toJson(QJsonDocument::Compact));
        mf.commit();
    }
}

void PieceJob::finish(const QString &result)
{
    if (!m_running) return;
    const QList<Request *> active = m_active;
    m_active.clear();
    for (Request *r : active) {
        r->reply->disconnect(this);
        r->reply->abort();
        r->reply->deleteLater();
        delete r;
    }
    m_queue.clear();
    m_saveTimer.stop();
    saveState();
    m_running = false;
    emit finished(result);
}
