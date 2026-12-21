#pragma once
// zirah-pim: one per person, started by its sockets (zirah-pim.socket) and
// kept running for reminders. It keeps every calendar and address book
// (store.h), keeps them in step with the person's accounts (accounts.json,
// CalDAV/CardDAV, Microsoft Graph, web calendars), works out holidays and
// birthdays, fires reminders (to the shell, which shows them), and answers:
//
//   - on the full socket: Calendar, Contacts, Control Panel › Accounts, the
//     shell and Nearby Share (see handle() for every question);
//   - on Mail's socket only: "who matches what I typed" (8 at most), "I wrote
//     to these people", and invitations handed over and answered.
//
// Sealed (src/seal, spec "pim"): the network (only to the account servers
// the person added; the firewall names it) and the keyring's own socket.
#include "dav.h"
#include "graph.h"
#include "ical.h"
#include "store.h"

#include <QFileSystemWatcher>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QLocalServer>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QTimeZone>

#include <functional>
#include <memory>
#include <thread>

class QLocalSocket;

class PimService : public QObject
{
    Q_OBJECT

  public:
    explicit PimService(QObject *parent = nullptr);
    ~PimService() override;
    /** Open the store and listen (on systemd's sockets, else on the paths in wire.h). */
    bool start(QString *error);

    using Reply = std::function<void(const QJsonObject &)>;

  private:
    // ---- connections ----
    struct Client
    {
        QPointer<QLocalSocket> socket;
        bool mail = false;        // came in on Mail's narrow socket
        bool watching = false;    // gets pushes (changes, reminders)
        QByteArray buffer;
    };
    void accept(QLocalServer *server, bool mail);
    void onFrame(Client *c, const QJsonObject &req);
    void send(Client *c, const QJsonObject &o);
    void push(const QJsonObject &o);
    void changed(const QString &what);
    QList<Client *> m_clients;
    QLocalServer m_full, m_mail;

    void handle(const QJsonObject &req, Reply reply);
    void handleMail(const QJsonObject &req, Reply reply);

    // ---- accounts (accounts.json) and their state ----
    struct State
    {
        QString status = QStringLiteral("idle");   // idle, syncing, ok, needs (the person must act), error, nosignin
        QString problem;
        qint64 synced = 0;
        bool syncing = false, again = false;
        QByteArray password;      // read once from the keyring
        QString accessToken;
        qint64 tokenUntil = 0;
        std::shared_ptr<pim::Dav> dav;
        std::shared_ptr<pim::Graph> graph;
        qint64 discovered = 0;
    };
    void loadAccounts();
    QJsonObject account(const QString &id) const;
    QJsonArray m_accounts;
    QHash<QString, State> m_states;
    QFileSystemWatcher m_watch;
    QJsonArray accountsInfo();
    void ensureBuiltIns();

    // ---- sync (sync.cpp) ----
    void syncAll(bool force);
    void syncAccount(const QString &id, bool force);
    void finishSync(const QString &id, const QString &problem, bool needsYou);
    void withSecret(const QString &id, const QString &key, std::function<void(const QByteArray &)> then);
    void withToken(const QString &id, std::function<void(const QString &token, const QString &error)> then);
    void syncDav(const QString &id, const QJsonObject &a, bool force);
    void syncDavCollections(const QString &id, QList<pim::Collection> list);
    void syncDavOne(const QString &id, const pim::Collection &c, std::function<void(const QString &problem)> done);
    void pushDirty(const QString &id, const pim::Collection &c, std::function<void(const QString &problem)> done);
    void syncGraph(const QString &id, const QJsonObject &a);
    void syncWebcal(const QString &id, const QJsonObject &a);
    void storeItems(const pim::Collection &c, const pim::DavSync &s);
    QString collectionId(const QString &account, const QString &url) const;
    QString nextColor() const;
    pim::DavConfig davConfig(const QJsonObject &a, const QByteArray &password, const QString &token) const;
    void discover(const QJsonObject &req, Reply reply);
    void addAccount(const QJsonObject &req, Reply reply);
    void removeAccount(const QString &id);
    void setPart(const QString &id, const QString &part, bool on);
    QTimer m_syncTimer;
    QNetworkAccessManager m_nam;

    // ---- calendars (calendar.cpp) ----
    QJsonArray calendarsInfo() const;
    QJsonArray occurrences(qint64 from, qint64 to, const QStringList &only, bool includeHidden = false) const;
    QJsonObject occurrenceJson(const pim::ical::Occurrence &o, const pim::Collection &c) const;
    QJsonObject eventDetails(const QString &calendar, const QString &uid, qint64 recurrenceId) const;
    void saveEvent(const QJsonObject &req, Reply reply);
    void deleteEvent(const QJsonObject &req, Reply reply);
    void moveEvent(const QJsonObject &req, Reply reply);
    QJsonObject importPreview(const QByteArray &ics, const QString &calendar) const;
    QJsonObject importEvents(const QByteArray &ics, const QString &calendar);
    QJsonObject today() const;
    QJsonArray holidayClashes(const QByteArray &ics, qint64 from) const;
    QStringList myEmails() const;
    QString emailForCalendar(const QString &calendar) const;
    void eventChanged(const pim::Collection &c);
    QHash<QString, QString> m_userColors;
    QSet<QString> m_pushSoon;     // accounts with changes to send in a moment

    // ---- contacts (contacts.cpp) ----
    QJsonObject cardSummary(const pim::CardRow &r) const;
    QJsonObject peopleList(const QJsonObject &req) const;
    QJsonObject cardDetails(const QString &uid) const;
    void saveCard(const QJsonObject &req, Reply reply);
    void deleteCard(const QJsonObject &req, Reply reply);
    QJsonObject cardsImportPreview(const QByteArray &data, const QString &format) const;
    QJsonObject cardsImport(const QByteArray &data, const QString &format, const QString &book);
    QJsonObject cardsExport(const QJsonObject &req) const;
    QJsonArray duplicates() const;
    QJsonObject mergeCards(const QJsonObject &req);
    QJsonArray complete(const QString &text, int limit) const;
    QJsonObject deviceName(const QString &key) const;
    QByteArray safePhoto(const QByteArray &bytes) const;
    QJsonArray addressBooksInfo() const;

    // ---- invitations (invites.cpp) ----
    void invitation(const QJsonObject &req, Reply reply);
    void answer(const QJsonObject &req, Reply reply);
    QString calendarForAddress(const QString &email) const;
    QHash<QString, QByteArray> m_cancelled;   // uid → the text taken off, for "Keep it anyway"

    // ---- reminders (reminders.cpp) ----
    void checkReminders();
    void scheduleReminders();
    void deliverPending();
    struct Pending
    {
        QJsonObject note;
        qint64 at = 0;           // snoozed until
    };
    QList<Pending> m_pending;    // waiting for the shell, or snoozed
    QTimer m_reminderTimer;
    qint64 m_lastCheck = 0;

    pim::Store m_store;
};
