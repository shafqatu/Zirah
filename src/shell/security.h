#pragma once
// The desktop's side of Zirah's security (src/securityd, USBGuard):
//
//   - questions from the security service meant for this person: an app going
//     online ("out"), an app that changed since it was allowed ("changed"), an
//     app that wants to accept connections ("in"); the shell draws them
//     (SecurityPrompts.qml) and sends the answer back;
//   - USB devices plugged in: at the Standard level, harmless kinds (mice,
//     storage, printers, sound, hubs…) are let in by themselves while this
//     session is in front and unlocked. Anything that can type (keyboards and
//     most other input devices), carry network traffic, or doesn't say what it
//     is asks first; at Strict every device asks. A device plugged in while
//     the screen is locked asks once it's unlocked, and one plugged in while
//     nobody's session was in front (the sign-in screen, another person's
//     turn) asks once this session is in front and unlocked (the security
//     service keeps them: UsbWaiting); one unplugged meanwhile doesn't.
//     Nothing but a keyboard, plugged in at the sign-in or lock screen when no
//     other keyboard is there, is let in for now so the password can be typed
//     with it, and still asks (the security service decides: onlykeyboard.h);
//   - the service's switches for the top bar and Quick settings (Block all
//     network, the level, Quiet mode).
//
// Questions never take the keyboard, so typing can't answer one.
#include <QMap>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class SecurityAgent : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Security)
    QML_SINGLETON
    // [{id, source: "net"|"usb", kind, …the service's fields…}]
    Q_PROPERTY(QVariantList questions READ questions NOTIFY questionsChanged)
    // {level, offline, quiet{on,until}, engine{connected}, …}; empty when the service isn't there
    Q_PROPERTY(QVariantMap status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool offline READ offline NOTIFY statusChanged)

public:
    explicit SecurityAgent(QObject *parent = nullptr);
    static SecurityAgent *instance();

    QVariantList questions() const { return m_questions; }
    QVariantMap status() const { return m_status; }
    bool offline() const { return m_status.value(QStringLiteral("offline")).toBool(); }
    /** The service has answered Status() once (or said it isn't there): until then
     *  status() says nothing yet, and the top bar counts nothing (shell.cpp) */
    bool answered() const { return m_answered; }

    // answer: {verdict: allow|deny, scope: site|any, duration: once|quit|always, network: this|any, remember: bool}
    Q_INVOKABLE void answer(const QString &id, const QVariantMap &answer);
    // Questions from the desktop's own parts (remote desktop's door)
    void ask(const QVariantMap &question) { addQuestion(question); }
    void forget(const QString &id) { removeQuestion(id); }
    // Explain this request (SecurityExplain.qml): ask the service to hold an
    // app-going-online question's timer while the person reads; once it has,
    // the question carries held: true and the card says "Timer stopped"
    Q_INVOKABLE void hold(const QString &id);
    Q_INVOKABLE void setOffline(bool on);
    Q_INVOKABLE void openNetworkMonitor();

signals:
    void questionsChanged();
    void statusChanged();

private slots:
    void onAsk(const QString &id, const QString &json);
    void onAskDone(const QString &id);
    // Lockers' USB helper asks before a USB device goes to a virtual machine
    void onGiveAsked(const QString &id, uint uid);
    void onGiveClosed(const QString &id);
    void onChanged();
    void onUsbPresence(uint id, uint event, uint target, const QString &rule, const QMap<QString, QString> &attributes);

private:
    struct Usb {
        uint id = 0;
        QString name, kind;   // keyboard | network | unknown | other
        bool whileLocked = false;
        QString hwId;         // vendor:product ("0781:5583"), as a lending's note names it
        bool whileAway = false;   // plugged in while nobody's session was in front (UsbWaiting)
        bool typing = false;      // let in meanwhile: the only keyboard (UsbOnlyKeyboard, UsbWaiting)
    };
    void refreshStatus();
    void addQuestion(const QVariantMap &q);
    void removeQuestion(const QString &id);
    void askUsb(const Usb &d);
    // The devices the security service holds for an answer (UsbWaiting), asked
    void askWaitingUsb();
    // Standard's quiet path: harmless kinds go in, the rest ask
    void askOrLetIn(const Usb &d);
    // A known probe or board at Standard with hardware work on (devboard.h):
    // waits for udev's record of it (up to 3 s), then lets it in or asks
    void devboardOrAsk(const Usb &d, const QString &port, const QString &usbId, int attempt);
    void allowUsb(uint id);
    void answerUsb(uint id, bool allow, bool remember);
    bool standard() const;
    bool locked() const;
    bool sessionActive() const;
    void restartIdle();

    QVariantList m_questions;
    QVariantMap m_status;
    QList<Usb> m_waitingUnlock;
    bool m_sample = false;   // ZIRAH_SECURITY_SAMPLE: made-up questions, for pictures
    QTimer m_unlockPoll;
    QString m_level;
    bool m_soon = false;                // travelling: the screen locks after two minutes (src/travel)
    bool m_answered = false;            // Status() has answered once
};
