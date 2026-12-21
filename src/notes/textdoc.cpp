#include "textdoc.h"
#include "textfold.h"

#include <QAbstractTextDocumentLayout>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQuickTextDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStringConverter>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTimer>
#include <QUrl>
#include <QUuid>
#include <unistd.h>

namespace
{
// TextEdit stays responsive up to about this size; bigger files belong in a
// tool made for them.
constexpr qint64 kMaxSize = 10 * 1024 * 1024;

struct Decoded
{
    QString text;
    QString encoding;
    bool text_ok = false;
};

Decoded decode(const QByteArray &b)
{
    auto run = [](QStringDecoder::Encoding e, QByteArrayView bytes, const char *name) {
        QStringDecoder d(e, QStringDecoder::Flag::Stateless);
        Decoded out;
        out.text = d.decode(bytes);
        out.encoding = QString::fromLatin1(name);
        out.text_ok = !d.hasError();
        return out;
    };
    if (b.startsWith("\xEF\xBB\xBF")) return run(QStringDecoder::Utf8, QByteArrayView(b).mid(3), "UTF-8 with BOM");
    if (b.startsWith("\xFF\xFE")) return run(QStringDecoder::Utf16LE, QByteArrayView(b).mid(2), "UTF-16 LE");
    if (b.startsWith("\xFE\xFF")) return run(QStringDecoder::Utf16BE, QByteArrayView(b).mid(2), "UTF-16 BE");
    // Zero bytes never appear in text in these encodings: this is a program,
    // an image, an archive...
    if (b.contains('\0')) return {};
    Decoded utf8 = run(QStringDecoder::Utf8, b, "UTF-8");
    if (utf8.text_ok) return utf8;
    // Older files: every byte is a Latin-1 character, so nothing is lost.
    Decoded latin = run(QStringDecoder::Latin1, b, "Latin-1");
    latin.text_ok = true;
    return latin;
}

QByteArray encode(const QString &s, const QString &encoding, bool *lossless)
{
    *lossless = true;
    if (encoding == "Latin-1") {
        for (QChar c : s)
            if (c.unicode() > 0xFF) { *lossless = false; return {}; }
        return s.toLatin1();
    }
    if (encoding.startsWith("UTF-16")) {
        const bool le = encoding.endsWith("LE");
        QStringEncoder e(le ? QStringEncoder::Utf16LE : QStringEncoder::Utf16BE);
        return QByteArray(le ? "\xFF\xFE" : "\xFE\xFF", 2) + QByteArray(e.encode(s));
    }
    const QByteArray utf8 = s.toUtf8();
    return encoding == "UTF-8 with BOM" ? QByteArray("\xEF\xBB\xBF") + utf8 : utf8;
}

QString localPath(const QString &pathOrUrl)
{
    QString p = pathOrUrl;
    if (p.startsWith("file:")) p = QUrl(p).toLocalFile();
    if (p.isEmpty()) return {};
    return QDir::cleanPath(QFileInfo(p).absoluteFilePath());
}

QVariantMap failure(const QString &error) { return {{"ok", false}, {"error", error}}; }

bool processIsNotes(qint64 pid)
{
    if (pid <= 0) return false;
    QFile comm(QStringLiteral("/proc/%1/comm").arg(pid));
    if (!comm.open(QIODevice::ReadOnly)) return false;
    return comm.readAll().trimmed() == "zirah-notes";
}

QTextDocument *textOf(QQuickTextDocument *doc) { return doc ? doc->textDocument() : nullptr; }

// Every place @needle is in @d as search compares text (textfold.h: no
// capitals or accents, Arabic and Urdu letter forms alike, vowel marks left
// out), in the document's positions: [start, end), at most @limit
QList<QPair<int, int>> foldedMatches(QTextDocument *d, const QString &needle, int limit = 9999)
{
    QList<QPair<int, int>> out;
    const QString n = zirah::fold(needle);
    if (n.isEmpty()) return out;
    QList<int> from;
    const QString hay = zirah::fold(d->toRawText(), &from);
    for (qsizetype at = hay.indexOf(n); at >= 0 && out.size() < limit; at = hay.indexOf(n, at + n.size()))
        out.append({from.at(at), from.at(at + n.size())});
    return out;
}

QTextDocument::FindFlags findFlags(bool backward, bool matchCase)
{
    QTextDocument::FindFlags f;
    if (backward) f |= QTextDocument::FindBackward;
    if (matchCase) f |= QTextDocument::FindCaseSensitively;
    return f;
}
}

TextDocument::TextDocument(QObject *parent) : QObject(parent)
{
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this] {
        // Editors save by replacing the file; look once things have settled.
        QTimer::singleShot(250, this, &TextDocument::onDiskChanged);
    });
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] {
        QTimer::singleShot(250, this, &TextDocument::onDiskChanged);
    });
}

QString TextDocument::name() const
{
    return m_path.isEmpty() ? tr("Untitled") : QFileInfo(m_path).fileName();
}

void TextDocument::setPath(const QString &path)
{
    m_path = path;
    emit pathChanged();
}

void TextDocument::setDiskState(const QString &state)
{
    if (m_diskState == state) return;
    m_diskState = state;
    emit diskStateChanged();
}

void TextDocument::rememberDisk()
{
    const QFileInfo info(m_path);
    m_diskTime = info.exists() ? info.lastModified() : QDateTime();
    m_diskSize = info.exists() ? info.size() : -1;
}

void TextDocument::watch()
{
    if (!m_watcher.files().isEmpty()) m_watcher.removePaths(m_watcher.files());
    if (!m_watcher.directories().isEmpty()) m_watcher.removePaths(m_watcher.directories());
    if (m_path.isEmpty()) return;
    if (QFileInfo::exists(m_path)) m_watcher.addPath(m_path);
    // The folder too, to see the file deleted, renamed or put back.
    m_watcher.addPath(QFileInfo(m_path).path());
}

void TextDocument::onDiskChanged()
{
    if (m_path.isEmpty() || !m_exists) return;
    const QFileInfo info(m_path);
    if (!info.exists()) { setDiskState("gone"); return; }
    if (!m_watcher.files().contains(m_path)) m_watcher.addPath(m_path);
    if (info.lastModified() == m_diskTime && info.size() == m_diskSize) {
        if (m_diskState == "gone") setDiskState("");
        return;
    }
    setDiskState("changed");
}

void TextDocument::reset(const QString &path)
{
    m_exists = false;
    m_readOnly = false;
    m_encoding = QStringLiteral("UTF-8");
    m_crlf = false;
    emit formatChanged();
    setPath(localPath(path));
    rememberDisk();
    setDiskState("");
    watch();
}

void TextDocument::readFormat(const QByteArray &bytes)
{
    const Decoded d = decode(bytes);
    m_encoding = d.encoding.isEmpty() ? QStringLiteral("UTF-8") : d.encoding;
    m_crlf = d.text.contains(QLatin1String("\r\n"));
    emit formatChanged();
}

QVariantMap TextDocument::load(const QString &pathOrUrl)
{
    const QString p = localPath(pathOrUrl);
    if (p.isEmpty()) return failure(tr("There's no file to open."));
    const QFileInfo info(p);
    const QString shown = info.fileName();
    if (!info.exists()) {
        // "zirah-notes plan.txt" starts plan.txt, as long as its folder exists.
        if (!QFileInfo(info.path()).isDir()) return failure(tr("“%1” isn't there any more.").arg(shown));
        reset(p);
        return {{"ok", true}, {"text", QString()}, {"isNew", true}};
    }
    if (info.isDir()) return failure(tr("“%1” is a folder.").arg(shown));
    // Devices and pipes could block forever or never end.
    if (!info.isFile()) return failure(tr("“%1” isn't a file Notes can open.").arg(shown));
    if (info.size() > kMaxSize) return failure(tr("“%1” is too big for Notes. It opens files up to 10 MB.").arg(shown));

    QFile f(p);
    if (!f.open(QIODevice::ReadOnly)) return failure(tr("You don't have permission to open “%1”.").arg(shown));
    const QByteArray bytes = f.read(kMaxSize + 1);
    if (bytes.size() > kMaxSize) return failure(tr("“%1” is too big for Notes. It opens files up to 10 MB.").arg(shown));

    Decoded d = decode(bytes);
    if (!d.text_ok) return failure(tr("“%1” isn't a text file, so Notes can't open it.").arg(shown));
    m_crlf = d.text.contains(QLatin1String("\r\n"));
    if (m_crlf) d.text.replace(QLatin1String("\r\n"), QLatin1String("\n"));
    m_encoding = d.encoding;
    emit formatChanged();

    m_exists = true;
    m_readOnly = !info.isWritable();
    setPath(p);
    rememberDisk();
    setDiskState("");
    watch();
    return {{"ok", true}, {"text", d.text}};
}

QVariantMap TextDocument::save(const QString &text, const QString &pathArg, bool overwriteNewer)
{
    const QString target = pathArg.isEmpty() ? m_path : localPath(pathArg);
    if (target.isEmpty()) return failure(tr("Choose where to save it first."));
    const QFileInfo info(target);
    const QString shown = info.fileName();
    if (info.isDir()) return failure(tr("“%1” is a folder.").arg(shown));

    // Another program saved this file since we read it: ask first.
    if (target == m_path && m_exists && !overwriteNewer && info.exists()
        && (info.lastModified() != m_diskTime || info.size() != m_diskSize))
        return {{"ok", false}, {"newer", true}};

    // Save through a link to the file it points at; the link stays.
    QString real = target;
    if (info.isSymLink()) {
        real = info.canonicalFilePath();
        if (real.isEmpty()) return failure(tr("“%1” is a link to a file that isn't there.").arg(shown));
    }
    const QFileInfo realInfo(real);
    if (realInfo.exists() && !realInfo.isWritable())
        return failure(tr("“%1” is read-only. Use Save As to keep your changes in a copy.").arg(shown));
    if (!realInfo.exists() && !QFileInfo(realInfo.path()).isWritable())
        return failure(tr("You can't save in “%1”. Choose another folder.").arg(QFileInfo(realInfo.path()).fileName()));

    QString body = text;
    if (m_crlf) body.replace(QLatin1Char('\n'), QLatin1String("\r\n"));
    QString encoding = m_encoding;
    QString note;
    bool lossless = true;
    QByteArray bytes = encode(body, encoding, &lossless);
    if (!lossless) {
        note = tr("Saved as UTF-8: some of the text can't be written in %1.").arg(encoding);
        encoding = QStringLiteral("UTF-8");
        bytes = encode(body, encoding, &lossless);
    }

    const bool existed = realInfo.exists();
    const QFile::Permissions perms = existed ? QFile(real).permissions() : QFile::Permissions();
    // Written whole or not at all: a crash mid-save never leaves half a file.
    QSaveFile f(real);
    f.setDirectWriteFallback(true);
    if (!f.open(QIODevice::WriteOnly)) return failure(tr("Couldn't save “%1”: %2.").arg(shown, f.errorString()));
    if (f.write(bytes) != bytes.size() || !f.commit()) return failure(tr("Couldn't save “%1”: %2.").arg(shown, f.errorString()));
    if (existed) QFile::setPermissions(real, perms);

    m_encoding = encoding;
    emit formatChanged();
    m_exists = true;
    m_readOnly = !QFileInfo(target).isWritable();
    if (target != m_path) setPath(target);
    else emit pathChanged();
    rememberDisk();
    setDiskState("");
    watch();
    return {{"ok", true}, {"note", note}};
}

void TextDocument::acceptDiskVersion()
{
    rememberDisk();
    setDiskState(QFileInfo::exists(m_path) ? QString() : QStringLiteral("gone"));
}

// ---- recovery copies ---------------------------------------------------------

QString TextDocument::stashDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + "/zirah/notes";
}

void TextDocument::stash(const QString &text)
{
    const QString dir = stashDir();
    if (!QDir().mkpath(dir)) return;
    QFile::setPermissions(dir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    if (m_stashId.isEmpty()) m_stashId = QUuid::createUuid().toString(QUuid::WithoutBraces);

    const QString base = dir + "/" + m_stashId;
    QSaveFile body(base + ".txt");
    if (!body.open(QIODevice::WriteOnly)) return;
    body.write(text.toUtf8());
    if (!body.commit()) return;
    QFile::setPermissions(base + ".txt", QFile::ReadOwner | QFile::WriteOwner);

    const QJsonObject meta{{"path", m_path},
                           {"exists", m_exists},
                           {"pid", qint64(getpid())},
                           {"saved", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)},
                           {"diskTime", m_diskTime.isValid() ? m_diskTime.toMSecsSinceEpoch() : qint64(-1)},
                           {"diskSize", m_diskSize}};
    QSaveFile info(base + ".json");
    if (!info.open(QIODevice::WriteOnly)) return;
    info.write(QJsonDocument(meta).toJson(QJsonDocument::Compact));
    if (info.commit()) QFile::setPermissions(base + ".json", QFile::ReadOwner | QFile::WriteOwner);
}

void TextDocument::discardStash()
{
    if (m_stashId.isEmpty()) return;
    const QString base = stashDir() + "/" + m_stashId;
    QFile::remove(base + ".txt");
    QFile::remove(base + ".json");
    m_stashId.clear();
}

static QJsonObject readStashMeta(const QString &id)
{
    QFile f(TextDocument::stashDir() + "/" + id + ".json");
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.read(64 * 1024)).object();
}

QStringList TextDocument::orphanedStashes()
{
    QList<QPair<QString, QString>> found;   // (saved time, id)
    const QDir dir(stashDir());
    for (const QString &file : dir.entryList({"*.json"}, QDir::Files)) {
        const QString id = file.chopped(5);
        if (QUuid::fromString(id).isNull()) continue;
        const QJsonObject meta = readStashMeta(id);
        if (meta.isEmpty() || !QFile::exists(dir.filePath(id + ".txt"))) continue;
        if (processIsNotes(meta.value("pid").toInteger())) continue;   // that window is still open
        found.append({meta.value("saved").toString(), id});
    }
    std::sort(found.begin(), found.end());
    QStringList ids;
    for (const auto &f : found) ids << f.second;
    return ids;
}

QString TextDocument::stashPath(const QString &id)
{
    return readStashMeta(id).value("path").toString();
}

QVariantMap TextDocument::restoreStash(const QString &id)
{
    if (QUuid::fromString(id).isNull()) return failure(QString());
    const QJsonObject meta = readStashMeta(id);
    QFile body(stashDir() + "/" + id + ".txt");
    if (meta.isEmpty() || !body.open(QIODevice::ReadOnly) || body.size() > kMaxSize) return failure(QString());
    const QString text = QString::fromUtf8(body.readAll());

    const QString path = meta.value("path").toString();
    reset(path);
    if (!path.isEmpty() && QFileInfo(path).isFile()) {
        QFile f(path);
        if (f.open(QIODevice::ReadOnly)) readFormat(f.read(kMaxSize));
        m_exists = meta.value("exists").toBool(true);
        m_readOnly = !QFileInfo(path).isWritable();
        // The file as it was when these changes were made: saving over a
        // newer version still asks first.
        const qint64 t = meta.value("diskTime").toInteger(-1);
        m_diskTime = t >= 0 ? QDateTime::fromMSecsSinceEpoch(t) : QDateTime();
        m_diskSize = meta.value("diskSize").toInteger(-1);
        emit pathChanged();
    }
    // This window owns the copy now.
    m_stashId = id;
    stash(text);
    return {{"ok", true}, {"text", text}};
}

// ---- editor helpers ----------------------------------------------------------

void TextDocument::prepare(QQuickTextDocument *doc, qreal lineHeight)
{
    QTextDocument *d = textOf(doc);
    if (!d) return;
    // Line spacing for every line, without an entry in the undo history.
    d->setUndoRedoEnabled(false);
    QTextCursor c(d);
    c.select(QTextCursor::Document);
    QTextBlockFormat f;
    f.setLineHeight(lineHeight * 100, QTextBlockFormat::ProportionalHeight);
    c.mergeBlockFormat(f);
    d->setUndoRedoEnabled(true);
    d->setModified(false);
}

QPoint TextDocument::lineColumn(QQuickTextDocument *doc, int position) const
{
    QTextDocument *d = textOf(doc);
    if (!d) return {1, 1};
    const QTextBlock b = d->findBlock(position);
    if (!b.isValid()) return {1, 1};
    return {position - b.position() + 1, b.blockNumber() + 1};
}

int TextDocument::lineCount(QQuickTextDocument *doc) const
{
    QTextDocument *d = textOf(doc);
    return d ? d->blockCount() : 1;
}

qreal TextDocument::lineAtY(QQuickTextDocument *doc, qreal y) const
{
    QTextDocument *d = textOf(doc);
    if (!d || d->blockCount() == 0) return 0;
    QAbstractTextDocumentLayout *layout = d->documentLayout();
    int lo = 0, hi = d->blockCount() - 1;
    while (lo < hi) {
        const int mid = (lo + hi + 1) / 2;
        if (layout->blockBoundingRect(d->findBlockByNumber(mid)).top() <= y) lo = mid;
        else hi = mid - 1;
    }
    const QRectF r = layout->blockBoundingRect(d->findBlockByNumber(lo));
    return lo + (r.height() > 0 ? qBound<qreal>(0, (y - r.top()) / r.height(), 1) : 0);
}

qreal TextDocument::yOfLine(QQuickTextDocument *doc, qreal line) const
{
    QTextDocument *d = textOf(doc);
    if (!d || d->blockCount() == 0) return 0;
    const int n = qBound(0, int(line), d->blockCount() - 1);
    const QRectF r = d->documentLayout()->blockBoundingRect(d->findBlockByNumber(n));
    return r.top() + qBound<qreal>(0, line - n, 1) * r.height();
}

QVariantMap TextDocument::taskBox(const QString &text, int index) const
{
    static const QRegularExpression taskRe(QStringLiteral("^\\s*(?:>\\s?)*(?:[-*+]|\\d{1,9}[.)])\\s+(\\[( |x|X)\\])(?:\\s|$)"));
    static const QRegularExpression fenceRe(QStringLiteral("^ {0,3}(`{3,}|~{3,})"));
    qsizetype at = 0;
    int k = 0;
    QString fence;
    while (at <= text.size()) {
        qsizetype nl = text.indexOf('\n', at);
        if (nl < 0) nl = text.size();
        const QString line = text.mid(at, nl - at);
        const auto f = fenceRe.match(line);
        if (!fence.isEmpty()) {
            if (f.hasMatch() && f.captured(1).at(0) == fence.at(0) && f.capturedLength(1) >= fence.size()) fence.clear();
        } else if (f.hasMatch()) {
            fence = f.captured(1);
        } else {
            const auto m = taskRe.match(line);
            if (m.hasMatch() && k++ == index)
                return {{"start", int(at + m.capturedStart(1))}, {"end", int(at + m.capturedEnd(1))}, {"checked", m.captured(2) != " "}};
        }
        at = nl + 1;
    }
    return {{"start", -1}, {"end", -1}, {"checked", false}};
}

int TextDocument::positionOfLine(QQuickTextDocument *doc, int line) const
{
    QTextDocument *d = textOf(doc);
    if (!d) return 0;
    const QTextBlock b = d->findBlockByNumber(qBound(0, line - 1, d->blockCount() - 1));
    return b.isValid() ? b.position() : 0;
}

QVariantMap TextDocument::find(QQuickTextDocument *doc, const QString &needle, int from, bool backward, bool matchCase) const
{
    QTextDocument *d = textOf(doc);
    if (!d || needle.isEmpty()) return {{"start", -1}};
    if (!matchCase) {
        const auto all = foldedMatches(d, needle);
        if (all.isEmpty()) return {{"start", -1}};
        if (!backward) {
            for (const auto &m : all)
                if (m.first >= from) return {{"start", m.first}, {"end", m.second}, {"wrapped", false}};
            return {{"start", all.first().first}, {"end", all.first().second}, {"wrapped", true}};
        }
        for (qsizetype i = all.size() - 1; i >= 0; --i)
            if (all.at(i).first < from) return {{"start", all.at(i).first}, {"end", all.at(i).second}, {"wrapped", false}};
        return {{"start", all.last().first}, {"end", all.last().second}, {"wrapped", true}};
    }
    const auto flags = findFlags(backward, matchCase);
    QTextCursor c = d->find(needle, from, flags);
    bool wrapped = false;
    if (c.isNull()) {
        c = d->find(needle, backward ? d->characterCount() - 1 : 0, flags);
        wrapped = true;
    }
    if (c.isNull()) return {{"start", -1}};
    return {{"start", c.selectionStart()}, {"end", c.selectionEnd()}, {"wrapped", wrapped}};
}

QVariantMap TextDocument::matchInfo(QQuickTextDocument *doc, const QString &needle, int selectionStart, bool matchCase) const
{
    QTextDocument *d = textOf(doc);
    if (!d || needle.isEmpty()) return {{"total", 0}, {"index", 0}};
    if (!matchCase) {
        const auto all = foldedMatches(d, needle);
        int index = 0;
        for (qsizetype i = 0; i < all.size(); ++i)
            if (all.at(i).first == selectionStart) index = int(i) + 1;
        return {{"total", int(all.size())}, {"index", index}};
    }
    int total = 0, index = 0;
    QTextCursor c(d);
    const auto flags = findFlags(false, matchCase);
    while (total < 9999) {
        c = d->find(needle, c, flags);
        if (c.isNull()) break;
        ++total;
        if (c.selectionStart() == selectionStart) index = total;
    }
    return {{"total", total}, {"index", index}};
}

int TextDocument::replaceAll(QQuickTextDocument *doc, const QString &needle, const QString &replacement, bool matchCase)
{
    QTextDocument *d = textOf(doc);
    if (!d || needle.isEmpty()) return 0;
    if (!matchCase) {
        const auto all = foldedMatches(d, needle);
        if (all.isEmpty()) return 0;
        QTextCursor block(d);
        block.beginEditBlock();   // one step to undo
        for (qsizetype i = all.size() - 1; i >= 0; --i) {   // from the end, so the earlier places stay put
            QTextCursor c(d);
            c.setPosition(all.at(i).first);
            c.setPosition(all.at(i).second, QTextCursor::KeepAnchor);
            c.insertText(replacement);
        }
        block.endEditBlock();
        return int(all.size());
    }
    int n = 0;
    QTextCursor block(d);
    block.beginEditBlock();   // one step to undo
    QTextCursor c(d);
    const auto flags = findFlags(false, matchCase);
    while (true) {
        c = d->find(needle, c, flags);
        if (c.isNull()) break;
        c.insertText(replacement);
        ++n;
    }
    block.endEditBlock();
    return n;
}

bool TextDocument::replaceSelection(QQuickTextDocument *doc, int start, int end, const QString &replacement)
{
    QTextDocument *d = textOf(doc);
    if (!d || start < 0 || end < start) return false;
    QTextCursor c(d);
    c.setPosition(start);
    c.setPosition(end, QTextCursor::KeepAnchor);
    c.insertText(replacement);
    return true;
}
