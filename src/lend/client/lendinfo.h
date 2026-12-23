#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// Lend it safely for windows (../CONTRACT.md): the same eyes and hands for the
// shell (the owner's and the borrower's), the lock screen, the greeter and
// Control Panel › Security Center › Lending. The state comes from
// /run/zirah/lend.json, watched; everything else is asked of zirah-lendd on
// the system bus. Passwords, PINs and keys go to it through a pipe.
#include <QDBusUnixFileDescriptor>
#include <QFileSystemWatcher>
#include <QObject>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

class LendInfo : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Lend)
    QML_SINGLETON
    // The status file as it is: {state, id, kind, preset, name, user, uid, owner, ownerUid, ownerName,
    // since, until, switches, share, space, spaceBytes, note, pin, returning, handover, warned, backId}
    Q_PROPERTY(QVariantMap status READ status NOTIFY statusChanged)
    Q_PROPERTY(QString state READ state NOTIFY statusChanged)
    // Something is lent out (preparing … restarted), not "none" or "back"
    Q_PROPERTY(bool active READ active NOTIFY statusChanged)
    // This program runs as the borrower (the lent account), or as the owner who lent it
    Q_PROPERTY(bool borrower READ borrower NOTIFY statusChanged)
    Q_PROPERTY(bool owner READ owner NOTIFY statusChanged)
    // The borrower is a child (no installs; the Store, Installer and Lockers ask this)
    Q_PROPERTY(bool child READ child NOTIFY statusChanged)
    // Switch is under way: from the call until the borrower's desktop is in
    // front, or the switch failed (the owner's lock shows "Starting Alex’s desktop…")
    Q_PROPERTY(bool switching READ switching NOTIFY statusChanged)
    Q_PROPERTY(QString name READ name NOTIFY statusChanged)              // "Alex"
    Q_PROPERTY(QString ownerName READ ownerName NOTIFY statusChanged)    // "Sam Lee"
    Q_PROPERTY(QString ownerFirst READ ownerFirst NOTIFY statusChanged)  // "Sam"
    // Minutes left until the end time (-1: no end time), counted each minute
    Q_PROPERTY(int minutesLeft READ minutesLeft NOTIFY clockChanged)
    Q_PROPERTY(int minutesLent READ minutesLent NOTIFY clockChanged)
    // The step zirah-lendd is on while preparing: "", space, walls, desktop
    Q_PROPERTY(QString step READ step NOTIFY stepChanged)
    // 10 or 1 when a warning came (the borrower's shell shows it), else 0
    Q_PROPERTY(int warning READ warning NOTIFY warningChanged)
    // Security Center › Lending, while followed
    Q_PROPERTY(QVariantList history READ history NOTIFY historyChanged)
    Q_PROPERTY(QVariantList kept READ kept NOTIFY keptChanged)
    // The last thing that went wrong, in words ("" when fine)
    Q_PROPERTY(QString problem READ problem NOTIFY problemChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    // Is there a swap part to hold the borrower's things through a restart? (the sheet says so)
    Q_PROPERTY(bool lastsRestart READ lastsRestart CONSTANT)

  public:
    // (no default: Qt then builds the QML singleton through create(), the same
    // object as instance(), never a second one)
    explicit LendInfo(QObject *parent);
    static LendInfo *create(QQmlEngine *, QJSEngine *);
    static LendInfo *instance();

    QVariantMap status() const { return m_status; }
    QString state() const { return m_status.value(QStringLiteral("state"), QStringLiteral("none")).toString(); }
    bool active() const;
    bool borrower() const;
    bool owner() const;
    bool child() const { return active() && m_status.value(QStringLiteral("kind")).toString() == QLatin1String("child"); }
    bool switching() const { return active() && m_status.value(QStringLiteral("switching")).toBool(); }
    QString name() const { return m_status.value(QStringLiteral("name")).toString(); }
    QString ownerName() const { return m_status.value(QStringLiteral("ownerName")).toString(); }
    QString ownerFirst() const;
    int minutesLeft() const;
    int minutesLent() const;
    QString step() const { return m_step; }
    int warning() const { return m_warning; }
    QVariantList history() const { return m_history; }
    QVariantList kept() const { return m_kept; }
    QString problem() const { return m_problem; }
    bool busy() const { return m_busy; }
    bool lastsRestart() const;

    // The owner's shell. plan: {kind, name, until (unix seconds, 0 = until I take it back), internet,
    // homeDevices, wifi, installs, sites (list, child), share (a folder's path, Partner), keep (Partner),
    // keptId, preset, tests, addons, firmware, note}. keptKey: the kept desktop's key from the keyring
    // (hex), or "". Answers with started(id, newKey) or failed(why).
    Q_INVOKABLE void start(const QVariantMap &plan, const QString &password, const QString &keptKey = QString());
    Q_INVOKABLE void switchNow();
    Q_INVOKABLE void cancel();
    // The borrower's shell (or their lock at time's up): it hands it back, or asks for more time ("time"): Sam's own lock screen comes up
    Q_INVOKABLE void giveBack(const QString &want = QStringLiteral("back"));
    // The sign-in screen after a cut: the borrower carries on (their PIN, or "")
    Q_INVOKABLE void continueLent(const QString &pin);
    Q_INVOKABLE void setPin(const QString &pin);
    Q_INVOKABLE void installAddon(const QString &name);
    // The owner's lock, and the greeter after a cut: answers with takenBack() or failed(why).
    // The owner's password is never asked for on the borrower's screen.
    Q_INVOKABLE void takeBack(const QString &password);
    // The owner's lock while it's handed back: back to the borrower's desktop, no password
    Q_INVOKABLE void resume();
    // The owner's lock only; until 0 = until I take it back. Answers with moreTimeGiven() or failed(why)
    Q_INVOKABLE void moreTime(const QString &password, qint64 until);
    // The owner (the note, Security Center)
    Q_INVOKABLE void fetchNote(const QString &id);
    Q_INVOKABLE void decide(const QString &id, const QVariantMap &choices);
    Q_INVOKABLE void refreshHistory();
    Q_INVOKABLE void refreshKept();
    Q_INVOKABLE void removeKept(const QString &id);
    // "14:05" / "15:05 tomorrow" for a unix time, in the person's language
    Q_INVOKABLE QString timeText(qint64 when) const;
    Q_INVOKABLE void clearProblem();

  signals:
    void statusChanged();
    void clockChanged();
    void stepChanged();
    void warningChanged();
    void historyChanged();
    void keptChanged();
    void problemChanged();
    void busyChanged();
    void started(const QString &id, const QString &newKey);
    void switched();
    void takenBack();
    void moreTimeGiven();
    void pinSet();
    void continued();
    void noteReady(const QString &id, const QVariantMap &note);
    void decided(const QString &id);
    void failed(const QString &why);

  private slots:
    void readStatus();
    void onProgress(const QString &step);
    void onWarn(int minutes);

  private:
    void call(const QString &method, const QVariantList &args, const std::function<void(const QList<QVariant> &)> &done);
    void setBusy(bool on);
    void setProblem(const QString &why);
    static QDBusUnixFileDescriptor pipeWith(const QByteArray &bytes);

    QVariantMap m_status;
    QString m_step;
    int m_warning = 0;
    QVariantList m_history, m_kept;
    QString m_problem;
    bool m_busy = false;
    QFileSystemWatcher m_watch;
    QTimer m_minute;
};
