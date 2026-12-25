// Smaller updates (docs/design.md, "Smaller updates"): an update whose
// channel offers piece lists (scripts/pieces.py) is put together in
// /var/lib/zirah-updated/staging/VERSION/ (the data partition) from what
// this computer already has and byte ranges of the plain files, then
// systemd-sysupdate writes the spare copy and the start file from there, as
// from a download (transfer files copied into /run/zirah-updated/local.d
// with that folder as their source). What doesn't check out, a server that
// doesn't answer byte ranges, or too little room on the disk: the whole
// update is downloaded as before.
#include "updated.h"
#include "fetch.h"
#include "pieces.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QTimer>
#include <QVersionNumber>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <memory>

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

namespace {
const QString kStaging = QStringLiteral("/var/lib/zirah-updated/staging");
const QString kLocalDefs = QStringLiteral("/run/zirah-updated/local.d");
constexpr int kMapCells = 384;   // the pieces strip on Control Panel › Updates (64 × 6)

QString archName()
{
#if defined(Q_PROCESSOR_ARM_64)
    return QStringLiteral("arm64");
#else
    return QStringLiteral("x86-64");
#endif
}

qint64 now() { return QDateTime::currentSecsSinceEpoch(); }

// How much of a /usr partition its erofs uses (the superblock at 1024:
// magic E0F5E1E2, block size as a shift at 12, blocks at 36); -1 when it isn't one
qint64 erofsSize(const QString &dev)
{
    const int fd = ::open(QFile::encodeName(dev).constData(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    unsigned char sb[128];
    const ssize_t n = ::pread(fd, sb, sizeof sb, 1024);
    ::close(fd);
    if (n != ssize_t(sizeof sb)) return -1;
    const quint32 magic = quint32(sb[0]) | quint32(sb[1]) << 8 | quint32(sb[2]) << 16 | quint32(sb[3]) << 24;
    if (magic != 0xE0F5E1E2u || sb[12] < 9 || sb[12] > 16) return -1;
    const quint64 blocks = quint64(sb[36]) | quint64(sb[37]) << 8 | quint64(sb[38]) << 16 | quint64(sb[39]) << 24;
    return qint64(blocks << sb[12]);
}

qint64 freeBytes(const QString &dir)
{
    struct statvfs v{};
    if (::statvfs(QFile::encodeName(dir).constData(), &v) != 0) return 0;
    return qint64(v.f_bavail) * qint64(v.f_frsize);
}

qint64 allocated(const QString &path)
{
    struct stat st{};
    return ::stat(QFile::encodeName(path).constData(), &st) == 0 ? qint64(st.st_blocks) * 512 : 0;
}

QString shaOfFile(const QString &path)
{
    QFile f(path);
    QCryptographicHash h(QCryptographicHash::Sha256);
    if (!f.open(QIODevice::ReadOnly) || !h.addData(&f)) return {};
    return QString::fromLatin1(h.result().toHex());
}
}   // namespace

QString Updates::stageDir(const QString &version) const { return kStaging + QLatin1Char('/') + version; }

// The channel's verified SHA256SUMS, kept by fetchListed()
void Updates::noteSums(const QByteArray &list)
{
    m_sums.clear();
    for (const QByteArray &line : list.split('\n')) {
        const QList<QByteArray> f = line.simplified().split(' ');
        if (f.size() != 2 || f[0].size() != 64) continue;
        QByteArray name = f[1];
        if (name.startsWith('*')) name.remove(0, 1);
        m_sums.insert(QString::fromUtf8(name), QString::fromLatin1(f[0]).toLower());
    }
}

// What each version costs to download (zirah-sizes.json, made by
// scripts/pieces.py when the channel is published): shown before
// downloading, also while the computer waits on a metered connection
void Updates::fetchSizes()
{
    fetchListed({QStringLiteral("zirah-sizes.json")}, [this](const QString &, const QByteArray &body) {
        const QJsonObject o = QJsonDocument::fromJson(body).object();
        if (o.value(QLatin1String("format")).toInt() != 1) return;
        m_state[QStringLiteral("sizes")] = o;
        save();
        emit Changed();
    });
}

// "download": what it costs from the running version, when the channel says;
// "whole": the whole download
QJsonObject Updates::sizeEstimate(const QString &version) const
{
    QJsonObject out;
    if (version.isEmpty()) return out;
    const QJsonObject v = m_state.value(QLatin1String("sizes")).toObject().value(QLatin1String("zirah")).toObject().value(version).toObject();
    const double whole = v.value(QLatin1String("whole")).toDouble();
    if (whole > 0) out[QStringLiteral("whole")] = whole;
    // (never more than the whole download: pieces cost more than a small .xz)
    const QJsonValue from = v.value(QLatin1String("from")).toObject().value(m_current);
    if (from.isDouble() && !m_state.value(QLatin1String("wholeOnly")).toObject().contains(version))
        out[QStringLiteral("download")] = whole > 0 ? std::min(from.toDouble(), whole) : from.toDouble();
    // The add-ons this computer has, the same way
    QJsonArray addons;
    const QJsonObject sizes = m_state.value(QLatin1String("sizes")).toObject().value(QLatin1String("addons")).toObject();
    for (const QString &name : installedAddons()) {
        const QJsonObject a = sizes.value(name).toObject().value(version).toObject();
        QJsonObject e{{"name", name}};
        if (a.contains(QLatin1String("whole"))) e[QStringLiteral("whole")] = a.value(QLatin1String("whole"));
        // (from the add-on this computer has for the running version)
        const QJsonValue af = a.value(QLatin1String("from")).toObject().value(m_current);
        const double aw = a.value(QLatin1String("whole")).toDouble();
        if (af.isDouble()) e[QStringLiteral("download")] = aw > 0 ? std::min(af.toDouble(), aw) : af.toDouble();
        addons.append(e);
    }
    out[QStringLiteral("addons")] = addons;
    return out;
}

// Whether pieces are worth it: what the channel says they cost from FROM, against
// the whole download (a small add-on's .xz can be smaller than its list and
// pieces). Not known: try the pieces.
bool Updates::piecesWorth(const QString &addon, const QString &version, const QString &from) const
{
    const QJsonObject sizes = m_state.value(QLatin1String("sizes")).toObject();
    const QJsonObject v = (addon.isEmpty() ? sizes.value(QLatin1String("zirah")).toObject()
                                           : sizes.value(QLatin1String("addons")).toObject().value(addon).toObject()).value(version).toObject();
    const QJsonValue cost = v.value(QLatin1String("from")).toObject().value(from);
    const double whole = v.value(QLatin1String("whole")).toDouble();
    return !cost.isDouble() || whole <= 0 || cost.toDouble() < whole;
}

// ---- Zirah itself -----------------------------------------------------------------------

bool Updates::startPieces(const QString &version)
{
    // Pieces from this computer that didn't check out before: this time
    // everything comes from the server (still checked piece by piece)
    const QJsonObject wholeOnly = m_state.value(QLatin1String("wholeOnly")).toObject();
    const bool fresh = wholeOnly.contains(version);
    m_fallback = fresh ? wholeOnly.value(version).toString() : QString();
    const QString v = QRegularExpression::escape(version), a = QRegularExpression::escape(archName());
    const QRegularExpression usrRe(QStringLiteral("^zirah_%1\\.usr-%2\\.[0-9a-fA-F-]+\\.raw$").arg(v, a));
    const QRegularExpression verRe(QStringLiteral("^zirah_%1\\.usr-%2-verity\\.[0-9a-fA-F-]+\\.raw\\.xz$").arg(v, a));
    const QRegularExpression sigRe(QStringLiteral("^zirah_%1\\.usr-%2-verity-sig\\.[0-9a-fA-F-]+\\.raw\\.xz$").arg(v, a));
    QString usr, verity, sig;
    for (auto it = m_sums.cbegin(); it != m_sums.cend(); ++it) {
        if (usrRe.match(it.key()).hasMatch() && m_sums.contains(it.key() + QStringLiteral(".pieces"))) usr = it.key();
        else if (verRe.match(it.key()).hasMatch()) verity = it.key();
        else if (sigRe.match(it.key()).hasMatch()) sig = it.key();
    }
    const QString efi = QStringLiteral("zirah_%1.efi").arg(version);
    // Every update is put together here, never downloaded by systemd-sysupdate
    // itself: /usr comes plain only from the version after the stepping stone
    // on (scripts/release.conf), and stops at its last piece that isn't zeros,
    // which only the pieces here add back
    if (usr.isEmpty() || verity.isEmpty() || sig.isEmpty() || !m_sums.contains(efi) || !m_sums.contains(efi + QStringLiteral(".pieces")))
        return false;   // (not all its files in the channel's list yet)

    // Older versions' folders go (an update that was overtaken)
    for (const QString &d : QDir(kStaging).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        if (d != version) QDir(kStaging + QLatin1Char('/') + d).removeRecursively();
    m_pc = Pieced{};
    m_pc.version = version;
    m_pc.dir = stageDir(version);
    m_pc.usr = usr;
    m_pc.efi = efi;
    m_pc.resumed = QFileInfo::exists(m_pc.dir + QStringLiteral("/lists/") + usr + QStringLiteral(".state"));
    m_pc.fresh = fresh;
    m_pc.whole = {usr + QStringLiteral(".pieces"), efi + QStringLiteral(".pieces"), verity, sig};
    m_pc.step = QStringLiteral("lists");
    m_pieced = true;
    QDir().mkpath(m_pc.dir + QStringLiteral("/lists"));   // (lists and state: PieceJob::aux)
    // Only what systemd-sysupdate is to read stays beside them (its patterns
    // would take a zirah_V.efi.pieces for the start file)
    for (const QString &f : QDir(m_pc.dir).entryList({QStringLiteral("*.pieces"), QStringLiteral("*.state"), QStringLiteral("*.meta")}, QDir::Files))
        QFile::remove(m_pc.dir + QLatin1Char('/') + f);
    QFile::setPermissions(kStaging, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    qInfo("zirah-updated: Zirah %s in pieces%s%s", qPrintable(version), m_pc.resumed ? " (carrying on)" : "",
          fresh ? " (all from the server)" : "");
    fetchWholeFiles(0);
    emit Changed();
    return true;
}

// The files that come whole (the piece lists, the verity data and its
// signature), one after the other; each checked against SHA256SUMS
void Updates::fetchWholeFiles(int i)
{
    if (!m_pieced) return;
    if (i >= m_pc.whole.size()) {
        piecesJobs();
        return;
    }
    const QString name = m_pc.whole[i], want = m_sums.value(name);
    const QString dest = m_pc.dir + (name.endsWith(QLatin1String(".pieces")) ? QStringLiteral("/lists/") : QStringLiteral("/")) + name;
    if (QFileInfo::exists(dest) && shaOfFile(dest) == want) {
        fetchWholeFiles(i + 1);
        return;
    }
    QNetworkRequest req{QUrl(sourceUrl() + name)};
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(60 * 1000);
    QNetworkReply *r = m_net.get(req);
    const QString version = m_pc.version;
    connect(r, &QNetworkReply::downloadProgress, this, [this](qint64 got, qint64) {
        m_pc.wholeNow = got;
        noteProgress();
    });
    connect(r, &QNetworkReply::finished, this, [this, r, i, name, dest, want, version] {
        r->deleteLater();
        if (!m_pieced || m_pc.version != version) return;
        m_pc.wholeNow = 0;
        const QByteArray body = r->readAll();
        if (r->error() != QNetworkReply::NoError) {
            piecesFailed(r->error() == QNetworkReply::ConnectionRefusedError || r->error() == QNetworkReply::HostNotFoundError
                             ? QStringLiteral("unreachable") : QStringLiteral("brokeOff"));
            return;
        }
        if (QString::fromLatin1(QCryptographicHash::hash(body, QCryptographicHash::Sha256).toHex()) != want) {
            qWarning("zirah-updated: %s doesn't match SHA256SUMS", qPrintable(name));
            piecesFailed(QStringLiteral("mismatch"));
            return;
        }
        QSaveFile f(dest);
        if (!f.open(QIODevice::WriteOnly) || f.write(body) != body.size() || !f.commit()) {
            piecesFailed(QStringLiteral("local"));
            return;
        }
        m_pc.wholeBytes += body.size();
        m_pc.fetchedBefore += body.size();
        fetchWholeFiles(i + 1);
    });
}

// Both copies of Zirah (the running one first), as far as their erofs goes
QList<PieceJob::Source> Updates::usrSources() const
{
    QList<PieceJob::Source> out;
    for (int pass = 0; pass < 2; ++pass) {
        for (const Slot &s : m_slots) {
            if (s.version.isEmpty() || (pass == 0) != (s.version == m_current)) continue;
            PieceJob::Source src;
            src.path = s.path;
            src.length = erofsSize(s.path);
            src.kind = pass == 0 ? 'a' : 'b';
            if (src.length > 0) out << src;
        }
    }
    return out;
}

// The start files on the ESP (the running version's first)
QList<PieceJob::Source> Updates::ukiSources() const
{
    QList<PieceJob::Source> out;
    const QString dir = espLinux();
    for (int pass = 0; pass < 2; ++pass)
        for (const Entry &e : m_entries)
            if ((pass == 0) == (e.version == m_current)) out << PieceJob::Source{dir + QLatin1Char('/') + e.file, -1, pass == 0 ? 'a' : 'b'};
    return out;
}

void Updates::piecesJobs()
{
    auto *uki = new PieceJob(&m_net, m_pc.dir, m_pc.efi, sourceUrl() + m_pc.efi, this);
    auto *usr = new PieceJob(&m_net, m_pc.dir, m_pc.usr, sourceUrl() + m_pc.usr, this);
    if (!uki->load(m_sums.value(m_pc.efi)) || !usr->load(m_sums.value(m_pc.usr))) {
        // (the lists don't describe the files SHA256SUMS names)
        qWarning("zirah-updated: %s's piece lists don't match SHA256SUMS", qPrintable(m_pc.version));
        delete uki;
        delete usr;
        piecesFailed(QStringLiteral("mismatch"));
        return;
    }
    // Room for both files on the data partition, and some to spare
    const qint64 need = uki->size() + usr->size() - allocated(uki->path()) - allocated(usr->path()) + 256LL * 1024 * 1024;
    if (freeBytes(m_pc.dir) < need) {
        qWarning("zirah-updated: %lld MB free for putting %s together, %lld MB needed", freeBytes(m_pc.dir) >> 20, qPrintable(m_pc.version), need >> 20);
        delete uki;
        delete usr;
        m_pc.need = need;
        piecesFailed(QStringLiteral("space"));
        return;
    }
    rescan();
    // (a server that sends the whole file for a byte range: taken whole)
    uki->setWholeAllowed(true);
    usr->setWholeAllowed(true);
    if (!m_pc.fresh) {
        uki->setSources(ukiSources());
        usr->setSources(usrSources());
    }
    m_pc.jobs = {uki, usr};
    for (PieceJob *j : m_pc.jobs) {
        connect(j, &PieceJob::changed, this, [this] { noteProgress(); });
        connect(j, &PieceJob::finished, this, [this, j](const QString &result) { pieceJobDone(j, result); });
    }
    // Both at once: /usr is compared (the disk) while the start file's pieces
    // come (the network); how much there is to download is known once /usr is
    m_pc.step = QStringLiteral("comparing");
    uki->start();
    usr->start();
    emit Changed();
}

void Updates::pieceJobDone(PieceJob *job, const QString &result)
{
    if (!m_pieced || !m_pc.jobs.contains(job)) return;
    if (!result.isEmpty()) {
        piecesFailed(result);
        return;
    }
    for (PieceJob *j : m_pc.jobs)
        if (j->phase() != QLatin1String("done")) return;   // (the other one is still at it)
    // All there and checked: systemd-sysupdate writes the spare copy and the
    // start file from the folder
    m_pc.step = QStringLiteral("writing");
    m_progress = 100;
    emit Changed();
    launchLocalSysupdate(m_pc.version);
}

void Updates::noteProgress()
{
    if (m_pieced && m_pc.step != QLatin1String("lists")) {
        qint64 fetched = m_pc.fetchedBefore, total = m_pc.fetchedBefore;
        bool comparing = false;
        for (PieceJob *j : m_pc.jobs) {
            fetched += j->fetched();
            total += j->toDownload();
            if (j->phase() == QLatin1String("comparing") || j->phase().isEmpty()) comparing = true;
        }
        if (m_pc.step != QLatin1String("writing")) m_pc.step = comparing ? QStringLiteral("comparing") : QStringLiteral("downloading");
        if (!comparing && total > 0 && m_pc.step == QLatin1String("downloading")) m_progress = uint(std::min<qint64>(99, fetched * 100 / total));
    }
    if (!m_progressTimer.isActive()) m_progressTimer.start(400);
}

void Updates::stopPieces()
{
    if (!m_pieced) return;
    for (PieceJob *j : m_pc.jobs) {
        j->disconnect(this);
        j->stop();
        j->deleteLater();
    }
    m_pc.jobs.clear();
    m_pieced = false;
}

void Updates::piecesFailed(const QString &why)
{
    const QString version = m_pc.version;
    const bool fresh = m_pc.fresh;
    const qint64 need = m_pc.need;
    qWarning("zirah-updated: Zirah %s in pieces: %s", qPrintable(version), qPrintable(why));
    stopPieces();
    if (why == QLatin1String("brokeOff") || why == QLatin1String("unreachable")) {
        // Kept for next time: it carries on where it stopped
        m_downloading = version;
        finishDownload(1, why == QLatin1String("unreachable") ? QStringLiteral("Connection refused") : QStringLiteral("Download truncated"));
        return;
    }
    QDir(stageDir(version)).removeRecursively();
    m_progress = 0;
    if ((why == QLatin1String("mismatch") || why == QLatin1String("noRanges")) && !fresh) {
        // Once more, everything from the server (no pieces from this computer)
        QJsonObject wo = m_state.value(QLatin1String("wholeOnly")).toObject();
        wo[version] = why;
        m_state[QStringLiteral("wholeOnly")] = wo;
        addHistory(version, QStringLiteral("whole"), QStringLiteral("The pieces didn't match, so Zirah downloaded the whole update."));
        save();
        emit Changed();
        if (startPieces(version)) return;
    }
    // Nothing more to try now; the next check tries again
    m_fallback.clear();
    m_phase = QStringLiteral("idle");
    m_downloading.clear();
    if (why == QLatin1String("space"))
        setError(QStringLiteral("Zirah %1 needs about %2 GB free on the disk to download. Make some room, and Zirah tries again.")
                     .arg(version, QString::number(double(need) / 1e9, 'f', 1)));
    else if (why == QLatin1String("mismatch"))
        setError(QStringLiteral("The download didn't match what Zirah signed, so it wasn't used. It tries again later."));
    else
        setError(QStringLiteral("Zirah %1 couldn't be put together on this computer (%2). It tries again later.").arg(version, why));
    emit Changed();
}

// systemd-sysupdate with transfer files whose source is the folder the pieces
// were put together in (copies of the ones in use, the channel's or
// /usr/lib's, under /run/zirah-updated)
bool Updates::writeLocalDefinitions(const QString &from, const QString &into, const QString &stage)
{
    QDir(into).removeRecursively();
    QDir().mkpath(into);
    // (/etc's copies, for another channel, are the ones in use)
    QDir src(from);
    const QString etcDir = QStringLiteral("/etc/") + QFileInfo(from).fileName();
    if (QDir(etcDir).entryList({QStringLiteral("*.transfer")}, QDir::Files).size() > 0) src = QDir(etcDir);
    int n = 0;
    for (const QString &name : src.entryList({QStringLiteral("*.transfer")}, QDir::Files)) {
        QFile in(src.filePath(name));
        if (!in.open(QIODevice::ReadOnly | QIODevice::Text)) continue;
        QString section, text;
        for (const QByteArray &raw : in.readAll().split('\n')) {
            const QString line = QString::fromUtf8(raw);
            const QString t = line.trimmed();
            if (t.startsWith(QLatin1Char('['))) section = t;
            if (section == QLatin1String("[Transfer]") && t.startsWith(QLatin1String("Verify="))) {
                // (checked here already: every file against the doubly signed list)
                text += QStringLiteral("Verify=no\n");
            } else if (section == QLatin1String("[Source]") && t.startsWith(QLatin1String("Type="))) {
                text += QStringLiteral("Type=regular-file\n");
            } else if (section == QLatin1String("[Source]") && t.startsWith(QLatin1String("Path="))) {
                text += QStringLiteral("Path=%1\n").arg(stage);
            } else if (section == QLatin1String("[Source]") && t.startsWith(QLatin1String("MatchPattern="))) {
                // The plain file put together here, or the .xz as downloaded
                QString p = t.mid(13).trimmed();
                if (p.endsWith(QLatin1String(".xz"))) p = p.left(p.size() - 3) + QLatin1Char(' ') + p;
                text += QStringLiteral("MatchPattern=%1\n").arg(p);
            } else {
                text += line + QLatin1Char('\n');
            }
        }
        QSaveFile out(into + QLatin1Char('/') + name);
        if (out.open(QIODevice::WriteOnly) && out.write(text.toUtf8()) > 0 && out.commit()) ++n;
    }
    return n > 0;
}

void Updates::launchLocalSysupdate(const QString &version)
{
    if (!writeLocalDefinitions(QStringLiteral("/usr/lib/sysupdate.d"), kLocalDefs, m_pc.dir)) {
        piecesFailed(QStringLiteral("local"));
        return;
    }
    m_proc = new QProcess(this);
    setSysupdate(m_proc, {QStringLiteral("--definitions=") + kLocalDefs, QStringLiteral("--no-pager"), QStringLiteral("update"), version});
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("NOTIFY_SOCKET"), QStringLiteral("/run/zirah-updated/notify"));
    m_proc->setProcessEnvironment(env);
    m_procErr.clear();
    connect(m_proc, &QProcess::readyReadStandardError, this, [this] {
        m_procErr += QString::fromUtf8(m_proc->readAllStandardError());
        if (m_procErr.size() > 20000) m_procErr = m_procErr.right(10000);
    });
    connect(m_proc, &QProcess::finished, this, [this](int code, QProcess::ExitStatus st) {
        finishDownload(st == QProcess::NormalExit ? code : -1, m_procErr);
    });
    m_proc->start();
}

// After systemd-sysupdate wrote a version put together from pieces: what it
// cost (for the page's "last four updates"), and the folder goes
void Updates::piecesWritten(const QString &version, bool ok)
{
    if (!m_pieced || m_pc.version != version) return;
    if (ok) {
        qint64 fetched = m_pc.fetchedBefore, a = 0, b = 0;
        for (PieceJob *j : m_pc.jobs) {
            fetched += j->fetched();
            a += j->fromThis();
            b += j->fromSecond();
        }
        noteDownloaded(version, fetched, QStringLiteral("pieces"));
        qInfo("zirah-updated: Zirah %s: %lld MB downloaded, %lld MB from this copy, %lld MB from the second copy", qPrintable(version),
              fetched >> 20, a >> 20, b >> 20);
        stopPieces();
        QDir(stageDir(version)).removeRecursively();
    } else {
        // (kept: the next try only writes it again)
        stopPieces();
    }
}

void Updates::noteDownloaded(const QString &version, qint64 bytes, const QString &mode)
{
    QJsonObject d = m_state.value(QLatin1String("downloads")).toObject();
    d[version] = QJsonObject{{"bytes", double(bytes)}, {"mode", mode}, {"time", double(now())},
                             {"whole", m_state.value(QLatin1String("info")).toObject().value(version).toObject().value(QLatin1String("size")).toDouble()}};
    // (the last eight)
    QStringList keys = d.keys();
    std::sort(keys.begin(), keys.end(), [](const QString &x, const QString &y) {
        return QVersionNumber::compare(QVersionNumber::fromString(x), QVersionNumber::fromString(y)) > 0;
    });
    for (int i = 8; i < keys.size(); ++i) d.remove(keys[i]);
    m_state[QStringLiteral("downloads")] = d;
    save();
}

// For Control Panel: how the download goes
QJsonObject Updates::downloadStatus() const
{
    if (m_phase != QLatin1String("downloading") && !m_pieced) return {};
    const QString v = m_pieced ? m_pc.version : m_downloading;
    const double whole = m_state.value(QLatin1String("info")).toObject().value(v).toObject().value(QLatin1String("size")).toDouble();
    QJsonObject o{{"version", v}, {"whole", whole}};
    if (!m_pieced) {
        o[QStringLiteral("mode")] = QStringLiteral("whole");
        o[QStringLiteral("reason")] = m_fallback;
        o[QStringLiteral("toDownload")] = whole;
        o[QStringLiteral("fetched")] = whole * m_progress / 100;
        return o;
    }
    qint64 fetched = m_pc.fetchedBefore + m_pc.wholeNow, total = m_pc.fetchedBefore + m_pc.wholeNow, a = 0, b = 0;
    int cmp = 0;
    bool known = !m_pc.jobs.isEmpty();
    for (PieceJob *j : m_pc.jobs) {
        fetched += j->fetched();
        total += j->toDownload();
        a += j->fromThis();
        b += j->fromSecond();
        if (j->phase() == QLatin1String("comparing")) cmp = j->comparePct();
        if (j->phase().isEmpty() || j->phase() == QLatin1String("comparing")) known = false;
    }
    o[QStringLiteral("mode")] = QStringLiteral("pieces");
    o[QStringLiteral("step")] = m_pc.step;
    o[QStringLiteral("comparePct")] = cmp;
    o[QStringLiteral("resumed")] = m_pc.resumed;
    o[QStringLiteral("fetched")] = double(fetched);
    o[QStringLiteral("toDownload")] = known ? double(total) : QJsonValue(QJsonValue::Null);
    o[QStringLiteral("thisCopy")] = double(a);
    o[QStringLiteral("secondCopy")] = double(b);
    if (m_pc.jobs.size() > 1) {
        o[QStringLiteral("map")] = QString::fromLatin1(m_pc.jobs[1]->map(kMapCells));
        o[QStringLiteral("size")] = double(m_pc.jobs[1]->size() + m_pc.jobs[0]->size());
    }
    if (!known) {
        const QJsonObject est = sizeEstimate(v);
        if (est.contains(QLatin1String("download"))) o[QStringLiteral("estimate")] = est.value(QLatin1String("download"));
    }
    return o;
}

// The last few downloads, newest first: { version, bytes, whole, mode }
QJsonArray Updates::downloadHistory() const
{
    const QJsonObject d = m_state.value(QLatin1String("downloads")).toObject();
    QStringList keys = d.keys();
    std::sort(keys.begin(), keys.end(), [](const QString &x, const QString &y) {
        return QVersionNumber::compare(QVersionNumber::fromString(x), QVersionNumber::fromString(y)) > 0;
    });
    QJsonArray out;
    for (const QString &k : keys) {
        QJsonObject e = d.value(k).toObject();
        e[QStringLiteral("version")] = k;
        out.append(e);
    }
    return out;
}

// ---- Add-ons -------------------------------------------------------------------------------
// An add-on whose earlier version is here: its new version put together from
// that one's pieces and the missing ones (scripts/build-addon.sh makes the
// plain image and its list); an unchanged add-on downloads only its list.
//
// An add-on that didn't change at all since an earlier Zirah (made with the
// same compatibility level, os-release's SYSEXT_LEVEL) is published once:
// scripts/publish.sh add carries it over, and the later versions'
// addon-NAME_<version>.json name its files' version as "image". Here it
// becomes a second name of the file already here (a hard link: no room, no
// download); otherwise its files are downloaded under the image's name and
// put in place under this version's (systemd-sysupdate's pattern).

// The version in the names of the add-on's files for a Zirah version
QString Updates::addonImage(const QString &name, const QString &version) const
{
    static const QRegularExpression re(QStringLiteral("^[0-9][0-9.]*$"));
    const QString i = m_state.value(QLatin1String("addonInfo")).toObject().value(name).toObject().value(version).toObject()
                          .value(QLatin1String("image")).toString();
    return re.match(i).hasMatch() ? i : version;
}

// The same add-on already here for another version: this version's name for
// it too. Both names are whole files of their own as far as
// zirah-addons-link and systemd-sysupdate are concerned (one removing a name
// leaves the other), and neither ever writes into one.
bool Updates::linkCarriedAddon()
{
    const AddonJob job = m_addonJob;
    const QString image = addonImage(job.name, job.version);
    if (image == job.version) return false;
    const QJsonObject per = m_state.value(QLatin1String("addonInfo")).toObject().value(job.name).toObject();
    const QString sha = per.value(job.version).toObject().value(QLatin1String("rawSha256")).toString();
    const QString dir = QStringLiteral("/var/lib/zirah/addons/") + job.name;
    const QString to = dir + QStringLiteral("/%1_%2.raw").arg(job.name, job.version);
    QString from;
    for (const QString &f : QDir(dir).entryList({job.name + QStringLiteral("_*.raw")}, QDir::Files)) {
        const QString w = f.mid(job.name.size() + 1).chopped(4);
        if (w == job.version) continue;
        const QJsonObject o = per.value(w).toObject();
        if (w == image || o.value(QLatin1String("image")).toString() == image
            || (sha.size() == 64 && o.value(QLatin1String("rawSha256")).toString() == sha)) {
            from = dir + QLatin1Char('/') + f;
            break;
        }
    }
    if (from.isEmpty()) return false;
    if (::link(QFile::encodeName(from).constData(), QFile::encodeName(to).constData()) != 0 && errno != EEXIST) {
        qWarning("zirah-updated: add-on %s for %s: can't link %s (%s); downloading it", qPrintable(job.name), qPrintable(job.version),
                 qPrintable(from), strerror(errno));
        return false;
    }
    qInfo("zirah-updated: add-on %s for %s is the one here for %s (unchanged: nothing downloaded)", qPrintable(job.name),
          qPrintable(job.version), qPrintable(QFileInfo(from).fileName()));
    addonJobDone(job, 0, QString(), false);
    return true;
}

bool Updates::startAddonPieces(const QString &name, const QString &version)
{
    // (the image's files, staged under this version's name)
    const QString image = addonImage(name, version);
    const QString remote = QStringLiteral("addon-%1_%2.raw").arg(name, image);
    const QString file = QStringLiteral("addon-%1_%2.raw").arg(name, version);
    if (!m_sums.contains(remote) || !m_sums.contains(remote + QStringLiteral(".pieces"))) return false;
    if (m_state.value(QLatin1String("wholeOnly")).toObject().contains(file)) return false;
    // The add-on's other versions here, newest first
    const QString dir = QStringLiteral("/var/lib/zirah/addons/") + name;
    QStringList have = QDir(dir).entryList({name + QStringLiteral("_*.raw")}, QDir::Files);
    std::sort(have.begin(), have.end(), [&name](const QString &x, const QString &y) {
        auto ver = [&name](const QString &f) { return QVersionNumber::fromString(f.mid(name.size() + 1).chopped(4)); };
        return QVersionNumber::compare(ver(x), ver(y)) > 0;
    });
    have.removeAll(QStringLiteral("%1_%2.raw").arg(name, version));
    if (have.isEmpty() || !piecesWorth(name, version, have[0].mid(name.size() + 1).chopped(4))) return false;
    const QString stage = kStaging + QStringLiteral("/addon-%1_%2").arg(name, version);
    QDir().mkpath(stage + QStringLiteral("/lists"));
    QList<PieceJob::Source> sources;
    for (int i = 0; i < have.size(); ++i) sources << PieceJob::Source{dir + QLatin1Char('/') + have[i], -1, i == 0 ? 'a' : 'b'};
    // Its list first (whole, checked), then the pieces
    const QString list = file + QStringLiteral(".pieces"), want = m_sums.value(remote + QStringLiteral(".pieces"));
    auto go = [this, name, version, remote, file, stage, sources] {
        auto *job = new PieceJob(&m_net, stage, file, sourceUrl() + remote, this);
        if (!job->load(m_sums.value(remote)) || freeBytes(stage) < job->size() - allocated(job->path()) + 128LL * 1024 * 1024) {
            delete job;
            addonPiecesFailed(name, version, QStringLiteral("space"));
            return;
        }
        job->setSources(sources);
        m_addonPieces = job;
        connect(job, &PieceJob::changed, this, [this, job] {
            if (job->phase() == QLatin1String("downloading") && job->toDownload() > 0)
                m_addonProgress = uint(std::min<qint64>(99, job->fetched() * 100 / job->toDownload()));
            if (!m_progressTimer.isActive()) m_progressTimer.start(400);
        });
        connect(job, &PieceJob::finished, this, [this, job, name, version, stage](const QString &result) {
            m_addonPieces = nullptr;
            job->deleteLater();
            if (!result.isEmpty()) {
                addonPiecesFailed(name, version, result);
                return;
            }
            qInfo("zirah-updated: add-on %s for %s: %lld KB downloaded, the rest from the one here", qPrintable(name), qPrintable(version),
                  job->fetched() >> 10);
            installStagedAddon(stage);
        });
        job->start();
        emit Changed();
    };
    if (QFileInfo::exists(stage + QStringLiteral("/lists/") + list) && shaOfFile(stage + QStringLiteral("/lists/") + list) == want) {
        QTimer::singleShot(0, this, go);
        return true;
    }
    // (carries on where it broke off, like the whole add-on: fetch.h)
    auto *fetch = new FileFetch(&m_net, QUrl(sourceUrl() + remote + QStringLiteral(".pieces")), stage + QStringLiteral("/lists/") + list, want, -1, this);
    m_addonFetch = fetch;
    connect(fetch, &FileFetch::finished, this, [this, fetch, name, version, go](const QString &result) {
        fetch->deleteLater();
        if (m_addonFetch != fetch) return;
        m_addonFetch = nullptr;
        if (!result.isEmpty()) {
            addonPiecesFailed(name, version, result);
            return;
        }
        go();
    });
    fetch->start();
    return true;
}

// The add-on's file put together (or downloaded) in STAGE: systemd-sysupdate
// puts it in place from the folder
void Updates::installStagedAddon(const QString &stage)
{
    const AddonJob job = m_addonJob;
    const QString defs = QStringLiteral("/run/zirah-updated/local-addon-") + job.name + QStringLiteral(".d");
    if (!writeLocalDefinitions(QStringLiteral("/usr/lib/sysupdate.addon-") + job.name + QStringLiteral(".d"), defs, stage)) {
        // (not the whole add-on from here again: it would come here again.
        // systemd-sysupdate downloads it itself, as before 0.9.9; a
        // carried-over one has no files of its own name, so it waits)
        qWarning("zirah-updated: add-on %s for %s: can't write %s", qPrintable(job.name), qPrintable(job.version), qPrintable(defs));
        if (addonImage(job.name, job.version) == job.version) runAddonSysupdate(job);
        else addonJobDone(job, 1, QStringLiteral("can't write in ") + defs, false);
        return;
    }
    m_addonProc = new QProcess(this);
    setSysupdate(m_addonProc, {QStringLiteral("--definitions=") + defs, QStringLiteral("--no-pager"), QStringLiteral("update"), job.version});
    connect(m_addonProc, &QProcess::finished, this, [this, stage](int code, QProcess::ExitStatus st) {
        QProcess *p = m_addonProc;
        p->deleteLater();
        m_addonProc = nullptr;
        const int c = st == QProcess::NormalExit ? code : -1;
        if (c == 0) QDir(stage).removeRecursively();
        addonJobDone(m_addonJob, c, QString::fromUtf8(p->readAllStandardError()), false);
    });
    m_addonProc->start();
}

// FileFetch's and PieceJob's results in the words downloadTrouble() knows
// (addonJobDone() says them to the person)
static QString addonTroubleWords(const QString &result, const QString &stage)
{
    if (result == QLatin1String("brokeOff")) return QStringLiteral("Download truncated");
    if (result == QLatin1String("unreachable")) return QStringLiteral("Connection refused");
    if (result == QLatin1String("mismatch")) return QStringLiteral("DOWNLOAD INVALID");
    if (result == QLatin1String("space")) return QStringLiteral("No space left on the disk");
    return QStringLiteral("can't write in ") + stage;
}

// The add-on's pieces didn't work out. Broken off (the server stopped
// answering for a while): the job ends with what came kept, and the next try
// carries on in pieces (m_addonRetry: in a minute or so). Anything else: the
// whole add-on, as before; the plain file put together so far goes first, so
// it never stands next to the whole one in the folder systemd-sysupdate
// installs from.
void Updates::addonPiecesFailed(const QString &name, const QString &version, const QString &why)
{
    const QString file = QStringLiteral("addon-%1_%2.raw").arg(name, version);
    const QString stage = kStaging + QStringLiteral("/addon-%1_%2").arg(name, version);
    if (why == QLatin1String("brokeOff") || why == QLatin1String("unreachable")) {
        qWarning("zirah-updated: add-on %s for %s in pieces: %s; what came is kept for the next try", qPrintable(name), qPrintable(version),
                 qPrintable(why));
        addonJobDone(m_addonJob, 1, addonTroubleWords(why, stage), false);
        return;
    }
    qWarning("zirah-updated: add-on %s for %s in pieces: %s; the whole add-on instead", qPrintable(name), qPrintable(version), qPrintable(why));
    if (why == QLatin1String("mismatch") || why == QLatin1String("noRanges")) {
        QJsonObject wo = m_state.value(QLatin1String("wholeOnly")).toObject();
        wo[file] = why;
        m_state[QStringLiteral("wholeOnly")] = wo;
        save();
        QDir(stage).removeRecursively();
    } else {
        QFile::remove(stage + QLatin1Char('/') + file);
    }
    addonWhole();
}

// The whole add-on: its .xz downloaded here (fetch.h: a download that breaks
// off carries on from where it stopped), then put in place from the folder
// by systemd-sysupdate; a carried-over one's is the image's. Only when the
// channel's doubly signed list isn't here (nothing to check the .xz with)
// does systemd-sysupdate download it itself, whole, as before 0.9.9.
void Updates::addonWhole()
{
    const QString image = addonImage(m_addonJob.name, m_addonJob.version);
    if (image != m_addonJob.version || m_sums.contains(QStringLiteral("addon-%1_%2.raw.xz").arg(m_addonJob.name, image))) fetchAddonWhole(image);
    else runAddonSysupdate(m_addonJob);
}

void Updates::fetchAddonWhole(const QString &image)
{
    const AddonJob job = m_addonJob;
    const QString remote = QStringLiteral("addon-%1_%2.raw.xz").arg(job.name, image);
    const QString want = m_sums.value(remote);
    if (want.isEmpty()) {
        addonJobDone(job, 1, QString(), true);
        return;
    }
    const QString stage = kStaging + QStringLiteral("/addon-%1_%2").arg(job.name, job.version);
    const QString dest = stage + QStringLiteral("/addon-%1_%2.raw.xz").arg(job.name, job.version);
    QDir().mkpath(stage);
    if (QFileInfo::exists(dest) && shaOfFile(dest) == want) {   // (from an earlier try)
        installStagedAddon(stage);
        return;
    }
    // (the .xz's size, from the add-on's signed .json: the most the server may send)
    const qint64 size = qint64(m_state.value(QLatin1String("addonInfo")).toObject().value(job.name).toObject().value(job.version).toObject()
                                   .value(QLatin1String("size")).toDouble());
    const qint64 have = QFileInfo(dest + QStringLiteral(".part")).size();
    if (freeBytes(stage) < std::max<qint64>(0, size - have) + 128LL * 1024 * 1024) {
        addonJobDone(job, 1, QStringLiteral("not enough free space"), false);
        return;
    }
    qInfo("zirah-updated: add-on %s for %s: the whole one (%s)", qPrintable(job.name), qPrintable(job.version), qPrintable(remote));
    auto *fetch = new FileFetch(&m_net, QUrl(sourceUrl() + remote), dest, want, size > 0 ? size : -1, this);
    m_addonFetch = fetch;
    connect(fetch, &FileFetch::progress, this, [this, fetch] {
        const qint64 total = fetch->size() > 0 ? fetch->size() : 0;
        if (total > 0) m_addonProgress = uint(std::min<qint64>(99, fetch->have() * 100 / total));
        if (!m_progressTimer.isActive()) m_progressTimer.start(400);
    });
    connect(fetch, &FileFetch::finished, this, [this, fetch, stage, job](const QString &result) {
        fetch->deleteLater();
        if (m_addonFetch != fetch) return;   // (stopped)
        m_addonFetch = nullptr;
        if (!result.isEmpty()) {
            addonJobDone(job, 1, addonTroubleWords(result, stage), false);
            return;
        }
        qInfo("zirah-updated: add-on %s for %s: %lld KB downloaded in %d %s", qPrintable(job.name), qPrintable(job.version), fetch->fetched() >> 10,
              fetch->tries(), fetch->tries() == 1 ? "try" : "tries");
        installStagedAddon(stage);
    });
    fetch->start();
    emit Changed();
}

// Names of the add-on's images no Zirah here can start any more (below the
// running version, in neither copy of /usr nor among the start files, not
// held): systemd-sysupdate removes them only when it puts a new one in place,
// which a carried-over add-on doesn't
void Updates::pruneAddonImages(const QString &name)
{
    QSet<QString> keep{m_current};
    for (const Slot &s : m_slots) keep << s.version;
    for (const Entry &e : m_entries) keep << e.version;
    for (const QString &h : heldVersions()) keep << h;
    const QString dir = QStringLiteral("/var/lib/zirah/addons/") + name;
    for (const QString &f : QDir(dir).entryList({name + QStringLiteral("_*.raw")}, QDir::Files)) {
        const QString w = f.mid(name.size() + 1).chopped(4);
        if (keep.contains(w) || QVersionNumber::compare(QVersionNumber::fromString(w), QVersionNumber::fromString(m_current)) >= 0) continue;
        if (QFile::remove(dir + QLatin1Char('/') + f)) qInfo("zirah-updated: add-on %s: %s removed (no Zirah here starts it)", qPrintable(name), qPrintable(f));
    }
}

bool Updates::addonBusy() const { return m_addonProc || m_addonPieces || m_addonFetch || m_addonInfoWait; }

void Updates::stopAddonPieces()
{
    if (m_addonFetch) {
        // (DEST.part stays: the next try carries on from it)
        FileFetch *f = m_addonFetch;
        m_addonFetch = nullptr;
        f->disconnect(this);
        f->stop();
        f->deleteLater();
    }
    if (m_addonPieces) {
        PieceJob *j = m_addonPieces;
        m_addonPieces = nullptr;
        j->disconnect(this);
        j->stop();
        j->deleteLater();
    }
    // (the next add-on, if any)
    QTimer::singleShot(0, this, [this] { if (!addonBusy()) afterAddons(); });
}

// Folders of versions that are gone (overtaken, withdrawn, already running)
void Updates::cleanStaging()
{
    const QStringList installed = installedAddons();
    for (const QString &d : QDir(kStaging).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (m_pieced && d == m_pc.version) continue;
        QString version = d, addon;
        if (d.startsWith(QLatin1String("addon-"))) {
            const int us = int(d.lastIndexOf(QLatin1Char('_')));
            addon = d.mid(6, us - 6);
            version = d.mid(us + 1);
            if (addonBusy() && m_addonJob.name == addon && m_addonJob.version == version) continue;
        }
        const bool old = QVersionNumber::compare(QVersionNumber::fromString(version), QVersionNumber::fromString(m_current)) <= 0;
        const bool gone = addon.isEmpty() ? !m_offered.contains(version) : !installed.contains(addon);
        if ((old && addon.isEmpty()) || gone || (!addon.isEmpty() && QVersionNumber::compare(QVersionNumber::fromString(version), QVersionNumber::fromString(m_current)) < 0)) {
            qInfo("zirah-updated: removing %s's unfinished pieces", qPrintable(d));
            QDir(kStaging + QLatin1Char('/') + d).removeRecursively();
        }
    }
}
