#include "dictapp.h"

#include "addontexts.h"
#include "gcide.h"
#include "language.h"
#include "passwordwait.h"
#include "speech.h"

#include <QClipboard>
#include <QCollator>
#include <QCoreApplication>
#include <QJSEngine>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>

#include <algorithm>

namespace
{
// FreeDict's dictionaries with English, one add-on per language ("dict-spa"):
// both ways where FreeDict has both (scripts/dictionary-addons.py makes the
// add-ons from the same list)
struct Lang {
    const char *code;
    const char *name;
    bool fromEnglish, toEnglish;
};
const Lang kLangs[] = {
    {"afr", QT_TRANSLATE_NOOP("DictApp", "Afrikaans"), true, true},  {"ara", QT_TRANSLATE_NOOP("DictApp", "Arabic"), true, true},     {"bul", QT_TRANSLATE_NOOP("DictApp", "Bulgarian"), true, false},
    {"cat", QT_TRANSLATE_NOOP("DictApp", "Catalan"), true, true},    {"zho", QT_TRANSLATE_NOOP("DictApp", "Chinese"), true, false},   {"hrv", QT_TRANSLATE_NOOP("DictApp", "Croatian"), true, true},
    {"ces", QT_TRANSLATE_NOOP("DictApp", "Czech"), true, true},      {"dan", QT_TRANSLATE_NOOP("DictApp", "Danish"), true, true},     {"nld", QT_TRANSLATE_NOOP("DictApp", "Dutch"), true, true},
    {"epo", QT_TRANSLATE_NOOP("DictApp", "Esperanto"), false, true}, {"fin", QT_TRANSLATE_NOOP("DictApp", "Finnish"), true, true},    {"fra", QT_TRANSLATE_NOOP("DictApp", "French"), true, true},
    {"deu", QT_TRANSLATE_NOOP("DictApp", "German"), true, true},     {"ell", QT_TRANSLATE_NOOP("DictApp", "Greek"), true, true},      {"hin", QT_TRANSLATE_NOOP("DictApp", "Hindi"), true, false},
    {"hun", QT_TRANSLATE_NOOP("DictApp", "Hungarian"), true, true},  {"isl", QT_TRANSLATE_NOOP("DictApp", "Icelandic"), false, true}, {"ind", QT_TRANSLATE_NOOP("DictApp", "Indonesian"), true, false},
    {"gle", QT_TRANSLATE_NOOP("DictApp", "Irish"), true, true},      {"ita", QT_TRANSLATE_NOOP("DictApp", "Italian"), true, true},    {"jpn", QT_TRANSLATE_NOOP("DictApp", "Japanese"), true, true},
    {"kha", QT_TRANSLATE_NOOP("DictApp", "Khasi"), false, true},     {"kur", QT_TRANSLATE_NOOP("DictApp", "Kurdish"), false, true},   {"lat", QT_TRANSLATE_NOOP("DictApp", "Latin"), true, true},
    {"lit", QT_TRANSLATE_NOOP("DictApp", "Lithuanian"), true, true}, {"nor", QT_TRANSLATE_NOOP("DictApp", "Norwegian"), true, false}, {"pol", QT_TRANSLATE_NOOP("DictApp", "Polish"), true, true},
    {"por", QT_TRANSLATE_NOOP("DictApp", "Portuguese"), true, true}, {"rom", QT_TRANSLATE_NOOP("DictApp", "Romani"), true, false},     {"rus", QT_TRANSLATE_NOOP("DictApp", "Russian"), true, true},
    {"srp", QT_TRANSLATE_NOOP("DictApp", "Serbian"), true, true},    {"slk", QT_TRANSLATE_NOOP("DictApp", "Slovak"), false, true},    {"slv", QT_TRANSLATE_NOOP("DictApp", "Slovenian"), false, true},
    {"spa", QT_TRANSLATE_NOOP("DictApp", "Spanish"), true, true},    {"swh", QT_TRANSLATE_NOOP("DictApp", "Swahili"), true, true},    {"swe", QT_TRANSLATE_NOOP("DictApp", "Swedish"), true, true},
    {"tur", QT_TRANSLATE_NOOP("DictApp", "Turkish"), true, true},    {"cym", QT_TRANSLATE_NOOP("DictApp", "Welsh"), true, true},
};

// A language's name in the person's language, by FreeDict's code: the list's,
// and English, Urdu and Pashto beside them (Engine::languageName's English otherwise)
QString nameOf(const QString &code)
{
    if (code == QLatin1String("eng")) return DictApp::tr("English");
    if (code == QLatin1String("urd")) return DictApp::tr("Urdu");
    if (code == QLatin1String("pus")) return DictApp::tr("Pashto");
    for (const Lang &l : kLangs)
        if (code == QLatin1String(l.code)) return DictApp::tr(l.name);
    return dict::Engine::languageName(code);
}

// Names are translated as a sentence has them ("allemand", "bahasa Jerman"):
// one that starts a list's line or a menu's item gets its capital
QString startOfLine(const QString &text)
{
    return text.isEmpty() ? text : QLocale(zirah::language::current()).toUpper(text.left(1)) + text.mid(1);
}

// "English → German" in the person's language (Urdu, Pashto and Arabic write ←)
QString pairTitle(const QString &from, const QString &to)
{
    return startOfLine(DictApp::tr("%1 → %2").arg(nameOf(from), nameOf(to)));
}

const char *kUpdates = "org.zirah.Updates";
const char *kUpdatesPath = "/org/zirah/Updates";
const char *kUpdatesIface = "org.zirah.Updates1";

QDBusMessage updatesCall(const char *method)
{
    return QDBusMessage::createMethodCall(QString::fromLatin1(kUpdates), QString::fromLatin1(kUpdatesPath), QString::fromLatin1(kUpdatesIface),
                                          QString::fromLatin1(method));
}

bool askedPassword(const QDBusError &e)
{
    return e.type() == QDBusError::AccessDenied || e.name().startsWith(QLatin1String("org.freedesktop.PolicyKit1.Error"))
        || e.message().contains(QLatin1String("uthoriz"));
}

QString configPath()
{
    const QString base = qEnvironmentVariableIsSet("XDG_CONFIG_HOME") ? qEnvironmentVariable("XDG_CONFIG_HOME") : QDir::homePath() + QStringLiteral("/.config");
    return base + QStringLiteral("/zirah/dictionary/settings.json");
}

QString fetchProgram()
{
    const QString env = qEnvironmentVariable("ZIRAH_DICTIONARY_FETCH");
    if (!env.isEmpty()) return env;
    const QString dir = QCoreApplication::applicationDirPath();
    const QString beside = dir + QStringLiteral("/zirah-dictionary-fetch");
    if (!dir.startsWith(QLatin1String("/usr/")) && QFileInfo::exists(beside)) return beside;
    return QStringLiteral("/usr/libexec/zirah-dictionary-fetch");
}

QString clean(const QString &word)
{
    QString w = word.simplified().left(80);
    w.remove(QChar(0));
    return w;
}
}   // namespace

DictApp::DictApp(QObject *parent) : QObject(parent)
{
    QFile f(configPath());
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        m_online = o.value(QLatin1String("online")).toBool(true);
        for (const QJsonValue &v : o.value(QLatin1String("recent")).toArray())
            if (m_recent.size() < 30 && !v.toString().isEmpty()) m_recent << v.toString().left(80);
        m_language = o.value(QLatin1String("language")).toString();
    }
    m_languages = namedLanguages();
    // Someone who reads Urdu or Pashto starts with Zirah's Urdu, Pashto and
    // English (until they pick another)
    if (m_language.isEmpty() && !QFile::exists(configPath())) {
        const QStringList langs = qEnvironmentVariable("LANGUAGE").split(u':') + QStringList{qEnvironmentVariable("LANG")};
        for (const QString &l : langs)
            if (l.startsWith(QLatin1String("ur")) || l.startsWith(QLatin1String("ps"))) { m_language = QStringLiteral("zirah-three"); break; }
            else if (!l.isEmpty()) break;
    }
    bool known = m_language.isEmpty();
    for (const QVariant &l : std::as_const(m_languages)) known = known || l.toMap().value("id") == m_language;
    if (!known) m_language.clear();

    m_follow.setInterval(2000);
    connect(&m_follow, &QTimer::timeout, this, [this] { askAddons(true); });

    // Wiktionary's answer (one word at a time; a newer word stops the older)
    m_fetch.setProcessChannelMode(QProcess::SeparateChannels);
    connect(&m_fetch, &QProcess::finished, this, [this] {
        if (m_fetchStopping) {
            m_fetchStopping = false;
            return;
        }
        const QJsonObject o = QJsonDocument::fromJson(m_fetch.readAllStandardOutput().left(4 * 1024 * 1024)).object();
        QVariantMap w{{"word", m_fetchWord}};
        if (o.isEmpty()) {
            w.insert("state", QStringLiteral("failed"));
            w.insert("detail", tr("The online lookup ended without an answer."));
        } else {
            w = o.toVariantMap();
            w.insert("state", o.contains(QLatin1String("error")) ? o.value(QLatin1String("error")).toString() : QStringLiteral("done"));
        }
        if (m_entry.value("query").toString() == m_fetchWord || m_entry.value("word").toString() == m_fetchWord) {
            m_web = w;
            emit webChanged();
        }
    });
    connect(&m_fetch, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        m_web = {{"word", m_fetchWord}, {"state", QStringLiteral("failed")}, {"detail", tr("The online part of Dictionary isn’t installed.")}};
        emit webChanged();
    });
    connect(&m_ipaProc, &QProcess::finished, this, [this] {
        const QString out = QString::fromUtf8(m_ipaProc.readAllStandardOutput()).simplified();
        m_ipa = out.isEmpty() ? QString() : u'/' + out + u'/';
        emit ipaChanged();
    });
    connect(&m_sayProc, &QProcess::finished, this, [this] {
        m_saying.clear();
        emit sayingChanged();
    });

    updateWords();
    if (addonsHere()) askAddons(false);
}

DictApp *DictApp::instance()
{
    static DictApp *app = new DictApp(nullptr);
    return app;
}

DictApp *DictApp::create(QQmlEngine *, QJSEngine *)
{
    DictApp *app = instance();
    QJSEngine::setObjectOwnership(app, QJSEngine::CppOwnership);
    return app;
}

void DictApp::save() const
{
    QDir().mkpath(QFileInfo(configPath()).absolutePath());
    QSaveFile f(configPath());
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(QJsonObject{{"online", m_online}, {"recent", QJsonArray::fromStringList(m_recent)}, {"language", m_language}})
                .toJson(QJsonDocument::Indented));
    f.commit();
}

// ---- Words --------------------------------------------------------------------------

void DictApp::setQuery(const QString &q)
{
    const QString c = q.left(80);
    if (c == m_query) return;
    m_query = c;
    emit queryChanged();
    updateWords();
}

void DictApp::updateWords()
{
    const QString q = m_query.trimmed();
    if (m_language.isEmpty()) {
        // An empty search lists the words around the one shown
        const QString start = q.isEmpty() ? m_entry.value("word").toString().left(3) : q;
        m_words = m_engine.list(start, 300);
    } else {
        m_words = m_engine.listIn(m_language, q.isEmpty() ? m_entry.value("word").toString().left(2) : q, 300);
    }
    emit wordsChanged();
    emit shownRowChanged();
}

int DictApp::shownRow() const
{
    const QString w = m_entry.value("word").toString();
    for (int i = 0; i < m_words.size(); ++i)
        if (m_words[i].toMap().value("word").toString().compare(w, Qt::CaseInsensitive) == 0) return i;
    return -1;
}

void DictApp::open(const QString &word)
{
    QString w = clean(word);
    QString lang = m_language;
    if (w.startsWith(QLatin1String("en:"))) { lang.clear(); w = w.mid(3); }
    else {
        // "freedict-eng-spa:word", "zirah-urd-eng:word", "zirah-three:word"
        static const QRegularExpression prefix(QStringLiteral("^(freedict-[a-z]{3}-[a-z]{3}|zirah-[a-z]{3}-[a-z]{3}|zirah-three):"));
        const auto m = prefix.match(w);
        if (m.hasMatch()) { lang = m.captured(1); w = w.mid(m.capturedLength()); }
    }
    if (w.isEmpty()) return;
    openIn(lang, w);
}

void DictApp::openIn(const QString &language, const QString &word)
{
    const QString w = clean(word);
    if (w.isEmpty()) return;
    const Shown s{language, w};
    if (m_at >= 0 && m_at < m_history.size() && m_history[m_at].language == s.language && m_history[m_at].word == s.word) {
        show(s);
        return;
    }
    while (m_history.size() > m_at + 1) m_history.removeLast();
    m_history.append(s);
    if (m_history.size() > 200) m_history.removeFirst();
    m_at = int(m_history.size()) - 1;
    emit historyChanged();
    show(s);
}

void DictApp::back()
{
    if (!canBack()) return;
    --m_at;
    emit historyChanged();
    show(m_history[m_at]);
}

void DictApp::forward()
{
    if (!canForward()) return;
    ++m_at;
    emit historyChanged();
    show(m_history[m_at]);
}

void DictApp::show(const Shown &s)
{
    if (s.language != m_language) {
        m_language = s.language;
        emit languageChanged();
        save();
    }
    m_entry = m_language.isEmpty() ? m_engine.entry(s.word) : m_engine.entryIn(m_language, s.word);
    m_entry.insert("language", m_language);
    if (const QStringList codes = m_language.section(u'-', 1).split(u'-'); m_language.startsWith(QLatin1String("freedict-")) && codes.size() == 2)
        m_entry.insert("title", pairTitle(codes[0], codes[1]));
    emit entryChanged();
    if (m_entry.value("found").toBool()) remember(m_entry.value("word").toString());
    // The list follows the word shown while the search is empty (a word
    // opened from the entry clears the search first: EntryView)
    if (m_query.trimmed().isEmpty()) updateWords();
    else emit shownRowChanged();
    startIpa();
    // Wiktionary: by itself only for English words not found here
    stopFetch();
    m_web.clear();
    if (m_language.isEmpty() && !m_entry.value("found").toBool() && m_online) lookOnline();
    else emit webChanged();
}

void DictApp::remember(const QString &word)
{
    if (word.isEmpty()) return;
    const QString key = m_language.isEmpty() ? word : m_language + u':' + word;
    m_recent.removeAll(key);
    m_recent.prepend(key);
    while (m_recent.size() > 30) m_recent.removeLast();
    emit recentChanged();
    save();
}

void DictApp::clearRecent()
{
    m_recent.clear();
    emit recentChanged();
    save();
}

// The language dictionaries, Zirah's Urdu, Pashto and English named in the
// person's language (the engine names it in all three: اردو · پښتو · English)
QVariantList DictApp::namedLanguages()
{
    QVariantList out = m_engine.languages();
    for (QVariant &v : out) {
        QVariantMap m = v.toMap();
        if (m.value("three").toBool()) {
            m.insert("title", tr("Urdu, Pashto and English"));
        } else {
            const QString from = m.value("fromCode").toString(), to = m.value("toCode").toString();
            m.insert("from", nameOf(from));
            m.insert("to", nameOf(to));
            m.insert("title", pairTitle(from, to));
        }
        v = m;
    }
    return out;
}

QString DictApp::languageTitle() const
{
    if (m_language.isEmpty()) return tr("English");
    for (const QVariant &l : m_languages)
        if (l.toMap().value("id") == m_language) return l.toMap().value("title").toString();
    return m_language;
}

void DictApp::setLanguage(const QString &id)
{
    if (id == m_language) return;
    bool known = id.isEmpty();
    for (const QVariant &l : std::as_const(m_languages)) known = known || l.toMap().value("id") == id;
    if (!known) return;
    m_language = id;
    emit languageChanged();
    save();
    m_entry.clear();
    m_web.clear();
    m_ipa.clear();
    emit entryChanged();
    emit webChanged();
    emit ipaChanged();
    updateWords();
    // Open the search's word, or the first in the list
    const QString q = m_query.trimmed();
    if (!q.isEmpty()) openIn(m_language, q);
    else if (!m_words.isEmpty()) openIn(m_language, m_words.first().toMap().value("word").toString());
}

QString DictApp::plain(const QString &html) const { return dict::plainText(html); }

void DictApp::copy(const QString &text)
{
    if (QGuiApplication::clipboard()) QGuiApplication::clipboard()->setText(text);
}

// ---- Wiktionary ----------------------------------------------------------------------

void DictApp::setOnline(bool on)
{
    if (on == m_online) return;
    m_online = on;
    emit settingsChanged();
    save();
    if (!on && m_fetch.state() != QProcess::NotRunning) {
        stopFetch();
        m_web.clear();
        emit webChanged();
    }
}

void DictApp::lookOnline()
{
    QString w = m_entry.value("query").toString();
    if (w.isEmpty()) w = m_entry.value("word").toString();
    if (w.isEmpty() || !m_language.isEmpty()) return;
    stopFetch();
    m_fetchWord = w;
    m_web = {{"word", w}, {"state", QStringLiteral("asking")}};
    emit webChanged();
    m_fetch.start(fetchProgram(), {w});
}

void DictApp::stopFetch()
{
    if (m_fetch.state() == QProcess::NotRunning) return;
    m_fetchStopping = true;
    m_fetch.kill();
    if (m_fetch.waitForFinished(500)) m_fetchStopping = false;
}

// ---- Speech -------------------------------------------------------------------------

bool DictApp::speech() const { return dict::Speech::available(); }

void DictApp::startIpa()
{
    m_ipaProc.kill();
    m_ipaProc.waitForFinished(200);
    m_ipa.clear();
    emit ipaChanged();
    const QString prog = dict::Speech::program();
    const QString w = m_entry.value("word").toString();
    if (prog.isEmpty() || !m_language.isEmpty() || !m_entry.value("found").toBool() || w.isEmpty()) return;
    m_ipaProc.start(prog, {QStringLiteral("-q"), QStringLiteral("--ipa"), QStringLiteral("-v"), QStringLiteral("en-us"), QStringLiteral("--stdin")});
    m_ipaProc.write(w.left(80).toUtf8() + '\n');
    m_ipaProc.closeWriteChannel();
}

void DictApp::say(const QString &word)
{
    const QString w = clean(word);
    if (w.isEmpty()) return;
    const QString prog = dict::Speech::program();
    if (prog.isEmpty()) {
        getSpeech();
        return;
    }
    // A FreeDict word in its own voice ("freedict-eng-spa": eSpeak's "es")
    QString voice = QStringLiteral("en-us");
    if (!m_language.isEmpty()) {
        static const QHash<QString, QString> voices{
            {"spa", "es"}, {"fra", "fr"}, {"deu", "de"}, {"ita", "it"}, {"por", "pt"}, {"nld", "nl"}, {"swe", "sv"}, {"pol", "pl"},
            {"rus", "ru"}, {"tur", "tr"}, {"ara", "ar"}, {"hin", "hi"}, {"zho", "cmn"}, {"jpn", "ja"}, {"ell", "el"}, {"fin", "fi"},
            {"ces", "cs"}, {"dan", "da"}, {"hun", "hu"}, {"hrv", "hr"}, {"srp", "sr"}, {"bul", "bg"}, {"cat", "ca"}, {"cym", "cy"},
            {"gle", "ga"}, {"lat", "la"}, {"lit", "lt"}, {"nor", "nb"}, {"swh", "sw"}, {"afr", "af"}, {"ind", "id"}, {"epo", "eo"},
            {"isl", "is"}, {"kur", "ku"}, {"slk", "sk"}, {"slv", "sl"}, {"urd", "ur"}};
        QString from = m_language.section(u'-', 1, 1);
        // Zirah's three: Urdu in eSpeak's Urdu voice; it has no Pashto one
        if (m_language.startsWith(QLatin1String("zirah-")))
            from = dict::Engine::isArabicScript(w) ? (m_entry.value("code").toString() == QLatin1String("pus") ? QStringLiteral("pus") : QStringLiteral("urd"))
                                                   : QStringLiteral("eng");
        if (from == QLatin1String("pus")) return;
        if (from != QLatin1String("eng")) voice = voices.value(from, voice);
    }
    m_sayProc.kill();
    m_sayProc.waitForFinished(200);
    m_saying = w;
    emit sayingChanged();
    m_sayProc.start(prog, {QStringLiteral("-v"), voice, QStringLiteral("-s"), QStringLiteral("150"), QStringLiteral("--stdin")});
    m_sayProc.write(w.toUtf8() + '\n');
    m_sayProc.closeWriteChannel();
}

void DictApp::getSpeech()
{
    if (speech() || m_speechState == QLatin1String("getting")) return;
    if (!addonsHere()) {
        m_speechState = QStringLiteral("dev");
        emit speechChanged();
        emit message(tr("Speech comes as an add-on on an installed Zirah; this one can’t fetch add-ons."));
        return;
    }
    m_speechState = QStringLiteral("getting");
    m_speechProgress = 0;
    emit speechChanged();
    installAddon(QStringLiteral("speech"));
}

// ---- Add-ons (speech and languages) -------------------------------------------------

bool DictApp::addonsHere() const
{
    return QFileInfo(QStringLiteral("/usr/lib/sysupdate.d")).isDir() || !qEnvironmentVariableIsEmpty("ZIRAH_DICTIONARY_ADDONS");
}

QVariantList DictApp::languageAddons() const
{
    QSet<QString> installed;
    for (const QVariant &l : m_languages) {
        const QVariantMap m = l.toMap();
        installed << (m.value("fromCode").toString() == QLatin1String("eng") ? m.value("toCode") : m.value("fromCode")).toString();
    }
    QVariantList out;
    for (const Lang &l : kLangs) {
        const QString name = QStringLiteral("dict-") + QLatin1String(l.code);
        const QVariantMap a = m_addons.value(name);
        QString state = QStringLiteral("none");
        const QString s = a.value("state").toString();
        if (installed.contains(QLatin1String(l.code))) state = s == QLatin1String("removing") ? QStringLiteral("removing") : QStringLiteral("on");
        else if (m_getting.contains(name) || s == QLatin1String("installing")) state = QStringLiteral("getting");
        else if (s == QLatin1String("on")) state = QStringLiteral("on");
        else if (s == QLatin1String("ready") || s == QLatin1String("waiting")) state = QStringLiteral("restart");
        else if (s == QLatin1String("bad")) state = QStringLiteral("failed");
        const QString language = tr(l.name);
        QString pairs = l.fromEnglish && l.toEnglish ? tr("English ⇄ %1").arg(language)
                      : l.fromEnglish                ? tr("English → %1").arg(language)
                                                     : tr("%1 → English").arg(language);
        out.append(QVariantMap{{"name", name}, {"language", language}, {"shown", startOfLine(language)}, {"code", QLatin1String(l.code)}, {"pairs", pairs},
                               {"state", state}, {"progress", a.value("progress").toInt()},
                               {"size", a.value("downloadSize").toDouble()}, {"published", a.value("published").toBool()}});
    }
    // (kLangs is in English's order)
    QCollator byName{QLocale(zirah::language::current())};
    std::sort(out.begin(), out.end(), [&byName](const QVariant &a, const QVariant &b) {
        return byName.compare(a.toMap().value("language").toString(), b.toMap().value("language").toString()) < 0;
    });
    return out;
}

void DictApp::refreshAddons()
{
    m_languages = namedLanguages();
    emit languagesChanged();
    emit addonsChanged();
    emit speechChanged();
    if (addonsHere()) askAddons(false);
}

void DictApp::askAddons(bool following)
{
    if (m_asking) return;
    m_asking = true;
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(updatesCall("Addons"), 15000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, following] {
        w->deleteLater();
        m_asking = false;
        QDBusPendingReply<QString> r = *w;
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (!r.isError()) {
            m_addons.clear();
            for (const QJsonValue &v : QJsonDocument::fromJson(r.value().toUtf8()).array()) {
                const QJsonObject o = v.toObject();
                const QString n = o.value(QLatin1String("name")).toString();
                if (n == QLatin1String("speech") || n.startsWith(QLatin1String("dict-"))) m_addons.insert(n, o.toVariantMap());
            }
        }
        // The ones being fetched: on, failed, or still coming
        const QStringList names = m_getting.keys();
        for (const QString &n : names) {
            const QVariantMap o = m_addons.value(n);
            const QString state = o.value("state").toString();
            const qint64 since = m_getting.value(n);
            QString outcome;
            if (state == QLatin1String("on")) outcome = QStringLiteral("on");
            else if (!o.value("error").toString().isEmpty() || state == QLatin1String("bad")) outcome = QStringLiteral("failed");
            else if ((state == QLatin1String("waiting") || state == QLatin1String("ready")) && now - since > 20000) outcome = QStringLiteral("restart");
            else if (state == QLatin1String("installing")) {
                if (n == QLatin1String("speech")) m_speechProgress = o.value("progress").toInt();
            } else if (state != QLatin1String("waiting") && state != QLatin1String("ready") && now - since > (r.isError() ? 60000 : 15000)) {
                outcome = QStringLiteral("failed");
            }
            if (outcome.isEmpty()) continue;
            m_getting.remove(n);
            const QString title = n == QLatin1String("speech") ? tr("Speech") : zirah::addontexts::inLanguage(o.value("title").toString());
            if (n == QLatin1String("speech")) m_speechState = outcome == QLatin1String("on") ? QString() : outcome;
            if (outcome == QLatin1String("on")) emit message(tr("%1 is ready.").arg(title));
            else if (outcome == QLatin1String("restart")) emit message(tr("%1 is here; it comes in when the computer restarts.").arg(title));
            else emit message(tr("%1 couldn’t be fetched%2.").arg(title, o.value("error").toString().isEmpty() ? QString() : QStringLiteral(": ") + o.value("error").toString()));
        }
        m_languages = namedLanguages();
        emit languagesChanged();
        emit addonsChanged();
        emit speechChanged();
        if (m_getting.isEmpty()) m_follow.stop();
        else if (!m_follow.isActive()) m_follow.start();
        if (m_speechState.isEmpty() && speech()) startIpa();
        Q_UNUSED(following)
    });
}

void DictApp::installAddon(const QString &name)
{
    QDBusMessage m = updatesCall("InstallAddon");
    m.setArguments({name});
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, ZirahPassword::kCallerWaitMs), this);
    m_getting.insert(name, QDateTime::currentMSecsSinceEpoch());
    emit addonsChanged();
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, name] {
        w->deleteLater();
        QDBusPendingReply<> r = *w;
        if (r.isError()) {
            m_getting.remove(name);
            const QString why = askedPassword(r.error()) ? QStringLiteral("password") : QStringLiteral("unreachable");
            if (name == QLatin1String("speech")) {
                m_speechState = why;
                emit speechChanged();
            }
            emit message(why == QLatin1String("password") ? tr("Not fetched: an administrator’s password is needed for add-ons.")
                                                          : tr("Not fetched: the update service didn’t answer."));
            emit addonsChanged();
            return;
        }
        m_getting.insert(name, QDateTime::currentMSecsSinceEpoch());
        m_follow.start();
        askAddons(true);
    });
}

void DictApp::getLanguage(const QString &addon)
{
    if (!addon.startsWith(QLatin1String("dict-")) || m_getting.contains(addon)) return;
    if (!addonsHere()) {
        emit message(tr("Languages come as add-ons on an installed Zirah; this one can’t fetch add-ons."));
        return;
    }
    installAddon(addon);
}

void DictApp::removeLanguage(const QString &addon)
{
    if (!addon.startsWith(QLatin1String("dict-")) || !addonsHere()) return;
    QDBusMessage m = updatesCall("RemoveAddon");
    m.setArguments({addon});
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, ZirahPassword::kCallerWaitMs), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        QDBusPendingReply<> r = *w;
        if (r.isError()) emit message(askedPassword(r.error()) ? tr("Not removed: an administrator’s password is needed.") : tr("Not removed: the update service didn’t answer."));
        else emit message(tr("Removed; it goes when the computer restarts."));
        askAddons(false);
    });
}
