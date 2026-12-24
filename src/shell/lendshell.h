#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// Lend it safely in the shell (src/lend/CONTRACT.md; the canvas boards
// LendStart, LendDesktop and LendBack, built as drawn on 23 Dec 2026).
//
// The owner's shell: the Lend sheet (LendSheet.qml), then the switch: the
// plan goes to zirah-lendd (Lend.start), a Partner's kept desktop has its key
// put in the owner's keyring or read from it, the keyring locks (LockAll),
// the screen locks, and once the lock is up the service switches to the
// borrower's desktop (Lend.switchNow). Back again: the note (LendNote.qml)
// and its choices (Lend.decide).
// The borrower's shell: Hello once per lending (remembered in their own
// home), a returning Partner's "Welcome back", their things and the sticks
// they can be copied to before giving the computer back.
// Faces are drawn by LendHost.qml; this only says which and holds the steps.
#include <QHash>
#include <QObject>
#include <QQmlEngine>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

class LendDesk : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(LendDesk)
    QML_SINGLETON
    // What the lend window shows: "" (nothing), "sheet", "switching", "note" (the owner's),
    // "hello", "giveback" (the borrower's)
    Q_PROPERTY(QString face READ face NOTIFY faceChanged)
    // The lend windows are wanted at all: this person lends, lent, or borrows (MainParts.qml makes them then)
    Q_PROPERTY(bool wanted READ wanted NOTIFY wantedChanged)
    // A password field shows on the lend window: Overlay.qml has it drawn black in captures
    Q_PROPERTY(bool secret READ secret NOTIFY faceChanged)
    // The switch: "", "starting" (zirah-lendd prepares), "keeping" (the kept desktop's key), "locking"
    // (keyring, then the screen), "switching" (to the borrower's desktop), "failed"
    Q_PROPERTY(QString phase READ phase NOTIFY phaseChanged)
    Q_PROPERTY(bool keyringLocked READ keyringLocked NOTIFY phaseChanged)
    Q_PROPERTY(bool appsLocked READ appsLocked NOTIFY phaseChanged)
    // The plan being lent (the switching card's words)
    Q_PROPERTY(QVariantMap plan READ plan NOTIFY phaseChanged)
    // What went wrong here (the keyring, the lock), in words; Lend.problem has the service's
    Q_PROPERTY(QString problem READ problem NOTIFY problemChanged)
    // The note waiting for the owner: its id and what Note(id) said
    Q_PROPERTY(QString noteId READ noteId NOTIFY noteChanged)
    Q_PROPERTY(QVariantMap note READ note NOTIFY noteChanged)
    Q_PROPERTY(bool deciding READ deciding NOTIFY noteChanged)
    // The owner's folders a Partner may look at: [{path, name}], Pictures ("Photos") first
    Q_PROPERTY(QVariantList folders READ folders CONSTANT)
    // The borrower's home, things in it and the sticks they can be copied to
    Q_PROPERTY(QString home READ home CONSTANT)
    Q_PROPERTY(QVariantList things READ things NOTIFY thingsChanged)
    Q_PROPERTY(int thingsCount READ thingsCount NOTIFY thingsChanged)
    Q_PROPERTY(qint64 thingsBytes READ thingsBytes NOTIFY thingsChanged)
    Q_PROPERTY(QVariantList sticks READ sticks NOTIFY sticksChanged)
    Q_PROPERTY(QStringList copiedPaths READ copiedPaths NOTIFY copyChanged)
    Q_PROPERTY(bool copying READ copying NOTIFY copyChanged)
    Q_PROPERTY(qreal copyProgress READ copyProgress NOTIFY copyChanged)
    Q_PROPERTY(QString copyProblem READ copyProblem NOTIFY copyChanged)
    // A returning Partner's card: {shown, when (unix seconds or 0), apps, files}
    Q_PROPERTY(QVariantMap welcome READ welcome NOTIFY welcomeChanged)
    // The languages Zirah speaks, for Hello: [{code, label}]
    Q_PROPERTY(QVariantList languages READ languages CONSTANT)

  public:
    explicit LendDesk(QObject *parent);   // (no default: QML makes it through create())
    static LendDesk *create(QQmlEngine *, QJSEngine *);
    static LendDesk *instance();

    QString face() const { return m_face; }
    bool wanted() const;
    bool secret() const { return m_face == QLatin1String("sheet"); }
    QString phase() const { return m_phase; }
    bool keyringLocked() const { return m_keyringLocked; }
    bool appsLocked() const { return m_appsLocked; }
    QVariantMap plan() const { return m_plan; }
    QString problem() const { return m_problem; }
    QString noteId() const { return m_noteId; }
    QVariantMap note() const { return m_note; }
    bool deciding() const { return m_deciding; }
    QVariantList folders() const;
    QString home() const;
    QVariantList things() const { return m_things; }
    int thingsCount() const { return int(m_things.size()); }
    qint64 thingsBytes() const { return m_thingsBytes; }
    QVariantList sticks() const { return m_sticks; }
    QStringList copiedPaths() const { return m_copied; }
    bool copying() const { return m_copying; }
    qreal copyProgress() const { return m_copyTotal > 0 ? qreal(m_copyDone) / qreal(m_copyTotal) : (m_copied.isEmpty() ? 0 : 1); }
    QString copyProblem() const { return m_copyProblem; }
    QVariantMap welcome() const { return m_welcome; }
    QVariantList languages() const;

    // The owner's: the sheet (the power card, the lock screen's Lend button through --lend)
    // start: "" (A friend), "repair" (Others, from the Repair shop preset: search's "repair")
    Q_INVOKABLE void openSheet(const QString &start = QString());
    // A lending's note again (zirah-shell --lend-note ID: Security Center › Lending's "Open the note"); ID is yyyyMMdd-HHmmss
    Q_INVOKABLE void openNote(const QString &id);
    Q_INVOKABLE void closeFace();
    // "Lend it now": plan as Lend.start takes it (lendinfo.h), and the owner's password
    Q_INVOKABLE void lend(const QVariantMap &plan, const QString &password);
    // The note's choices ({things: throw|folder|keep, "addon:NAME": keep|remove})
    Q_INVOKABLE void decide(const QVariantMap &choices);
    // The borrower's
    Q_INVOKABLE void helloDone();
    Q_INVOKABLE void welcomeDone();
    Q_INVOKABLE void openGiveBack();
    Q_INVOKABLE void refreshThings();
    Q_INVOKABLE void refreshSticks();
    // Copies these things (paths in the home) into "Alex’s things" on the stick at stick
    Q_INVOKABLE void copyToStick(const QStringList &paths, const QString &stick);
    // "24 MB", "180 KB", "1.2 GB"
    Q_INVOKABLE QString sizeText(qint64 bytes) const;

    // A picture without a service (ZIRAH_SHELL_PICTURE_LEND, main.cpp's picture mode)
    void sample(const QString &what);

  signals:
    void faceChanged();
    void wantedChanged();
    void phaseChanged();
    void problemChanged();
    void noteChanged();
    void thingsChanged();
    void sticksChanged();
    void copyChanged();
    void welcomeChanged();
    // The Lent card wanted open (pictures; LendParts.qml opens it under the tag)
    void cardWanted();
    void sticksMenuWanted();    // (a picture's: the give-back sheet's menu of sticks, open)

  private:
    enum class Waiting { Nothing, Start, Switch, Decide };
    void setFace(const QString &face);
    void setPhase(const QString &phase);
    void setProblem(const QString &why);
    void checkWanted();
    void statusChanged();
    void onStarted(const QString &id, const QString &newKey);
    void onFailed(const QString &why);
    void keepKey(const QString &newKey);
    void lockAndSwitch();
    void lockedNow();
    void trySwitch();
    void fail(const QString &why);
    void readRemembered();
    void remember(const QString &key, const QVariant &value);
    void noteSeen();

    QString m_face;
    QString m_phase;
    bool m_keyringLocked = false;
    bool m_appsLocked = false;
    bool m_wasWanted = false;
    QVariantMap m_plan;
    QString m_problem;
    Waiting m_waiting = Waiting::Nothing;
    int m_switchTries = 0;
    QTimer m_lockWatch;          // the lock screen coming up
    int m_lockTicks = 0;
    QTimer m_stickWatch;         // sticks plugged in while Give it back is up
    QTimer m_seen;               // the borrower's own record of this lending, for next time
    QSet<QString> m_fetched;     // notes asked for in this session
    QString m_noteId;
    QVariantMap m_note;
    bool m_deciding = false;
    QVariantMap m_remembered;    // ~/.config/zirah/lend.json (the borrower's)
    QVariantList m_things;
    qint64 m_thingsBytes = 0;
    bool m_counting = false;
    QVariantList m_sticks;
    QStringList m_copied;
    bool m_copying = false;
    int m_copyDone = 0;
    int m_copyTotal = 0;
    QString m_copyProblem;
    QVariantMap m_welcome;
    QString m_pendingKey;        // a new kept desktop's key, until it's in the keyring
};
