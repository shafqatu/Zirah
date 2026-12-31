#pragma once
// What every lock screen window shows and does: who is locked out, the clock,
// battery and network, the count of notifications, and unlocking through
// zirah-lock-auth (PAM service "zirah-lock": "password or finger").
// Exposed to QML as the singleton "Lock".
#include "kernelnews.h"
#include "minuteclock.h"
#include <QObject>
#include <QProcess>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantMap>

#include <functional>

class LockScreen : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Lock)
    QML_SINGLETON
    Q_PROPERTY(QString userName READ userName CONSTANT)
    Q_PROPERTY(QString fullName READ fullName CONSTANT)
    Q_PROPERTY(QString picture READ picture CONSTANT)
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)        // starting, ready, busy, error, unlocking
    Q_PROPERTY(QString message READ message NOTIFY stateChanged)
    Q_PROPERTY(QString finger READ finger NOTIFY fingerChanged)     // "", waiting, retry, missed, matched, password
    Q_PROPERTY(int fingerTries READ fingerTries NOTIFY fingerChanged)
    Q_PROPERTY(QString fingerNote READ fingerNote NOTIFY fingerChanged)
    Q_PROPERTY(QString timeText READ timeText NOTIFY clockChanged)
    Q_PROPERTY(QString dateText READ dateText NOTIFY clockChanged)
    Q_PROPERTY(QVariantMap network READ network NOTIFY factsChanged)
    Q_PROPERTY(QVariantMap battery READ battery NOTIFY factsChanged)
    Q_PROPERTY(int notifications READ notifications NOTIFY factsChanged)
    // Phone link (Zirah Phone): how many came from each phone, never who or what: [{phone, count}]
    Q_PROPERTY(QVariantList phoneCounts READ phoneCounts NOTIFY factsChanged)
    Q_PROPERTY(QString keyboardLayout READ keyboardLayout CONSTANT)
    Q_PROPERTY(QString version READ version CONSTANT)
    // A hook for an on-screen keyboard on the lock screen (Control Panel ›
    // Accessibility's "a11y.osk"): shown only once its program exists
    Q_PROPERTY(bool keyboardButton READ keyboardButton CONSTANT)
    // The person's keyboard ways (Fcitx's keyboard-LAYOUT[-VARIANT]), the one in use first:
    // the lock screen's own keyboard types in their letters (0.9.6)
    Q_PROPERTY(QStringList keyboardWays READ keyboardWays CONSTANT)
    // Lend it safely (src/lend/CONTRACT.md), which face this lock shows:
    //   ""          the usual one
    //   "takeback"  the owner's while it's lent: "Taking it back from Alex", the password only
    //   "timeup"    the borrower's when the time's up or it was given back: the owner's password
    //   "borrower"  the borrower's own lock while it's lent: their PIN
    Q_PROPERTY(QString lendMode READ lendMode NOTIFY lendChanged)
    // The "Lend this computer" button: a person's own account (not a borrower's,
    // not the install stick's guest) on a Zirah that has the lending service
    Q_PROPERTY(bool canLend READ canLend CONSTANT)
    // The borrower's things, as the time's-up face counts them: {count, bytes, size}
    Q_PROPERTY(QVariantMap things READ things NOTIFY lendChanged)
    // The owner's own wallpaper from their home, on their lock while it's lent
    // (a borrower can't read it, so can't draw a copy of this screen): a file URL or ""
    Q_PROPERTY(QString ownPicture READ ownPicture NOTIFY lendChanged)
    // The switch to the borrower didn't come through: the normal unlock, with why
    Q_PROPERTY(bool switchFailed READ switchFailed NOTIFY lendChanged)
    // Pictures only (ZIRAH_LOCK_DEMO): which picture, so a sheet can be shown open
    Q_PROPERTY(QString demoKind READ demoKind CONSTANT)

  public:
    // No default: QML must take main's instance through create() (Qt 6 would
    // otherwise build a second one with a default constructor)
    explicit LockScreen(QObject *parent);
    ~LockScreen() override;
    static LockScreen *instance();
    static LockScreen *create(QQmlEngine *, QJSEngine *);

    // Zirah Remote's covered screen (remoteunlock.h): the password someone
    // signed in with from a paired computer, tried as if typed here;
    // answered() gets PAM's answer, and a yes gives nothing back yet. false:
    // not now (lent, a try going on)
    bool tryForRemote(const QByteArray &password, std::function<void(bool)> answered);
    // After that yes: given back (go), or not; stillWanted() is asked again
    // right before the session is given back, given() says whether it was
    void remoteGo(bool go, std::function<bool()> stillWanted, std::function<void(bool)> given);

    QString userName() const { return m_user; }
    QString fullName() const { return m_fullName; }
    QString picture() const { return m_picture; }
    QString state() const { return m_state; }
    QString message() const { return m_message; }
    QString finger() const { return m_finger; }
    int fingerTries() const { return m_fingerTries; }
    QString fingerNote() const { return m_fingerNote; }
    QString timeText() const { return m_timeText; }
    QString dateText() const { return m_dateText; }
    QVariantMap network() const { return m_network; }
    QVariantMap battery() const { return m_battery; }
    int notifications() const { return m_notifications; }
    QVariantList phoneCounts() const { return m_phoneCounts; }
    QString keyboardLayout() const;
    QString version() const;
    bool keyboardButton() const;
    QStringList keyboardWays() const;
    Q_INVOKABLE void showKeyboard();

    /** Start asking (the PAM conversation), so a finger works at once. */
    void begin();
    /** What to do once the person proved who they are (main: give the session back). */
    std::function<void()> onUnlocked;
    /** A demo state for snapshots (ZIRAH_LOCK_DEMO): waiting, missed, restart… */
    void demo(const QString &kind);

    /** The typed password. thenLend: after the unlock, the shell opens its Lend sheet. */
    Q_INVOKABLE void submit(const QString &password, bool thenLend = false);
    Q_INVOKABLE void restart();
    Q_INVOKABLE void shutDown();

    QString lendMode() const;
    bool canLend() const;
    QVariantMap things() const { return m_things; }
    QString ownPicture() const { return m_ownPicture; }
    bool switchFailed() const { return m_switch == Switch::Failed; }
    /** Bytes as the shell writes them ("24 MB") */
    Q_INVOKABLE QString sizeText(double bytes) const;
    QString demoKind() const { return m_demoKind; }
    /** A time (unix seconds) as this lock's clock writes it ("14:05", or "2:05 pm") */
    Q_INVOKABLE QString clockAt(qint64 secs) const;
    /** A person's picture (Control Panel › Users) as a URL, or "" */
    Q_INVOKABLE QString pictureOf(const QString &user) const;
    /** Take it back, on the owner's own lock only: PAM, then zirah-lendd, then the
        keyring with the same password, then the session. */
    Q_INVOKABLE void takeBack(const QString &password);
    /** More time for the borrower (until: unix seconds, 0 = until the owner takes it
        back), on the owner's own lock only: zirah-lendd checks the password and
        goes back to the borrower, whose lock then opens by itself. */
    Q_INVOKABLE void moreTime(const QString &password, qint64 until);
    /** The borrower's time's-up face: "back" gives it back, "time" asks for more
        time. zirah-lendd brings up the owner's own lock; no password here. */
    Q_INVOKABLE void giveBack(const QString &want);
    /** The owner's own lock, once it was given back or the time's up: back to the
        borrower's desktop as it was (no password). */
    Q_INVOKABLE void resume();
    /** What main does once the session is given back (the shell's Lend sheet). */
    void afterUnlock();

  signals:
    void stateChanged();
    void fingerChanged();
    void lendChanged();
    void clockChanged();
    void factsChanged();
    /** The person proved who they are: give the session back. */
    void unlocked();

  private slots:
    void fingerState(const QString &token, const QString &state, const QString &json);

  private:
    // What a password that PAM said yes to goes on to do
    enum class Then { Unlock, Lend, TakeBack };
    void startHelper();
    void readHelper();
    void proved();
    void giveSessionBack();
    void openKeyringThenGiveBack();
    void lendStatus();
    void lendAnswered(bool ok, const QString &why);
    void countThings();
    void sendPassword(const QByteArray &pw, Then then);
    bool passwordOnly() const;
    bool keyringAfter() const;
    bool borrowerAccount() const;
    void lendMaybeChanged();
    QString findOwnPicture() const;
    void setSwitch(int stage);
    void readySoon(const QString &call);
    void answer(const QString &text);
    void setState(const QString &s, const QString &m = {});
    void setFinger(const QString &state, int tries = 0, const QString &note = {});
    void tick();
    void refreshFacts();

    QString m_user, m_fullName, m_picture;
    std::function<void(bool)> m_remoteDone;   // tryForRemote's answer, once PAM has said
    bool m_remoteHeld = false;                // PAM said yes to it; waiting for remoteGo
    std::function<bool()> m_remoteStill;      // remoteGo's, until the session is given back
    std::function<void(bool)> m_remoteGiven;
    void forgetRemote();
    QString m_state = QStringLiteral("starting"), m_message;
    QString m_finger, m_fingerToken, m_fingerNote;
    int m_fingerTries = 0;
    QProcess *m_helper = nullptr;
    QByteArray m_buffer;
    bool m_promptPending = false;
    QByteArray m_typed;          // typed before the helper asked
    bool m_lastWasFinger = false;
    bool m_demo = false;
    zirah::MinuteClock m_clock;
    zirah::KernelNews m_news;
    QTimer m_facts, m_again;
    QString m_timeText, m_dateText;
    QVariantMap m_network, m_battery;
    int m_notifications = 0;
    QVariantList m_phoneCounts;
    // Lend it safely
    Then m_then = Then::Unlock;
    QByteArray m_kept;           // the password, while what it unlocks is on its way (wiped after)
    bool m_keyringToo = false;   // with it: open the keyring before giving the session back
    QString m_lendCall;          // "", "takeback", "moretime", "giveback", "resume": zirah-lendd's answer awaited
    bool m_lendBusy = false;     // the owner's take-back on its way
    QString m_ownPicture;        // the owner's own wallpaper (file URL) on their lock while it's lent
    bool m_begun = false, m_thenLend = false, m_givenBack = false, m_newHelper = false;
    bool m_borrowerLocked = false;   // the borrower locked it themselves (their PIN face showed)
    // The owner's lock during Switch (zirah-lendd locks the session, then starts
    // the borrower's desktop): Starting (zirah-lendd's "switching" flag is up),
    // Failed (it came down and the state went back to "ready")
    struct Switch { enum { None, Starting, Failed }; };
    int m_switch = Switch::None;
    QTimer m_switchCap;
    QString m_lastLendMode, m_lastLendState;
    QVariantMap m_things;
    QString m_demoKind;
    QTimer m_thingsTimer;
};
