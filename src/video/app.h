#pragma once
// Zirah Video as a whole, for QML: the player, the settings
// (~/.config/zirah/video.json), the folder as a playlist, where each video
// was left (~/.local/state/zirah/video/positions.json, the last 200, never
// in private mode), picture-in-picture, keeping the screen awake, MPRIS and
// the D-Bus service org.zirah.Video.
#include "player.h"

#include <QDBusContext>
#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantMap>

class QWindow;

namespace Video
{
class IdleInhibitor;
class Mpris;

class VideoApp : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(VideoApp)
    QML_SINGLETON
    Q_PROPERTY(Video::Player *player READ player CONSTANT)
    Q_PROPERTY(QVariantMap settings READ settings NOTIFY settingsChanged)
    Q_PROPERTY(QVariantMap demo READ demo CONSTANT)                       // --screenshot: theme, dark, step
    Q_PROPERTY(bool softwareRender READ softwareRender CONSTANT)          // no GPU: mpv draws in memory
    Q_PROPERTY(QVariantList playlist READ playlist NOTIFY playlistChanged)   // the folder's videos (or music)
    Q_PROPERTY(int playlistIndex READ playlistIndex NOTIFY playlistChanged)
    Q_PROPERTY(QString folderName READ folderName NOTIFY playlistChanged)
    Q_PROPERTY(QVariantMap resume READ resume NOTIFY resumeChanged)       // {position, label} while the card shows
    Q_PROPERTY(QVariantList recent READ recent NOTIFY recentChanged)      // [{path, name, position, duration, watched}]
    Q_PROPERTY(bool pip READ pip NOTIFY pipChanged)
    Q_PROPERTY(bool keepingAwake READ keepingAwake NOTIFY awakeChanged)
    Q_PROPERTY(bool awakeWorks READ awakeWorks CONSTANT)                  // the compositor offers idle-inhibit
    Q_PROPERTY(QString title READ title NOTIFY titleChanged)              // the window title's file part

  public:
    static VideoApp *instance();
    static VideoApp *create(QQmlEngine *, QJSEngine *);
    static void setPersist(bool on);                 // tests and screenshots leave the files alone

    Player *player() const { return m_player; }
    QVariantMap settings() const { return m_settings; }
    QVariantMap demo() const { return m_demo; }
    void setDemo(const QVariantMap &demo) { m_demo = demo; }
    bool softwareRender() const;
    QVariantList playlist() const { return m_playlist; }
    int playlistIndex() const { return m_index; }
    QString folderName() const { return m_folderName; }
    QVariantMap resume() const { return m_resume; }
    QVariantList recent() const;
    bool pip() const { return m_pip; }
    bool keepingAwake() const { return m_awake; }
    bool awakeWorks() const;
    QString title() const;

    void start(const QStringList &paths);
    Mpris *mpris() const { return m_mpris; }

    // Files
    Q_INVOKABLE bool open(const QString &path);
    Q_INVOKABLE bool openAddress(const QString &address);
    Q_INVOKABLE void playIndex(int index);
    Q_INVOKABLE void next();
    Q_INVOKABLE void previous();
    Q_INVOKABLE bool canGoNext() const { return m_index >= 0 && m_index + 1 < m_playlist.size(); }
    Q_INVOKABLE bool canGoPrevious() const { return m_index > 0; }
    Q_INVOKABLE QVariantList places() const;                              // [{name, path}]
    Q_INVOKABLE QVariantList listFolder(const QString &folder) const;     // [{name, path, folder, media}]
    Q_INVOKABLE QVariantList subtitleFiles() const;                       // beside the video, then in Downloads
    Q_INVOKABLE QString fileName(const QString &path) const;
    Q_INVOKABLE QString folderOf(const QString &path) const;
    Q_INVOKABLE void showInFiles(const QString &path);
    Q_INVOKABLE QString thumbUrl(const QString &path, double seconds, int width = 192) const;

    // Where it was left
    Q_INVOKABLE void carryOn();
    Q_INVOKABLE void startOver();
    Q_INVOKABLE void forgetAll();
    Q_INVOKABLE double watchedFraction(const QString &path) const;

    // Settings
    Q_INVOKABLE void set(const QString &key, const QVariant &value);

    // The picture: finds the black bars round the video and crops them (or not)
    Q_INVOKABLE bool cropBlackBars(bool on);

    // Picture-in-picture and keeping the screen awake
    Q_INVOKABLE void setPip(bool on);
    Q_INVOKABLE void setAwakeWindow(QObject *window);

    // For QML: 75.5 → "1.15", 3725 → "1.02.05"
    Q_INVOKABLE QString clock(double seconds) const;
    Q_INVOKABLE QString clockMs(double seconds) const;                    // "21.12.480"

    // --screenshot: set up the demo as a step of the design shows it
    Q_INVOKABLE void setUpDemo(const QString &step, const QString &sample);

  signals:
    void settingsChanged();
    void playlistChanged();
    void resumeChanged();
    void recentChanged();
    void pipChanged();
    void awakeChanged();
    void titleChanged();
    void raiseRequested();
    void openRequested(const QStringList &paths);
    void toast(const QString &title, const QString &text);
    void countdown(int seconds);                     // the next video starts in N s (0: cancelled)

  private:
    explicit VideoApp(QObject *parent = nullptr);
    void loadSettings();
    void saveSettings();
    void loadPositions();
    void savePositions();
    void remember();                                 // the playing file's position now
    void buildPlaylist(const QString &path);
    void updateAwake();
    void onEnd();
    void applySettingsToPlayer();

    Player *m_player = nullptr;
    QVariantMap m_settings, m_demo;
    QVariantList m_playlist;
    int m_index = -1;
    QString m_folderName;
    QVariantMap m_resume;
    QVariantMap m_positions;                         // path → {pos, dur, at}
    bool m_pip = false;
    bool m_awake = false;
    QPointer<QWindow> m_awakeWindow;
    IdleInhibitor *m_inhibitor = nullptr;
    Mpris *m_mpris = nullptr;
    QTimer m_saveTimer;
    QTimer m_countdown;
    int m_countdownLeft = 0;
};

class Service : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Video")

  public:
    explicit Service(VideoApp *app);
    bool registerOnBus();

  public slots:
    Q_SCRIPTABLE bool Open(const QStringList &paths);
    Q_SCRIPTABLE void Activate();

  private:
    VideoApp *m_app;
};

bool isMediaFile(const QString &name);
bool isSubtitleFile(const QString &name);
}
