#pragma once
// The apps' side of zirah-clouds' socket (cloudswire.h): Files and Control
// Panel › Accounts. Connects by itself, and again when the service restarts;
// requests made meanwhile wait (30 s at most). Watches the service, so
// `state` is always the latest. From QML (module Zirah.Clouds):
//
//   Clouds.drives                    [{id, name, kind, label, mount, status, quota, kept, queue, conflicts…}]
//   Clouds.ask("keep", {path: p}, function (r) { … r.error … })
//   Clouds.stateOf(path, size, isDir) "kept" | "here" | "online" | "uploading" | "fetching" | "needs" | ""
//   Connections { target: Clouds; function onSignin(r) { … } }
//
// Files' folder model asks stateOf() from C++ as it lists a folder in a
// drive (no request: worked out from the pushed state and rclone's cache
// folder, so listing stays quick and nothing is fetched).
//
// ZIRAH_CLOUDS_SAMPLE=<file.json> (pictures of the pages): that state, and
// no connection to the service.
#include <QHash>
#include <QJSValue>
#include <QJsonObject>
#include <QLocalSocket>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

class QQmlEngine;

class CloudsClient : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool connected READ connected NOTIFY connectedChanged)
    Q_PROPERTY(QVariantMap state READ state NOTIFY changed)
    Q_PROPERTY(QVariantList drives READ drives NOTIFY changed)
    Q_PROPERTY(bool online READ online NOTIFY changed)
    Q_PROPERTY(bool metered READ metered NOTIFY changed)
    Q_PROPERTY(bool paused READ paused NOTIFY changed)
    Q_PROPERTY(QString mountRoot READ mountRoot CONSTANT)

  public:
    explicit CloudsClient(bool watch = true, QObject *parent = nullptr);
    ~CloudsClient() override;
    static CloudsClient *instance();

    bool connected() const { return m_socket.state() == QLocalSocket::ConnectedState && m_ready; }
    QVariantMap state() const { return m_state; }
    QVariantList drives() const { return m_drives; }
    bool online() const { return m_state.value(QStringLiteral("online"), true).toBool(); }
    bool metered() const { return m_state.value(QStringLiteral("metered")).toBool(); }
    bool paused() const { return m_state.value(QStringLiteral("paused")).toBool(); }
    QString mountRoot() const;

    using Answer = std::function<void(const QJsonObject &)>;
    void ask(const QString &op, const QJsonObject &args, Answer answer);
    Q_INVOKABLE void ask(const QString &op, const QVariantMap &args = {}, const QJSValue &callback = QJSValue());
    /** Start the service if it isn't running (its socket starts it; this connects). */
    Q_INVOKABLE void wake();

    /** In a cloud drive (mounted or not)? */
    Q_INVOKABLE bool isCloud(const QString &path) const;
    /** The drive a path is in ({} when none). */
    Q_INVOKABLE QVariantMap driveFor(const QString &path) const;
    /** The drive's mount itself (its top folder)? */
    Q_INVOKABLE bool isDriveTop(const QString &path) const;
    /** Where a file is: kept | here | online | uploading | fetching | needs; "" outside drives. */
    Q_INVOKABLE QString stateOf(const QString &path, qint64 size = -1, bool isDir = false) const;
    /** The kept folder holding a path ({} when it isn't kept). */
    Q_INVOKABLE QVariantMap keptFor(const QString &path) const;
    /** "Changed in two places" for a path (the file or either copy), {} when none. */
    Q_INVOKABLE QVariantMap conflictFor(const QString &path) const;
    /** The upload queue's entry for a path ({} when it isn't waiting to go up). */
    Q_INVOKABLE QVariantMap uploadFor(const QString &path) const;
    /** A web page in the person's browser (Open on the web, a service's bin); "" or why not. */
    Q_INVOKABLE QString openUrl(const QString &url) const;
    /** Files at a folder, or at a file's folder with the file chosen; "" or why not. */
    Q_INVOKABLE QString showInFiles(const QString &path) const;
    /** Control Panel › Accounts (sub: "", "add", "nextcloud"…); "" or why not. */
    Q_INVOKABLE QString openAccounts(const QString &sub = QString()) const;
    /** Bytes in words: "1.2 GB". */
    Q_INVOKABLE QString sizeText(qint64 bytes) const;

  signals:
    void connectedChanged();
    void changed();
    /** A sign-in finished (or moved on): {flow, error?, drive?, stage?}. */
    void signin(const QVariantMap &result);

  private:
    void connectNow();
    void onFrame(const QJsonObject &o);
    void setState(const QJsonObject &s);
    const QVariantMap *driveMap(const QString &path, QString *rel) const;
    struct Waiting
    {
        Answer answer;
        QJsonObject request;
        qint64 since = 0;
        bool sent = false;
    };
    QLocalSocket m_socket;
    QByteArray m_buffer;
    QTimer m_retry, m_expire;
    QHash<qint64, Waiting> m_waiting;
    qint64 m_nextId = 1;
    bool m_ready = false, m_watch = true;
    QVariantMap m_state;
    QVariantList m_drives;
    QList<QVariantMap> m_driveList;
    // quick lookups, from the state
    QHash<QString, QSet<QString>> m_queued;     // drive id → names in the upload queue
    QHash<QString, QSet<QString>> m_conflicted; // drive id → paths (the file and its copies)
};

/** The Clouds singleton for QML (module Zirah.Clouds). */
CloudsClient *registerClouds(QQmlEngine &engine);
