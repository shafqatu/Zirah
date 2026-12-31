#pragma once
// Zirah Remote's covered screen, the shell's side (src/remote/CONTRACT.md,
// "The covered screen"; decided 30 Dec 2026, "Unlock, cover this screen").
//
// Someone signs in from a paired computer with the right password while this
// Zirah is locked, or nobody has touched it for 5 minutes: it unlocks for
// them and covers its own screens. Their desktop goes on the compositor's
// twins of the screens (src/capture/cover.hpp), which only Zirah Remote's
// screen program sees; this computer's own screens show the cover, "In use
// from another computer": who, since when, and a password field. Other keys
// and the mouse do nothing here (the compositor keeps them from the desktop
// and hands what's typed to this cover). The right password typed here ends
// the connection at once, and the desktop is back. When they leave, the
// screen locks again first. Screen shared and Stop stay in the top bar (on
// the twin, where they are).
//
// In use here (unlocked, touched in the last 5 minutes): nothing is covered,
// as before (remotedesktop.h).
//
// The unlock: the password they signed in with goes to the lock screen,
// which tries it as if typed there (src/lock/remoteunlock.h); only the
// protected lock screen gets it, only from the protected shell.
#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QElapsedTimer>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include <functional>

class QJSEngine;
class QProcess;
class QSocketNotifier;
class QQmlEngine;
class WayfireIpc;

class RemoteCover : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(RemoteCover)
    QML_SINGLETON
    // The cover is up on this computer's own screens
    Q_PROPERTY(bool covered READ covered NOTIFY changed)
    // Those screens (QScreen names); the twins are the rest
    Q_PROPERTY(QStringList realScreens READ realScreens NOTIFY changed)
    // Who uses it ("Alex’s MacBook Air"), since when ("09:12")
    Q_PROPERTY(QString who READ who NOTIFY changed)
    Q_PROPERTY(QString sinceText READ sinceText NOTIFY changed)
    // The password field: how many characters are in it, a word under it, checking
    Q_PROPERTY(int typed READ typed NOTIFY typedChanged)
    Q_PROPERTY(QString note READ note NOTIFY typedChanged)
    Q_PROPERTY(bool checking READ checking NOTIFY typedChanged)
    // Sound is kept quiet here while covered (the desk's sound says so when it does)
    Q_PROPERTY(bool quiet READ quiet WRITE setQuiet NOTIFY changed)

public:
    explicit RemoteCover(QObject *parent);
    ~RemoteCover() override;
    static RemoteCover *instance();
    static RemoteCover *create(QQmlEngine *, QJSEngine *);

    bool covered() const { return m_covered; }
    QStringList realScreens() const { return m_real; }
    QString who() const { return m_who; }
    QString sinceText() const;
    int typed() const { return int(m_typed.size()); }
    QString note() const { return m_note; }
    bool checking() const { return m_check != nullptr; }
    bool quiet() const { return m_quiet; }
    void setQuiet(bool on);
    // The twin standing in for this real screen, while covered
    QString twinOf(const QString &real) const { return m_twinOf.value(real); }

    // Someone (the line's id) signed in with the right password. done() gets
    // the twins to show them (covered), none (in use here: as before), or a
    // reason to end it ("locked": the lock screen wouldn't open). password
    // is wiped here.
    using Admitted = std::function<void(const QStringList &screens, const QString &failure)>;
    // sharedHere: someone else is in already, uncovered
    void admit(const QString &id, const QString &name, QByteArray &password, bool sharedHere, Admitted done);
    // That connection ended. Returns how the Security Center log says it:
    // "locked" (the last one left: locked again, then uncovered), "back"
    // (the password typed here ended it), "" (not covered)
    QString left(const QString &id);
    // That connection came back as another, with its come-back key
    // (CONTRACT.md "Coming back"): covered still, as `to` from now on
    void carry(const QString &from, const QString &to);
    bool isCovered(const QString &id) const { return m_ids.contains(id); }
    // The twins a covered connection's screen program shows (none: not covered)
    QStringList screensFor(const QString &id) const { return m_ids.contains(id) ? m_twins : QStringList(); }
    // Its screen program asks for a twin it shows at the app window's size
    // (src/remotedesktop/view.h): set while they're the only one in, covered;
    // with two or more, every twin is its real screen's size again. Only a
    // twin it said it shows (showing(): the app's windows, one twin each)
    void fit(const QString &id, const QJsonObject &view);
    void showing(const QString &id, const QStringList &twins);

    // Security Center's log (remotedesktop.cpp keeps its words)
    std::function<void(const QString &)> log;

signals:
    void changed();
    void typedChanged();
    // The password typed here was right: every covered connection ends now
    void cameBack();
    // The cover is shown on every real screen (the lock may open now)
    void shown();
    // Esc with nothing typed: the connections that are away (their app is
    // coming back, W3) end; "Coming back for …" on the cover says so
    void endAway();
    // The cover went without the shell's word (the compositor uncovered by
    // itself behind the lock, or the connection to it broke): these covered
    // connections end now, as "relocked" (remotedesktop.cpp)
    void lost(const QStringList &ids);

public:
    // RemoteCoverScreen.qml: its window is on the screen at its full size
    Q_INVOKABLE void screenShown(const QString &name);

private:
    struct Pending {
        QString id, name;
        QByteArray password;
        Admitted done;
        bool sharedHere = false;
        quint64 serial = 0;
        bool wantCover = false;   // let in only while covered (decide())
    };
    // The lock screen's door (src/lock/remoteunlock.h), while a try is on
    enum class Door { None, Asked, Going };
    void ask(const QJsonObject &data, std::function<void(const QJsonObject &)> then);
    void connected();
    void onEvent(const QString &name, const QJsonObject &data);
    void next();
    void decide(const QJsonObject &state);
    void read(const QJsonObject &state);
    void coverNow();
    void unlockThen();
    void doorSaid(const QByteArray &word);
    void closeDoor();
    void waitUnlocked(quint64 serial);
    bool stillWanted(quint64 serial) const;
    void finish(quint64 serial, const QString &failure);
    void typedKey(const QJsonObject &data);
    void check();
    void relockThenUncover();
    void lockWaitTick();
    void lockWatchTick();
    void uncover();
    void clearTyped();
    void coverGone(const char *why);
    void applyFits();

    WayfireIpc *m_ipc;
    bool m_covered = false, m_quiet = false, m_back = false, m_relocking = false, m_lockedAtAdmit = false;
    QStringList m_real, m_twins;
    QHash<QString, QString> m_twinOf;   // real screen → its twin
    QSet<QString> m_ids;                // covered connections
    QHash<QString, QHash<QString, QJsonObject>> m_views;   // what each one's screen program asked for, a twin each (fit())
    QHash<QString, QStringList> m_showing;                 // the twins each one's windows show (showing())
    QHash<QString, QJsonObject> m_fitted; // twin → what it was set to (none: its own)
    QHash<QString, qint64> m_fitAt, m_scaleAt;   // twin → when a size, a scale was set last (applyFits)
    QTimer m_fitWait;
    QElapsedTimer m_clock;
    QString m_who;
    qint64 m_since = 0;
    QString m_typed;                    // the password field (wiped as it goes)
    QString m_note;
    QProcess *m_check = nullptr;
    QSet<QString> m_shownOn;
    QList<Pending> m_pending;           // waiting to be let in, in turn
    quint64 m_serial = 0;
    bool m_admitting = false;           // one admit at a time (decide() to finish())
    bool m_uncovering = false;          // asked the compositor to uncover
    QTimer m_shownWait, m_lockWait, m_doorWait;
    QTimer m_lockWatch;                 // while someone's in covered: the lock by itself (lockWatchTick)
    bool m_lockAsked = false;           // (one question at a time)
    QObject *m_shownOnce = nullptr;
    int m_lockTries = 0;
    int m_door = -1;
    Door m_doorStage = Door::None;
    quint64 m_doorFor = 0;              // the admit it's for
    QSocketNotifier *m_doorNotifier = nullptr;
};
