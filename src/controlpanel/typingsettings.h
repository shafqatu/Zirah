#pragma once
// Control Panel › Language & Region › Typing (canvas board TypingCJK, steps
// "Language & Region" and "Add Chinese"): the ways to type, from the shell's
// typing service (src/shell/typing.cpp, org.zirah.Shell.Typing on the
// session bus), and adding one.
//
// Adding Japanese fetches the Mozc add-on first (Fcitx can't have it before).
// The first Chinese, Japanese or Korean way to type, or language (Language &
// Region › Languages), fetches the CJK fonts add-on (the user's answer, 4 Dec
// 2026: fonts only when such a language is added) in the background: the way
// to type is added at once and works; its letters show as boxes until the
// fonts are here. Both add-ons go through zirah-updated's InstallAddon (an
// administrator's password, as for every add-on), which queues the download
// and answers; this follows it in Addons() until it joins the running system
// (Live=yes). Without the update service (a development image, offline, no
// update server yet) the fonts say plainly that they couldn't come, with Try
// again; D-Bus's own words are never shown.
#include <QDBusError>
#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QQmlEngine>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <functional>

class TypingSettings : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(TypingSettings)
    QML_SINGLETON
    // The shell's typing service answered and Fcitx runs
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    // [{id, short, name, sub, native, lang}] in order, and the one in use
    Q_PROPERTY(QVariantList methods READ methods NOTIFY changed)
    Q_PROPERTY(QString current READ current NOTIFY changed)
    // Ways to type Zirah offers in "Add a way to type": [{id, short, name,
    // lang, langName, script, about, sample, addon, size, installed, added}]
    Q_PROPERTY(QVariantList offers READ offers NOTIFY changed)
    // Noto CJK is on this computer (the fonts add-on, or a full image)
    Q_PROPERTY(bool fonts READ fonts NOTIFY changed)
    // The fonts add-on: "have" | "getting" | "failed" | "restart" (here, shows
    // after a restart) | "" (not asked for); how far, in %; why it failed
    Q_PROPERTY(QString fontsState READ fontsState NOTIFY changed)
    Q_PROPERTY(int fontsProgress READ fontsProgress NOTIFY changed)
    Q_PROPERTY(QString fontsNote READ fontsNote NOTIFY changed)
    // Adding a way to type: "" | "mozc" (its add-on, how far in %) | "adding"; why the last try failed
    Q_PROPERTY(QString busy READ busy NOTIFY changed)
    Q_PROPERTY(int progress READ progress NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    // Language packs asked for here and not here yet (the Spelling card's bar):
    // {lang-ru: {state: "getting" | "failed" | "password", progress (%), size (bytes to download, 0 unknown)}}
    Q_PROPERTY(QVariantMap packs READ packs NOTIFY changed)

public:
    explicit TypingSettings(QObject *parent = nullptr);
    bool ready() const { return m_ready; }
    QVariantList methods() const { return m_methods; }
    QString current() const { return m_current; }
    QVariantList offers() const;
    bool fonts() const;
    QString fontsState() const;
    int fontsProgress() const { return m_fontsProgress; }
    QString fontsNote() const { return m_fontsNote; }
    QString busy() const { return m_busy; }
    int progress() const { return m_progress; }
    QString error() const { return m_error; }
    QVariantMap packs() const { return m_packs; }

    Q_INVOKABLE void refresh();
    /** Add a way to type (an offer's id): Mozc's add-on first if needed; the
        fonts follow in the background. */
    Q_INVOKABLE void add(const QString &id);
    Q_INVOKABLE void remove(const QString &id);
    Q_INVOKABLE void moveFirst(const QString &id);
    Q_INVOKABLE void switchTo(const QString &id);
    /** Get the CJK fonts in the background (a Chinese, Japanese or Korean
        language or way to type; also "Try again"). */
    Q_INVOKABLE void getFonts();
    /** A language code ("zh_CN", "ja", "ko_KR") that needs the CJK fonts */
    Q_INVOKABLE static bool needsCjkFonts(const QString &lang);
    // A language's pack (scripts/language-addons.py): Firefox and Zirah
    // Office in it, fetched in the background when the language is added.
    // "sv_SE" → lang-sv, "pt_BR" → lang-pt_BR; nothing when there's none.
    Q_INVOKABLE void getLanguagePack(const QString &lang);
    /** The pack a language has in the catalog ("lang-fr"), or "" */
    Q_INVOKABLE static QString languagePack(const QString &lang);
    /** Its pack brings the spelling list alone, not Firefox's and Office's words
     *  (Swahili, and 0.9.7's Russian, Ukrainian, Greek, Hebrew, Basque, Galician):
     *  the catalog says SpellingOnly=yes */
    Q_INVOKABLE static bool spellingOnlyPack(const QString &lang);
    /** Spell check's "Add a language": the packs' download sizes, packSizes({name: bytes}) follows
     *  (nothing where add-ons don't come from zirah-updated) */
    Q_INVOKABLE void askPackSizes();

signals:
    void changed();
    void packSizes(const QVariantMap &sizes);

private slots:
    void shellChanged();

private:
    using Done = std::function<void(bool ok, const QString &state)>;
    void setMethods(const QStringList &ids);
    void installAddon(const QString &name, Done done);
    void checkFetches();
    void fetched(const QString &name, bool ok, const QString &state);
    void finishAdd();
    QStringList ids() const;
    bool hasEngine(const QString &id) const;
    static bool askedPassword(const QDBusError &e);

    bool m_ready = false;
    QVariantList m_methods, m_available;
    QString m_current;
    QString m_busy, m_error;
    int m_progress = 0;
    QString m_adding;            // the id being added, waiting for Fcitx to have it
    QElapsedTimer m_waited;   // since the way to type was asked for
    bool m_again = false;     // asking again in a moment
    // The fonts: getting them, how far, and the last try's outcome
    bool m_fontsGetting = false, m_fontsRestart = false;
    int m_fontsProgress = 0;
    QString m_fontsNote;
    // Add-ons asked for and followed in Addons() until they're on
    struct Fetch
    {
        Done done;
        qint64 since = 0;
    };
    QHash<QString, Fetch> m_fetches;
    QTimer m_watch;
    bool m_checking = false;
    QVariantMap m_packs;
};
