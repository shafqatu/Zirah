#pragma once
// The helper's warnings (12 Dec 2026, docs/design.md "Warnings and the
// professor"): an app that stopped by itself, an app that stopped answering,
// a battery running out, a disk filling up. Each is a card at the top right
// (WarningCard.qml) saying what happened, what it means for your work and what
// to do about it, with the professor acting it out (Professor.qml).
//
//   - Stopped: a window went while its program was being written down by
//     systemd-coredump (the kernel keeps a crashed program, its windows too,
//     until that's done; one you closed has no such file yet), or the kernel
//     ended it for lack of memory.
//   - Frozen: the desktop plugin asks an app that was clicked whether it still
//     reads what it's sent (src/desktop-plugin/frozen.hpp) and says when it
//     hasn't for eight seconds, and when it does again.
//   - Battery: at 10% and at 3%, on battery only. At 2% the computer turns
//     itself off properly after a minute; plugging in stops that.
//   - Disk: under 5 GB (or a tenth of a small disk) free where your files are,
//     at most once a day, with what takes the most space.
//
// One card at a time, the pressing ones first. Do Not Disturb holds them back,
// except the last two about the battery. One nobody answered stays in the
// clock's panel, with its buttons, until it's answered or dismissed there.
//
// Kept in ~/.local/state/zirah/professor.json: how often an app stopped today,
// the day of the last disk warning, and the power mode to go back to.
#include <QFileSystemWatcher>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;

class Warnings : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // The card showing now, or {}: {id, kind, step, move, loop, title, body, icon, appId, busy,
    //  buttons: [{key, label}], gauge: [{part, tone}], legend: [{tone, label}], urgent, time}
    Q_PROPERTY(QVariantMap current READ current NOTIFY changed)
    // All of them not answered yet, for the clock's panel (the showing one first)
    Q_PROPERTY(QVariantList list READ list NOTIFY changed)
    // How many are waiting unseen (the bell)
    Q_PROPERTY(int unseen READ unseen NOTIFY changed)

public:
    // (no default: QML would make a default-constructible singleton itself, not through create())
    explicit Warnings(QObject *parent);
    static Warnings *instance();
    static Warnings *create(QQmlEngine *, QJSEngine *);

    QVariantMap current() const;
    QVariantList list() const;
    int unseen() const;

    Q_INVOKABLE void press(const QString &id, const QString &key);
    Q_INVOKABLE void dismiss(const QString &id);
    // The clock's panel was opened
    Q_INVOKABLE void markSeen();

    // From the shell: Wayfire's window events and the desktop plugin's own
    void windowEvent(const QString &name, const QJsonObject &data);
    void frozenEvent(const QJsonObject &data);
    // The desktop plugin answers with what's frozen already (the shell restarted)
    void frozenNow(const QJsonObject &reply);
    // The battery was read (every 5 seconds, ShellController::refreshFacts)
    void batteryRead();
    // The disk opens without a password (ShellController's facts, each tick): a card once a day
    void diskLockRead(bool open);
    // The desktop itself stopped (signal 0: it ended by itself) and was started again (zirah-desktop-keeper)
    void desktopCameBack(int signal);
    // A made-up card, for pictures (ZIRAH_SHELL_PICTURE_WARNING) only
    void sample(const QString &what);

signals:
    void changed();

private:
    struct Card {
        QString id, kind, step;     // "stopped:1234"; stopped, frozen, battery, disk; main, why, busy…
        int priority = 0;
        bool urgent = false;        // comes through Do Not Disturb
        bool show = true;           // false: only in the clock's panel, or nowhere yet (hidden)
        bool hidden = false;        // waiting for something (the app opening again)
        bool seen = false;
        int shownFor = 0;           // seconds on screen…
        int limit = 0;              // …and how many it gets (0: until answered or over)
        QVariantMap view;           // what QML draws
        QVariantMap data;
        qint64 since = 0;           // seconds since 1970
    };
    struct Window {
        qint64 pid = 0;
        QString appId, app, name, icon;
        QStringList files;          // the documents it was started with
    };

    Card *find(const QString &id);
    Card &put(const Card &card);          // new, or instead of the one with its id
    void remove(const QString &id);
    void arrange();                       // who's showing; the clock
    void tick();
    void expire(Card &c);
    static void say(Card &c, const QString &step, const QString &move, const QString &title, const QString &body,
                    const QVariantList &buttons, int limit = 0, bool loop = false);

    void remember();
    void appStopped(qint64 pid, const Window &w, int signal, bool memory);
    void whyStopped(Card &c);
    // Problem reports (src/problems): the card's report part. ask: a strip that
    // asks (and offers "by themselves" for Zirah's own programs), whose yes opens
    // the report window, where the person sends it; itself: one quiet line, the
    // report already handed to zirah-problems-agent
    void offerReport(Card &c, qint64 pid, const QString &appId, const QString &name, bool desktop);
    void reportPressed(Card &c, const QString &key);
    static void startReportAgent();
    // A report by itself, followed by its ask (problems::askState): "will be sent when it
    // can be" while it waits, "was sent" once the receiver has it, nothing if none was made.
    // The reports' folders are watched only while a card waits
    static QVariantMap reportWaiting();
    static QVariantMap reportSent(const QString &name);
    void watchReports();
    void reportsMoved();
    QFileSystemWatcher *m_reportWatch = nullptr;
    void openAgain(Card &c);
    void showFrozen(int view, const QJsonObject &data);
    QString frozenBody(const Card &c) const;
    void closeFrozen(Card &c);
    QString batteryBody(int minutes) const;
    void savePower();
    void restorePower();
    void checkDisk();
    void measured(const QVariantMap &what);
    void diskCard(const QVariantMap &what);
    void emptyTrash(const QString &id);

    QVariantMap state() const;
    void saveState(const QVariantMap &s) const;

    QList<Card> m_cards;
    QString m_current;                    // its id
    QTimer m_tick;                        // once a second, only with a card
    QTimer m_diskTimer;
    QHash<int, Window> m_windows;         // view id → what it belongs to
    QHash<qint64, qint64> m_handled;      // pid → when: one card per program that stopped; ones closed here
    qint64 m_oomCount = -1, m_oomAt = 0;
    void noteOom();
    // Battery
    bool m_onBattery = false, m_asked10 = false, m_asked3 = false;
    int m_readings2 = 0;                  // in a row at 2% or less
    bool m_turningOff = false;
    bool m_diskLow = false, m_measuring = false;
    qint64 m_openSeenAt = 0;              // when this sign-in first saw the disk open
};
