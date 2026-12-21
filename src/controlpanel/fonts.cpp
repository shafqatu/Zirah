#include "fonts.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHash>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QUrl>

FontCatalog::FontCatalog(QObject *parent) : QObject(parent) { reload(); }

QString FontCatalog::userFolder() const
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/fonts";
}

void FontCatalog::reload()
{
    // fontconfig's own list: family, style, file and spacing (100 = monospaced).
    QProcess p;
    p.start("fc-list", {"--format", "%{family[0]}\t%{style[0]}\t%{file}\t%{spacing}\n"});
    p.waitForFinished(8000);
    struct Fam { int styles = 0; bool user = false, mono = false; QSet<QString> seen; };
    QHash<QString, Fam> fams;
    const QString mine = userFolder() + "/";
    const QString mineOld = QDir::homePath() + "/.fonts/";
    for (const QString &line : QString::fromUtf8(p.readAllStandardOutput()).split('\n', Qt::SkipEmptyParts)) {
        const QStringList f = line.split('\t');
        if (f.size() < 4 || f.at(0).isEmpty()) continue;
        Fam &fam = fams[f.at(0)];
        if (!fam.seen.contains(f.at(1))) { fam.seen.insert(f.at(1)); ++fam.styles; }
        if (f.at(2).startsWith(mine) || f.at(2).startsWith(mineOld)) fam.user = true;
        if (f.at(3) == "100") fam.mono = true;
    }
    QStringList names = fams.keys();
    std::sort(names.begin(), names.end(), [](const QString &a, const QString &b) { return a.localeAwareCompare(b) < 0; });
    m_families.clear();
    for (const QString &n : names) {
        const Fam &f = fams.value(n);
        m_families << QVariantMap{{"name", n}, {"styles", f.styles}, {"user", f.user}, {"monospace", f.mono}};
    }
    emit changed();
}

QStringList FontCatalog::names(bool monospaceOnly) const
{
    QStringList out;
    for (const QVariant &v : m_families) {
        const QVariantMap m = v.toMap();
        if (!monospaceOnly || m.value("monospace").toBool()) out << m.value("name").toString();
    }
    return out;
}

// A font file is what its name says and what FreeType can read; anything
// else (a renamed program, a damaged download) is refused.
QString FontCatalog::check(const QString &path) const
{
    const QFileInfo info(path);
    const QString name = info.fileName();
    if (!info.isFile()) return tr("%1 isn't a file.").arg(name);
    if (info.size() > 40 * 1024 * 1024) return tr("%1 is too big to be a font.").arg(name);
    const QString ext = info.suffix().toLower();
    static const QHash<QString, QList<QByteArray>> magic{
        {"ttf", {QByteArray("\x00\x01\x00\x00", 4), "true", "OTTO"}}, {"otf", {"OTTO", QByteArray("\x00\x01\x00\x00", 4)}},
        {"ttc", {"ttcf"}}, {"otc", {"ttcf"}}, {"woff", {"wOFF"}}, {"woff2", {"wOF2"}}};
    if (!magic.contains(ext)) return tr("%1 isn't a font file (.ttf, .otf, .ttc, .woff or .woff2).").arg(name);
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return tr("%1 can't be read.").arg(name);
    const QByteArray head = f.read(4);
    bool ok = false;
    for (const QByteArray &m : magic.value(ext)) ok = ok || head == m;
    if (!ok) return tr("%1 isn't really a font: its contents don't match its name.").arg(name);
    const int id = QFontDatabase::addApplicationFont(path);
    if (id < 0) return tr("%1 is damaged or in a format this computer can't read.").arg(name);
    QFontDatabase::removeApplicationFont(id);
    return {};
}

void FontCatalog::install(const QVariantList &files)
{
    if (m_busy) return;
    const QString dir = userFolder();
    QDir().mkpath(dir);
    QStringList refused, done;
    for (const QVariant &v : files) {
        QString path = v.toString();
        if (path.startsWith("file:")) path = QUrl(path).toLocalFile();
        if (const QString why = check(path); !why.isEmpty()) { refused << why; continue; }
        const QFileInfo info(path);
        if (info.absolutePath() == QFileInfo(dir).absoluteFilePath()) { done << info.fileName(); continue; }
        // Safe file name: letters, digits and a few signs
        QString base = info.completeBaseName();
        base.replace(QRegularExpression("[^A-Za-z0-9 ._+-]"), "_");
        const QString ext = info.suffix().toLower();
        QString target = dir + "/" + base + "." + ext;
        for (int n = 2; QFileInfo::exists(target) && n < 1000; ++n) {
            QFile a(target), b(path);
            if (a.size() == b.size() && a.open(QIODevice::ReadOnly) && b.open(QIODevice::ReadOnly) && a.readAll() == b.readAll()) break;
            target = dir + "/" + base + QString("-%1.").arg(n) + ext;
        }
        if (!QFileInfo::exists(target) && !QFile::copy(path, target)) { refused << tr("%1 couldn't be copied.").arg(info.fileName()); continue; }
        QFile::setPermissions(target, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther);
        done << info.fileName();
    }
    QString message;
    if (!done.isEmpty()) message = done.size() == 1 ? tr("Installed %1.").arg(done.first()) : tr("Installed %1 font files.").arg(done.size());
    if (!refused.isEmpty()) message += (message.isEmpty() ? "" : " ") + refused.join(" ");
    if (done.isEmpty()) { emit installed(message); return; }
    refreshCache(message);
}

void FontCatalog::refreshCache(const QString &message)
{
    m_busy = true;
    emit busyChanged();
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p, message] {
        p->deleteLater();
        m_busy = false;
        emit busyChanged();
        reload();
        emit installed(message);
    });
    p->start("fc-cache", {"-f", userFolder()});
}

QString FontCatalog::remove(const QString &family)
{
    // Only files in this person's own font folders
    QProcess p;
    p.start("fc-list", {"--format", "%{file}\n", family});
    p.waitForFinished(5000);
    const QString mine = userFolder() + "/", mineOld = QDir::homePath() + "/.fonts/";
    int removed = 0;
    for (const QString &file : QString::fromUtf8(p.readAllStandardOutput()).split('\n', Qt::SkipEmptyParts)) {
        const QString canon = QFileInfo(file).absoluteFilePath();
        if (!canon.startsWith(mine) && !canon.startsWith(mineOld)) continue;
        if (QFile::remove(canon)) ++removed;
    }
    if (!removed) return tr("%1 came with Zirah, so it stays.").arg(family);
    refreshCache(tr("Removed %1.").arg(family));
    return {};
}

QVariantList FontCatalog::findFontFiles() const
{
    QVariantList out;
    const QStringList exts{"*.ttf", "*.otf", "*.ttc", "*.otc", "*.woff", "*.woff2", "*.TTF", "*.OTF"};
    for (auto loc : {QStandardPaths::DownloadLocation, QStandardPaths::DesktopLocation, QStandardPaths::DocumentsLocation}) {
        const QString dir = QStandardPaths::writableLocation(loc);
        if (dir.isEmpty() || dir == QDir::homePath()) continue;
        QDirIterator it(dir, exts, QDir::Files, QDirIterator::Subdirectories);
        int n = 0;
        while (it.hasNext() && n < 200) {
            const QString path = it.next();
            if (QDir(dir).relativeFilePath(path).count('/') > 3) continue;
            out << QVariantMap{{"path", path}, {"name", it.fileName()},
                               {"folder", QDir(QDir::homePath()).relativeFilePath(QFileInfo(path).absolutePath())}};
            ++n;
        }
    }
    return out;
}
