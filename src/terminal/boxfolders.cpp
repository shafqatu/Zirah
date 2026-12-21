#include "boxfolders.h"
#include "boxanswers.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QProcess>

using namespace lockers::answers;

BoxFolders::BoxFolders(QObject *parent) : QObject(parent)
{
    m_soon.setSingleShot(true);
    m_soon.setInterval(120);
    connect(&m_soon, &QTimer::timeout, this, [this] { watch(); read(); });
    // (the folders: each file is replaced whole, which ends a watch on it)
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, &m_soon, qOverload<>(&QTimer::start));
    watch();
    read();
}

BoxFolders *BoxFolders::create(QQmlEngine *, QJSEngine *)
{
    static BoxFolders *one = new BoxFolders;
    QQmlEngine::setObjectOwnership(one, QQmlEngine::CppOwnership);
    return one;
}

void BoxFolders::watch()
{
    // The nearest folder that's there already: Lockers makes the rest with the first box
    for (QString dir : {QFileInfo(settingsFile()).path(), indexDir()}) {
        while (dir.size() > 1 && !QFileInfo::exists(dir)) dir = QFileInfo(dir).path();
        if (dir.startsWith(QDir::homePath()) && !m_watcher.directories().contains(dir)) m_watcher.addPath(dir);
    }
}

void BoxFolders::read()
{
    QVariantList now;
    for (const Box &b : readBoxes())
        now << QVariantMap{{"name", b.name}, {"system", b.system}, {"letter", b.letter}, {"hue", b.hue}};
    m_boxes = now;
    emit changed();
}

QVariantMap BoxFolders::here(const QString &directory) const
{
    const QString cwd = QFileInfo(directory.isEmpty() ? QDir::homePath() : directory).canonicalFilePath();
    const Settings settings = Settings::read();
    Place place = Place::Missing;
    const QString folder = projectFolder(cwd, settings, &place);
    const QString marked = settings.folderWithBox(cwd);
    const QString box = marked.isEmpty() ? QString() : settings.folders.value(marked).box;
    QVariantMap out{{"folder", folder}, {"shown", shown(folder.isEmpty() ? cwd : folder)}, {"box", box}, {"letter", ""}, {"hue", ""}, {"why", ""}};
    for (const QVariant &v : m_boxes) {
        const QVariantMap b = v.toMap();
        if (b.value("name") == box) { out["letter"] = b.value("letter"); out["hue"] = b.value("hue"); }
    }
    if (folder.isEmpty()) {
        out["why"] = place == Place::Home     ? tr("This is your whole home folder, so no box sees it. Go to a folder in it first.")
                     : place == Place::Hidden ? tr("Hidden folders hold settings and keys, so no box sees them.")
                     : place == Place::BoxHomes ? tr("These are your boxes’ own home folders.")
                     : place == Place::Drive  ? tr("This is a whole drive, so no box sees it. Go to a folder on it first.")
                     : place == Place::Backup ? tr("These are your backups, so no box sees them.")
                                              : tr("This folder isn’t yours, so no box sees it.");
    }
    return out;
}

void BoxFolders::use(const QString &directory, const QString &box)
{
    const QString cwd = QFileInfo(directory.isEmpty() ? QDir::homePath() : directory).canonicalFilePath();
    Settings::change([&](Settings &s) {
        if (box.isEmpty()) {
            if (const QString at = s.folderWithBox(cwd); !at.isEmpty()) s.folders[at].box.clear();
            return;
        }
        const QString folder = projectFolder(cwd, s);
        if (folder.isEmpty()) return;
        Folder &f = s.folders[folder];
        f.box = box;
        if (!f.told.contains(box)) f.told << box;   // the card has just said what it sees
    });
    emit changed();
}

void BoxFolders::openLockers() const
{
    QProcess::startDetached(QStringLiteral("zirah-lockers"), {QStringLiteral("--page"), QStringLiteral("commands")});
}
