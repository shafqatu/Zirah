// SPDX-License-Identifier: GPL-3.0-or-later
#include "made.h"

#include "once.h"
#include "packagekind.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QRegularExpression>
#include <QStandardPaths>

#include <sys/stat.h>

namespace zirah::once
{
namespace
{
QString tr(const char *s) { return QCoreApplication::translate("zirah::Once", s); }

constexpr qint64 kRead = 48LL * 1024 * 1024;      // of one file
constexpr qint64 kInflated = 64LL * 1024 * 1024;  // a PDF's packed parts, all together

bool programName(const QString &name)
{
    static const QRegularExpression ends(QStringLiteral("\\.(exe|msi|scr|com|bat|cmd|ps1|vbs|vbe|js|jse|wsf|wsh|hta|lnk|dll|cpl|jar|sh|bash|run|bin|elf|desktop|"
                                                        "deb|rpm|appimage|apk|py|pl|msix|appx|reg|iso|img|dmg|pkg)$"),
                                         QRegularExpression::CaseInsensitiveOption);
    return ends.match(name).hasMatch();
}

// A PDF's names that make it do things: in its plain parts, and in the parts packed with Flate
// (object streams), which a careful writer of a bad PDF uses
QString pdfHides(const QByteArray &data)
{
    auto find = [](const QByteArray &part) -> QString {
        // "/J#61vaScript" is the same name
        QByteArray p = part;
        if (p.contains('#')) {
            static const QRegularExpression esc(QStringLiteral("#([0-9A-Fa-f]{2})"));
            QString s = QString::fromLatin1(p);
            auto it = esc.globalMatch(s);
            QString out;
            qsizetype last = 0;
            while (it.hasNext()) {
                const auto m = it.next();
                out += QStringView(s).mid(last, m.capturedStart() - last);
                out += QChar(m.captured(1).toInt(nullptr, 16));
                last = m.capturedEnd();
            }
            p = (out + s.mid(last)).toLatin1();
        }
        if (p.contains("/Launch")) return tr("it can start programs");
        if (p.contains("/JavaScript") || QString::fromLatin1(p).contains(QRegularExpression(QStringLiteral("/JS[\\s(<]")))) return tr("it carries small programs (scripts)");
        if (p.contains("/EmbeddedFile")) return tr("there are other files hidden in it");
        return {};
    };
    if (const QString w = find(data); !w.isEmpty()) return w;
    qint64 total = 0;
    for (qsizetype at = 0; (at = data.indexOf("stream", at)) >= 0 && total < kInflated;) {
        qsizetype from = at + 6;
        at = from;
        if (from >= 9 && data.mid(from - 9, 3) == "end") continue;
        if (from < data.size() && data.at(from) == '\r') ++from;
        if (from < data.size() && data.at(from) == '\n') ++from;
        // zlib's two header bytes: the rest (fonts, pictures of another kind) isn't text anyway
        if (from + 2 >= data.size() || quint8(data.at(from)) != 0x78) continue;
        const qsizetype end = data.indexOf("endstream", from);
        if (end < 0) break;
        QByteArray packed = data.mid(from, end - from);
        packed.prepend(QByteArray("\x00\x08\x00\x00", 4));   // qUncompress' first guess of the size
        if (packed.size() > 8 * 1024 * 1024) continue;       // a picture
        const QByteArray plain = qUncompress(packed);
        total += plain.size();
        if (const QString w = find(plain); !w.isEmpty()) return w;
        at = end;
    }
    if (data.contains("/Encrypt")) return tr("it’s locked, so it couldn’t be looked through");
    return {};
}
}

Look lookAt(const QString &path)
{
    const QFileInfo info(path);
    if (!windowsProgramKind(path).isEmpty() || isElfProgram(path) || isScript(path) || !packageKind(path).isEmpty())
        return {true, programName(info.fileName()) ? tr("It’s a program. Keep it only if you meant to get one.")
                                                   : tr("It’s a program, though its name doesn’t say so.")};
    if (programName(info.fileName())) return {true, tr("Its name is a program’s.")};
    if (hasMacros(path)) return {true, tr("It carries macros: small programs inside a document.")};

    QMimeDatabase db;
    const QMimeType named = db.mimeTypeForFile(info, QMimeDatabase::MatchExtension), is = db.mimeTypeForFile(info, QMimeDatabase::MatchContent);
    const auto family = [](const QMimeType &t) {
        const QString n = t.name();
        for (const char *f : {"image/", "audio/", "video/"})
            if (n.startsWith(QLatin1String(f))) return QString::fromLatin1(f);
        return QString();
    };
    const bool pdfName = named.inherits(QStringLiteral("application/pdf")), pdf = is.inherits(QStringLiteral("application/pdf"));
    if ((pdfName && !pdf) || (pdf && !pdfName && !named.isDefault()) || (!family(named).isEmpty() && family(is) != family(named) && !is.isDefault()
        && !(family(named) != QLatin1String("image/") && (family(is) == QLatin1String("audio/") || family(is) == QLatin1String("video/")))
        && !named.inherits(QStringLiteral("text/plain")) && !named.inherits(QStringLiteral("application/xml"))))
        return {true, tr("Its name says it’s one kind of file, what’s in it says another.")};

    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {true, tr("It couldn’t be read.")};
    const QByteArray data = f.read(kRead);
    if (pdf) {
        if (const QString w = pdfHides(data); !w.isEmpty()) return {true, tr("Careful: %1.").arg(w)};
    } else if (is.inherits(QStringLiteral("image/svg+xml")) || named.inherits(QStringLiteral("text/html"))) {
        if (data.toLower().contains("<script")) return {true, tr("Careful: %1.").arg(tr("it carries small programs (scripts)"))};
    } else if (data.startsWith(QByteArray("PK\x03\x04", 4)) && !is.name().contains(QLatin1String("officedocument")) && !is.name().contains(QLatin1String("opendocument"))) {
        int programs = 0, all = 0;
        QString first;
        for (const QByteArray &n : detail::zipNames(f)) {
            if (n.endsWith('/')) continue;
            ++all;
            const QString name = QString::fromUtf8(n).section(u'/', -1);
            if (programName(name) && programs++ == 0) first = name;
        }
        if (programs) return {true, tr("There are programs in it, such as %1.").arg(first.left(60))};
        if (all) return {false, tr("checked, %n files in it, no programs").replace(QLatin1String("%n"), QString::number(all))};
    } else if (is.inherits(QStringLiteral("application/x-7z-compressed")) || is.inherits(QStringLiteral("application/vnd.rar")) || is.inherits(QStringLiteral("application/x-tar"))
               || is.inherits(QStringLiteral("application/gzip")) || is.inherits(QStringLiteral("application/x-xz")) || is.inherits(QStringLiteral("application/zstd"))) {
        return {true, tr("It’s packed, so what’s in it couldn’t be checked.")};
    }
    if (f.size() > kRead) return {false, tr("checked as far as its first 48 MB, nothing hidden in it")};
    return {false, tr("checked, nothing hidden in it")};
}

QList<Made> gather(const QString &home, const QStringList &folders, const QString &to, const QString &given, const QString &givenStamp, qint64 since)
{
    QStringList found;
    qint64 total = 0;
    auto take = [&](const QString &path) {
        struct stat st{};
        // A link would point out of the locker; a file with more names isn't only here
        if (::lstat(QFile::encodeName(path).constData(), &st) != 0 || !S_ISREG(st.st_mode) || st.st_size == 0 || st.st_uid != ::getuid()) return;
        if (path == given && fileStamp(path) == givenStamp) return;
        if (st.st_mtim.tv_sec < since) return;   // (as old as it was in the archive)
        if (found.size() >= 60 || total + st.st_size > 8LL * 1024 * 1024 * 1024) return;
        total += st.st_size;
        found << path;
    };
    for (const QFileInfo &i : QDir(home).entryInfoList(QDir::Files, QDir::Time)) take(i.filePath());
    for (const QString &folder : folders) {
        const QString root = home + u'/' + folder;
        if (QFileInfo(root).isSymLink()) continue;
        QDirIterator it(root, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);   // (no links followed, nothing hidden)
        while (it.hasNext() && found.size() < 60) take(it.next());
    }
    QList<Made> made;
    if (found.isEmpty() || !QDir().mkpath(to)) return made;
    for (const QString &path : std::as_const(found)) {
        const QFileInfo info(path);
        const qint64 bytes = info.size();   // (before it moves)
        // One line of plain text as its name, whatever it was
        QString name = info.fileName();
        for (QChar &c : name)
            if (c.category() == QChar::Other_Control || c.category() == QChar::Other_Format || c.category() == QChar::Separator_Line || c.category() == QChar::Separator_Paragraph) c = u'_';
        name = name.right(180);
        if (name.startsWith(u'.')) name.prepend(u'_');
        QString free = name;
        for (int n = 2; QFile::exists(to + u'/' + free); ++n) free = QStringLiteral("%1 (%2)%3").arg(QFileInfo(name).completeBaseName()).arg(n).arg(info.suffix().isEmpty() ? QString() : u'.' + info.suffix());
        if (!QFile::rename(path, to + u'/' + free)) continue;
        QFile::setPermissions(to + u'/' + free, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        made << Made{free, bytes, lookAt(to + u'/' + free)};
    }
    return made;
}

QString keepInDownloads(const QString &path, const QString &original, QString *why)
{
    const QFileInfo info(path);
    if (!info.isFile() || info.isSymLink()) {
        *why = tr("That file isn’t there any more.");
        return {};
    }
    QString folder = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    if (folder.isEmpty() || !QDir().mkpath(folder)) folder = QDir::homePath();
    QString to = folder + u'/' + info.fileName();
    const QString ext = info.suffix().isEmpty() ? QString() : u'.' + info.suffix();
    for (int n = 2; QFile::exists(to); ++n) to = folder + u'/' + info.completeBaseName() + QStringLiteral(" (%1)").arg(n) + ext;
    // (Downloads may be on another disk; rename() copies then)
    if (!QFile::rename(path, to)) {
        *why = tr("It couldn’t be saved in Downloads.");
        return {};
    }
    QFile::setPermissions(to, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther);
    // It stays known as something from outside: programs get the question, the globe shows it
    if (!original.isEmpty()) copyMarks(original, to);
    setMark(to, kMarkSavedBy, QStringLiteral("Just this once"));
    return to;
}
}
