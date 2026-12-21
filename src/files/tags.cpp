// Colour tags and renaming many at once.
//
// Tags are kept on the file itself, in the freedesktop.org extended
// attribute user.xdg.tags (comma separated, as other file managers keep
// theirs; Files' colours are the words red, orange, yellow, green, blue,
// purple and gray, and other tags there are kept as they are). FAT and exFAT
// drives can't keep them.
//
// Renaming many: find and replace, numbering, or adding text, shown first
// (renamePreview) and done in two steps, so names can swap; Undo puts every
// name back.
#include "fileops.h"
#include "folder.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <cerrno>
#include <sys/xattr.h>

namespace
{
const char *kTagAttr = "user.xdg.tags";

QStringList readTags(const QString &path)
{
    char buf[1024];
    const ssize_t n = ::getxattr(QFile::encodeName(path).constData(), kTagAttr, buf, sizeof buf);
    if (n <= 0) return {};
    QStringList out;
    for (const QString &t : QString::fromUtf8(buf, int(n)).split(',', Qt::SkipEmptyParts)) out << t.trimmed();
    return out;
}

/** "" or an errno */
int writeTags(const QString &path, const QStringList &tags)
{
    const QByteArray file = QFile::encodeName(path);
    if (tags.isEmpty()) {
        if (::removexattr(file.constData(), kTagAttr) != 0 && errno != ENODATA) return errno;
        return 0;
    }
    const QByteArray value = tags.join(',').toUtf8();
    return ::setxattr(file.constData(), kTagAttr, value.constData(), size_t(value.size()), 0) == 0 ? 0 : errno;
}

struct Spec {
    QString mode, find, replace, base, text, where;
    bool matchCase = false;
    int start = 1, digits = 2;
};

Spec specFrom(const QVariantMap &m)
{
    Spec s;
    s.mode = m.value("mode", "replace").toString();
    s.find = m.value("find").toString();
    s.replace = m.value("replace").toString();
    s.matchCase = m.value("matchCase").toBool();
    s.base = m.value("base").toString();
    s.start = m.value("start", 1).toInt();
    s.digits = std::clamp(m.value("digits", 2).toInt(), 1, 6);
    s.text = m.value("text").toString();
    s.where = m.value("where", "after").toString();
    return s;
}

/** The new name for the n-th (the extension is kept) */
QString newName(const QFileInfo &info, const Spec &s, int n)
{
    const QString name = info.fileName();
    const bool dir = info.isDir();
    const QString stem = dir || info.completeBaseName().isEmpty() ? name : info.completeBaseName();
    const QString ext = stem == name ? QString() : "." + info.suffix();
    if (s.mode == "number") {
        const QString number = QString::number(s.start + n).rightJustified(s.digits, '0');
        return (s.base.trimmed().isEmpty() ? stem : s.base.trimmed()) + " " + number + ext;
    }
    if (s.mode == "add") return s.where == "before" ? s.text + stem + ext : stem + s.text + ext;
    if (s.find.isEmpty()) return name;
    QString changed = stem;
    changed.replace(s.find, s.replace, s.matchCase ? Qt::CaseSensitive : Qt::CaseInsensitive);
    return changed + ext;
}

QString whyNot(const QString &name)
{
    if (name.trimmed().isEmpty()) return QCoreApplication::translate("FileOps", "no name");
    if (name.contains('/')) return QCoreApplication::translate("FileOps", "has a “/”");
    if (name == "." || name == "..") return QCoreApplication::translate("FileOps", "not allowed");
    if (name.toUtf8().size() > 255) return QCoreApplication::translate("FileOps", "too long");
    return {};
}
}

QVariantList FileOps::tagColors() const
{
    return {QVariantMap{{"key", "red"}, {"label", tr("Red")}, {"color", "#EF4444"}},
            QVariantMap{{"key", "orange"}, {"label", tr("Orange")}, {"color", "#F97316"}},
            QVariantMap{{"key", "yellow"}, {"label", tr("Yellow")}, {"color", "#EAB308"}},
            QVariantMap{{"key", "green"}, {"label", tr("Green")}, {"color", "#22C55E"}},
            QVariantMap{{"key", "blue"}, {"label", tr("Blue")}, {"color", "#3B82F6"}},
            QVariantMap{{"key", "purple"}, {"label", tr("Purple")}, {"color", "#A855F7"}},
            QVariantMap{{"key", "gray"}, {"label", tr("Gray")}, {"color", "#94A3B8"}}};
}

QStringList FileOps::tagsOf(const QStringList &paths) const
{
    // The colours every one of them has
    QStringList common;
    bool first = true;
    for (const QString &p : paths) {
        const QStringList t = readTags(p);
        if (first) { common = t; first = false; }
        else common.erase(std::remove_if(common.begin(), common.end(), [&t](const QString &c) { return !t.contains(c); }), common.end());
    }
    return common;
}

QString FileOps::setTag(const QStringList &paths, const QString &color, bool on)
{
    int failed = 0, unsupported = 0;
    for (const QString &p : paths) {
        QStringList t = readTags(p);
        if (on == t.contains(color)) continue;
        if (on) t << color;
        else t.removeAll(color);
        const int err = writeTags(p, t);
        if (err == ENOTSUP || err == EOPNOTSUPP) ++unsupported;
        else if (err) ++failed;
    }
    if (unsupported) return tr("This drive can’t keep tags (FAT and exFAT drives can’t).");
    if (failed) return tr("Couldn't tag %1 of them.").arg(failed);
    return {};
}

QVariantList FileOps::renamePreview(const QStringList &paths, const QVariantMap &specMap) const
{
    const Spec s = specFrom(specMap);
    QVariantList out;
    QHash<QString, int> seen;   // new full paths, to find two the same
    QSet<QString> leaving;
    for (const QString &p : paths) leaving.insert(QDir::cleanPath(p));
    QList<QPair<QString, QString>> pairs;
    for (int i = 0; i < paths.size(); ++i) {
        const QFileInfo info(paths.at(i));
        const QString to = newName(info, s, i);
        pairs << qMakePair(info.absoluteFilePath(), info.absolutePath() + "/" + to);
        seen[info.absolutePath() + "/" + to]++;
    }
    for (const auto &pr : pairs) {
        const QString to = QFileInfo(pr.second).fileName();
        QString clash = whyNot(to);
        if (clash.isEmpty() && seen.value(pr.second) > 1) clash = tr("two would be called this");
        // Something else already called that (not one of these, which move out of the way)
        if (clash.isEmpty() && pr.second != pr.first && QFileInfo::exists(pr.second) && !leaving.contains(QDir::cleanPath(pr.second)))
            clash = tr("already here");
        out << QVariantMap{{"from", QFileInfo(pr.first).fileName()}, {"to", to}, {"same", pr.first == pr.second}, {"clash", clash}};
    }
    return out;
}

QString FileOps::renameMany(const QStringList &paths, const QVariantMap &specMap)
{
    const QVariantList preview = renamePreview(paths, specMap);
    for (const QVariant &v : preview)
        if (!v.toMap().value("clash").toString().isEmpty()) return tr("Some names clash; change them first.");
    // Two steps: each to a passing name, then to its own (so A↔B can swap)
    QList<QPair<QString, QString>> moves;
    for (int i = 0; i < paths.size(); ++i) {
        const QFileInfo info(paths.at(i));
        const QString to = info.absolutePath() + "/" + preview.at(i).toMap().value("to").toString();
        if (to != info.absoluteFilePath()) moves << qMakePair(info.absoluteFilePath(), to);
    }
    if (moves.isEmpty()) return tr("Nothing would change.");
    QList<QPair<QString, QString>> passing;
    for (int i = 0; i < moves.size(); ++i) {
        const QString tmp = QFileInfo(moves.at(i).first).absolutePath() + "/.zirah-renaming-" + QString::number(i) + "-" + QFileInfo(moves.at(i).first).fileName();
        if (!QFile::rename(moves.at(i).first, tmp)) {
            for (const auto &back : passing) QFile::rename(back.second, back.first);
            return tr("Couldn't rename “%1”.").arg(QFileInfo(moves.at(i).first).fileName());
        }
        passing << qMakePair(moves.at(i).first, tmp);
    }
    QList<QPair<QString, QString>> done;   // (new, old), for Undo
    QStringList failed;
    for (int i = 0; i < moves.size(); ++i) {
        if (QFile::rename(passing.at(i).second, moves.at(i).second)) done << qMakePair(moves.at(i).second, moves.at(i).first);
        else if (QFile::rename(passing.at(i).second, moves.at(i).first)) failed << QFileInfo(moves.at(i).first).fileName();
    }
    if (!done.isEmpty()) pushUndo({"rename", done.size() == 1 ? tr("Undo Rename") : tr("Undo Rename of %1 Items").arg(done.size()), done, {}});
    if (!failed.isEmpty()) return tr("Couldn't rename %1.").arg(failed.join(", "));
    return {};
}
