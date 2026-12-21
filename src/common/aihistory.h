#pragma once
// Each person's AI history (docs/design.md, "Built-in AI"), as the QML
// singleton AiHistory: Ask Professor writes and reads it; Control Panel ›
// AI Assistant › History shows the counts, how long answers are kept, and
// deletes them.
//
// Where it lives, all in the person's own folders and nowhere else:
//   ~/.config/zirah/ai.json                   {keepDays: 0 (don't keep) | 1 | 7 | 30 | -1 (until
//                                              deleted), chatDefaults: {style, think, creativity,
//                                              answerIn}, enterSends}
//   ~/.local/share/zirah/ai/history/index.json  [{id, t, source, kind, chars, deletesAt (0: never),
//                                                 created, turns, keep (starred or in a project)}]
//     (no words: when, from where and how big, as the AI log keeps too)
//   ~/.local/share/zirah/ai/history/<id>.bin  the words, sealed with AES-256-GCM
//     (12-byte nonce, ciphertext, 16-byte tag; the id is the associated data)
//   ~/.local/share/zirah/ai/history/projects.bin, profile.bin  the chat window's
//     projects and "About you", sealed the same way ("projects", "profile")
//
// Whole chats (0.9.6, the chat window, aichats.h has their form) are entries
// of kind "chat"; answers kept one by one open as chats of one turn. Starred
// chats and chats in a project stay until they're deleted; private chats are
// never given to this.
// The key (32 random bytes) is kept in the person's keyring through the
// Secret Service (attribute xdg:schema = org.zirah.AI.History), which opens
// when they log in; other people on the computer can't read it, administrators
// included. With the keyring locked or missing, nothing is kept (keyReady false).
//
// An entry, opened: {id, t, source, kind, question, handed: [{kind, label, size, text}],
//                    answer, model, modelName, ms, suggestions[], used}
//
// For pictures: with ZIRAH_AI_SAMPLE naming a file that has "sampleHistory"
// (entries as above, "ago" in seconds instead of t), those entries are shown
// and kept in memory only; nothing is read from or written to the disk or
// the keyring.
#include <QDBusVariant>
#include <QHash>
#include <QObject>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class AiHistory : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(AiHistory)
    QML_SINGLETON
    Q_PROPERTY(int keepDays READ keepDays WRITE setKeepDays NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(double bytes READ bytes NOTIFY changed)
    Q_PROPERTY(QVariantList index READ index NOTIFY changed)       // newest first, no words
    Q_PROPERTY(bool keyReady READ keyReady NOTIFY changed)
    // Why there's no key when there isn't: "closed" (the keyring is locked),
    // "denied" (another Zirah program made it and this one isn't allowed yet),
    // "none" (no keyring answered); "" with a key
    Q_PROPERTY(QString keyWhy READ keyWhy NOTIFY changed)
    // The chat window: every chat (answers too, as chats of one turn), newest
    // first, as aichats::summary() gives them; read when the key is there
    Q_PROPERTY(QVariantList chats READ chats NOTIFY chatsChanged)
    // [{id, name, about, hue, instructions, created, chats, files: [{name, kind, kindWord, bytes, pages, partWord, chars}]}]
    // (the files' words: projectFiles())
    Q_PROPERTY(QVariantList projects READ projects NOTIFY chatsChanged)
    // "About you" and Your own style (sealed), new chats' choices, Enter sends
    Q_PROPERTY(QString about READ about NOTIFY profileChanged)
    Q_PROPERTY(QString ownStyle READ ownStyle NOTIFY profileChanged)
    Q_PROPERTY(QVariantMap chatDefaults READ chatDefaults WRITE setChatDefaults NOTIFY profileChanged)
    Q_PROPERTY(bool enterSends READ enterSends WRITE setEnterSends NOTIFY profileChanged)

public:
    explicit AiHistory(QObject *parent = nullptr);

    int keepDays() const { return m_keepDays; }
    void setKeepDays(int days);
    int count() const { return m_index.size(); }
    double bytes() const;
    QVariantList index() const { return m_index; }
    bool keyReady();
    QString keyWhy() const { return m_keyWhy; }
    QVariantList chats();
    QVariantList projects();
    QString about();
    QString ownStyle();
    QVariantMap chatDefaults() const { return m_defaults; }
    void setChatDefaults(const QVariantMap &d);
    bool enterSends() const { return m_enterSends; }
    void setEnterSends(bool on);

    // Keep an answer (nothing when keepDays is 0 or the keyring is closed); returns its id
    Q_INVOKABLE QString add(const QVariantMap &entry);
    // Note which suggestion was used
    Q_INVOKABLE void markUsed(const QString &id, const QString &what);
    // The whole entry, opened (empty if it can't be)
    Q_INVOKABLE QVariantMap open(const QString &id);
    // Every entry whose words contain the text (opens them all)
    Q_INVOKABLE QVariantList search(const QString &text);
    Q_INVOKABLE void remove(const QString &id);
    Q_INVOKABLE void clear();
    // Days per entry (for "deletes itself on…"), and the last 36 days' counts
    Q_INVOKABLE QVariantList perDay(int days) const;
    Q_INVOKABLE void reload();
    // Ask the keyring for the key: its own prompt (the login password when it's
    // closed, "Allow" for another Zirah program's key); then `unlocked`
    Q_INVOKABLE void unlock();

    // ---- whole chats (the chat window) ----
    // Keep a chat (new when its id is empty); its id, or "" when it can't be kept
    Q_INVOKABLE QString saveChat(const QVariantMap &chat);
    Q_INVOKABLE QVariantMap openChat(const QString &id);
    // title, starred or project
    Q_INVOKABLE bool setChat(const QString &id, const QString &key, const QVariant &value);
    Q_INVOKABLE void removeChats(const QStringList &ids);
    // Chats whose words have the text: [{…summary, snippet}]
    Q_INVOKABLE QVariantList searchChats(const QString &text);
    // ---- projects ----
    Q_INVOKABLE QString saveProject(const QVariantMap &project);
    // Its chats stay, outside any project
    Q_INVOKABLE void removeProject(const QString &id);
    Q_INVOKABLE QVariantMap project(const QString &id);
    // A project's files with their words: [{name, kind, kindWord, bytes, pages, partWord, parts}]
    Q_INVOKABLE QVariantList projectFiles(const QString &id);
    Q_INVOKABLE void setProfile(const QString &about, const QString &ownStyle);

signals:
    void changed();
    void unlocked(bool ok);
    void chatsChanged();
    void profileChanged();

private slots:
    void promptDone(bool dismissed, const QDBusVariant &result);

private:
    QString dir() const;
    void saveIndex();
    void prune();
    QByteArray key();
    QByteArray seal(const QByteArray &plain, const QByteArray &aad);
    QByteArray unseal(const QByteArray &sealed, const QByteArray &aad);
    void loadChats();
    void loadProfile();
    bool writeSealed(const QString &name, const QVariant &value, const QByteArray &aad);
    QVariant readSealed(const QString &name, const QByteArray &aad);
    void saveConfig();
    void saveProjects();
    int indexOf(const QString &id) const;

    int m_keepDays = 30;
    QVariantList m_index;
    bool m_sample = false;
    QHash<QString, QVariantMap> m_sampleEntries;   // id → entry (pictures only)
    // The chat window's: chats opened once (id → chat), their summaries, projects, profile
    QHash<QString, QVariantMap> m_chatCache;
    QVariantList m_chats;
    bool m_chatsLoaded = false;
    QVariantList m_projects;       // with the files' words
    QVariantMap m_profile;         // {about, ownStyle}
    bool m_profileLoaded = false;
    QVariantMap m_defaults;
    bool m_enterSends = true;
    QByteArray m_key;
    // A key not got is asked for again after a while (the keyring may open
    // later), not never again for the life of the program
    qint64 m_triedAt = 0;
    QString m_keyWhy;
    QString m_lockedItem;          // the key's item, when it's another program's
    QString m_prompt;              // the keyring's prompt being shown
};
