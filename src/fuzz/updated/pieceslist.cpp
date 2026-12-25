// fuzz-updated-pieces-list: the update service's reader of a piece list
// (src/updated/pieces.cpp, PieceJob::load: scripts/pieces.py's .pieces file,
// a smaller update's list of the 4 KiB pieces of /usr, the start file or an
// add-on), as zirah-updated (root) runs it. The service checks each list
// against the doubly signed SHA256SUMS before reading it, so this is a
// signed file's reader, fuzzed because it's cheap. The bytes are the list;
// the SHA-256 it's asked to be for is the one it says (the service's comes
// from SHA256SUMS), so it gets past that check. Then it's read again as a
// download carried on after a restart (its .state and .meta beside it, made
// from the input too), and the progress strip is drawn from it.
#include "scratch.h"
#include "updated/pieces.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>

#include <cstddef>
#include <cstdint>
#include <cstdlib>

namespace {
QString g_dir;
const QString kName = QStringLiteral("zirah_9.9.9.efi");

void quiet(QtMsgType t, const QMessageLogContext &, const QString &)
{
    if (t == QtFatalMsg) std::abort();
}

bool put(const QString &path, const QByteArray &data)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    return f.write(data) == data.size();
}

// The SHA-256 the list says it's for, as SHA256SUMS would have it
QString claimed(const QByteArray &list)
{
    const int format = list.size() > 8 ? quint8(list[8]) : 0;
    const int head = format == 1 ? 56 : format == 2 ? 64 : 0;
    if (!head || list.size() < head) return QStringLiteral("00");
    return QString::fromLatin1(list.mid(head - 32, 32).toHex());
}

void look(const PieceJob &job)
{
    (void)job.size();
    (void)job.total();
    (void)job.fromThis();
    (void)job.fromSecond();
    (void)job.toDownload();
    (void)job.comparePct();
    for (int cells : {1, 7, 384, 5000}) {
        const QByteArray m = job.map(cells);
        if (!m.isEmpty() && m.size() != cells) __builtin_trap();
    }
}
}   // namespace

extern "C" int LLVMFuzzerInitialize(int *, char ***)
{
    static int argc = 1;
    static char name[] = "fuzz-updated-pieces-list";
    static char *argv[] = {name, nullptr};
    new QCoreApplication(argc, argv);   // (never deleted, as Qt is torn down at exit)
    qInstallMessageHandler(quiet);
    // (in memory when it can be: the list is written for every input)
    g_dir = fuzzscratch::make(QStringLiteral("zirah-fuzz-pieces-list"));
    if (g_dir.isEmpty() || !QDir().mkpath(g_dir + QStringLiteral("/lists"))) std::abort();
    std::atexit([] { QDir(g_dir).removeRecursively(); });
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    const QByteArray list(reinterpret_cast<const char *>(data), qsizetype(size));
    const QString dir = g_dir;
    const QString lists = dir + QStringLiteral("/lists/") + kName;
    QFile::remove(dir + QLatin1Char('/') + kName);
    QFile::remove(lists + QStringLiteral(".state"));
    QFile::remove(lists + QStringLiteral(".meta"));
    if (!put(lists + QStringLiteral(".pieces"), list)) return 0;
    const QString sha = claimed(list);

    // A list for another file: refused
    {
        PieceJob job(nullptr, dir, kName, QStringLiteral("https://updates.invalid/") + kName);
        if (job.load(QStringLiteral("ff") + sha.mid(2)) && sha.mid(0, 2) != QLatin1String("ff")) __builtin_trap();
    }
    qint64 pieces = 0;
    {
        PieceJob job(nullptr, dir, kName, QStringLiteral("https://updates.invalid/") + kName);
        if (!job.load(sha)) return 0;
        if (job.size() <= 0 || job.total() < job.size()) __builtin_trap();
        pieces = (job.size() + 4095) / 4096;
        look(job);
    }
    // Carried on: what was done before, from the input's own bytes (any
    // letters, as a damaged .state could have), the file at its full size
    // the second time round (put together before, its zeros added)
    QByteArray state(pieces, '\0');
    static const char kinds[] = {0, 'a', 'b', 'd', 'x'};
    for (qint64 i = 0; i < pieces; ++i) state[i] = kinds[quint8(list[qsizetype(i % list.size())]) % 5];
    put(lists + QStringLiteral(".state"), state);
    put(lists + QStringLiteral(".meta"), QJsonDocument(QJsonObject{{"sha", sha}, {"compared", true}, {"fetched", double(size)}}).toJson());
    for (int round = 0; round < 2; ++round) {
        PieceJob job(nullptr, dir, kName, QStringLiteral("https://updates.invalid/") + kName);
        if (!job.load(sha)) __builtin_trap();   // (it was a list a moment ago)
        look(job);
        if (round == 0 && job.total() > job.size() && job.total() - job.size() < (qint64(1) << 26)) {
            QFile f(job.path());
            if (f.open(QIODevice::ReadWrite)) f.resize(job.total());
        }
    }
    return 0;
}
