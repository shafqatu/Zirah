#pragma once
// Zirah Dictionary's window model: the search and the word list, the word
// shown with back and forward, recent words, the language (English, or a
// FreeDict pair from an add-on), Wiktionary for words not found here (through
// zirah-dictionary-fetch, sealed), and speech (eSpeak NG, an add-on fetched
// on the first press of a speaker). The window itself never goes online.
//
// Settings and recent words: ~/.config/zirah/dictionary/settings.json
#include "engine.h"

#include <QHash>
#include <QObject>
#include <QProcess>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;

class DictApp : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Dictionary)
    QML_SINGLETON
    Q_PROPERTY(bool hasData READ hasData CONSTANT)
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY queryChanged)
    // The list beside the entry: [{word, pos, from}]
    Q_PROPERTY(QVariantList words READ words NOTIFY wordsChanged)
    Q_PROPERTY(int shownRow READ shownRow NOTIFY shownRowChanged)
    // The word shown (engine.cpp's entry(), or entryIn()'s for a language)
    Q_PROPERTY(QVariantMap entry READ entry NOTIFY entryChanged)
    Q_PROPERTY(QString ipa READ ipa NOTIFY ipaChanged)
    Q_PROPERTY(bool canBack READ canBack NOTIFY historyChanged)
    Q_PROPERTY(bool canForward READ canForward NOTIFY historyChanged)
    Q_PROPERTY(QStringList recent READ recent NOTIFY recentChanged)
    // "" (English) or a FreeDict id (freedict-eng-spa)
    Q_PROPERTY(QString language READ language NOTIFY languageChanged)
    Q_PROPERTY(QString languageTitle READ languageTitle NOTIFY languageChanged)
    // Installed pairs: [{id, from, to, title}]
    Q_PROPERTY(QVariantList languages READ languages NOTIFY languagesChanged)
    // Every language add-on: [{name, language, code, pairs, state, progress, size}]
    //   state: none, getting, on, restart, removing, failed
    Q_PROPERTY(QVariantList languageAddons READ languageAddons NOTIFY addonsChanged)
    Q_PROPERTY(bool addonsHere READ addonsHere CONSTANT)   // add-ons can be fetched (an installed Zirah)
    // Wiktionary: {state: "" | asking | done | notfound | offline | failed, word, url, entries, detail}
    Q_PROPERTY(bool online READ online WRITE setOnline NOTIFY settingsChanged)
    Q_PROPERTY(QVariantMap web READ web NOTIFY webChanged)
    // Speech: available, or being fetched ("getting", progress), or why not
    Q_PROPERTY(bool speech READ speech NOTIFY speechChanged)
    Q_PROPERTY(QString speechState READ speechState NOTIFY speechChanged)
    Q_PROPERTY(int speechProgress READ speechProgress NOTIFY speechChanged)
    Q_PROPERTY(QString saying READ saying NOTIFY sayingChanged)

  public:
    // (no default: QML would make a default-constructible singleton itself, not through create())
    explicit DictApp(QObject *parent);
    static DictApp *instance();
    static DictApp *create(QQmlEngine *, QJSEngine *);

    bool hasData() const { return m_engine.hasWordNet() || m_engine.hasGcide(); }
    QString query() const { return m_query; }
    void setQuery(const QString &q);
    QVariantList words() const { return m_words; }
    int shownRow() const;
    QVariantMap entry() const { return m_entry; }
    QString ipa() const { return m_ipa; }
    bool canBack() const { return m_at > 0; }
    bool canForward() const { return m_at + 1 < m_history.size(); }
    QStringList recent() const { return m_recent; }
    QString language() const { return m_language; }
    QString languageTitle() const;
    QVariantList languages() const { return m_languages; }
    QVariantList languageAddons() const;
    bool addonsHere() const;
    bool online() const { return m_online; }
    void setOnline(bool on);
    QVariantMap web() const { return m_web; }
    bool speech() const;
    QString speechState() const { return m_speechState; }
    int speechProgress() const { return m_speechProgress; }
    QString saying() const { return m_saying; }

    /** Show a word (in the language chosen; "en:" or "freedict-…:" in front picks one) */
    Q_INVOKABLE void open(const QString &word);
    Q_INVOKABLE void openIn(const QString &language, const QString &word);
    Q_INVOKABLE void back();
    Q_INVOKABLE void forward();
    Q_INVOKABLE void setLanguage(const QString &id);
    Q_INVOKABLE void clearRecent();
    Q_INVOKABLE void lookOnline();
    Q_INVOKABLE void say(const QString &word);
    Q_INVOKABLE void getSpeech();
    Q_INVOKABLE void getLanguage(const QString &addon);
    Q_INVOKABLE void removeLanguage(const QString &addon);
    Q_INVOKABLE void copy(const QString &text);
    Q_INVOKABLE void refreshAddons();
    /** The Webster's text without its markup (Copy) */
    Q_INVOKABLE QString plain(const QString &html) const;

  signals:
    void queryChanged();
    void wordsChanged();
    void shownRowChanged();
    void entryChanged();
    void ipaChanged();
    void historyChanged();
    void recentChanged();
    void languageChanged();
    void languagesChanged();
    void addonsChanged();
    void settingsChanged();
    void webChanged();
    void speechChanged();
    void sayingChanged();
    void message(const QString &text);

  private:
    struct Shown { QString language, word; };
    void show(const Shown &s);
    void updateWords();
    void remember(const QString &word);
    void save() const;
    void startIpa();
    // Stops a Wiktionary lookup still running; its finished() is then ignored
    void stopFetch();
    void askAddons(bool following);
    void installAddon(const QString &name);
    QVariantList namedLanguages();

    dict::Engine m_engine;
    QString m_query, m_language, m_ipa, m_saying;
    QVariantList m_words, m_languages;
    QVariantMap m_entry, m_web;
    QList<Shown> m_history;
    int m_at = -1;
    QStringList m_recent;
    bool m_online = true;
    QProcess m_fetch, m_ipaProc, m_sayProc;
    QString m_fetchWord;
    bool m_fetchStopping = false;
    // Add-ons: what zirah-updated said, and the ones being fetched
    QHash<QString, QVariantMap> m_addons;
    QHash<QString, qint64> m_getting;
    QTimer m_follow;
    bool m_asking = false;
    QString m_speechState;
    int m_speechProgress = 0;
};
