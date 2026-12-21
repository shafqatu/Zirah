#pragma once
// Shows the keyring's prompts. Each prompt is a small program of ours
// (zirah-keyring-prompt: a layer-shell overlay in the desktop's theme)
// started by the daemon with one end of a private socket pair; the typed
// password comes back over that socket, never over the session bus, and the
// prompt process is not dumpable either.
//
// Why a separate process and not a window of the daemon: the daemon starts
// at login, before the compositor exists, and a Qt GUI application can't
// attach to a display that appears after it started; and keeping Qt Quick,
// the QML engine, fonts and graphics drivers out of the process that holds
// the keys keeps that process small (and lets it run with
// MemoryDenyWriteExecute).
//
// Messages (JSON, one per datagram):
//   daemon → prompt  {"type":"show", "kind":…, "title":…, …}   the card to show
//                    {"type":"result", "done":true}            close
//                    {"type":"result", "error":"…"}            show the error, ask again
//                    {"type":"finger", "state":…, "tries":…}   a finger works here too (Passwords' question)
//   prompt → daemon  {"type":"answer", "action":"submit"|"cancel"|"once"|"always"|"deny"|"reset",
//                     "password":…, "repeat":…, "passphrase":…}
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QProcessEnvironment>
#include <QTimer>

#include <functional>
#include <optional>

class QProcess;
class QSocketNotifier;

namespace keyring
{
class Prompter : public QObject
{
    Q_OBJECT

  public:
    /**
     * Called with each answer except "cancel". Returns what to do next:
     * {"done": true}, {"error": "…"} to ask again, or {"show": {card}} to
     * switch to another card. Runs on the main thread.
     */
    using Handler = std::function<QJsonObject(QJsonObject &answer)>;
    /** answered: false when cancelled, timed out, or no prompt could be shown. */
    using Finished = std::function<void(bool answered)>;

    explicit Prompter(QObject *parent = nullptr);
    ~Prompter() override;

    /** Called with the request's id when its card is on screen. */
    using Shown = std::function<void(int id)>;
    /** Queue a prompt. `owner` is the D-Bus name it is for (dropped if it leaves). */
    int ask(const QJsonObject &card, const QString &owner, Handler handler, Finished finished, Shown shown = {});
    /** A message for the card of request `id` while it shows (a finger's progress); nothing otherwise. */
    void notify(int id, const QJsonObject &message);
    /** Close request `id` as answered, without anything typed (a finger matched). */
    void complete(int id);
    void cancel(int id);
    void cancelOwner(const QString &owner);
    /** True when there is a desktop to show prompts on. */
    bool available();
    bool busy() const { return m_current.has_value(); }

  private:
    struct Request
    {
        int id = 0;
        QJsonObject card;
        QString owner;
        Handler handler;
        Finished finished;
        Shown shown;
    };
    void startNext();
    void onReadable();
    void send(const QJsonObject &message);
    void finish(bool answered);
    QProcessEnvironment environment();

    QList<Request> m_queue;
    std::optional<Request> m_current;
    QProcess *m_process = nullptr;
    int m_fd = -1;
    QSocketNotifier *m_notifier = nullptr;
    QTimer m_timeout;
    int m_next = 1;
};
}
