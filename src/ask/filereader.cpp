#include "filereader.h"
#include "kinds.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QMimeDatabase>
#include <QProcessEnvironment>
#include <QUrl>

namespace
{
constexpr int kSecondsPerFile = 40;                  // a long scanned PDF's words take a while
constexpr qint64 kFileLimit = 200LL * 1024 * 1024;   // past this it's a library, not a letter

QString pathOf(const QString &pathOrUrl)
{
    const QUrl url(pathOrUrl);
    return url.isLocalFile() ? url.toLocalFile() : pathOrUrl;
}

// What the window says of a kind (Word, PDF…), from the file's name
QString kindWord(const QString &name, const QString &kind)
{
    const QString ext = QFileInfo(name).suffix().toLower();
    if (ext == QLatin1String("pdf")) return FileReader::tr("PDF");
    if (ext == QLatin1String("docx") || ext == QLatin1String("docm") || ext == QLatin1String("dotx")) return QStringLiteral("Word"); // the product's name: never translated (Control Panel's "Word" is a word)
    if (ext == QLatin1String("odt") || ext == QLatin1String("rtf")) return FileReader::tr("Document");
    if (ext == QLatin1String("xlsx") || ext == QLatin1String("xlsm") || ext == QLatin1String("ods") || ext == QLatin1String("csv") || ext == QLatin1String("tsv"))
        return FileReader::tr("Spreadsheet");
    if (ext == QLatin1String("pptx") || ext == QLatin1String("ppsx") || ext == QLatin1String("odp")) return FileReader::tr("Slides");
    if (ext == QLatin1String("epub")) return FileReader::tr("E-book");
    if (ext == QLatin1String("md") || ext == QLatin1String("markdown")) return FileReader::tr("Markdown");
    if (kind == QLatin1String("photo")) return FileReader::tr("Picture");
    if (kind == QLatin1String("code")) return FileReader::tr("Code");
    return FileReader::tr("Text");
}

// Each part's name in what the model reads: "[page 3]"
QString partWordOf(const QString &name)
{
    const QString ext = QFileInfo(name).suffix().toLower();
    if (ext == QLatin1String("pdf")) return QStringLiteral("page");
    if (ext == QLatin1String("pptx") || ext == QLatin1String("ppsx") || ext == QLatin1String("odp")) return QStringLiteral("slide");
    if (ext == QLatin1String("epub")) return QStringLiteral("chapter");
    if (ext == QLatin1String("xlsx") || ext == QLatin1String("xlsm") || ext == QLatin1String("ods")) return QStringLiteral("sheet");
    return {};
}
}

FileReader::FileReader(QObject *parent) : QObject(parent)
{
    m_timeout.setSingleShot(true);
    m_timeout.setInterval(kSecondsPerFile * 1000);
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        // Stuck on one file: that one fails, the reader starts again for the rest
        stopReader();
        answered({{"ok", false}, {"error", "timeout"}});
    });
}

FileReader::~FileReader() { stopReader(); }

QString FileReader::program()
{
    const QString own = qEnvironmentVariable("ZIRAH_SEARCH_READ");
    return own.isEmpty() ? QStringLiteral("/usr/libexec/zirah-search-read") : own;
}

QString FileReader::pictureFlags()
{
    // The person's own languages' letters too, when they read Urdu or Pashto
    QString flags = QStringLiteral("o");
    for (const QString &l : QLocale().uiLanguages()) {
        if (l.startsWith(QLatin1String("ur")) && !flags.contains(QLatin1Char('U'))) flags += QLatin1Char('U');
        if (l.startsWith(QLatin1String("ps")) && !flags.contains(QLatin1Char('P'))) flags += QLatin1Char('P');
    }
    return flags;
}

QVariantMap FileReader::look(const QString &pathOrUrl)
{
    const QString path = pathOf(pathOrUrl);
    const QFileInfo fi(path);
    QVariantMap out{{"ok", false}, {"name", fi.fileName()}, {"path", fi.absoluteFilePath()}, {"folder", fi.absolutePath()}, {"bytes", fi.size()}};
    if (fi.isDir()) {
        out.insert(QStringLiteral("why"), tr("A folder can’t be handed over: hand it the files in it."));
        return out;
    }
    if (!fi.isFile() || !fi.isReadable()) {
        out.insert(QStringLiteral("why"), tr("This file can’t be opened."));
        return out;
    }
    const kinds::Kind k = kinds::of(fi.fileName());
    QString kind = QString::fromLatin1(k.reader);
    const QString group = QString::fromLatin1(k.group);
    if (group == QLatin1String("video") || kind == QLatin1String("music")) {
        out.insert(QStringLiteral("why"), tr("The professor reads, but can’t watch or listen: hand it the words instead (a transcript or subtitles)."));
        return out;
    }
    if (kind.isEmpty()) {
        const QString ext = fi.suffix().toLower();
        if (ext == QLatin1String("doc") || ext == QLatin1String("xls") || ext == QLatin1String("ppt")) {
            out.insert(QStringLiteral("why"), tr("Files from Office 2003 and older can’t be read. Save it again as .%1 first.").arg(ext + QLatin1Char('x')));
            return out;
        }
        // Any other text: a file with no ending, a config, a script
        const QMimeType mime = QMimeDatabase().mimeTypeForFile(fi);
        if (mime.inherits(QStringLiteral("text/plain"))) kind = QStringLiteral("text");
        else {
            out.insert(QStringLiteral("why"), tr("The professor can read text, documents, PDFs, slides, spreadsheets, e-books and the words in pictures, not this kind of file."));
            return out;
        }
    }
    if (fi.size() > kFileLimit) {
        out.insert(QStringLiteral("why"), tr("This file is too big to read here (over 200 MB)."));
        return out;
    }
    out.insert(QStringLiteral("ok"), true);
    out.insert(QStringLiteral("kind"), kind);
    out.insert(QStringLiteral("kindWord"), kindWord(fi.fileName(), kind));
    return out;
}

QString FileReader::read(const QStringList &paths)
{
    Job j;
    j.id = QString::number(++m_counter);
    for (const QString &p : paths) j.paths << pathOf(p);
    m_jobs.append(j);
    if (m_jobs.size() == 1) QTimer::singleShot(0, this, [this] { startNext(); });
    return j.id;
}

void FileReader::cancel(const QString &job)
{
    for (int i = 0; i < m_jobs.size(); ++i) {
        if (m_jobs.at(i).id != job) continue;
        m_jobs.removeAt(i);
        if (i == 0) {
            stopReader();
            QTimer::singleShot(0, this, [this] { startNext(); });
        }
        return;
    }
}

void FileReader::startNext()
{
    if (m_jobs.isEmpty() || m_proc) return;
    Job &j = m_jobs.first();
    if (j.next >= j.paths.size()) {
        const QString id = j.id;
        m_jobs.removeFirst();
        emit finished(id);
        QTimer::singleShot(0, this, [this] { startNext(); });
        return;
    }
    // Walled to the folders of the files still to read, nothing else of the person's
    QStringList roots;
    for (int i = j.next; i < j.paths.size(); ++i) {
        const QString folder = QFileInfo(j.paths.at(i)).absolutePath();
        if (!roots.contains(folder)) roots << folder;
    }
    QStringList args;
    for (const QString &r : std::as_const(roots)) args << QStringLiteral("--root") << r;
    args << QStringLiteral("--data-mb") << QStringLiteral("768");
    m_proc = new QProcess(this);
    m_proc->setProcessChannelMode(QProcess::SeparateChannels);
    m_proc->setStandardErrorFile(QProcess::nullDevice());
    QProcessEnvironment env;
    env.insert(QStringLiteral("HOME"), QDir::homePath());
    env.insert(QStringLiteral("LANG"), QStringLiteral("C.UTF-8"));
    env.insert(QStringLiteral("PATH"), QStringLiteral("/usr/bin:/bin"));
    m_proc->setProcessEnvironment(env);
    m_buffer.clear();
    connect(m_proc, &QProcess::readyReadStandardOutput, this, [this, p = m_proc] {
        if (p != m_proc) return;
        m_buffer += p->readAllStandardOutput();
        qsizetype nl;
        while (m_proc == p && (nl = m_buffer.indexOf('\n')) >= 0) {
            const QByteArray line = m_buffer.left(nl);
            m_buffer.remove(0, nl + 1);
            answered(QJsonDocument::fromJson(line).object());
        }
    });
    connect(m_proc, &QProcess::finished, this, [this, p = m_proc] {
        if (p != m_proc) return;
        // Crashed or walled off while reading: that file can't be read, the rest go on
        stopReader();
        answered({{"ok", false}, {"error", "the reader stopped"}});
    });
    m_proc->start(program(), args);
    if (!m_proc->waitForStarted(5000)) {
        stopReader();
        // No reader at all: every file left says so
        Job &job = m_jobs.first();
        while (job.next < job.paths.size()) {
            const QVariantMap look = FileReader::look(job.paths.at(job.next));
            QVariantMap r = look;
            r.insert(QStringLiteral("ok"), false);
            r.insert(QStringLiteral("why"), tr("Zirah’s file reader isn’t there, so files can’t be read."));
            emit fileDone(job.id, job.next++, r);
        }
        QTimer::singleShot(0, this, [this] { startNext(); });
        return;
    }
    ask();
}

void FileReader::ask()
{
    if (m_jobs.isEmpty() || !m_proc) return;
    Job &j = m_jobs.first();
    const QString path = j.paths.at(j.next);
    const QVariantMap look = FileReader::look(path);
    if (!look.value(QStringLiteral("ok")).toBool()) {
        // Never sent to the reader: said at once
        emit fileDone(j.id, j.next++, look);
        if (j.next >= j.paths.size()) {
            stopReader();
            QTimer::singleShot(0, this, [this] { startNext(); });
        } else {
            ask();
        }
        return;
    }
    const QString kind = look.value(QStringLiteral("kind")).toString();
    const QString flags = kind == QLatin1String("photo") ? pictureFlags() : QString();
    m_timeout.start();
    m_proc->write(kind.toLatin1() + '\t' + flags.toLatin1() + '\t' + QFile::encodeName(path) + '\n');
}

void FileReader::answered(const QJsonObject &answer)
{
    m_timeout.stop();
    if (m_jobs.isEmpty()) return;
    Job &j = m_jobs.first();
    if (j.next >= j.paths.size()) return;
    QVariantMap r = FileReader::look(j.paths.at(j.next));
    const QString name = r.value(QStringLiteral("name")).toString();
    QStringList parts;
    for (const QJsonValue &v : answer.value(QLatin1String("parts")).toArray()) parts << v.toString();
    int chars = 0;
    for (const QString &p : std::as_const(parts)) chars += int(p.size());
    if (!answer.value(QLatin1String("ok")).toBool()) {
        const QString error = answer.value(QLatin1String("error")).toString();
        r.insert(QStringLiteral("ok"), false);
        r.insert(QStringLiteral("why"), error == QLatin1String("timeout") ? tr("Reading this file took too long.")
                                        : error.contains(QLatin1String("lock"), Qt::CaseInsensitive) ? tr("This file is locked with a password.")
                                                                                                       : tr("This file couldn’t be read: it may be damaged."));
    } else if (chars == 0) {
        r.insert(QStringLiteral("ok"), false);
        r.insert(QStringLiteral("why"), r.value(QStringLiteral("kind")).toString() == QLatin1String("photo")
                                            ? tr("No words were found in this picture.")
                                            : tr("No words were found in this file: it may be pictures of pages."));
    } else {
        r.insert(QStringLiteral("parts"), parts);
        r.insert(QStringLiteral("partWord"), parts.size() > 1 ? partWordOf(name) : QString());
        r.insert(QStringLiteral("title"), answer.value(QLatin1String("title")).toString());
        r.insert(QStringLiteral("chars"), chars);
        r.insert(QStringLiteral("pages"), answer.value(QLatin1String("meta")).toObject().value(QLatin1String("pages")).toInt(int(parts.size())));
    }
    emit fileDone(j.id, j.next++, r);
    if (j.next >= j.paths.size()) {
        stopReader();
        QTimer::singleShot(0, this, [this] { startNext(); });
    } else if (m_proc) {
        ask();
    } else {
        QTimer::singleShot(0, this, [this] { startNext(); });
    }
}

void FileReader::stopReader()
{
    m_timeout.stop();
    if (!m_proc) return;
    QProcess *p = m_proc;
    m_proc = nullptr;
    p->disconnect(this);
    p->closeWriteChannel();
    if (!p->waitForFinished(300)) {
        p->kill();
        p->waitForFinished(1000);
    }
    p->deleteLater();
}
