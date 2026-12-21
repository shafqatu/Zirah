#pragma once
// Mail as a whole, for the QML side: accounts and their folders, the message
// list, the open message (with its S/MIME status), writing and sending, and
// adding accounts. Network work runs on one worker thread per account (vmime
// is synchronous); nothing here blocks the window.
#include "accounts.h"
#include "mime.h"
#include "net.h"
#include "oauth.h"
#include "smime.h"

#include <QFileSystemWatcher>
#include <QHash>
#include <QJSValue>
#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QSet>
#include <QThreadPool>
#include <QTimer>
#include <QVariantMap>

#include <functional>
#include <memory>

namespace zirah { class RowsModel; }
class PimClient;
class QAbstractItemModel;

class MailApp : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Mail)
    QML_SINGLETON
    Q_PROPERTY(QVariantList boxes READ boxes NOTIFY boxesChanged)
    Q_PROPERTY(QString box READ box WRITE setBox NOTIFY boxChanged)
    Q_PROPERTY(QString boxTitle READ boxTitle NOTIFY boxChanged)
    Q_PROPERTY(QAbstractItemModel *messages READ messages CONSTANT)
    Q_PROPERTY(int shown READ shown NOTIFY shownChanged)
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY searchChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY statusChanged)
    Q_PROPERTY(QVariantMap current READ current NOTIFY currentChanged)
    Q_PROPERTY(QString currentKey READ currentKey NOTIFY currentChanged)
    Q_PROPERTY(QVariantList accounts READ accounts NOTIFY accountsChanged)
    Q_PROPERTY(bool demo READ demo CONSTANT)
    Q_PROPERTY(QString secretsWhere READ secretsWhere CONSTANT)
    Q_PROPERTY(QVariantMap startup READ startup CONSTANT)
    Q_PROPERTY(bool signingIn READ signingIn NOTIFY signingInChanged)
    Q_PROPERTY(QString quoteColour READ quoteColour WRITE setQuoteColour NOTIFY quoteColourChanged)

  public:
    static MailApp *instance();
    static MailApp *create(QQmlEngine *, QJSEngine *);
    ~MailApp() override;

    /** Command-line options: --demo DIR and the snapshot helpers (--open, --compose, --add-account). */
    void setOptions(const QStringList &args);
    /** Load accounts (or the demo folder) and start checking for mail. */
    void start();

    QVariantList boxes() const { return m_boxes; }
    QString box() const { return m_box; }
    void setBox(const QString &key);
    QString boxTitle() const;
    QAbstractItemModel *messages() const;
    int shown() const;
    QString search() const { return m_search; }
    void setSearch(const QString &s);
    QString status() const { return m_status; }
    bool busy() const { return m_busy > 0; }
    QVariantMap current() const { return m_current; }
    QString currentKey() const { return m_current.value("key").toString(); }
    QVariantList accounts() const;
    bool demo() const { return !m_demoDir.isEmpty(); }
    QString secretsWhere() const;
    QVariantMap startup() const { return m_startup; }
    bool signingIn() const { return m_flow != nullptr; }
    QString quoteColour() const { return m_quoteColour; }
    void setQuoteColour(const QString &c);

    // ---- reading ----
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void open(const QString &key);
    Q_INVOKABLE void closeMessage();
    Q_INVOKABLE void setRead(const QString &key, bool read);
    Q_INVOKABLE bool isRead(const QString &key) const;
    Q_INVOKABLE void remove(const QString &key);
    Q_INVOKABLE bool inTrash(const QString &key) const;
    Q_INVOKABLE void loadImages();
    Q_INVOKABLE void showPlain(bool plain);
    Q_INVOKABLE void openAttachment(int index);
    Q_INVOKABLE void saveAttachment(int index);
    /** `inMessage`: a link in the open message, not one of Mail's own. */
    Q_INVOKABLE void openLink(const QString &url, bool inMessage = false);
    Q_INVOKABLE void saveSignerCertificate();
    Q_INVOKABLE void openProtected();

    // ---- writing ----
    /** A new draft: mode new, reply, replyAll, forward, draft (a saved one: key), or mailto (key: the URL). */
    Q_INVOKABLE QVariantMap draftFor(const QString &mode, const QString &key) const;
    /** About one address typed into To or Cc: {email, name, valid, problem, hasCert, self}. */
    Q_INVOKABLE QVariantMap recipientInfo(const QString &address) const;
    /** About the person's own certificate for an account: {canSign, canEncrypt, name, problem}. */
    Q_INVOKABLE QVariantMap identityFor(const QString &accountId) const;
    Q_INVOKABLE QVariantMap fileInfo(const QString &path) const;
    Q_INVOKABLE QVariantList listFolder(const QString &path) const;
    Q_INVOKABLE QVariantList places() const;
    Q_INVOKABLE void send(const QVariantMap &draft);
    Q_INVOKABLE QString saveDraft(const QVariantMap &draft);
    Q_INVOKABLE void discardDraft(const QString &id);

    // ---- a message another app started ("Send by email", the Email portal) ----
    /**
     * The files of a message an app started (~/.local/share/zirah/mail/from-apps/<id>) are
     * removed once it's sent or thrown away; a draft keeps them.
     */
    Q_INVOKABLE void forgetFromApp(const QString &requestId);
    /**
     * "Make them smaller for mail": copies of the pictures among these attachments, 1600
     * pixels across at most, as JPEG; the rest as they are.
     * {files: [fileInfo…], before, after (bytes), beforeText, afterText, pictures}
     */
    Q_INVOKABLE QVariantMap smallerPictures(const QVariantList &attachments, const QString &requestId) const;
    Q_INVOKABLE bool isPicture(const QString &path) const;

    // ---- printing the open message ----
    /** The open message as a PDF for Zirah's print sheet ({paper, landscape}): its path, or "". */
    Q_INVOKABLE QString printPdf(const QVariantMap &options) const;

    // ---- accounts ----
    /** {oauth: configured, passwords: accepted, note} for google, microsoft, other. */
    Q_INVOKABLE QVariantMap providerInfo(const QString &provider) const;
    Q_INVOKABLE QVariantMap guessServers(const QString &email) const;
    Q_INVOKABLE void addAccount(const QVariantMap &settings, const QString &password);
    Q_INVOKABLE void signIn(const QVariantMap &settings);
    Q_INVOKABLE void cancelSignIn();
    Q_INVOKABLE QVariantMap accountDetails(const QString &id) const;
    Q_INVOKABLE void setSaveSent(const QString &id, bool on);
    Q_INVOKABLE void updatePassword(const QString &id, const QString &password);
    Q_INVOKABLE void removeAccount(const QString &id);
    // ---- Calendar and Contacts (zirah-pim, over Mail's narrow socket) ----
    /** Answer the open message's invitation: ACCEPTED, TENTATIVE or DECLINED (quiet: tell nobody). */
    Q_INVOKABLE void answerInvitation(const QString &how, const QString &comment, bool quiet, const QString &calendar);
    /** "Keep it anyway" after a cancellation took the event off. */
    Q_INVOKABLE void keepCancelled();
    /** Who matches what was typed (Contacts, then people written to; 8 at most): callback(list). */
    Q_INVOKABLE void complete(const QString &text, const QJSValue &callback);

  public slots:
    /** From a second start (its instance socket): a mailto: link opens a new message here. */
    void handleArguments(const QStringList &args);

  signals:
    void boxesChanged();
    void boxChanged();
    void shownChanged();
    void searchChanged();
    void statusChanged();
    void currentChanged();
    void accountsChanged();
    void signingInChanged();
    void toast(const QString &message);
    void sendFinished(bool ok, const QString &message);
    void accountResult(bool ok, const QString &message);
    void composeRequested(const QVariantMap &draft);
    void activateRequested();
    void quoteColourChanged();

  private:
    struct Folder
    {
        QString key, account, name, use;
        QStringList path;
        bool selectable = true;
        bool synced = false;
        quint32 uidValidity = 0;
        QHash<QString, QVariantMap> rows;   // by uid
        QHash<QString, QByteArray> demoBodies;
    };
    struct TokenCache;
    struct Account
    {
        mail::Account account;
        QThreadPool *pool = nullptr;
        std::shared_ptr<mail::net::Session> session;
        std::shared_ptr<TokenCache> tokens;
        std::shared_ptr<std::atomic_bool> cancel;
        QStringList folders;                 // keys, in order
        bool syncing = false;
        QString problem;
        bool needsSignIn = false;
        QDateTime checked;
    };
    struct Worker;

    explicit MailApp(QObject *parent = nullptr);
    Account *accountById(const QString &id) const;
    Folder *folderByKey(const QString &key) const;
    Folder *folderFor(const QString &messageKey, QString *uid) const;
    Folder *folderOfUse(const QString &accountId, const QString &use) const;
    void addAccountState(const mail::Account &a);
    void runOn(Account *a, std::function<void(Worker &)> work);
    void gui(std::function<void()> fn);
    void busyStep(int delta, const QString &status = {});

    void sync(Account *a, bool everything);
    void applyFolders(const QString &accountId, const QList<mail::net::Folder> &folders);
    void applySync(const QString &accountId, const QStringList &path, const mail::net::SyncResult &r);
    void prefetch(Account *a, Folder *f);
    void loadCache(Account *a);
    void saveCache(const Folder *f) const;
    QString cacheDir(const QString &accountId) const;
    QString bodyPath(const Folder *f, const QString &uid) const;
    void storeBody(const Folder *f, const QString &uid, const QByteArray &raw);
    QByteArray cachedBody(const Folder *f, const QString &uid) const;

    void loadDemo();
    void rebuildBoxes();
    void rebuildList();
    QVariantMap displayRow(const QVariantMap &row, const Folder *f) const;
    void present(const QString &key, const QByteArray &raw);
    void showCurrent();
    void loadDrafts();
    QString draftsDir() const;
    QString fromAppsDir() const;
    QVariantMap fromAppDraft(const QString &requestId) const;

    void finishSignIn(const QVariantMap &settings, const mail::Tokens &tokens);
    void saveAccountsNow();
    void applyStartup();

    // ---- is the sender new? ----
    // Attachments and links from someone the person never wrote to may ask
    // before they open (src/once/CONTRACT.md). Known are: the person's own
    // addresses, whoever is in anything sent that Mail has seen (the newest of
    // Sent, and what's sent from here; kept in written.json beside the account's
    // cache) and whoever is in Contacts. Anyone else is new.
    struct SenderQuestion
    {
        QString email;
        bool answered = true;                       // Contacts has answered, or wasn't needed
        QList<std::function<void()>> waiting;
    };
    QString writtenPath(const QString &accountId) const;
    /** Whom this account wrote to (read from its file the first time). */
    QSet<QString> &writtenBy(const QString &accountId);
    void noteWritten(const QString &accountId, const QStringList &emails);
    void learnFromSent(const QString &accountId, const QList<QVariantMap> &rows);
    bool senderIsNew(const QString &email) const;
    void askAboutSender();
    /** `then(new sender?)` for the open message: at once, or when Contacts has answered (2 seconds at most). */
    void withSender(std::function<void(bool)> then);
    void openPart(const mail::mime::Part &part, const QString &from, bool newSender);
    void savePart(const mail::mime::Part &part, const QString &from, bool newSender);
    static void settle(const std::shared_ptr<SenderQuestion> &q);
    QHash<QString, QSet<QString>> m_written;        // by account, lower case
    QSet<QString> m_inContacts;                     // found there since Mail started
    std::shared_ptr<SenderQuestion> m_sender;
    void setStatusFor(Account *a, const QString &problem, bool signIn);

    zirah::RowsModel *m_rows;
    QList<Account *> m_accounts;
    QHash<QString, Folder *> m_folders;
    QVariantList m_boxes;
    QString m_box = "all";
    QString m_search;
    QString m_status;
    int m_busy = 0;
    QTimer m_poll;

    // The open message
    QVariantMap m_current;
    QByteArray m_currentRaw;
    QList<mail::mime::Part> m_currentAttachments;
    QList<QByteArray> m_currentImages;
    mail::smime::Layers m_currentLayers;
    mail::mime::Body m_currentBody;
    // The open message's invitation (its calendar part) and what the calendar service said of it
    QByteArray m_currentIcs;
    QString m_inviteKey;
    QVariantMap m_invite;
    PimClient *pim();
    PimClient *m_pim = nullptr;
    void askInvitation(const QString &key);
    // accounts.json changed (Control Panel › Accounts): accounts added or taken away here too
    QFileSystemWatcher m_accountsWatch;
    void reloadAccounts();
    mail::mime::Envelope m_currentEnvelope;
    mail::mime::Protection m_currentProtection;
    bool m_remoteAllowed = false;
    bool m_plainPreferred = true;
    int m_openSerial = 0;

    QHash<QString, QVariantMap> m_drafts;   // local drafts by id
    QPointer<mail::OAuthFlow> m_flow;
    QString m_demoDir;
    QVariantMap m_startup;
    bool m_started = false;
    QString m_quoteColour = "#64748B";
};
