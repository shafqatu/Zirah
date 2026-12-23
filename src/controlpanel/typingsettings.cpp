#include "typingsettings.h"

#include "cjkfonts.h"
#include "passwordwait.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QDateTime>

namespace {
const char *kShell = "org.zirah.Shell";
const char *kPath = "/org/zirah/Shell/Typing";
const char *kIface = "org.zirah.Shell.Typing";

QDBusMessage shellCall(const char *method)
{
    return QDBusMessage::createMethodCall(QString::fromLatin1(kShell), QString::fromLatin1(kPath), QString::fromLatin1(kIface),
                                          QString::fromLatin1(method));
}

struct Offer
{
    const char *id, *shortName, *name, *lang, *langName, *script, *about, *sample, *addon, *size;
};
// What Zirah offers. Rime isn't in Zirah yet (its schemas are 75 MB); Mozc
// comes as an add-on. Sizes are the download.
const Offer kOffers[] = {
    {"pinyin", "拼", "Pinyin", "zh", "Chinese", "Simplified",
     QT_TRANSLATE_NOOP("TypingSettings", "Type the sound in Latin letters, whole phrases at once. Shuangpin and Wubi come with it."),
     "nihao → 你好", "", ""},
    {"shuangpin", "双", "Shuangpin", "zh", "Chinese", "Simplified",
     QT_TRANSLATE_NOOP("TypingSettings", "Pinyin with two keys for each syllable."), "nihk → 你好", "", ""},
    {"wbx", "五", "Wubi", "zh", "Chinese", "Simplified",
     QT_TRANSLATE_NOOP("TypingSettings", "Type by the parts of a character, for people who know them."), "wqvb → 你好", "", ""},
    {"cangjie", "倉", "Cangjie", "zh", "Chinese", "Traditional",
     QT_TRANSLATE_NOOP("TypingSettings", "Type by the shapes of a character; Traditional characters."), "onf vnd → 你好", "", ""},
    {"mozc", "あ", "Mozc", "ja", "Japanese", "",
     QT_TRANSLATE_NOOP("TypingSettings", "Romaji or kana keys; Space turns them into kanji. Google’s open engine, on this computer."),
     "kaigi → 会議", "mozc", "16 MB"},
    {"hangul", "한", "Hangul", "ko", "Korean", "",
     QT_TRANSLATE_NOOP("TypingSettings", "Letters join into syllables as you type; Hanja gives Chinese characters."),
     "gksrmf → 한글", "", ""},
    // Urdu and Pashto: Linux's own keyboards (docs/design.md, "Urdu and Pashto"),
    // added beside English when the language is (LanguagePage.qml)
    {"keyboard-pk-urd-crulp", "اردو", "Urdu (CRULP phonetic)", "ur", "Urdu", "",
     QT_TRANSLATE_NOOP("TypingSettings", "Each letter on the key that sounds like it: ک on K, ب on B. Shift and Right Alt give the rest."),
     "ktab → کتاب", "", ""},
    // Pashto phonetic: Zirah's own map for Fcitx's m17n engine
    // (/usr/share/m17n/ps-phonetic-pk.mim), the Urdu phonetic keys with
    // Pashto's own letters on Shift; the one Pashto readers get first
    {"m17n_ps_phonetic-pk", "پښتو", "Pashto (phonetic)", "ps", "Pashto", "",
     QT_TRANSLATE_NOOP("TypingSettings", "The Urdu phonetic keys, so ک is on K and ب on B; ي is on I. Pashto’s own letters are on Shift: ټ T, ډ D, ړ R, ښ X, ږ Z, ځ J, څ C, ڼ N, ې E, ۍ Y. ` then a key gives Urdu’s ٹ ڈ ڑ گ ں ہ and ژ ض ذ ث."),
     "pXtw → پښتو", "", ""},
    {"keyboard-af-ps", "پښتو", "Pashto (Afghanistan)", "ps", "Pashto", "",
     QT_TRANSLATE_NOOP("TypingSettings", "Afghanistan’s Pashto keyboard; ے, ٹ, ڈ, ڑ, ں and گ are on Right Alt."),
     "sghl → سلام", "", ""},
    // Arabic and Hindi (14 Dec 2026): the usual Arabic keyboard; Hindi by
    // sound (m17n's ITRANS map, kept in the image) or InScript, India's standard
    {"keyboard-ara", "عربي", "Arabic", "ar", "Arabic", "",
     QT_TRANSLATE_NOOP("TypingSettings", "The Arabic keyboard of Windows and most printed keys: ت on J, م on L."),
     "sghl → سلام", "", ""},
    {"m17n_hi_itrans", "हि", "Hindi (by sound)", "hi", "Hindi", "",
     QT_TRANSLATE_NOOP("TypingSettings", "Type the sound in Latin letters: k for क, aa or A for आ, .n for the dot of ं."),
     "namaste → नमस्ते", "", ""},
    {"keyboard-in", "हि", "Hindi (InScript)", "hi", "Hindi", "",
     QT_TRANSLATE_NOOP("TypingSettings", "India’s standard Hindi keyboard, printed on Indian keys: vowels on the left, consonants on the right."),
     "vcmdls → नमस्ते", "", ""},
};

const char *kUpdates = "org.zirah.Updates";
const char *kUpdatesPath = "/org/zirah/Updates";
const char *kUpdatesIface = "org.zirah.Updates1";

QDBusMessage updatesCall(const char *method)
{
    return QDBusMessage::createMethodCall(QString::fromLatin1(kUpdates), QString::fromLatin1(kUpdatesPath), QString::fromLatin1(kUpdatesIface),
                                          QString::fromLatin1(method));
}
}   // namespace

bool TypingSettings::needsCjkFonts(const QString &lang)
{
    return lang.startsWith(QLatin1String("zh")) || lang.startsWith(QLatin1String("ja")) || lang.startsWith(QLatin1String("ko"));
}

TypingSettings::TypingSettings(QObject *parent) : QObject(parent)
{
    QDBusConnection::sessionBus().connect(QString::fromLatin1(kShell), QString::fromLatin1(kPath), QString::fromLatin1(kIface),
                                          QStringLiteral("Changed"), this, SLOT(shellChanged()));
    m_watch.setInterval(2000);
    connect(&m_watch, &QTimer::timeout, this, &TypingSettings::checkFetches);
    refresh();
    // The fonts on their way already (asked for before this window opened):
    // follow them. Only where the update service runs (sealed Zirah: its
    // unit's condition), so a development image isn't asked at every start.
    if (!fonts() && qEnvironmentVariableIsEmpty("ZIRAH_TYPING_SAMPLE") && QFileInfo(QStringLiteral("/usr/lib/sysupdate.d")).isDir()) {
        auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(updatesCall("Addons"), 15000), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
            w->deleteLater();
            QDBusPendingReply<QString> r = *w;
            if (r.isError() || m_fetches.contains(QStringLiteral("fonts-cjk"))) return;
            for (const QJsonValue &v : QJsonDocument::fromJson(r.value().toUtf8()).array()) {
                const QJsonObject o = v.toObject();
                if (o.value(QLatin1String("name")).toString() != QLatin1String("fonts-cjk")) continue;
                if (o.value(QLatin1String("state")).toString() != QLatin1String("installing")) return;
                m_fontsGetting = true;
                m_fontsProgress = o.value(QLatin1String("progress")).toInt();
                m_fetches.insert(QStringLiteral("fonts-cjk"), Fetch{[this](bool ok, const QString &state) { fetched(QStringLiteral("fonts-cjk"), ok, state); },
                                                                    QDateTime::currentMSecsSinceEpoch()});
                m_watch.start();
                emit changed();
            }
        });
    }
}

void TypingSettings::shellChanged()
{
    refresh();
}

void TypingSettings::refresh()
{
    // Pictures of this page (ZIRAH_TYPING_SAMPLE=1): made-up ways to type
    if (!qEnvironmentVariableIsEmpty("ZIRAH_TYPING_SAMPLE")) {
        auto way = [](const char *id, const char *shortName, const QString &name, const char *sub, const char *lang) {
            // (the flag as the shell gives it: typing.cpp flagFor)
            const QString l = QString::fromLatin1(lang);
            const QString flag = QString::fromLatin1(id) == QLatin1String("keyboard-gb") ? QStringLiteral("gb")
                               : l == QLatin1String("zh_CN") && qstrcmp(id, "cangjie") != 0 ? QStringLiteral("cn")
                               : l == QLatin1String("ja") ? QStringLiteral("jp") : l == QLatin1String("ko") ? QStringLiteral("kr") : QString();
            return QVariantMap{{"id", QString::fromLatin1(id)}, {"short", QString::fromUtf8(shortName)}, {"name", name},
                               {"sub", QString::fromLatin1(sub)}, {"lang", l}, {"flag", flag}, {"tag", QString()}};
        };
        m_ready = true;
        m_current = QStringLiteral("keyboard-gb");
        m_methods = {way("keyboard-gb", "EN", tr("English (UK)"), "Keyboard layout", "en"),
                     way("pinyin", "拼", tr("Chinese (Simplified)"), "Pinyin", "zh_CN"),
                     way("mozc", "あ", tr("Japanese"), "Mozc", "ja")};
        m_available = {way("pinyin", "拼", tr("Chinese (Simplified)"), "Pinyin", "zh_CN"), way("shuangpin", "双", tr("Chinese (Simplified)"), "Shuangpin", "zh_CN"),
                       way("wbx", "五", tr("Chinese (Simplified)"), "Wubi", "zh_CN"), way("cangjie", "倉", tr("Chinese (Traditional)"), "Cangjie", "zh_CN"),
                       way("hangul", "한", tr("Korean"), "Hangul", "ko"), way("mozc", "あ", tr("Japanese"), "Mozc", "ja")};
        emit changed();
        return;
    }
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(shellCall("State"), 3000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        QDBusPendingReply<QString> r = *w;
        if (r.isError()) {
            m_ready = false;
            emit changed();
            return;
        }
        const QJsonObject o = QJsonDocument::fromJson(r.value().toUtf8()).object();
        m_ready = o.value(QStringLiteral("ready")).toBool();
        m_current = o.value(QStringLiteral("current")).toString();
        m_methods = o.value(QStringLiteral("methods")).toArray().toVariantList();
        m_available = o.value(QStringLiteral("available")).toArray().toVariantList();
        // The fonts joined since this window opened: its own text gets them too
        // (Qt Quick lays its text out again when the font database changes)
        zirah::cjk::registerInProcess();
        emit changed();
        if (!m_adding.isEmpty()) finishAdd();
    });
}

QStringList TypingSettings::ids() const
{
    QStringList out;
    for (const QVariant &v : m_methods) out.append(v.toMap().value(QStringLiteral("id")).toString());
    return out;
}

bool TypingSettings::hasEngine(const QString &id) const
{
    // Linux's own keyboards are always there; Fcitx's list leaves them out
    // (src/typing-fcitx: they are Keyboard & Mouse's)
    if (id.startsWith(QLatin1String("keyboard-"))) return m_ready;
    for (const QVariant &v : m_available)
        if (v.toMap().value(QStringLiteral("id")).toString() == id) return true;
    return false;
}

bool TypingSettings::fonts() const
{
    return zirah::cjk::present();
}

// Mozc's files are here (its add-on joined) though Fcitx, started before,
// doesn't list it yet: the shell starts Fcitx again when asked to Refresh
static bool engineOnDisk(const QString &id)
{
    return QFile::exists(QStringLiteral("/usr/share/fcitx5/inputmethod/%1.conf").arg(id));
}

QString TypingSettings::fontsState() const
{
    if (fonts()) return QStringLiteral("have");
    if (m_fontsGetting) return QStringLiteral("getting");
    if (m_fontsRestart) return QStringLiteral("restart");
    if (!m_fontsNote.isEmpty()) return QStringLiteral("failed");
    return QString();
}

QVariantList TypingSettings::offers() const
{
    const QStringList have = ids();
    QVariantList out;
    for (const Offer &o : kOffers) {
        const QString id = QString::fromLatin1(o.id);
        const bool addon = *o.addon;
        // Only what this computer has, or can get as an add-on
        if (!addon && !hasEngine(id)) continue;
        out.append(QVariantMap{{"id", id}, {"short", QString::fromUtf8(o.shortName)}, {"name", QString::fromLatin1(o.name)},
                               {"lang", QString::fromLatin1(o.lang)}, {"langName", tr(o.langName)},
                               {"script", tr(o.script)}, {"about", tr(o.about)}, {"sample", QString::fromUtf8(o.sample)},
                               {"addon", QString::fromLatin1(o.addon)}, {"size", QString::fromLatin1(o.size)},
                               {"installed", hasEngine(id) || engineOnDisk(id)}, {"added", have.contains(id)}});
    }
    return out;
}

void TypingSettings::setMethods(const QStringList &list)
{
    QDBusMessage m = shellCall("SetMethods");
    m.setArguments({list});
    QDBusConnection::sessionBus().asyncCall(m, 3000);
}

void TypingSettings::remove(const QString &id)
{
    QStringList list = ids();
    list.removeAll(id);
    if (!list.isEmpty()) setMethods(list);
}

void TypingSettings::moveFirst(const QString &id)
{
    QStringList list = ids();
    list.removeAll(id);
    list.prepend(id);
    setMethods(list);
}

void TypingSettings::switchTo(const QString &id)
{
    QDBusMessage m = shellCall("SwitchTo");
    m.setArguments({id});
    QDBusConnection::sessionBus().asyncCall(m, 3000);
}

// ---- Add-ons -------------------------------------------------------------------

bool TypingSettings::askedPassword(const QDBusError &e)
{
    return e.type() == QDBusError::AccessDenied || e.name().startsWith(QLatin1String("org.freedesktop.PolicyKit1.Error"))
        || e.message().contains(QLatin1String("uthoriz"));
}

// Asks zirah-updated for the add-on (an administrator's password, through
// the shell's polkit agent). Its answer only says the download is queued:
// checkFetches() follows it until it's on, or failed.
void TypingSettings::installAddon(const QString &name, Done done)
{
    QDBusMessage m = updatesCall("InstallAddon");
    m.setArguments({name});
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, ZirahPassword::kCallerWaitMs), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, name, done] {
        w->deleteLater();
        QDBusPendingReply<> r = *w;
        if (r.isError()) {
            qInfo().noquote() << "zirah-controlpanel: typing: add-on" << name << "not fetched:" << r.error().name() << r.error().message();
            done(false, askedPassword(r.error()) ? QStringLiteral("password") : QStringLiteral("unreachable"));
            return;
        }
        m_fetches.insert(name, Fetch{done, QDateTime::currentMSecsSinceEpoch()});
        m_watch.start();
        checkFetches();
    });
}

void TypingSettings::checkFetches()
{
    if (m_fetches.isEmpty()) {
        m_watch.stop();
        return;
    }
    if (m_checking) return;
    m_checking = true;
    // By name: a language's pack is hidden, and Addons() leaves it out until it's here
    QDBusMessage m = updatesCall("AddonsNamed");
    m.setArguments({QStringList(m_fetches.keys())});
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 15000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        m_checking = false;
        QDBusPendingReply<QString> r = *w;
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        QHash<QString, QJsonObject> by;
        if (!r.isError())
            for (const QJsonValue &v : QJsonDocument::fromJson(r.value().toUtf8()).array())
                by.insert(v.toObject().value(QLatin1String("name")).toString(), v.toObject());
        const QStringList names = m_fetches.keys();
        bool moved = false;
        for (const QString &name : names) {
            const Fetch f = m_fetches.value(name);
            const QJsonObject o = by.value(name);
            const QString state = o.value(QLatin1String("state")).toString();
            QString outcome;   // "on" | "failed" | "restart" | "" (still coming)
            if ((name == QLatin1String("fonts-cjk") && fonts()) || state == QLatin1String("on")) outcome = QStringLiteral("on");
            else if (o.contains(QLatin1String("error")) || state == QLatin1String("bad")) outcome = QStringLiteral("failed");
            else if (state == QLatin1String("waiting") || state == QLatin1String("ready")) {
                // Fetched, but not joined yet: a live add-on joins within
                // moments; otherwise at the next start
                if (now - f.since > 20000) outcome = QStringLiteral("restart");
            } else if (state == QLatin1String("installing")) {
                const int pc = o.value(QLatin1String("progress")).toInt();
                if (name == QLatin1String("fonts-cjk") && pc != m_fontsProgress) { m_fontsProgress = pc; moved = true; }
                if (name == QLatin1String("mozc") && pc != m_progress) { m_progress = pc; moved = true; }
                if (m_packs.contains(name)) {
                    QVariantMap p = m_packs.value(name).toMap();
                    const double size = o.value(QLatin1String("downloadSize")).toDouble();
                    if (p.value(QStringLiteral("progress")).toInt() != pc || p.value(QStringLiteral("size")).toDouble() != size) {
                        p.insert(QStringLiteral("progress"), pc);
                        p.insert(QStringLiteral("size"), size);
                        m_packs.insert(name, p);
                        moved = true;
                    }
                }
            } else if (r.isError() ? now - f.since > 60000 : now - f.since > 15000) {
                // The service went away, or forgot it
                outcome = QStringLiteral("failed");
            }
            if (outcome.isEmpty()) continue;
            if (!o.value(QLatin1String("error")).toString().isEmpty())
                qInfo().noquote() << "zirah-controlpanel: typing: add-on" << name << "failed:" << o.value(QLatin1String("error")).toString();
            m_fetches.remove(name);
            f.done(outcome == QLatin1String("on"), outcome);
        }
        if (m_fetches.isEmpty()) m_watch.stop();
        if (moved) emit changed();
    });
}

// The fonts came, or didn't
void TypingSettings::fetched(const QString &name, bool ok, const QString &state)
{
    if (name != QLatin1String("fonts-cjk")) return;
    m_fontsGetting = false;
    m_fontsProgress = 0;
    m_fontsRestart = state == QLatin1String("restart");
    m_fontsNote = ok || m_fontsRestart ? QString()
                : state == QLatin1String("password")
                    ? tr("The fonts need an administrator’s password to come. Typing works; the letters show once the fonts arrive.")
                    : tr("Zirah couldn’t get the fonts right now. Typing works; the letters show once the fonts arrive.");
    // This window's own text (Qt read the fonts at start), and the shell: the
    // top bar's 拼, あ, 한 instead of ZH, JA, KO, and Fcitx started again for
    // its candidate window
    if (ok) {
        zirah::cjk::registerInProcess();
        QDBusConnection::sessionBus().asyncCall(shellCall("Refresh"), 3000);
    }
    emit changed();
}

void TypingSettings::getFonts()
{
    if (fonts() || m_fontsGetting) return;
    m_fontsGetting = true;
    m_fontsRestart = false;
    m_fontsProgress = 0;
    m_fontsNote.clear();
    emit changed();
    if (!qEnvironmentVariableIsEmpty("ZIRAH_TYPING_SAMPLE")) return;   // pictures: "getting" stays
    installAddon(QStringLiteral("fonts-cjk"), [this](bool ok, const QString &state) { fetched(QStringLiteral("fonts-cjk"), ok, state); });
}

QString TypingSettings::languagePack(const QString &lang)
{
    // Its add-on is listed in the catalog only where there is one (and only
    // on sealed Zirah, where add-ons come from zirah-updated)
    const QString full = lang.section(u'.', 0, 0).section(u'@', 0, 0);
    const QString dir = QStringLiteral("/usr/share/zirah/addons/");
    // (add-on names are a-z, 0-9 and -: pt_BR's is lang-pt-br)
    for (QString c : {full, full.section(u'_', 0, 0)}) {
        c = c.toLower().replace(u'_', u'-');
        if (QFile::exists(dir + QStringLiteral("lang-") + c + QStringLiteral(".conf"))) return QStringLiteral("lang-") + c;
    }
    return {};
}

bool TypingSettings::spellingOnlyPack(const QString &lang)
{
    const QString name = languagePack(lang);
    if (name.isEmpty()) return false;
    QSettings conf(QStringLiteral("/usr/share/zirah/addons/") + name + QStringLiteral(".conf"), QSettings::IniFormat);
    return conf.value(QStringLiteral("Addon/SpellingOnly")).toString() == QLatin1String("yes");
}

void TypingSettings::askPackSizes()
{
    if (!QFileInfo(QStringLiteral("/usr/lib/sysupdate.d")).isDir()) return;
    // The packs by name (hidden: Addons() leaves them out until they're here)
    QStringList names;
    for (const QString &f : QDir(QStringLiteral("/usr/share/zirah/addons")).entryList({QStringLiteral("lang-*.conf")}, QDir::Files))
        names << f.chopped(5);
    if (names.isEmpty()) return;
    QDBusMessage m = updatesCall("AddonsNamed");
    m.setArguments({names.mid(0, 64)});
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 15000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        QDBusPendingReply<QString> r = *w;
        if (r.isError()) return;
        QVariantMap sizes;
        for (const QJsonValue &v : QJsonDocument::fromJson(r.value().toUtf8()).array()) {
            const QJsonObject o = v.toObject();
            const QString name = o.value(QLatin1String("name")).toString();
            if (name.startsWith(QLatin1String("lang-")))
                sizes.insert(name, QVariantMap{{"size", o.value(QLatin1String("downloadSize")).toDouble()},
                                               {"installed", o.value(QLatin1String("installed")).toBool() || o.value(QLatin1String("merged")).toBool()}});
        }
        emit packSizes(sizes);
    });
}

void TypingSettings::getLanguagePack(const QString &lang)
{
    const QString name = languagePack(lang);
    if (name.isEmpty() || m_fetches.contains(name) || m_packs.value(name).toMap().value(QStringLiteral("state")).toString() == QLatin1String("getting")) return;
    // In the background: the language works without it (Zirah's own apps
    // speak it, or it's for spelling only); Firefox and Office follow once
    // it's here, from the next time they open. The Spelling card shows how far.
    m_packs.insert(name, QVariantMap{{"state", "getting"}, {"progress", 0}, {"size", 0.0}});
    emit changed();
    installAddon(name, [this, name](bool ok, const QString &state) {
        qInfo().noquote() << "zirah-controlpanel: language pack" << name << (ok ? "is here" : "didn't come:") << (ok ? QString() : state);
        if (ok || state == QLatin1String("restart")) {
            m_packs.remove(name);
        } else {
            QVariantMap p = m_packs.value(name).toMap();
            p.insert(QStringLiteral("state"), state == QLatin1String("password") ? QStringLiteral("password") : QStringLiteral("failed"));
            m_packs.insert(name, p);
        }
        emit changed();
    });
}

void TypingSettings::add(const QString &id)
{
    if (!m_busy.isEmpty() || ids().contains(id)) return;
    const Offer *offer = nullptr;
    for (const Offer &o : kOffers)
        if (id == QLatin1String(o.id)) offer = &o;
    if (!offer) return;
    m_adding = id;
    m_waited.start();
    m_error.clear();
    const QString addon = QString::fromLatin1(offer->addon);
    if (!addon.isEmpty() && !hasEngine(id) && engineOnDisk(id)) {
        // Its add-on is here already: Fcitx needs starting again to have it
        m_busy = QStringLiteral("adding");
        emit changed();
        QDBusConnection::sessionBus().asyncCall(shellCall("Refresh"), 3000);
        QTimer::singleShot(1500, this, &TypingSettings::refresh);
        return;
    }
    if (addon.isEmpty() || hasEngine(id)) {
        // In Zirah already: added at once; the fonts follow (finishAdd)
        m_busy = QStringLiteral("adding");
        emit changed();
        finishAdd();
        return;
    }
    // Mozc: Fcitx can't have it before its add-on is here
    m_busy = addon;
    m_progress = 0;
    emit changed();
    installAddon(addon, [this, addon](bool ok, const QString &state) {
        if (!ok) {
            m_adding.clear();
            m_busy.clear();
            m_progress = 0;
            m_error = state == QLatin1String("password") ? tr("Mozc needs an administrator’s password to come, so Japanese wasn’t added.")
                    : state == QLatin1String("restart") ? tr("Mozc is here and comes into use after a restart. Add Japanese again then.")
                    : tr("Zirah couldn’t get Mozc right now, so Japanese wasn’t added. Try again later.");
            emit changed();
            return;
        }
        m_waited.start();   // (the download took its own time)
        m_busy = QStringLiteral("adding");
        emit changed();
        // Fcitx loads the new input method when asked what it has
        QDBusConnection::sessionBus().asyncCall(shellCall("Refresh"), 3000);
        QTimer::singleShot(600, this, &TypingSettings::refresh);
    });
}

void TypingSettings::finishAdd()
{
    if (m_adding.isEmpty()) return;
    if (!hasEngine(m_adding)) {
        // Wait for Fcitx to say it has it (an add-on just came, and the shell
        // starts Fcitx again for it: a few seconds). By the clock: every word
        // from Fcitx comes through here too
        if (m_waited.elapsed() > 20000) {
            m_error = tr("It came, but the typing service doesn’t have it yet. Log out and in, then try again.");
            m_adding.clear();
            m_busy.clear();
            emit changed();
            return;
        }
        if (m_again) return;
        m_again = true;
        QTimer::singleShot(700, this, [this] {
            m_again = false;
            QDBusConnection::sessionBus().asyncCall(shellCall("Refresh"), 3000);
            refresh();
        });
        return;
    }
    QString lang;
    for (const Offer &o : kOffers)
        if (m_adding == QLatin1String(o.id)) lang = QString::fromLatin1(o.lang);
    QStringList list = ids();
    if (!list.contains(m_adding)) list.append(m_adding);
    setMethods(list);
    m_adding.clear();
    m_busy.clear();
    m_progress = 0;
    emit changed();
    // The letters need the fonts: they come in the background
    if (needsCjkFonts(lang)) getFonts();
}
