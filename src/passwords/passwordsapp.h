#pragma once
// Zirah Passwords' side of the keyring: the groups and the list, the selected
// item, its verification code, showing and copying (the keyring's own prompt
// asks for the login password; then not again for 5 minutes), editing,
// Recently deleted, the on-device security check, and export/import.
//
// Everything goes through zirah::keyring::Client (src/keyring/client), which
// seals secrets in its encrypted bus session. This app has no network code:
// no favicons, no breach lookups, nothing. Secrets the app holds (a shown
// password, a note, a code) are dropped as soon as they're not on screen, and
// whenever Passwords locks.
#include "keyringclient.h"

#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QQmlEngine>
#include <QSet>
#include <QSettings>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

class PasswordsApp : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Passwords)
    QML_SINGLETON

    // ---- the keyring's state
    Q_PROPERTY(bool ready READ ready NOTIFY stateChanged)                 // the first answer came
    Q_PROPERTY(bool available READ available NOTIFY stateChanged)         // the keyring runs (or can start)
    Q_PROPERTY(bool unlocked READ unlocked NOTIFY stateChanged)           // this app has its 5 minutes
    Q_PROPERTY(bool keyringOpen READ keyringOpen NOTIFY stateChanged)     // the login keyring is open
    Q_PROPERTY(int graceSeconds READ graceSeconds NOTIFY graceChanged)
    Q_PROPERTY(bool asking READ asking NOTIFY askingChanged)              // the keyring's prompt is up
    Q_PROPERTY(QVariantMap counts READ counts NOTIFY countsChanged)       // all, passkeys, codes, notes, wifi, security, deleted
    Q_PROPERTY(int appSecrets READ appSecrets NOTIFY appSecretsChanged)   // other programs' saved passwords, -1 unknown

    // ---- what's shown
    Q_PROPERTY(QString group READ group WRITE setGroup NOTIFY groupChanged)     // all, passkeys, codes, notes, wifi, security, deleted
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY searchChanged)
    Q_PROPERTY(QVariantList rows READ rows NOTIFY rowsChanged)
    Q_PROPERTY(bool listed READ listed NOTIFY rowsChanged)                      // the list for this group arrived
    Q_PROPERTY(QString selectedId READ selectedId WRITE select NOTIFY selectionChanged)
    Q_PROPERTY(QVariantMap detail READ detail NOTIFY detailChanged)
    Q_PROPERTY(QString revealed READ revealed NOTIFY revealedChanged)           // the selected password, while shown
    Q_PROPERTY(QString notes READ notes NOTIFY notesChanged)                    // the selected item's notes
    Q_PROPERTY(bool notesLoaded READ notesLoaded NOTIFY notesChanged)
    Q_PROPERTY(QVariantMap codes READ codes NOTIFY codesChanged)                // id → {code, secondsLeft, period}

    // ---- start-up switches (for the design's states and snapshots)
    Q_PROPERTY(QVariantMap start READ start CONSTANT)

  public:
    static PasswordsApp *instance();
    static PasswordsApp *create(QQmlEngine *, QJSEngine *);
    /** From the command line: view (a group, locked, new, edit, export, import), select (a title), reveal, fill. */
    static void setStart(const QVariantMap &start);

    bool ready() const { return m_ready; }
    bool available() const { return m_available; }
    bool unlocked() const { return m_unlocked; }
    bool keyringOpen() const { return m_keyringOpen; }
    int graceSeconds() const { return m_graceSeconds; }
    bool asking() const { return m_asking > 0; }
    QVariantMap counts() const { return m_counts; }
    int appSecrets() const { return m_appSecrets; }
    QString group() const { return m_group; }
    void setGroup(const QString &group);
    QString search() const { return m_search; }
    void setSearch(const QString &search);
    QVariantList rows() const { return m_rows; }
    bool listed() const { return m_listed; }
    QString selectedId() const { return m_selectedId; }
    void select(const QString &id);
    QVariantMap detail() const { return m_detail; }
    QString revealed() const { return m_revealed; }
    QString notes() const { return m_notes; }
    bool notesLoaded() const { return m_notesLoaded; }
    QVariantMap codes() const { return m_codes; }
    QVariantMap start() const;

    // ---- the lock
    /** The keyring's prompt asks for the login password; then Passwords is open for 5 minutes. */
    Q_INVOKABLE void unlock();
    /** End the 5 minutes now (every program's, as the keyring does). */
    Q_INVOKABLE void lock();
    Q_INVOKABLE void refresh();

    // ---- the selected item
    /** Show (or hide) the selected password. */
    Q_INVOKABLE void reveal(bool on);
    /** Put a password or a verification code on the clipboard; it's cleared after 60 s if still there. */
    Q_INVOKABLE void copyPassword(const QString &id);
    Q_INVOKABLE void copyCode(const QString &id);
    /** Not secret (a user name, a website): copied without clearing. */
    Q_INVOKABLE void copyText(const QString &text, const QString &what);
    /** Open a website in Firefox (Change on website…, Fill in Firefox…). */
    Q_INVOKABLE void openSite(const QString &host);

    // ---- editing
    /** An item's password, notes and code link for the Edit sheet: secretsLoaded(). */
    Q_INVOKABLE void loadSecrets(const QString &id);
    /**
     * Save a new item (id "") or changes. fields: kind, title, sites (list), username.
     * secrets: password, notes, otpauth; only the keys given change ("" clears one).
     */
    Q_INVOKABLE void save(const QString &id, const QVariantMap &fields, const QVariantMap &secrets);
    /** A new strong password: generated(). */
    Q_INVOKABLE void generate();
    /** {score, bits, weak, common, words, label, fraction} for a password or passphrase being typed. */
    Q_INVOKABLE QVariantMap rate(const QString &password) const;
    /**
     * The same for an export passphrase, more cautiously: words count as words
     * (about 12.9 bits each, like a word picked from a long list), not letters.
     */
    Q_INVOKABLE QVariantMap ratePassphrase(const QString &passphrase) const;
    /** "fieldnote.example" from what was typed in "Website or name" ("" when it's just a name). */
    Q_INVOKABLE QString hostFrom(const QString &typed) const;
    /** Whether a setup key or otpauth:// link looks usable ("" or why not); the keyring checks it again. */
    Q_INVOKABLE QString checkSetupKey(const QString &typed) const;
    Q_INVOKABLE void remove(const QString &id);    // into Recently deleted
    Q_INVOKABLE void restore(const QString &id);
    Q_INVOKABLE void purge(const QString &id);     // for good

    // ---- moving to a new install
    Q_INVOKABLE void countAppSecrets();
    Q_INVOKABLE QString exportFolder() const;
    Q_INVOKABLE QString exportName() const;
    Q_INVOKABLE void exportTo(const QString &path, const QString &passphrase);
    Q_INVOKABLE void importFrom(const QString &path, const QString &passphrase);
    Q_INVOKABLE void importCsv(const QString &path);
    /** "" when the file went to the Trash, or why not. */
    Q_INVOKABLE QString moveToTrash(const QString &path);
    Q_INVOKABLE QString fileName(const QString &path) const;
    Q_INVOKABLE QString displayPath(const QString &path) const;
    Q_INVOKABLE QString lastFolder() const;
    Q_INVOKABLE void setLastFolder(const QString &folder);

    // ---- the window
    Q_INVOKABLE QVariantMap windowState() const;
    Q_INVOKABLE void saveWindowState(int width, int height, bool maximized);

    /** Another start of the app (single instance over D-Bus) asked to show a view. */
    void requestShow(const QString &view) { emit showRequested(view); }

  signals:
    void stateChanged();
    void graceChanged();
    void askingChanged();
    void countsChanged();
    void appSecretsChanged();
    void groupChanged();
    void searchChanged();
    void rowsChanged();
    void selectionChanged();
    void detailChanged();
    void revealedChanged();
    void notesChanged();
    void codesChanged();
    void showRequested(const QString &view);
    /** A message for the person. */
    void toast(const QString &text);
    void secretsLoaded(const QString &id, const QVariantMap &secrets);
    void generated(const QString &password);
    /** Something asked for finished: op is save, delete, restore, purge, export, import, csv. */
    void finished(const QString &op, bool ok, const QString &message, const QVariantMap &result);

  private:
    explicit PasswordsApp(QObject *parent = nullptr);
    void applyStatus(const zirah::keyring::Status &s, const zirah::keyring::Error &e);
    void setLocked();
    void reloadCounts();
    void reloadList();
    void buildRows();
    void buildDetail();
    void buildPasskeyDetail(const zirah::keyring::Entry &e);
    QString usedText(const QDateTime &t) const;
    void loadNotes();
    void syncCodes();
    void fetchCode(const QString &id);
    void tick();
    void forgetSecrets();
    void setAsking(bool on);
    bool handleLocked(const zirah::keyring::Error &e);
    QString failure(const zirah::keyring::Error &e, const QString &fallback) const;
    void putOnClipboard(const QString &text, bool secret);
    void clearClipboardIfOurs();
    const zirah::keyring::Entry *entry(const QString &id) const;
    QVariantMap rowOf(const zirah::keyring::Entry &e) const;
    QString titleOf(const QString &id) const;
    QString whenText(const QDateTime &t) const;
    QString agoText(const QDateTime &t) const;

    zirah::keyring::Client m_client;
    QSettings m_settings;
    bool m_ready = false, m_available = false, m_unlocked = false, m_keyringOpen = false;
    bool m_triedAutoUnlock = false;
    int m_graceSeconds = 0;
    int m_asking = 0;
    QVariantMap m_counts;
    int m_appSecrets = -1;
    QString m_group = QStringLiteral("all");
    QString m_search;
    QList<zirah::keyring::Entry> m_entries;               // the current group
    QHash<QString, zirah::keyring::Entry> m_all;          // every item not deleted (titles for "Also used for…")
    QHash<QString, zirah::keyring::AuditResult> m_audit;  // the on-device check
    QVariantList m_rows;
    bool m_listed = false;
    bool m_listedShown = false;   // what QML last heard
    int m_listGeneration = 0;
    QString m_selectedId;
    QString m_pendingSelect;  // just saved: select it when the list has it
    QVariantMap m_detail;
    QString m_revealed, m_revealedId;
    QString m_notes, m_notesId;
    bool m_notesLoaded = false;
    QVariantMap m_codes;
    QSet<QString> m_codesFetching;
    QTimer m_ticker;          // once a second: the grace and the codes count down
    QTimer m_hideTimer;       // a shown password hides again after a minute
    QTimer m_clipTimer;       // a copied secret leaves the clipboard after 60 s
    QByteArray m_clipHash;    // SHA-256 of what we put there (not the secret itself)
};
