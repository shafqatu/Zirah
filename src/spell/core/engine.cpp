#include "engine.h"

#include <QDir>
#include <QFile>
#include <QJsonObject>

#include <algorithm>

namespace zirah::spell
{

Engine::Engine(const QString &dir) : m_dir(dir) {}

void Engine::setLanguages(const QStringList &codes, const QString &english, bool again)
{
    if (!again && codes == m_codes && english == m_english && !m_loaded.empty()) return;
    m_codes = codes;
    m_english = english;
    m_arabicShared = false;
    std::vector<Loaded> loaded;
    QSet<QString> seen;
    for (const QString &code : codes) {
        const QString base = code.section(u'_', 0, 0);
        if (base == QLatin1String("ur") || base == QLatin1String("ps") || base == QLatin1String("fa") || base == QLatin1String("sd"))
            m_arabicShared = true;
        const Language *l = languageFor(code);
        if (!l || seen.contains(QLatin1String(l->code))) continue;
        seen.insert(QLatin1String(l->code));
        // The list already open for it stays (a language moved up or down)
        std::unique_ptr<WordList> list;
        for (Loaded &old : m_loaded)
            if (old.code == code && old.list && (base != QLatin1String("en"))) list = std::move(old.list);
        if (!list) {
            if (l->kind == Kind::Voikko) {
                list = WordList::voikko();
            } else if (l->kind == Kind::Hunspell) {
                QStringList names = QString::fromLatin1(l->files).split(u' ', Qt::SkipEmptyParts);
                if (base == QLatin1String("en")) names = {englishList(code, english)};
                for (const QString &n : names)
                    if ((list = WordList::hunspell(m_dir, n))) break;
            }
        }
        loaded.push_back(Loaded{code, nativeName(code, english), l->script, std::move(list)});
    }
    m_loaded = std::move(loaded);
}

bool Engine::listArrived() const
{
    for (const Loaded &l : m_loaded) {
        if (l.list) continue;
        const Language *lang = languageFor(l.code);
        if (!lang) continue;
        if (lang->kind == Kind::Voikko && WordList::haveVoikko()) return true;
        if (lang->kind != Kind::Hunspell) continue;
        QStringList names = QString::fromLatin1(lang->files).split(u' ', Qt::SkipEmptyParts);
        if (l.code.startsWith(QLatin1String("en"))) names = {englishList(l.code, m_english)};
        for (const QString &n : names)
            if (QFile::exists(m_dir + u'/' + n + QStringLiteral(".dic"))) return true;
    }
    return false;
}

void Engine::setOwnWords(const QStringList &words)
{
    m_own = QSet<QString>(words.begin(), words.end());
    m_ownLower.clear();
    for (const QString &w : words) m_ownLower.insert(w.toLower());
}

QJsonArray Engine::describe() const
{
    QJsonArray out;
    for (const QString &code : m_codes) {
        const Language *l = languageFor(code);
        QString state = QStringLiteral("none"), pack;
        if (l) {
            pack = QString::fromLatin1(l->pack);
            switch (l->kind) {
            case Kind::Unneeded: state = QStringLiteral("unneeded"); break;
            case Kind::None: state = QStringLiteral("none"); break;
            case Kind::Voikko:
            case Kind::Hunspell: {
                bool here = false;
                for (const Loaded &x : m_loaded)
                    if (x.code == code) here = x.list != nullptr;
                state = !here ? QStringLiteral("pack") : l->kind == Kind::Voikko ? QStringLiteral("apps") : QStringLiteral("ready");
                break;
            }
            }
        }
        QJsonObject o{{"code", code}, {"name", nativeName(code, m_english)}, {"state", state}, {"pack", pack}};
        // English: which spellings (Control Panel's British or American)
        if (code.section(u'_', 0, 0) == QLatin1String("en")) o.insert(QStringLiteral("list"), englishList(code, m_english));
        out.append(o);
    }
    return out;
}

bool Engine::worthChecking(const QString &word)
{
    int letters = 0, upper = 0, lower = 0;
    bool capitalInside = false;
    QChar::Script script = QChar::Script_Unknown;
    for (int i = 0; i < word.size(); ++i) {
        const QChar c = word.at(i);
        if (c.isDigit()) return false;
        if (!c.isLetter()) continue;
        ++letters;
        if (c.isUpper()) {
            ++upper;
            if (lower > 0) capitalInside = true;   // camelCase, iPhone… not words a list knows
        } else if (c.isLower()) {
            ++lower;
        }
        const QChar::Script s = c.script();
        if (s != QChar::Script_Common && s != QChar::Script_Inherited) {
            if (script != QChar::Script_Unknown && s != script) return false;   // letters of two scripts: a code, a name
            script = s;
        }
    }
    if (letters < 2) return false;
    if (upper >= 2 && lower == 0) return false;   // NATO, PDF: abbreviations
    if (capitalInside) return false;
    return true;
}

bool Engine::own(const QString &word) const
{
    if (m_own.contains(word)) return true;
    // "Hunza" added is right at the start of a sentence and in capitals too; "hunza" isn't
    const QString lower = word.toLower();
    if (!m_ownLower.contains(lower)) return false;
    for (const QString &w : m_own) {
        if (w.compare(word, Qt::CaseInsensitive) != 0) continue;
        if (word == word.toUpper()) return true;
        if (w.at(0).isLower() && word.at(0).isUpper() && word.mid(1) == w.mid(1)) return true;
    }
    return false;
}

const std::vector<const Engine::Loaded *> Engine::listsFor(QChar::Script script) const
{
    std::vector<const Loaded *> out;
    if (script == QChar::Script_Arabic && m_arabicShared) return out;
    for (const Loaded &l : m_loaded)
        if (l.list && l.script == script) out.push_back(&l);
    return out;
}

const std::vector<const Engine::Loaded *> Engine::listsFor(const QString &word) const
{
    std::vector<const Loaded *> out;
    for (const Loaded *l : listsFor(scriptOf(word)))
        if (alphabetHas(l->code, word)) out.push_back(l);
    return out;
}

bool Engine::right(const QString &word) const
{
    if (!worthChecking(word) || own(word)) return true;
    const auto lists = listsFor(word);
    if (lists.empty()) return true;   // no list judges these letters: never marked
    for (const Loaded *l : lists)
        if (l->list->knows(word)) return true;
    return false;
}

QString Engine::looksLike(const QString &word) const
{
    const QChar::Script script = scriptOf(word);
    if (script == QChar::Script_Latin || script == QChar::Script_Unknown || script == QChar::Script_Common) return {};
    if (!worthChecking(word) || own(word) || !listsFor(word).empty()) return {};
    // (Arabic's letters with Urdu, Pashto, Persian or Sindhi: never marked, never hinted)
    if (script == QChar::Script_Arabic && m_arabicShared) return {};
    for (const QString &code : m_codes) {
        const Language *l = languageFor(code);
        // (one whose list is here, or whose alphabet the word doesn't fit, can't be it)
        if (!l || l->script != script || !alphabetHas(code, word)) continue;
        if (std::any_of(m_loaded.begin(), m_loaded.end(), [&](const Loaded &d) { return d.list && d.code == code; })) continue;
        // Theirs: its list on its way (Hunspell), or none to have (Urdu)
        return l->kind == Kind::Hunspell ? QString::fromLatin1(l->code) : QString();
    }
    // Only a language whose pack there is to have
    const QString guess = guessLanguage(word);
    return !guess.isEmpty() && m_packs.contains(QStringLiteral("lang-") + guess) ? guess : QString();
}

QSet<QString> Engine::catalogPacks(const QString &dir)
{
    QSet<QString> out;
    for (const QString &f : QDir(dir).entryList({QStringLiteral("lang-*.conf")}, QDir::Files)) out.insert(f.chopped(5));
    return out;
}

QStringList Engine::suggest(const QString &word, int most) const
{
    // Each list's best in turn: the first language's first, then the next's
    QList<QStringList> each;
    for (const Loaded *l : listsFor(word)) each << l->list->suggest(word, most);
    QStringList out;
    for (int i = 0; out.size() < most; ++i) {
        bool any = false;
        for (const QStringList &s : each) {
            if (i >= s.size()) continue;
            any = true;
            if (!out.contains(s.at(i)) && out.size() < most) out << s.at(i);
        }
        if (!any) break;
    }
    return out;
}

QStringList Engine::checkedIn(const QString &word) const
{
    QStringList out;
    if (!worthChecking(word)) return out;
    for (const Loaded *l : listsFor(word)) out << l->name;
    return out;
}

}   // namespace zirah::spell
