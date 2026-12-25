// fuzz-updated-pieces-fetch: what the update service does with an update
// server's answers to its byte-range requests (src/updated/pieces.cpp,
// PieceJob: readReply, replyDone, planRuns, pump, verifyAll, verified), the
// one part of a smaller update that takes the server's bytes before anything
// is checked (each 4 KiB piece against its fingerprint, then the whole file
// against its SHA-256). zirah-updated runs it as root.
//
// The input: a few bytes that make the file and its piece list (as
// scripts/pieces.py writes them, so the list is a good one, as the doubly
// signed SHA256SUMS makes sure), then a script for the server: for each
// request, what it answers (206, 200, 404, 416, 500, nothing), with what
// (the right bytes, cut short, with more after them, or bytes of the input)
// and in how many parts. A fake network (QNetworkAccessManager::createRequest)
// plays it; no request leaves the program. A job that says the file is done
// must have it byte for byte.
#include "scratch.h"
#include "updated/pieces.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QThread>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
constexpr qint64 kPiece = 4096;

struct Script {
    const uint8_t *p = nullptr;
    size_t n = 0, at = 0;
    bool empty() const { return at >= n; }
    uint8_t byte() { return at < n ? p[at++] : 0; }
    QByteArray bytes(size_t k)
    {
        k = std::min(k, n - std::min(at, n));
        const QByteArray b(reinterpret_cast<const char *>(p + at), qsizetype(k));
        at += k;
        return b;
    }
};

Script g_script;
QByteArray g_file;        // the file as the server has it
bool g_redirect = false;  // the server sends the requests on to a signed address
int g_inFlight = 0, g_signed = 0, g_requests = 0;
quint64 g_activity = 0;   // anything that happened: requests, parts of answers
const QString kBase = QStringLiteral("https://updates.invalid/zirah_9.9.9.usr-x86-64.raw");

void quiet(QtMsgType t, const QMessageLogContext &, const QString &)
{
    if (t == QtFatalMsg) std::abort();
}

class FakeReply : public QNetworkReply
{
public:
    FakeReply(const QNetworkRequest &req, QObject *parent) : QNetworkReply(parent)
    {
        setRequest(req);
        setOperation(QNetworkAccessManager::GetOperation);
        // Where it came from in the end (after GitHub's redirect)
        QUrl url = req.url();
        if (g_redirect && url == QUrl(kBase)) url = QUrl(QStringLiteral("https://objects.invalid/signed/%1").arg(++g_signed));
        setUrl(url);
        QIODevice::open(QIODevice::ReadOnly | QIODevice::Unbuffered);
        ++g_inFlight;
        ++g_requests;
        ++g_activity;
        plan(req);
        QMetaObject::invokeMethod(this, [this] { step(); }, Qt::QueuedConnection);
    }
    ~FakeReply() override
    {
        if (!m_done) --g_inFlight;
    }
    void abort() override
    {
        if (m_done) return;
        m_done = true;
        --g_inFlight;
        setError(OperationCanceledError, QStringLiteral("Operation canceled"));
        setFinished(true);
    }
    bool isSequential() const override { return true; }
    qint64 bytesAvailable() const override { return m_buf.size() - m_pos + QNetworkReply::bytesAvailable(); }

protected:
    qint64 readData(char *data, qint64 max) override
    {
        const qint64 n = std::min<qint64>(max, m_buf.size() - m_pos);
        if (n <= 0) return 0;
        std::memcpy(data, m_buf.constData() + m_pos, size_t(n));
        m_pos += n;
        return n;
    }

private:
    void plan(const QNetworkRequest &req)
    {
        // Out of script: nobody answers
        const uint8_t op = g_script.empty() ? 7 : g_script.byte();
        static const int statuses[] = {206, 206, 206, 200, 404, 416, 500, 0};
        const int status = statuses[op & 7];
        qint64 from = 0, to = -1;
        const QByteArray range = req.rawHeader("Range");
        if (range.startsWith("bytes=")) {
            const QList<QByteArray> ft = range.mid(6).split('-');
            if (ft.size() == 2) {
                from = ft[0].toLongLong();
                to = ft[1].toLongLong();
            }
        }
        QByteArray body;
        if (status == 206) body = g_file.mid(from, std::max<qint64>(0, to - from + 1));
        else if (status == 200) body = g_file;
        else if (status != 0) body = "<html>No</html>";
        switch ((op >> 3) & 3) {
        case 1: body.truncate(body.isEmpty() ? 0 : qsizetype(g_script.byte() * 97 % body.size())); break;
        case 2: body += g_script.bytes(g_script.byte()); break;
        case 3: if (status == 206 || status == 200) body = g_script.bytes(size_t(g_script.byte()) * 17); break;
        default: break;
        }
        if (status) setAttribute(QNetworkRequest::HttpStatusCodeAttribute, status);
        if (status == 404) m_err = ContentNotFoundError;
        else if (status == 416) m_err = UnknownContentError;
        else if (status == 500) m_err = InternalServerError;
        else if (status == 0) m_err = (op & 0x80) ? TimeoutError : ConnectionRefusedError;
        else if (op & 0x80) m_err = RemoteHostClosedError;   // broke off at the end
        // In 1 to 4 parts
        const int parts = 1 + ((op >> 5) & 3);
        qsizetype at = 0;
        for (int i = 1; i < parts; ++i) {
            const qsizetype cut = std::min<qsizetype>(body.size(), at + qsizetype(g_script.byte()) * body.size() / 256);
            m_parts << body.mid(at, cut - at);
            at = cut;
        }
        m_parts << body.mid(at);
    }
    void step()
    {
        if (m_done) return;
        ++g_activity;
        if (m_next < m_parts.size()) {
            m_buf += m_parts[m_next++];
            if (!m_buf.isEmpty()) emit readyRead();
            QMetaObject::invokeMethod(this, [this] { step(); }, Qt::QueuedConnection);
            return;
        }
        m_done = true;
        --g_inFlight;
        if (m_err != NoError) {
            setError(m_err, QStringLiteral("fake"));
            emit errorOccurred(m_err);
        }
        setFinished(true);
        emit finished();
    }

    QList<QByteArray> m_parts;
    int m_next = 0;
    bool m_done = false;
    QByteArray m_buf;
    qint64 m_pos = 0;
    NetworkError m_err = NoError;
};

class FakeNet : public QNetworkAccessManager
{
protected:
    QNetworkReply *createRequest(Operation, const QNetworkRequest &req, QIODevice *) override { return new FakeReply(req, this); }
};

QString g_dir;
FakeNet *g_net = nullptr;

void le32(QByteArray &b, quint32 v) { for (int i = 0; i < 4; ++i) b.append(char(v >> (8 * i))); }
void le64(QByteArray &b, quint64 v) { for (int i = 0; i < 8; ++i) b.append(char(v >> (8 * i))); }
QByteArray fp(const QByteArray &piece) { return QCryptographicHash::hash(piece, QCryptographicHash::Sha256).left(16); }

bool put(const QString &path, const QByteArray &data)
{
    QFile f(path);
    return f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write(data) == data.size();
}
}   // namespace

extern "C" int LLVMFuzzerInitialize(int *, char ***)
{
    static int argc = 1;
    static char name[] = "fuzz-updated-pieces-fetch";
    static char *argv[] = {name, nullptr};
    // (never deleted: Qt's network parts, gone at exit by then, still hear of its end)
    new QCoreApplication(argc, argv);
    qInstallMessageHandler(quiet);
    g_dir = fuzzscratch::make(QStringLiteral("zirah-fuzz-pieces-fetch"));
    if (g_dir.isEmpty() || !QDir().mkpath(g_dir + QStringLiteral("/stage/lists"))) std::abort();
    g_net = new FakeNet;
    // (both before the application goes: Qt's network parts don't outlive it)
    std::atexit([] {
        delete g_net;
        QDir(g_dir).removeRecursively();
    });
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size < 6) return 0;
    g_script = Script{data, size, 6};
    const uint8_t flags = data[0];
    const bool wholeAllowed = flags & 1, sources = flags & 2, zeros = flags & 8, resume = flags & 16, damaged = flags & 32, wrongFp = flags & 64;
    g_redirect = flags & 4;
    g_inFlight = 0;
    g_signed = 0;
    g_requests = 0;
    // The file: 1 to 24 pieces, the last one 16 to 4,096 bytes; a piece's
    // bytes all one value, so some pieces can be alike (step 0: all of them)
    const qint64 pieces = 1 + data[1] % 24;
    const qint64 last = data[2] == 0 ? kPiece : data[2] * 16;
    const qint64 fileSize = (pieces - 1) * kPiece + last;
    const qint64 total = zeros ? fileSize + 2 * kPiece : fileSize;
    g_file = QByteArray(fileSize, '\0');
    for (qint64 i = 0; i < pieces; ++i)
        std::memset(g_file.data() + i * kPiece, (data[3] + i * data[4]) & 0xff, size_t(std::min(kPiece, fileSize - i * kPiece)));
    // Its list (scripts/pieces.py)
    const QByteArray sha = QCryptographicHash::hash(g_file, QCryptographicHash::Sha256);
    QByteArray list("FXPIECES");
    list.append(char(zeros ? 2 : 1)).append(char(16)).append(2, '\0');
    le32(list, quint32(kPiece));
    le64(list, quint64(fileSize));
    if (zeros) le64(list, quint64(total));
    list += sha;
    for (qint64 i = 0; i < pieces; ++i) {
        QByteArray f = fp(g_file.mid(i * kPiece, kPiece));
        if (wrongFp && i == pieces / 2) f[0] = char(f[0] ^ 1);   // (the server's file isn't the listed one there)
        list += f;
    }

    const QString dir = g_dir + QStringLiteral("/stage");
    const QString name = QStringLiteral("zirah_9.9.9.usr-x86-64.raw");
    const QString lists = dir + QStringLiteral("/lists/") + name;
    QFile::remove(dir + QLatin1Char('/') + name);
    QFile::remove(lists + QStringLiteral(".state"));
    QFile::remove(lists + QStringLiteral(".meta"));
    if (!put(lists + QStringLiteral(".pieces"), list)) return 0;
    // Carrying on after a restart: some pieces there already (or damaged)
    if (resume) {
        QByteArray state(pieces, '\0'), have(fileSize, '\0');
        for (qint64 i = 0; i < pieces; ++i) {
            if (!((data[5] >> (i % 8)) & 1)) continue;
            state[i] = 'd';
            std::memcpy(have.data() + i * kPiece, g_file.constData() + i * kPiece, size_t(std::min(kPiece, fileSize - i * kPiece)));
        }
        if (damaged) have[0] = char(have[0] ^ 0x5a);
        put(dir + QLatin1Char('/') + name, have);
        put(lists + QStringLiteral(".state"), state);
        put(lists + QStringLiteral(".meta"), QJsonDocument(QJsonObject{{"sha", QString::fromLatin1(sha.toHex())}, {"compared", true}, {"fetched", 0}}).toJson());
    }
    // What this computer has: a copy with every other piece of the new one, out of place
    QList<PieceJob::Source> srcs;
    if (sources) {
        QByteArray older;
        for (qint64 i = pieces - 1; i >= 0; i -= 2) older += g_file.mid(i * kPiece, kPiece).leftJustified(kPiece, '\x01');
        older += QByteArray(kPiece, '\x02');
        put(g_dir + QStringLiteral("/older"), older);
        srcs << PieceJob::Source{g_dir + QStringLiteral("/older"), -1, 'a'}
             << PieceJob::Source{g_dir + QStringLiteral("/older"), kPiece + 100, 'b'}
             << PieceJob::Source{g_dir + QStringLiteral("/missing"), -1, 'b'};
    }

    QString result;
    bool finished = false;
    {
        PieceJob job(g_net, dir, name, kBase);
        if (!job.load(QString::fromLatin1(sha.toHex()))) __builtin_trap();   // (a good list)
        job.setSources(srcs);
        job.setWholeAllowed(wholeAllowed);
        QObject::connect(&job, &PieceJob::finished, &job, [&](const QString &r) {
            finished = true;
            result = r;
        });
        job.start();
        // Until it's done, or it waits for a timer (a broken-off request is
        // asked again 2 s later: enough for one input), or runs too long
        int idle = 0;
        for (int round = 0; round < 20000 && !finished; ++round) {
            const quint64 before = g_activity;
            QCoreApplication::processEvents();
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            if (finished) break;
            const QString phase = job.phase();
            if (phase == QLatin1String("comparing") || phase == QLatin1String("checking")) {
                // (a thread of its own reads the files)
                QThread::yieldCurrentThread();
                idle = 0;
                continue;
            }
            idle = (g_activity == before && g_inFlight == 0) ? idle + 1 : 0;
            if (idle >= 3) break;
        }
        if (finished && result.isEmpty()) {
            // Done: byte for byte the server's file (and the zeros after it)
            QFile f(job.path());
            if (!f.open(QIODevice::ReadOnly) || f.size() != total) __builtin_trap();
            const QByteArray got = f.readAll();
            if (got.left(fileSize) != g_file || got.mid(fileSize).count('\0') != total - fileSize) __builtin_trap();
            if (job.fetched() < 0 || job.toDownload() < job.fetched()) __builtin_trap();
        }
        (void)job.map(384);
        // ZIRAH_FUZZ_SAY=1: how each input ended (to see that the seeds reach every end)
        static const bool say = qEnvironmentVariableIsSet("ZIRAH_FUZZ_SAY");
        if (say)
            std::fprintf(stderr, "==fetch== %s phase %s, %lld of %lld bytes downloaded, %d requests\n",
                         finished ? (result.isEmpty() ? "done" : qPrintable(result)) : "waiting", qPrintable(job.phase()), job.fetched(),
                         job.toDownload(), g_requests);
        job.stop();
    }
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    return 0;
}
