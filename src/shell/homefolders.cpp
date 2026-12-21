// The standard folders' names after a language change (homefolders.h).
//
// xdg-user-dirs names them once, at the first sign-in, in that language
// (~/.config/user-dirs.dirs, and the language in user-dirs.locale) and never
// again. When Zirah's language changes, the professor offers to rename them
// (GuideHost.qml): only folders still called by a standard name, in English or
// in the language they were named in, never one the person named. Names come
// from xdg-user-dirs' own translations (read straight from its .mo files, so
// the old language's too); for the languages it has none in (Urdu, Malay,
// Filipino, Swahili), from Zirah's words.
#include "homefolders.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTranslator>
#include <QUrl>
#include <QtEndian>

#include <memory>

namespace homefolders
{
namespace
{
struct Text
{
    const char *source;
    const char *comment;
};
struct Std
{
    const char *key;
    Text name;   // xdg-user-dirs' English name (its message id)
};
// (in the order the card lists them: the ones people know best first)
const Std kStd[] = {
    {"DOCUMENTS", QT_TRANSLATE_NOOP3("homefolders", "Documents", "a standard folder's name in the home folder")},
    {"DOWNLOAD", QT_TRANSLATE_NOOP3("homefolders", "Downloads", "a standard folder's name in the home folder")},
    {"PICTURES", QT_TRANSLATE_NOOP3("homefolders", "Pictures", "a standard folder's name in the home folder")},
    {"MUSIC", QT_TRANSLATE_NOOP3("homefolders", "Music", "a standard folder's name in the home folder")},
    {"VIDEOS", QT_TRANSLATE_NOOP3("homefolders", "Videos", "a standard folder's name in the home folder")},
    {"DESKTOP", QT_TRANSLATE_NOOP3("homefolders", "Desktop", "a standard folder's name in the home folder")},
    {"PUBLICSHARE", QT_TRANSLATE_NOOP3("homefolders", "Public", "a standard folder's name in the home folder")},
    {"TEMPLATES", QT_TRANSLATE_NOOP3("homefolders", "Templates", "a standard folder's name in the home folder")},
};

QString configHome() { return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation); }
QString dirsFile() { return configHome() + QStringLiteral("/user-dirs.dirs"); }
QString localeFile() { return configHome() + QStringLiteral("/user-dirs.locale"); }
// The language "Keep these names" was said in
QString keptFile() { return configHome() + QStringLiteral("/zirah/folder-names-kept"); }

QString readSmall(const QString &path, qint64 most = 1 << 16)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > most) return {};
    return QString::fromUtf8(f.readAll());
}

bool writeWhole(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(data) == data.size() && f.commit();
}

// "sv_SE.UTF-8@euro" → ["sv_SE", "sv"], as gettext looks them up
QStringList lookups(const QString &locale)
{
    const QString full = locale.section(u'.', 0, 0).section(u'@', 0, 0);
    const QString code = full.section(u'_', 0, 0);
    return full == code ? QStringList{full} : QStringList{full, code};
}
bool english(const QString &locale)
{
    const QString code = locale.section(u'_', 0, 0).section(u'.', 0, 0);
    return code.isEmpty() || code == u"en" || code == u"C" || code == u"POSIX";
}

// A gettext .mo file: message id → translation
QHash<QByteArray, QString> readMo(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > (1 << 20)) return {};
    const QByteArray d = f.readAll();
    if (d.size() < 28) return {};
    const bool little = qFromLittleEndian<quint32>(d.constData()) == 0x950412deu;
    if (!little && qFromBigEndian<quint32>(d.constData()) != 0x950412deu) return {};
    const auto at = [&](qint64 i) -> qint64 {
        if (i < 0 || i + 4 > d.size()) return -1;
        return little ? qFromLittleEndian<quint32>(d.constData() + i) : qFromBigEndian<quint32>(d.constData() + i);
    };
    const qint64 n = at(8), ids = at(12), texts = at(16);
    QHash<QByteArray, QString> out;
    for (qint64 i = 0; i < n && i < 4096; ++i) {
        const qint64 il = at(ids + 8 * i), io = at(ids + 8 * i + 4), tl = at(texts + 8 * i), to = at(texts + 8 * i + 4);
        if (il < 0 || io < 0 || tl < 0 || to < 0 || io + il > d.size() || to + tl > d.size()) continue;
        out.insert(d.mid(io, il), QString::fromUtf8(d.mid(to, tl)));
    }
    return out;
}

// xdg-user-dirs' name for it in a language, or ""
QString xdgName(const QString &locale, const char *source)
{
    static QHash<QString, QHash<QByteArray, QString>> files;
    for (const QString &l : lookups(locale)) {
        if (!files.contains(l))
            files.insert(l, readMo(QStringLiteral("/usr/share/locale/%1/LC_MESSAGES/xdg-user-dirs.mo").arg(l)));
        const QString t = files.value(l).value(QByteArray(source));
        if (!t.isEmpty()) return t;
        if (!files.value(l).isEmpty()) return {};   // the language's file, without this name
    }
    return {};
}

// Zirah's own name for it in a language (its words, src/language), or ""
QString zirahName(const QString &locale, const Text &name)
{
    static QHash<QString, std::shared_ptr<QTranslator>> words;
    for (const QString &l : lookups(locale)) {
        if (!words.contains(l)) {
            auto t = std::make_shared<QTranslator>();
            words.insert(l, t->load(QStringLiteral("/usr/share/zirah/translations/zirah_%1.qm").arg(l)) ? t : nullptr);
        }
        if (const auto &t = words.value(l)) return t->translate("homefolders", name.source, name.comment);
    }
    return {};
}

bool goodName(const QString &n) { return !n.isEmpty() && n.size() < 200 && !n.contains(u'/') && n != u"." && n != u".."; }

// Its name in a language: xdg-user-dirs', else Zirah's, else English
QString nameIn(const QString &locale, const Std &s)
{
    const QString en = QString::fromLatin1(s.name.source);
    if (english(locale)) return en;
    QString n = xdgName(locale, s.name.source);
    if (!goodName(n)) n = zirahName(locale, s.name);
    return goodName(n) ? n : en;
}

// XDG_DOCUMENTS_DIR="$HOME/Dokument" → {DOCUMENTS: "Dokument"}: only folders right in the home folder
QMap<QString, QString> currentNames()
{
    static const QRegularExpression line(QStringLiteral(R"re(^XDG_([A-Z]+)_DIR="\$HOME/((?:[^"\\]|\\.)+)"\s*$)re"));
    QMap<QString, QString> out;
    for (const QString &l : readSmall(dirsFile()).split(u'\n')) {
        const auto m = line.match(l);
        if (!m.hasMatch()) continue;
        QString name;
        const QString raw = m.captured(2);
        for (qsizetype i = 0; i < raw.size(); ++i) name += raw[i] == u'\\' && i + 1 < raw.size() ? raw[++i] : raw[i];
        if (goodName(name)) out.insert(m.captured(1), name);
    }
    return out;
}

// user-dirs.dirs with these folders' new names, the rest of it as it was
bool writeNames(const QMap<QString, QString> &changed)
{
    QStringList lines = readSmall(dirsFile()).split(u'\n');
    static const QRegularExpression key(QStringLiteral(R"(^XDG_([A-Z]+)_DIR=)"));
    for (QString &l : lines) {
        const auto m = key.match(l);
        if (!m.hasMatch() || !changed.contains(m.captured(1))) continue;
        QString esc;
        for (const QChar c : changed.value(m.captured(1))) {
            if (c == u'"' || c == u'\\' || c == u'$' || c == u'`') esc += u'\\';
            esc += c;
        }
        l = QStringLiteral("XDG_%1_DIR=\"$HOME/%2\"").arg(m.captured(1), esc);
    }
    return writeWhole(dirsFile(), lines.join(u'\n').toUtf8());
}

bool emptyFolder(const QString &path)
{
    return QDir(path).isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
}

// ---- the new paths where Zirah kept the old ones ----
QJsonValue moveIn(const QJsonValue &v, const QMap<QString, QString> &moves, bool &changed)
{
    if (v.isString()) {
        const QString was = v.toString(), now = movedPath(was, moves);
        if (now != was) changed = true;
        return now;
    }
    if (v.isArray()) {
        QJsonArray a = v.toArray();
        for (qsizetype i = 0; i < a.size(); ++i) a[i] = moveIn(a[i], moves, changed);
        return a;
    }
    if (v.isObject()) {
        // (paths as keys too: settings kept per folder)
        const QJsonObject o = v.toObject();
        QJsonObject out;
        for (auto it = o.begin(); it != o.end(); ++it) {
            const QString key = movedPath(it.key(), moves);
            if (key != it.key()) changed = true;
            out.insert(key, moveIn(it.value(), moves, changed));
        }
        return out;
    }
    return v;
}

// Files' pins (the GTK bookmarks file) and Zirah's settings and flows, ~/.config/zirah
// (not the shell's own: it changes its paths itself, ShellController::foldersMoved)
void moveReferences(const QMap<QString, QString> &moves)
{
    const QString marks = configHome() + QStringLiteral("/gtk-3.0/bookmarks");
    if (QFileInfo::exists(marks)) {
        QStringList lines = readSmall(marks, 1 << 20).split(u'\n');
        bool changed = false;
        for (QString &l : lines) {
            const QString url = l.section(u' ', 0, 0), label = l.section(u' ', 1);
            if (!url.startsWith(QLatin1String("file://"))) continue;
            const QString was = QUrl(url).toLocalFile(), now = movedPath(was, moves);
            if (now == was) continue;
            l = QString::fromUtf8(QUrl::fromLocalFile(now).toEncoded()) + (label.isEmpty() ? QString() : u' ' + label);
            changed = true;
        }
        if (changed) writeWhole(marks, lines.join(u'\n').toUtf8());
    }
    const QString own = configHome() + QStringLiteral("/zirah");
    const QString shell = own + QStringLiteral("/shell.json");
    // (Workflows' flows too, *.fxflow: its agent then watches the new folders)
    QDirIterator it(own, {QStringLiteral("*.json"), QStringLiteral("*.fxflow")}, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
    for (int n = 0; it.hasNext() && n < 500; ++n) {
        const QString path = it.next();
        if (path == shell || it.fileInfo().size() > (4 << 20) || path.mid(own.size()).count(u'/') > 3) continue;
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) continue;
        QJsonParseError e;
        const QJsonDocument d = QJsonDocument::fromJson(f.readAll(), &e);
        f.close();
        if (e.error != QJsonParseError::NoError) continue;
        bool changed = false;
        const QJsonValue v = moveIn(d.isArray() ? QJsonValue(d.array()) : QJsonValue(d.object()), moves, changed);
        if (changed) writeWhole(path, (v.isArray() ? QJsonDocument(v.toArray()) : QJsonDocument(v.toObject())).toJson());
    }
}
}   // namespace

QString movedPath(const QString &path, const QMap<QString, QString> &moves)
{
    if (path.startsWith(QLatin1String("file://"))) {
        const QUrl u(path);
        if (!u.isLocalFile()) return path;
        const QString was = u.toLocalFile(), now = movedPath(was, moves);
        return now == was ? path : QUrl::fromLocalFile(now).toString();
    }
    const QString home = QDir::homePath();
    for (auto it = moves.cbegin(); it != moves.cend(); ++it) {
        const QString from = it.key(), to = it.value();
        for (const auto &[a, b] : {std::pair{from, to}, std::pair{u'~' + from.mid(home.size()), u'~' + to.mid(home.size())}}) {
            if (path == a) return b;
            if (path.startsWith(a + u'/')) return b + path.mid(a.size());
        }
    }
    return path;
}

QString language()
{
    const QString l = qEnvironmentVariable("LANG").section(u'.', 0, 0).section(u'@', 0, 0);
    return l.isEmpty() ? QStringLiteral("C") : l;
}

QList<Folder> outOfLanguage()
{
    const QString now = language();
    if (readSmall(keptFile()).trimmed() == now) return {};   // "Keep these names", in this language
    // The language they were named in. (xdg-user-dirs names them in English
    // where it has no names of its own: Urdu's then come from Zirah.)
    const QString before = readSmall(localeFile()).trimmed().section(u'.', 0, 0);
    QList<Folder> out;
    const QMap<QString, QString> names = currentNames();
    for (const Std &s : kStd) {
        const QString name = names.value(QString::fromLatin1(s.key));
        if (name.isEmpty()) continue;
        const QString want = nameIn(now, s);
        if (name == want) continue;
        // Only a standard name: English, or the language it was named in
        if (name != QLatin1String(s.name.source) && name != nameIn(before, s)) continue;
        out << Folder{QString::fromLatin1(s.key), name, want};
    }
    return out;
}

QStringList rename(const QList<Folder> &folders, QMap<QString, QString> *moves)
{
    const QString home = QDir::homePath();
    QMap<QString, QString> changed, moved;
    QStringList stayed;
    for (const Folder &f : folders) {
        if (!goodName(f.from) || !goodName(f.to)) continue;
        const QString from = home + u'/' + f.from, to = home + u'/' + f.to;
        const QFileInfo a(from), b(to);
        bool ok = false;
        if (!a.exists() && !b.exists()) ok = QDir().mkpath(to);
        else if (!a.exists()) ok = b.isDir();
        else if (!a.isDir()) ok = false;
        else if (!b.exists() && !b.isSymLink()) ok = QDir().rename(from, to);
        else if (b.isDir() && !b.isSymLink() && emptyFolder(to)) ok = QDir().rmdir(to) && QDir().rename(from, to);
        else if (b.isDir() && emptyFolder(from)) ok = QDir().rmdir(from);   // the new one is there already, with files
        if (!ok) { stayed << f.from; continue; }
        changed.insert(f.key, f.to);
        if (a.exists()) moved.insert(from, to);
    }
    if (!changed.isEmpty()) writeNames(changed);
    writeWhole(localeFile(), language().toUtf8());
    if (!moved.isEmpty()) moveReferences(moved);
    if (moves) *moves = moved;
    return stayed;
}

void keep() { writeWhole(keptFile(), language().toUtf8()); }
}
