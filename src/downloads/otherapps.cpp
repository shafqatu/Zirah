#include "otherapps.h"
#include "engine.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QStandardPaths>

#include <algorithm>
#include <unistd.h>

namespace
{
QHash<QString, QString> readEntry(const QString &path)
{
    QHash<QString, QString> kv;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > (256 << 10)) return kv;
    bool main = false;
    for (const QByteArray &raw : f.readAll().split('\n')) {
        const QString line = QString::fromUtf8(raw).trimmed();
        if (line.startsWith(u'[')) {
            main = line == QLatin1String("[Desktop Entry]");
            continue;
        }
        const int eq = line.indexOf(u'=');
        if (main && eq > 0 && !kv.contains(line.left(eq).trimmed())) kv.insert(line.left(eq).trimmed(), line.mid(eq + 1).trimmed());
    }
    return kv;
}

QString baseOf(QString program)
{
    if (program.startsWith(u'"')) program = program.mid(1).section(u'"', 0, 0);
    return QFileInfo(program).fileName();
}

// The program a box app's entry starts: "zirah-box run BOX [env A=B] PROGRAM …"
QString boxProgram(const QString &exec, const QString &box)
{
    const QStringList w = exec.split(u' ', Qt::SkipEmptyParts);
    for (int i = 0; i + 3 < w.size(); ++i) {
        if (!w[i].endsWith(QLatin1String("zirah-box")) || w[i + 1] != QLatin1String("run") || w[i + 2] != box) continue;
        int j = i + 3;
        if (w[j] == QLatin1String("env") || w[j].endsWith(QLatin1String("/env"))) {
            ++j;
            while (j < w.size() && w[j].contains(u'=')) ++j;
        }
        return j < w.size() ? baseOf(w[j]) : QString();
    }
    return {};
}

// A store app's own icon, as Flatpak exports it
QString flatpakIcon(const QString &id)
{
    const QStringList roots{QDir::homePath() + QStringLiteral("/.local/share/flatpak/exports/share/icons/hicolor"),
                            QStringLiteral("/var/lib/flatpak/exports/share/icons/hicolor")};
    for (const QString &root : roots)
        for (const char *size : {"scalable", "512x512", "256x256", "128x128", "96x96", "64x64", "48x48"})
            for (const char *ext : {".svg", ".png"}) {
                const QString path = root + u'/' + QLatin1String(size) + QStringLiteral("/apps/") + id + QLatin1String(ext);
                if (QFileInfo(path).isFile()) return path;
            }
    return {};
}
}

OtherApps::OtherApps(Engine *engine, QObject *parent) : QObject(parent), m_engine(engine)
{
    m_soon.setSingleShot(true);
    m_soon.setInterval(150);   // a few notes at once are read together
    connect(&m_soon, &QTimer::timeout, this, &OtherApps::readNotes);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] {
        watchFolder();
        m_soon.start();
    });
    watchFolder();
}

QString OtherApps::folder()
{
    const QString test = qEnvironmentVariable("ZIRAH_DOWNLOADS_NOTES");
    if (!test.isEmpty()) return test;
    return QStringLiteral("/run/zirah-downloads/%1").arg(::getuid());
}

// The notes' folder; while it isn't there yet, the folder it's made in
void OtherApps::watchFolder()
{
    const QString notes = folder();
    const QString parent = QFileInfo(notes).absolutePath();
    const QString want = QFileInfo(notes).isDir() ? notes : (QFileInfo(parent).isDir() ? parent : QString());
    if (want.isEmpty() || m_watcher.directories() == QStringList{want}) return;
    if (!m_watcher.directories().isEmpty()) m_watcher.removePaths(m_watcher.directories());
    m_watcher.addPath(want);
}

void OtherApps::readNotes()
{
    const QDir dir(folder());
    if (!dir.exists()) return;
    // A note left half-written (the service stopped while writing it) would keep the folder from emptying
    for (const QFileInfo &half : dir.entryInfoList({QStringLiteral(".n-*")}, QDir::Files | QDir::Hidden))
        if (half.lastModified().secsTo(QDateTime::currentDateTime()) > 60) QFile::remove(half.filePath());
    // Named <ms>-<n>.json, in the order they were written; hidden ones are still being written
    struct Note
    {
        qint64 at, n;
        QString file;
    };
    QList<Note> notes;
    for (const QString &name : dir.entryList({QStringLiteral("*.json")}, QDir::Files))
        notes << Note{name.section(u'-', 0, 0).toLongLong(), name.section(u'-', 1).section(u'.', 0, 0).toLongLong(), name};
    std::sort(notes.begin(), notes.end(), [](const Note &a, const Note &b) { return a.at != b.at ? a.at < b.at : a.n < b.n; });
    const QString home = QDir::homePath() + u'/';
    for (const Note &n : std::as_const(notes)) {
        const QString path = dir.filePath(n.file);
        QByteArray body;
        QFile f(path);
        if (f.open(QIODevice::ReadOnly) && f.size() < (64 << 10)) body = f.readAll();
        f.close();
        QFile::remove(path);   // read once, whatever it says
        const QJsonObject o = QJsonDocument::fromJson(body).object();
        const QString file = o.value(QLatin1String("path")).toString();
        if (o.isEmpty() || !QDir::cleanPath(file).startsWith(home)) continue;
        const Look look = lookOf(o);
        Engine::OtherApp a;
        a.event = o.value(QLatin1String("event")).toString();
        a.path = QDir::cleanPath(file);
        a.key = o.value(QLatin1String("dev")).toString() + u':' + o.value(QLatin1String("ino")).toString();
        a.size = qint64(o.value(QLatin1String("size")).toDouble(-1));
        a.appName = look.name;
        a.appIcon = look.icon;
        a.appHome = look.home;
        a.appBadge = look.badge;
        a.appHue = look.hue;
        a.appKind = look.kind;
        m_engine->otherApp(a);
    }
}

// The app as Apps shows it: its name and icon, and its home
OtherApps::Look OtherApps::lookOf(const QJsonObject &note)
{
    Look l;
    l.kind = note.value(QLatin1String("kind")).toString();
    if (l.kind == QLatin1String("store")) {
        const QString id = note.value(QLatin1String("app")).toString();
        l.home = tr("Zirah Store");
        l.name = note.value(QLatin1String("name")).toString();
        for (const QString &dir : {QDir::homePath() + QStringLiteral("/.local/share/flatpak/exports/share/applications"),
                                   QStringLiteral("/var/lib/flatpak/exports/share/applications")}) {
            const QHash<QString, QString> kv = readEntry(dir + u'/' + id + QStringLiteral(".desktop"));
            if (kv.isEmpty()) continue;
            if (!kv.value(QStringLiteral("Name")).isEmpty()) l.name = kv.value(QStringLiteral("Name"));
            break;
        }
        if (l.name.isEmpty()) l.name = id.section(u'.', -1);
        l.icon = flatpakIcon(id);
        if (l.icon.isEmpty()) l.icon = note.value(QLatin1String("icon")).toString();
        return l;
    }
    l.kind = QStringLiteral("box");
    const QString box = note.value(QLatin1String("box")).toString();
    l.home = box == QLatin1String("debian-apps") ? tr("Debian apps box")
           : box == QLatin1String("fedora-apps") ? tr("Fedora box")
           : tr("Linux box “%1”").arg(box);
    l.badge = box == QLatin1String("fedora-apps") ? QStringLiteral("F") : box == QLatin1String("debian-apps") ? QStringLiteral("D") : box.left(1).toUpper();
    l.hue = box == QLatin1String("fedora-apps") ? QStringLiteral("#2563EB") : QStringLiteral("#BE123C");
    // The program, as the box sees it; comm is cut at 15 characters
    QStringList wants;
    for (const QString &w : {baseOf(note.value(QLatin1String("exe")).toString()), baseOf(note.value(QLatin1String("argv0")).toString()),
                             note.value(QLatin1String("comm")).toString()})
        if (!w.isEmpty() && !wants.contains(w)) wants << w;
    const QDir apps(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/applications"));
    bool boxSeen = false;
    for (const QString &file : apps.entryList({QStringLiteral("zirah-box-*.desktop")}, QDir::Files)) {
        const QHash<QString, QString> kv = readEntry(apps.filePath(file));
        if (kv.value(QStringLiteral("X-Zirah-Box")) != box) continue;
        if (!boxSeen && !kv.value(QStringLiteral("X-Zirah-Box-Letter")).isEmpty()) {
            boxSeen = true;
            l.badge = kv.value(QStringLiteral("X-Zirah-Box-Letter"));
            l.hue = kv.value(QStringLiteral("X-Zirah-Box-Hue"), l.hue);
        }
        const QString program = boxProgram(kv.value(QStringLiteral("Exec")), box);
        if (program.isEmpty()) continue;
        bool same = false;
        for (const QString &w : std::as_const(wants))
            if (w == program || (w.size() == 15 && program.startsWith(w))) same = true;
        if (!same) continue;
        l.name = kv.value(QStringLiteral("Name"));
        l.icon = kv.value(QStringLiteral("Icon"));
        break;
    }
    // A program of the box's without an entry in Apps (a command): its own name
    if (l.name.isEmpty()) l.name = wants.isEmpty() ? tr("An app") : wants.first();
    return l;
}
