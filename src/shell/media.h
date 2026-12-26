#pragma once
// Now playing, for the top bar (MediaLight.qml) and its card
// (NowPlayingPanel.qml): every app that plays sound and says so over MPRIS
// (org.mpris.MediaPlayer2.*): Zirah Audio, Zirah Video, Firefox and others.
//
// The players are found by their D-Bus names and followed through their
// PropertiesChanged signals; the position is asked once a second only while
// the card is open. "Current" is the one playing now (the one that started
// last, if several), else the one that played last. The keyboard's media keys
// go to the same one (mkosi.extra/usr/bin/zirah-media picks it the same way).
//
// Cover pictures are shown only from files on this computer (file://); the
// shell never fetches a picture from the internet for an app.
#include <QDBusMessage>
#include <QHash>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QDBusPendingCallWatcher;

class MediaAgent : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Media)
    QML_SINGLETON
    // [{service, name, desktopEntry, video (a film, not music), status: Playing|Paused|Stopped, title, artist, album, art (file:// or ""),
    //   length (seconds, 0 when unknown), canNext, canPrevious, canPause, canPlay, canSeek, canRaise}]
    Q_PROPERTY(QVariantList players READ players NOTIFY changed)
    // The one the top bar shows; {} when nothing plays or played
    Q_PROPERTY(QVariantMap current READ current NOTIFY changed)
    // Where the current one is, in seconds (kept up to date while watch(true))
    Q_PROPERTY(double position READ position NOTIFY positionChanged)

  public:
    explicit MediaAgent(QObject *parent = nullptr);

    QVariantList players() const;
    QVariantMap current() const;
    double position() const { return m_position; }

    /** The card is open: ask the position once a second. */
    Q_INVOKABLE void watch(bool on);
    // Each takes a player's service name; empty means the current one
    Q_INVOKABLE void playPause(const QString &service = {});
    Q_INVOKABLE void next(const QString &service = {});
    Q_INVOKABLE void previous(const QString &service = {});
    Q_INVOKABLE void raise(const QString &service = {});
    /** Jump to a point of the current one, in seconds. */
    Q_INVOKABLE void setPosition(double seconds);
    /** Show this one in the top bar (the card's list of other players). */
    Q_INVOKABLE void choose(const QString &service);

  signals:
    void changed();
    void positionChanged();

  private slots:
    void nameOwnerChanged(const QString &name, const QString &oldOwner, const QString &newOwner);
    void propertiesChanged(const QDBusMessage &msg);
    void seeked(const QDBusMessage &msg);

  private:
    struct Player {
        QString service;      // org.mpris.MediaPlayer2.…
        QString owner;        // its unique bus name, which signals come from
        QVariantMap root;     // org.mpris.MediaPlayer2's properties
        QVariantMap player;   // org.mpris.MediaPlayer2.Player's properties
        qint64 active = 0;    // when it last started or stopped playing (ms since the epoch)
        qint64 order = 0;     // when it appeared
    };
    void add(const QString &service, const QString &owner);
    void fetch(const QString &service);
    void call(const QString &service, const QString &method, const QList<QVariant> &args = {});
    void pickCurrent();
    void askPosition();
    QString serviceFor(const QString &service) const;
    QString serviceByOwner(const QString &owner) const;
    static QVariantMap describe(const Player &p);

    QHash<QString, Player> m_players;
    QString m_current;
    QString m_chosen;         // picked in the card; wins until it stops for good
    double m_position = 0;
    qint64 m_counter = 0;
    QTimer m_poll;
};
