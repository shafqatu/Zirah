// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// "Open it just this once" (src/once/CONTRACT.md), the part many programs
// share: where a file came from (extended attributes), the person's settings,
// which files Zirah asks about before opening them, and starting one.
// Header only: the opener (opener.cpp) is built into most Zirah programs.
//
// What's read here may come from anyone (a mail attachment, a download), so
// nothing is unpacked: a document's list of parts is enough to see macros.
#include "packagekind.h"

#include <QByteArray>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMimeDatabase>
#include <QSaveFile>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <sys/stat.h>
#if defined(Q_OS_LINUX)
#include <sys/xattr.h>
#endif

namespace zirah::once
{
inline constexpr const char *kProgram = "/usr/bin/zirah-once";

// ---- Where a file came from -------------------------------------------------------

inline constexpr const char *kMarkUrl = "user.xdg.origin.url";
inline constexpr const char *kMarkPage = "user.xdg.referrer.url";
inline constexpr const char *kMarkSavedBy = "user.zirah.saved-by";
inline constexpr const char *kMarkMailFrom = "user.zirah.mail-from";
inline constexpr const char *kMarkNewSender = "user.zirah.new-sender";
inline constexpr const char *kMarkWhen = "user.zirah.downloaded";   // when it was saved: "2026-12-18T14:21:00Z" (Downloads' and Nearby Share's mark)
inline constexpr const char *kMarkOpened = "user.zirah.opened";

inline QString readMark(const QString &path, const char *name)
{
#if defined(Q_OS_LINUX)
    char buf[16384];   // (Chrome writes whole signed addresses, longer than ours)
    const ssize_t n = ::getxattr(QFile::encodeName(path).constData(), name, buf, sizeof buf);
    if (n <= 0) return {};
    // One line of plain text, whoever wrote it
    QString s = QString::fromUtf8(buf, n);
    for (QChar &c : s)
        if (c.category() == QChar::Other_Control || c.category() == QChar::Separator_Line || c.category() == QChar::Separator_Paragraph) c = u' ';
    return s.trimmed();
#else
    Q_UNUSED(path) Q_UNUSED(name)
    return {};
#endif
}

/** Sets a mark ("" takes it off). False when this disk can't keep them (a FAT stick). */
inline bool setMark(const QString &path, const char *name, const QString &value)
{
#if defined(Q_OS_LINUX)
    const QByteArray file = QFile::encodeName(path);
    if (value.isEmpty()) return ::removexattr(file.constData(), name) == 0;
    const QByteArray v = value.toUtf8().left(2000);
    return ::setxattr(file.constData(), name, v.constData(), size_t(v.size()), 0) == 0;
#else
    Q_UNUSED(path) Q_UNUSED(name) Q_UNUSED(value)
    return false;
#endif
}

struct Origin
{
    QString url, page;        // where it was downloaded from, and the page it was on
    QString savedBy;          // "Firefox", "Downloads", "Mail"…
    QString mailFrom;         // who sent it
    bool newSender = false;   // you had never written to them
    QDateTime when;           // when it was saved, if that's known
    bool known() const { return !url.isEmpty() || !page.isEmpty() || !savedBy.isEmpty() || !mailFrom.isEmpty(); }
    /** The site, for people: "tinytasks.example", or "". */
    QString site() const
    {
        for (const QString &u : {url, page}) {
            const QString h = QUrl(u).host();
            if (!h.isEmpty()) return h.startsWith(QLatin1String("www.")) ? h.mid(4) : h;
        }
        return {};
    }
};

inline Origin originOf(const QString &path)
{
    Origin o;
    o.url = readMark(path, kMarkUrl);
    o.page = readMark(path, kMarkPage);
    o.savedBy = readMark(path, kMarkSavedBy);
    o.mailFrom = readMark(path, kMarkMailFrom);
    o.newSender = readMark(path, kMarkNewSender) == QLatin1String("1");
    o.when = QDateTime::fromString(readMark(path, kMarkWhen), Qt::ISODate);
    return o;
}

/** An address without its sign-in part: marks are read by other programs too. */
inline QString plainAddress(const QString &address)
{
    QUrl u(address);
    if (!u.isValid() || (u.scheme() != QLatin1String("http") && u.scheme() != QLatin1String("https") && u.scheme() != QLatin1String("ftp"))) return {};
    u.setUserInfo(QString());
    u.setFragment(QString());
    if (u.hasQuery()) u.setQuery(QString());   // signed links carry keys in there
    return u.toString(QUrl::FullyEncoded);
}

inline void markWhen(const QString &path) { setMark(path, kMarkWhen, QDateTime::currentDateTimeUtc().toString(Qt::ISODate)); }

inline void markDownloaded(const QString &path, const QString &url, const QString &page, const QString &savedBy)
{
    setMark(path, kMarkUrl, plainAddress(url));
    setMark(path, kMarkPage, plainAddress(page));
    setMark(path, kMarkSavedBy, savedBy);
    markWhen(path);
}

inline void markMail(const QString &path, const QString &from, bool newSender)
{
    setMark(path, kMarkSavedBy, QStringLiteral("Mail"));
    setMark(path, kMarkMailFrom, from);
    setMark(path, kMarkNewSender, newSender ? QStringLiteral("1") : QString());
    markWhen(path);
}

/** A copy of a file, or a file taken out of an archive, came from the same place. */
inline void copyMarks(const QString &from, const QString &to)
{
    for (const char *m : {kMarkUrl, kMarkPage, kMarkSavedBy, kMarkMailFrom, kMarkNewSender, kMarkWhen})
        if (const QString v = readMark(from, m); !v.isEmpty()) setMark(to, m, v);
}

// ---- The person chose "Open normally" ------------------------------------------------

inline QString fileStamp(const QString &path)
{
    struct stat st{};
    if (::stat(QFile::encodeName(path).constData(), &st) != 0) return {};
    return QString::number(qint64(st.st_size)) + u':' + QString::number(qint64(st.st_mtime));
}
inline bool openedNormally(const QString &path)
{
    const QString v = readMark(path, kMarkOpened);
    return !v.isEmpty() && v == fileStamp(path);
}
inline void rememberOpened(const QString &path) { setMark(path, kMarkOpened, fileStamp(path)); }

// ---- Settings (~/.config/zirah/once.json) ----------------------------------------------

struct Settings
{
    bool askPrograms = true, askMacros = true, askAttachments = true, askLinks = false;
    QString internet = QStringLiteral("off");    // "off", "ask", "on"
    QString clipboard = QStringLiteral("in");    // "in", "both"
    QString files = QStringLiteral("ask");       // "ask", "never"

    static QString path() { return QDir::homePath() + QStringLiteral("/.config/zirah/once.json"); }
    static Settings load()
    {
        Settings s;
        QFile f(path());
        if (!f.open(QIODevice::ReadOnly)) return s;
        const QJsonObject o = QJsonDocument::fromJson(f.read(64 * 1024)).object();
        s.askPrograms = o.value(QLatin1String("ask.programs")).toBool(s.askPrograms);
        s.askMacros = o.value(QLatin1String("ask.macros")).toBool(s.askMacros);
        s.askAttachments = o.value(QLatin1String("ask.attachments")).toBool(s.askAttachments);
        s.askLinks = o.value(QLatin1String("ask.links")).toBool(s.askLinks);
        const auto oneOf = [&o](const char *key, const QStringList &values, QString *to) {
            const QString v = o.value(QLatin1String(key)).toString();
            if (values.contains(v)) *to = v;
        };
        oneOf("internet", {QStringLiteral("off"), QStringLiteral("ask"), QStringLiteral("on")}, &s.internet);
        oneOf("clipboard", {QStringLiteral("in"), QStringLiteral("both")}, &s.clipboard);
        oneOf("files", {QStringLiteral("ask"), QStringLiteral("never")}, &s.files);
        return s;
    }
    bool save() const
    {
        QDir().mkpath(QFileInfo(path()).path());
        QSaveFile f(path());
        if (!f.open(QIODevice::WriteOnly)) return false;
        f.write(QJsonDocument(QJsonObject{{"ask.programs", askPrograms}, {"ask.macros", askMacros}, {"ask.attachments", askAttachments},
                                          {"ask.links", askLinks}, {"internet", internet}, {"clipboard", clipboard}, {"files", files}})
                    .toJson(QJsonDocument::Indented));
        return f.commit();
    }
};

// ---- What a file is, for a once-locker -----------------------------------------------------

enum class Kind { None, Windows, Linux, Document, Link };
inline QString kindName(Kind k)
{
    switch (k) {
    case Kind::Windows: return QStringLiteral("windows");
    case Kind::Linux: return QStringLiteral("linux");
    case Kind::Document: return QStringLiteral("document");
    case Kind::Link: return QStringLiteral("link");
    default: return {};
    }
}

/** A script with a "#!" line for a shell, Python or Perl: it runs in a fresh Debian box. */
inline bool isScript(const QString &path)
{
    QFile f(path);
    return QFileInfo(path).isFile() && f.open(QIODevice::ReadOnly) && f.read(2) == "#!";
}

/** A plain Linux program file (not an AppImage). */
inline bool isElfProgram(const QString &path)
{
    QFile f(path);
    if (!QFileInfo(path).isFile() || !f.open(QIODevice::ReadOnly)) return false;
    const QByteArray head = f.read(20);
    if (!head.startsWith("\x7f" "ELF") || head.size() < 18) return false;
    const int type = quint8(head.at(5)) == 2 ? quint8(head.at(17)) : quint8(head.at(16));
    return type == 2 || (type == 3 && !QFileInfo(path).fileName().contains(QLatin1String(".so")));
}

inline Kind kindOf(const QString &fileOrUrl)
{
    if (fileOrUrl.startsWith(QLatin1String("http://"), Qt::CaseInsensitive) || fileOrUrl.startsWith(QLatin1String("https://"), Qt::CaseInsensitive))
        return Kind::Link;
    const QFileInfo info(fileOrUrl);
    if (!info.isFile()) return Kind::None;
    const QString package = packageKind(fileOrUrl);
    if (package == QLatin1String("windows")) return Kind::Windows;
    if (package == QLatin1String("deb") || package == QLatin1String("rpm") || package == QLatin1String("appimage")) return Kind::Linux;
    if (!package.isEmpty()) return Kind::None;   // Flatpaks need the Store; type-1 AppImages don't run
    if (isScript(fileOrUrl) || isElfProgram(fileOrUrl)) return Kind::Linux;
    return Kind::Document;
}

/** "Open just this once" makes sense for it (Files' menu). */
inline bool canOpen(const QString &fileOrUrl) { return !qEnvironmentVariableIsSet("ZIRAH_ONCE") && kindOf(fileOrUrl) != Kind::None; }

// ---- Macros ------------------------------------------------------------------------------------

namespace detail
{
inline quint16 u16(const QByteArray &b, qsizetype at) { return at >= 0 && at + 2 <= b.size() ? quint16(quint8(b.at(at)) | (quint8(b.at(at + 1)) << 8)) : quint16(0); }
inline quint32 u32(const QByteArray &b, qsizetype at) { return quint32(u16(b, at)) | (quint32(u16(b, at + 2)) << 16); }

/** The names in a zip's list of parts (nothing is unpacked), 5,000 at most. */
inline QList<QByteArray> zipNames(QFile &f)
{
    const qint64 size = f.size();
    const qint64 tail = qMin<qint64>(size, 66 * 1024);
    if (!f.seek(size - tail)) return {};
    const QByteArray end = f.read(tail);
    const qsizetype at = end.lastIndexOf(QByteArray("PK\x05\x06", 4));
    if (at < 0) return {};
    const quint32 length = u32(end, at + 12), offset = u32(end, at + 16);
    if (length > 8 * 1024 * 1024 || qint64(offset) + length > size || !f.seek(offset)) return {};
    const QByteArray dir = f.read(length);
    QList<QByteArray> names;
    qsizetype p = 0;
    while (p + 46 <= dir.size() && names.size() < 5000 && dir.mid(p, 4) == QByteArray("PK\x01\x02", 4)) {
        const int n = u16(dir, p + 28), extra = u16(dir, p + 30), comment = u16(dir, p + 32);
        names << dir.mid(p + 46, n);
        p += 46 + n + extra + comment;
    }
    return names;
}
}   // namespace detail

/** A Word, Excel, PowerPoint or LibreOffice file that carries small programs. */
inline bool hasMacros(const QString &path)
{
    QFile f(path);
    if (!QFileInfo(path).isFile() || !f.open(QIODevice::ReadOnly)) return false;
    const QByteArray head = f.read(8);
    if (head.startsWith(QByteArray("PK\x03\x04", 4))) {
        for (const QByteArray &raw : detail::zipNames(f)) {
            const QByteArray n = raw.toLower();
            if (n.endsWith("vbaproject.bin") || n.endsWith("vbadata.xml")) return true;   // Office's
            if ((n.startsWith("basic/") && n != "basic/" && !n.endsWith("script-lc.xml") && n.endsWith(".xml")) || (n.startsWith("scripts/") && !n.endsWith('/')))
                return true;                                                              // LibreOffice's
        }
        return false;
    }
    if (head.startsWith("\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1")) {
        // An older Office file: its macros are in a folder named _VBA_PROJECT_CUR or
        // Macros, holding _VBA_PROJECT (names are UTF-16 in the file's own list)
        static const QByteArray name = [] {
            QByteArray b;
            for (const char c : QByteArray("_VBA_PROJECT")) b.append(c).append('\0');
            return b;
        }();
        f.seek(0);
        QByteArray last;
        for (qint64 read = 0; read < 64LL * 1024 * 1024;) {
            const QByteArray part = f.read(1 << 20);
            if (part.isEmpty()) break;
            if ((last + part).contains(name)) return true;
            last = part.right(name.size());
            read += part.size();
        }
    }
    return false;
}

// ---- Ask first? ------------------------------------------------------------------------------------

/** Why Zirah asks before opening it: "program", "macros", "new-sender", or "". */
inline QString whyAsk(const QString &path, const Settings &s = Settings::load())
{
    // (Inside a once-locker everything is in its own walls already)
    if (qEnvironmentVariableIsSet("ZIRAH_ONCE") || !QFile::exists(QString::fromLatin1(kProgram)) || openedNormally(path)) return {};
    const Kind kind = kindOf(path);
    if (kind == Kind::None) return {};
    const Origin o = originOf(path);
    if (kind == Kind::Windows || kind == Kind::Linux) return s.askPrograms && o.known() ? QStringLiteral("program") : QString();
    if (s.askAttachments && o.newSender && !o.mailFrom.isEmpty()) return QStringLiteral("new-sender");
    if (s.askMacros && hasMacros(path)) return QStringLiteral("macros");
    return {};
}
}   // namespace zirah::once
