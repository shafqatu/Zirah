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

  public:
    // No default: QML must take main's instance through create() (Qt 6 would
    // otherwise build a second one with a default constructor)
    explicit LockScreen(QObject *parent);
    ~LockScreen() override;
    static LockScreen *instance();
    static LockScreen *create(QQmlEngine *, QJSEngine *);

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

    Q_INVOKABLE void submit(const QString &password);
    Q_INVOKABLE void restart();
    Q_INVOKABLE void shutDown();

  signals:
    void stateChanged();
    void fingerChanged();
    void clockChanged();
    void factsChanged();
    /** The person proved who they are: give the session back. */
    void unlocked();

  private slots:
    void fingerState(const QString &token, const QString &state, const QString &json);

  private:
    void startHelper();
    void readHelper();
    void answer(const QString &text);
    void setState(const QString &s, const QString &m = {});
    void setFinger(const QString &state, int tries = 0, const QString &note = {});
    void tick();
    void refreshFacts();

    QString m_user, m_fullName, m_picture;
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
};
