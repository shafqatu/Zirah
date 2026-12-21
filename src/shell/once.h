#pragma once
// "Just this once" in the top bar (src/once/CONTRACT.md; canvas boards OnceOpen
// and OnceKinds): what's open in a throwaway locker now. The pill counts them
// (OnceLight.qml) and opens their list (OnceList.qml); the chip on one's window
// opens what it has done so far (OncePanel.qml), as does its row in the list.
//
// Each once-locker's keeper writes /run/user/<uid>/zirah-once/<id>.json and
// renames it into place; the folder is watched. What's in it was partly chosen
// by the file that was opened (its name, its sites, its programs), so it's
// checked, shortened and shown as plain text. "Throw away" and "Let it go
// online" run zirah-once, which does the work.
//
// A panel is the shell's open panel "once:<id>", so whatever closes the others
// closes it. One that asks for the internet opens its panel by itself, once
// nothing else is open, and then never takes the keyboard.
//
// The compositor learns from here what its chip says and whether something may
// be copied out (two options, sent again when Wayfire is back).
#include <QElapsedTimer>
#include <QFileSystemWatcher>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QRectF>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;

class OnceLockers : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Once)
    QML_SINGLETON
    // What's open, the oldest first: their ids, changing only when one comes or goes
    Q_PROPERTY(QStringList ids READ ids NOTIFY idsChanged)
    // By id: {id, kind, name, title, app, file, from, state, step, progress, started, online,
    //  asks, sites: [newest first], files, bytes, programs, page: {host, password, saved, known},
    //  busy: "throw", "online" or "" (pressed a moment ago)}
    Q_PROPERTY(QVariantMap lockers READ lockers NOTIFY lockersChanged)
    // Seconds since 1970, every quarter of a minute while something is open
    Q_PROPERTY(qint64 now READ now NOTIFY nowChanged)
    // The panel of one: whose, on which screen, the thing it hangs from (in that screen's own
    // points), and whether that's the top bar's pill, not a window's chip
    Q_PROPERTY(QString panel READ panel NOTIFY panelChanged)
    Q_PROPERTY(QString panelScreen READ panelScreen NOTIFY panelChanged)
    Q_PROPERTY(QRectF panelAt READ panelAt NOTIFY panelChanged)
    Q_PROPERTY(bool underPill READ underPill NOTIFY panelChanged)
    // It opened by itself, to ask
    Q_PROPERTY(bool asking READ asking NOTIFY panelChanged)
    // What the list and a panel from it hang from in the bar, as the bar is laid out: the
    // pill, and a little past its end (TopBar.qml)
    Q_PROPERTY(QRectF pill READ pill WRITE setPill NOTIFY pillChanged)

public:
    explicit OnceLockers(QObject *parent = nullptr);
    static OnceLockers *instance();
    static OnceLockers *create(QQmlEngine *, QJSEngine *);

    QStringList ids() const { return m_ids; }
    QVariantMap lockers() const { return m_lockers; }
    qint64 now() const { return m_now; }
    QString panel() const { return m_panel; }
    QString panelScreen() const { return m_panelScreen; }
    QRectF panelAt() const;
    bool underPill() const { return m_underPill; }
    bool asking() const { return m_asking; }
    QRectF pill() const { return m_pill; }
    void setPill(const QRectF &pill);

    // From the list: its panel, under the pill
    Q_INVOKABLE void openPanel(const QString &id);
    Q_INVOKABLE void letOnline(const QString &id);
    Q_INVOKABLE void throwAway(const QString &id);
    Q_INVOKABLE bool throwAllAway();   // was there anything?
    Q_INVOKABLE QString sizeText(double bytes) const;
    // "6 min", "1 h 5 min", or nothing in the first minute
    Q_INVOKABLE QString ageText(double started, qint64 now) const;

    // From the compositor, through the shell: the chip on a window was clicked
    void chipClicked(const QJsonObject &data);

signals:
    void idsChanged();
    void lockersChanged();
    void nowChanged();
    void panelChanged();
    void pillChanged();

private:
    void watch();
    void read();
    void tick();
    void panelMoved();
    void consider();
    bool wantsAnswer(const QString &id) const;
    void seen(const QString &id);
    void pressed(const QString &id, const QString &what);
    void run(const QStringList &args) const;
    void readSettings();
    void applySettings(bool again);

    struct Seen { qint64 at = 0; QSet<QString> sites; };   // the question was put away: when, knowing which sites
    const QString m_dir;
    const bool m_sample;                  // ZIRAH_ONCE_DIR: made-up ones, for pictures
    QFileSystemWatcher m_watcher;
    QTimer m_reread, m_reset, m_tick;
    QElapsedTimer m_clock;
    QStringList m_ids;
    QVariantMap m_lockers;
    QHash<QString, QString> m_busy;
    QHash<QString, Seen> m_seen;
    qint64 m_now = 0;
    QString m_panel, m_panelScreen;
    QRectF m_chip, m_pill;
    bool m_underPill = true, m_asking = false;
    QString m_next;                       // the panel openPanel(), chipClicked() and consider() are opening
    QString m_closed;                     // the last one closed, and when
    qint64 m_closedAt = 0;
    bool m_copyOut = false, m_copyOutSent = false, m_labelSent = false;
};
