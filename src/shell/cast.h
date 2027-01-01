#pragma once
// The desktop's side of Cast (src/cast): the Cast panel (Quick settings and
// the top bar), the rose "Casting · Living room TV" light and its card.
//
// Screens, videos and photos go through Zirah's Cast service
// (org.zirah.Cast). The screen or a window is different: only the shell may
// start that, here, after the person picked it in the panel. It runs
// /usr/libexec/zirah-cast-mirror (one of Zirah's capture programs, which
// refuses any other parent), and hands its output, a live picture, to the
// Cast service, which it first checks is the real one (the owner of
// org.zirah.Cast runs /usr/bin/zirah-cast, unsteered, as
// src/capture/trust.hpp checks), so no app can stand in for it and receive
// the screen.
#include <QHash>
#include <QSet>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QDBusPendingCallWatcher;

class CastAgent : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Cast)
    QML_SINGLETON
    // [{id, kind, name, model, status, genuine: yes|no|unknown|n/a, video, group, casting}]
    Q_PROPERTY(QVariantList screens READ screens NOTIFY changed)
    // [{id, screen, screenName, model, kind, what, title, phase, state, position, duration, volume, muted,
    //   since, genuine, why, steps, subtitles, subtitle, photo, paused (picture paused here)}]
    Q_PROPERTY(QVariantList sessions READ sessions NOTIFY changed)
    Q_PROPERTY(bool casting READ casting NOTIFY changed)
    // Something went wrong, for the panel: {screen, text, notProven}; {} when nothing
    Q_PROPERTY(QVariantMap problem READ problem NOTIFY changed)
    // Recent videos and photos for "A video or photos": [{path, name, kind: video|photo}]
    Q_PROPERTY(QVariantList recent READ recent NOTIFY recentChanged)
    // While the window picker shows: {viewId: "file:///…png?n"}
    Q_PROPERTY(QVariantMap thumbnails READ thumbnails NOTIFY thumbnailsChanged)
    // Control Panel › Casting (~/.config/zirah/cast.json, the Cast service's):
    // its switch (off: no Cast tile, and the panel sends there instead), and
    // what each cast starts with: where the sound plays (tv | both | here), the pointer
    Q_PROPERTY(bool castingOn READ castingOn NOTIFY settingsChanged)
    Q_PROPERTY(QString startSound READ startSound NOTIFY settingsChanged)
    Q_PROPERTY(bool pointer READ pointer NOTIFY settingsChanged)

  public:
    explicit CastAgent(QObject *parent = nullptr);
    ~CastAgent() override;

    QVariantList screens() const { return m_screens; }
    QVariantList sessions() const { return m_sessions; }
    bool casting() const;
    QVariantMap problem() const { return m_problem; }
    QVariantList recent() const { return m_recent; }
    QVariantMap thumbnails() const { return m_thumbs; }
    bool castingOn() const { return m_on; }
    QString startSound() const { return m_startSound; }
    bool pointer() const { return m_pointer; }

    /** Look for screens while the panel shows (starts the service). */
    Q_INVOKABLE void watch(bool on);
    /** what: screen | window | file. sound: tv | both | here. trust: cast even if not proven. */
    Q_INVOKABLE void castScreen(const QString &screenId, const QString &output, const QString &sound, bool pointer, bool trust);
    Q_INVOKABLE void castWindow(const QString &screenId, int viewId, const QString &title, const QString &sound, bool pointer, bool trust);
    Q_INVOKABLE void castFile(const QString &screenId, const QString &path, bool trust);
    Q_INVOKABLE void stop(const QString &sessionId);
    Q_INVOKABLE void stopAll();
    /** Screen or window: freeze the picture on the TV. Video: pause there. */
    Q_INVOKABLE void togglePause(const QString &sessionId);
    Q_INVOKABLE void setVolume(const QString &sessionId, double level);
    Q_INVOKABLE void seek(const QString &sessionId, double seconds);
    Q_INVOKABLE void dismissProblem();
    /** A screen already known not to be proven: ask before casting (the panel's question). */
    Q_INVOKABLE void askTrust(const QString &screenId);
    /** "Cast anyway": this screen, though not proven, until the desktop restarts. */
    Q_INVOKABLE void trustScreen(const QString &screenId) { m_trusted.insert(screenId); }
    Q_INVOKABLE bool trusted(const QString &screenId) const { return m_trusted.contains(screenId); }
    /** Miracast: the number the display shows. */
    Q_INVOKABLE void setPin(const QString &sessionId, const QString &pin);
    /** Live pictures of these windows for the picker, every two seconds while on. */
    Q_INVOKABLE void watchThumbnails(const QVariantList &viewIds);
    Q_INVOKABLE void refreshRecent();
    /** "Hide notifications on the TV": the notifications' "quiet while the screen is shared" */
    Q_INVOKABLE bool hideNotifications() const;
    Q_INVOKABLE void setHideNotifications(bool on);

  signals:
    void changed();
    void recentChanged();
    void thumbnailsChanged();
    void settingsChanged();

  private slots:
    void onChanged();

  private:
    struct Mirror
    {
        QPointer<QProcess> process;
        QString screenId, label;
        bool paused = false;
        bool sound = false;
        int restoreMute = -1;   // sink id muted for "On the TV", or -1
    };
    void refresh();
    void readSettings();
    bool serviceGenuine();
    void startMirror(const QString &screenId, const QStringList &target, const QString &what, const QString &title, const QString &sound,
                     bool pointer, bool trust);
    /** Starts the mirror with these arguments; its output's read end in *readEnd. */
    QProcess *launchMirror(const QStringList &args, int *readEnd);
    void startMiracast(const QString &screenId, const QStringList &target, const QString &what, const QString &title, const QString &sound,
                       bool pointer);
    void feedMiracast(const QString &sessionId, const QVariantMap &wants);
    QString screenKind(const QString &screenId) const;
    struct Waiting
    {
        QString screenId;
        QStringList target;
        QString sound;
        bool pointer = true;
    };
    QHash<QString, Waiting> m_waiting;   // Miracast sessions waiting to agree on the picture
    QSet<QString> m_told;                 // ended sessions whose reason was shown
    QSet<QString> m_trusted;              // screens the person said "Cast anyway" to
    void handleError(const QString &screenId, const QString &errorName, const QString &message);
    void endMirror(const QString &sessionId);
    void takeThumbnails();
    QString screenName(const QString &screenId) const;

    QVariantList m_screens, m_sessions, m_recent;
    QVariantMap m_problem, m_thumbs;
    QHash<QString, Mirror> m_mirrors;   // session id → its mirror
    QTimer m_poll, m_thumbTimer;
    QVariantList m_thumbViews;
    int m_thumbRound = 0;
    bool m_watching = false;
    bool m_refreshing = false;
    bool m_on = true, m_pointer = true;
    QString m_startSound = QStringLiteral("tv");
    class QFileSystemWatcher *m_settingsWatch = nullptr;
};
