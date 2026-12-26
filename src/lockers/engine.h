#pragma once
// Lockers' view of Podman, for the QML pages (the singleton "Lockers").
//
// Reads go to Podman's API on its socket (unixhttp.h): the containers, live
// processor and memory every second, events (so the lists follow what
// happens, in Lockers or in a terminal), images, space used, and an image's
// download progress. Changes run the podman and docker-compose commands, the
// same ones a person would type, so nothing Lockers makes is special to it:
//
//   containers   podman run / start / stop / rm, or a Quadlet file when it
//                starts at login (~/.config/containers/systemd/NAME.container)
//   images       podman rmi, podman image prune -a (unused only)
//   projects     docker-compose -f FILE -p NAME up -d / stop / pull, against
//                Podman's Docker-compatible socket (DOCKER_HOST)
//
// Everything is rootless: containers run as the person, never as root.
// Linux boxes are containers with the label org.zirah.box=1 (boxes.h).
#include "registry.h"
#include "rowsmodel.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

namespace lockers
{
class UnixHttp;

class Engine : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Lockers)
    QML_SINGLETON
    // starting | ok | missing (no Podman) | error
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY statusChanged)
    Q_PROPERTY(QString version READ version NOTIFY statusChanged)
    Q_PROPERTY(QString arch READ arch CONSTANT)
    // Containers and boxes, one row each (roles: see engine.cpp's itemRoles)
    Q_PROPERTY(zirah::RowsModel *items READ items CONSTANT)
    Q_PROPERTY(zirah::RowsModel *images READ images CONSTANT)
    Q_PROPERTY(zirah::RowsModel *projects READ projects CONSTANT)
    Q_PROPERTY(zirah::RowsModel *results READ results CONSTANT)
    // { running, stopped, boxes, containers, projectCount, cpu, cores, cpuHistory, memUsed, memTotal, memParts }
    Q_PROPERTY(QVariantMap totals READ totals NOTIFY totalsChanged)
    // { total, free, parts: [{ key, label, bytes }] }
    Q_PROPERTY(QVariantMap disk READ disk NOTIFY diskChanged)
    // The disk is encrypted: "/" on dm-crypt, as Files decides ("Disk encrypted"); read once
    Q_PROPERTY(bool diskEncrypted READ diskEncrypted CONSTANT)
    // Downloads under way: [{ ref, current, total, parts, partsDone, status, error }]
    Q_PROPERTY(QVariantList pulls READ pulls NOTIFY pullsChanged)
    Q_PROPERTY(bool searching READ searching NOTIFY resultsChanged)
    Q_PROPERTY(QString searchNote READ searchNote NOTIFY resultsChanged)
    // While false (the window minimised) the live numbers pause
    Q_PROPERTY(bool watching READ watching WRITE setWatching NOTIFY watchingChanged)

  public:
    // Not default-constructible on purpose: QML would otherwise make a second
    // instance with it (Qt prefers a default constructor to create())
    explicit Engine(QObject *parent);
    static Engine *instance();
    static Engine *create(QQmlEngine *, QJSEngine *) { return instance(); }

    QString status() const { return m_status; }
    QString statusText() const { return m_statusText; }
    QString version() const { return m_version; }
    QString arch() const { return Registry::arch(); }
    zirah::RowsModel *items() const { return m_items; }
    zirah::RowsModel *images() const { return m_images; }
    zirah::RowsModel *projects() const { return m_projects; }
    zirah::RowsModel *results() const { return m_results; }
    QVariantMap totals() const { return m_totals; }
    QVariantMap disk() const { return m_disk; }
    bool diskEncrypted() const { return m_diskEncrypted; }
    QVariantList pulls() const;
    bool searching() const { return m_searching > 0; }
    QString searchNote() const { return m_searchNote; }
    bool watching() const { return m_watching; }
    void setWatching(bool on);

    /** The socket Podman's API answers on (the podman.socket user unit). */
    static QString socketPath();
    /** Run a command; done(exit code, stdout, stderr). */
    void run(const QString &program, const QStringList &args, std::function<void(int, QByteArray, QByteArray)> done,
             const QByteArray &input = {}, const QMap<QString, QString> &env = {});
    /** One GET to Podman's API, the whole answer parsed. */
    void api(const QString &path, std::function<void(int, QJsonDocument)> done);
    /** The containers as Podman listed them last (raw JSON objects, by ID). */
    QList<QJsonObject> containersRaw() const { return m_raw; }
    QVariantMap statsFor(const QString &id) const { return m_stats.value(id); }

    Q_INVOKABLE void refresh();
    /** Another start of Lockers asked to show the window (and maybe a container or box by name). */
    void requestShow(const QString &what) { emit showRequested(what); }
    // Compose files under the home folder (two folders deep), for "Open a project"
    Q_INVOKABLE QStringList composeFiles() const;
    // Saved data (Podman volumes): roles key, name, size, sizeText, usedBy, project, created
    Q_PROPERTY(zirah::RowsModel *volumes READ volumes CONSTANT)
    zirah::RowsModel *volumes() const { return m_volumes; }
    Q_INVOKABLE void removeVolume(const QString &name);
    // A container or box, by name
    Q_INVOKABLE void start(const QString &name);
    Q_INVOKABLE void stop(const QString &name);
    Q_INVOKABLE void restart(const QString &name);
    Q_INVOKABLE void remove(const QString &name);
    Q_INVOKABLE QVariantMap item(const QString &name) const;
    // What a container can reach, for the Walls page: { files: [..], online, network, ports: [..], admin, notes }
    Q_INVOKABLE void walls(const QString &name);
    // Images
    Q_INVOKABLE void search(const QString &text);
    Q_INVOKABLE void check(const QString &ref);       // → checked(ref, facts)
    Q_INVOKABLE void pull(const QString &ref);
    Q_INVOKABLE void dismissPull(const QString &ref);
    Q_INVOKABLE void removeImage(const QString &id);
    Q_INVOKABLE void cleanUp();
    Q_INVOKABLE void checkForNewer();
    Q_INVOKABLE void imageDefaults(const QString &ref);   // → defaults(ref, { ports: [..], volumes: [..], env: [..] })
    // Making a container: spec = { image, name, ports: [{ host, inside, proto }], reach: "local" | "network",
    // folders: [{ host, inside, readOnly }], env: [{ key, value, secret }], atLogin, restart, memoryMB }
    Q_INVOKABLE QString commandFor(const QVariantMap &spec) const;
    Q_INVOKABLE QString problemWith(const QVariantMap &spec) const;
    Q_INVOKABLE void create(const QVariantMap &spec);
    Q_INVOKABLE QString suggestName(const QString &image) const;
    // Compose projects
    Q_INVOKABLE void openProject(const QString &file);
    Q_INVOKABLE void projectUp(const QString &name);
    Q_INVOKABLE void projectStop(const QString &name);
    Q_INVOKABLE void projectUpdate(const QString &name);
    Q_INVOKABLE void forgetProject(const QString &name);
    Q_INVOKABLE QString projectFile(const QString &name) const;
    // Folders in the home folder, for "Share a folder"
    Q_INVOKABLE QStringList homeFolders() const;
    Q_INVOKABLE QString homePath() const;
    Q_INVOKABLE QString niceSize(double bytes) const;
    // The network now, as the security service writes it
    // (/run/zirah-net/network.json): {ask, name}. On a metered network where
    // the person wants to be asked, downloads ask first.
    Q_INVOKABLE QVariantMap metered() const;
    // Whether an image is here already (nothing to download)
    Q_INVOKABLE bool hasImage(const QString &ref) const;
    // Opens Zirah Terminal: with nothing, as from the dock; else in a window that
    // runs this (a shell in a container or box), under a line saying what's special there
    Q_INVOKABLE void openTerminal(const QStringList &command = {}, const QString &note = {}) const;
    // Colour and letter for an image or box name, the same everywhere
    Q_INVOKABLE QVariantMap tileFor(const QString &name) const;

  signals:
    void statusChanged();
    void totalsChanged();
    void diskChanged();
    void pullsChanged();
    void resultsChanged();
    void watchingChanged();
    void itemsUpdated();
    void checked(const QString &ref, const QVariantMap &facts);
    void defaults(const QString &ref, const QVariantMap &facts);
    void wallsReady(const QString &name, const QVariantMap &walls);
    /** A change finished: ok, and a sentence for the person. */
    void done(const QString &what, bool ok, const QString &message);
    void created(const QString &name);
    void showRequested(const QString &what);

  private:
    void setStatus(const QString &status, const QString &text);
    void connectSocket(int attempt);
    void listContainers();
    void listImages();
    void readDisk();
    void listVolumes(const QJsonObject &df);
    void applyDisk(const QJsonObject &df);
    void applyVolumes(const QJsonObject &df, const QJsonArray &list);
    void startStats();
    void startEvents();
    void rebuildItems();
    void rebuildImages();
    void rebuildProjects();
    void rebuildTotals(bool sample = false);
    void scheduleRefresh(int ms = 250);
    void action(const QString &what, const QString &name, const QStringList &args);
    QString unitOf(const QString &name) const;
    void loadSettings();
    void saveSettings() const;
    QStringList composeArgs(const QString &name) const;
    void compose(const QString &what, const QString &name, const QStringList &args);

    QString m_status = QStringLiteral("starting"), m_statusText, m_version;
    zirah::RowsModel *m_items, *m_images, *m_projects, *m_results, *m_volumes;
    QList<QJsonObject> m_raw;
    QList<QJsonObject> m_rawImages;
    QHash<QString, QVariantMap> m_stats;            // by container ID
    QHash<QString, QVariantList> m_cpuHistory;      // by container ID
    QVariantList m_totalHistory;
    QVariantMap m_totals, m_disk;
    QHash<QString, QString> m_newer;                // image ID → "newer" | "current"
    struct Pull { QString ref; qint64 current = 0, total = 0; QHash<QString, QPair<qint64, qint64>> parts; QSet<QString> doneParts;
                  QString status, error; bool finished = false; };
    QList<Pull> m_pulls;
    QHash<QString, QString> m_projectFiles;         // remembered: name → compose file
    QString m_searchNote;
    int m_searching = 0;
    int m_searchSerial = 0;
    bool m_watching = true;
    bool m_sample = false;
    bool m_diskEncrypted = false;
    QPointer<UnixHttp> m_statsStream, m_eventStream;
    QTimer m_refresh, m_retry;
    Registry m_registry;
};
}
