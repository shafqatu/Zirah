#include "engine.h"

#include "gcide.h"

#include <QDir>
#include <QFileInfo>
#include <QMap>
#include <QRegularExpression>
#include <QSet>

namespace dict
{

namespace
{
QString spaced(QString lemma)
{
    return lemma.replace(u'_', u' ');
}

void addOnce(QStringList &list, const QString &w, const QString &not1 = QString())
{
    if (w.isEmpty() || w.compare(not1, Qt::CaseInsensitive) == 0) return;
    for (const QString &x : list)
        if (x.compare(w, Qt::CaseInsensitive) == 0) return;
    list.append(w);
}

// Zirah's Urdu, Pashto and English (see "Other languages" below)
const QString kThree = QStringLiteral("zirah-three");

bool arabicScript(const QString &w)
{
    for (const QChar c : w) {
        const char16_t u = c.unicode();
        if ((u >= 0x0600 && u <= 0x06FF) || (u >= 0x0750 && u <= 0x077F) || (u >= 0xFB50 && u <= 0xFDFF) || (u >= 0xFE70 && u <= 0xFEFF))
            return true;
        if (c.isLetter()) return false;
    }
    return false;
}

QString nativeName(const QString &code)
{
    if (code == QLatin1String("urd")) return QStringLiteral("اردو");
    if (code == QLatin1String("pus")) return QStringLiteral("پښتو");
    return QStringLiteral("English");
}

QVariantMap blockMap(const GcideBlock &b)
{
    QVariantList senses;
    for (const GcideBlock::Sense &s : b.senses)
        senses.append(QVariantMap{{"number", s.number}, {"html", s.html}, {"label", s.label}});
    return {{"headword", b.headword}, {"syllables", b.syllables}, {"pronunciation", b.pronunciation}, {"pos", b.pos},
            {"origin", b.origin}, {"senses", senses}, {"phrases", b.phrases}, {"notes", b.notes}, {"synonyms", b.synonyms}};
}
}   // namespace

QString Engine::defaultRoot()
{
    const QString env = qEnvironmentVariable("ZIRAH_DICTIONARY_DATA");
    return env.isEmpty() ? QStringLiteral("/usr/share/zirah/dictionary") : env;
}

Engine::Engine(const QString &root) : m_root(root)
{
    m_wordnet.open(root + QStringLiteral("/wordnet"));
    m_gcide.open(root + QStringLiteral("/gcide"));
}

QString Engine::languageName(const QString &code)
{
    static const QHash<QString, QString> names{
        {"eng", "English"}, {"spa", "Spanish"}, {"fra", "French"}, {"deu", "German"}, {"ita", "Italian"}, {"por", "Portuguese"},
        {"nld", "Dutch"}, {"swe", "Swedish"}, {"pol", "Polish"}, {"rus", "Russian"}, {"tur", "Turkish"}, {"ara", "Arabic"},
        {"hin", "Hindi"}, {"zho", "Chinese"}, {"jpn", "Japanese"}, {"ell", "Greek"}, {"fin", "Finnish"}, {"ces", "Czech"},
        {"dan", "Danish"}, {"hun", "Hungarian"}, {"hrv", "Croatian"}, {"srp", "Serbian"}, {"bul", "Bulgarian"},
        {"cat", "Catalan"}, {"cym", "Welsh"}, {"gle", "Irish"}, {"lat", "Latin"}, {"lit", "Lithuanian"}, {"nor", "Norwegian"},
        {"rom", "Romani"}, {"swh", "Swahili"}, {"afr", "Afrikaans"}, {"ind", "Indonesian"}, {"epo", "Esperanto"},
        {"isl", "Icelandic"}, {"kha", "Khasi"}, {"kur", "Kurdish"}, {"slk", "Slovak"}, {"slv", "Slovenian"},
        {"urd", "Urdu"}, {"pus", "Pashto"},
    };
    return names.value(code, code);
}

// ---- The word list ----------------------------------------------------------------

QVariantList Engine::list(const QString &prefix, int limit)
{
    QMap<std::string, QVariantMap> merged;
    for (const auto &[w, pos] : m_wordnet.startingWith(prefix, limit))
        merged.insert(foldKey(w), QVariantMap{{"word", w}, {"pos", pos}, {"from", QStringLiteral("wordnet")}});
    for (const QString &h : m_gcide.startingWith(prefix, limit)) {
        const std::string k = foldKey(h);
        if (k.empty() || merged.contains(k)) continue;
        QString shown = h;
        if (shown.size() > 1 && shown[0].isUpper() && shown.mid(1) == shown.mid(1).toLower()) shown[0] = shown[0].toLower();
        merged.insert(k, QVariantMap{{"word", shown}, {"pos", QString()}, {"from", QStringLiteral("gcide")}});
    }
    QVariantList out;
    for (auto it = merged.cbegin(); it != merged.cend() && out.size() < limit; ++it) out.append(it.value());
    return out;
}

// ---- One word ---------------------------------------------------------------------
//
// {query, word, found, shownFor (the word as typed, when it's a form of word),
//  syllables, origin (rich text), sources: [names],
//  groups: [{pos, senses: [{definition, examples, synonyms, opposites, similar, kindOf}]}],
//  similar, opposites: [words], family: [{word, pos}],
//  webster: [{headword, syllables, pronunciation, pos, origin, senses: [{number, html, label}],
//             phrases, notes, synonyms}],
//  suggestions: [words] (when nothing was found)}

QVariantMap Engine::entry(const QString &word)
{
    const QString q = word.trimmed().simplified();
    QVariantMap out{{"query", q}, {"word", q}};
    if (q.isEmpty()) return out;

    QVariantList groups, family;
    QStringList similar, opposites, lemmas;
    QSet<QString> familySeen;
    QString head;
    static const char order[] = {'n', 'v', 'a', 'r'};
    for (const char pos : order) {
        QVariantList senses;
        for (const QString &lemma : m_wordnet.baseForms(q, pos)) {
            const QString lemmaWords = spaced(lemma);
            addOnce(lemmas, lemmaWords);
            for (const quint32 off : m_wordnet.senses(lemma, pos)) {
                const WordNet::Synset s = m_wordnet.synset(pos, off);
                if (!s.valid()) continue;
                int mine = 0;
                for (int i = 0; i < s.words.size(); ++i)
                    if (s.words[i].compare(lemmaWords, Qt::CaseInsensitive) == 0) { mine = i + 1; break; }
                if (head.isEmpty() && mine) head = s.words[mine - 1];
                QStringList syn, opp, like;
                QString kindOf;
                for (const QString &w : s.words) addOnce(syn, w, lemmaWords);
                for (const WordNet::Pointer &p : s.pointers) {
                    const bool ours = p.source == 0 || p.source == mine;
                    if (p.symbol == QLatin1String("!") && ours) {
                        const WordNet::Synset t = m_wordnet.synset(p.pos, p.offset);
                        addOnce(opp, t.words.value(p.target > 0 ? p.target - 1 : 0));
                    } else if (p.symbol == QLatin1String("&") && like.size() < 4) {
                        const WordNet::Synset t = m_wordnet.synset(p.pos, p.offset);
                        addOnce(like, t.words.value(0), lemmaWords);
                        // A satellite adjective's opposites are its head's
                        if (s.pos == 's' && opp.isEmpty())
                            for (const WordNet::Pointer &hp : t.pointers)
                                if (hp.symbol == QLatin1String("!")) {
                                    const WordNet::Synset a = m_wordnet.synset(hp.pos, hp.offset);
                                    addOnce(opp, a.words.value(hp.target > 0 ? hp.target - 1 : 0));
                                }
                    } else if ((p.symbol == QLatin1String("@") || p.symbol == QLatin1String("@i")) && kindOf.isEmpty()) {
                        kindOf = m_wordnet.synset(p.pos, p.offset).words.value(0);
                    } else if ((p.symbol == QLatin1String("+") || p.symbol == QLatin1String("\\") || p.symbol == QLatin1String("<")) && ours) {
                        const WordNet::Synset t = m_wordnet.synset(p.pos, p.offset);
                        const QString w = t.words.value(p.target > 0 ? p.target - 1 : 0);
                        const QString pn = WordNet::posName(t.pos);
                        const QString key = w.toLower() + u'|' + pn;
                        if (!w.isEmpty() && w.compare(lemmaWords, Qt::CaseInsensitive) != 0 && !familySeen.contains(key) && family.size() < 24) {
                            familySeen.insert(key);
                            family.append(QVariantMap{{"word", w}, {"pos", pn}});
                        }
                    }
                }
                for (const QString &w : syn) addOnce(similar, w, lemmaWords);
                for (const QString &w : like) addOnce(similar, w, lemmaWords);
                for (const QString &w : opp) addOnce(opposites, w);
                senses.append(QVariantMap{{"definition", s.definition}, {"examples", s.examples}, {"synonyms", syn.mid(0, 8)},
                                          {"opposites", opp}, {"similar", like}, {"kindOf", kindOf}});
            }
            // An adjective's adverb ("steadfast" → "steadfastly") lists the
            // adjective, not the other way round: look for it
            if (pos == 'a') {
                QStringList cands{lemma + QStringLiteral("ly")};
                if (lemma.endsWith(u'y')) cands << lemma.left(lemma.size() - 1) + QStringLiteral("ily");
                if (lemma.endsWith(QLatin1String("le"))) cands << lemma.left(lemma.size() - 1) + u'y';
                if (lemma.endsWith(QLatin1String("ic"))) cands << lemma + QStringLiteral("ally");
                for (const QString &c : cands) {
                    if (!m_wordnet.has(c, 'r')) continue;
                    bool back = false;
                    for (const quint32 off : m_wordnet.senses(c, 'r')) {
                        const WordNet::Synset rs = m_wordnet.synset('r', off);
                        for (const WordNet::Pointer &p : rs.pointers)
                            if (p.symbol == QLatin1String("\\") && m_wordnet.synset(p.pos, p.offset).words.contains(lemmaWords, Qt::CaseInsensitive)) back = true;
                        if (back) break;
                    }
                    const QString key = spaced(c) + QStringLiteral("|adverb");
                    if (back && !familySeen.contains(key)) {
                        familySeen.insert(key);
                        family.append(QVariantMap{{"word", spaced(c)}, {"pos", QStringLiteral("adverb")}});
                    }
                }
            }
        }
        if (!senses.isEmpty()) groups.append(QVariantMap{{"pos", WordNet::posName(pos)}, {"senses", senses}});
    }

    // Webster's 1913 (GCIDE): the word, and the forms WordNet found
    QVariantList webster;
    QSet<QString> blockSeen;
    QString syllables, origin;
    QStringList keys = lemmas;
    addOnce(keys, q);
    for (const QString &k : keys) {
        for (const QString &text : m_gcide.texts(k)) {
            for (const GcideBlock &b : parseGcide(text)) {
                const QString id = b.headword.toLower() + u'|' + b.pos + u'|' + (b.senses.isEmpty() ? QString() : b.senses.first().html.left(60));
                if (blockSeen.contains(id) || webster.size() >= 12) continue;
                blockSeen.insert(id);
                webster.append(blockMap(b));
                const bool same = b.headword.compare(head.isEmpty() ? k : head, Qt::CaseInsensitive) == 0;
                if (same && syllables.isEmpty() && !b.syllables.isEmpty()) syllables = b.syllables;
                if (same && origin.isEmpty() && !b.origin.isEmpty()) origin = b.origin;
            }
        }
    }
    if (head.isEmpty() && !webster.isEmpty()) {
        head = webster.first().toMap().value("headword").toString();
        if (head.size() > 1 && head[0].isUpper() && head.mid(1) == head.mid(1).toLower()) head[0] = head[0].toLower();
    }

    const bool found = !groups.isEmpty() || !webster.isEmpty();
    out.insert("found", found);
    if (!head.isEmpty()) out.insert("word", head);
    if (found && head.compare(q, Qt::CaseInsensitive) != 0 && !head.isEmpty()) out.insert("shownFor", q);
    out.insert("syllables", syllables);
    out.insert("origin", origin);
    out.insert("groups", groups);
    out.insert("similar", similar.mid(0, 40));
    out.insert("opposites", opposites.mid(0, 20));
    out.insert("family", family);
    out.insert("webster", webster);
    QStringList sources;
    if (!groups.isEmpty()) sources << QStringLiteral("WordNet 3.0");
    if (!webster.isEmpty()) sources << QStringLiteral("GCIDE (Webster’s 1913)");
    out.insert("sources", sources);
    if (!found) out.insert("suggestions", suggestions(q));
    return out;
}

QVariantMap Engine::card(const QString &word)
{
    // A word in Arabic letters: Zirah's Urdu and Pashto (its first meanings
    // in English, and the word in the other language)
    if (arabicScript(word)) {
        const QVariantMap t = entryThree(word);
        QVariantList senses;
        int total = 0;
        QStringList other;
        for (const QVariant &sv : t.value("sections").toList()) {
            const QVariantMap sec = sv.toMap();
            const bool toEnglish = sec.value("to") == QLatin1String("eng");
            for (const QVariant &b : sec.value("blocks").toList()) {
                const QVariantMap bm = b.toMap();
                if (toEnglish) {
                    const QString pos = nativeName(sec.value("code").toString())
                                        + (bm.value("pos").toString().isEmpty() ? QString() : QStringLiteral(" · ") + bm.value("pos").toString());
                    for (const QVariant &m : bm.value("senses").toList()) {
                        ++total;
                        const QVariantMap mm = m.toMap();
                        const QVariantMap ex = mm.value("examples").toList().value(0).toMap();
                        if (senses.size() < 3)
                            senses.append(QVariantMap{{"pos", pos}, {"text", mm.value("text")},
                                                      {"example", ex.isEmpty() ? QString() : ex.value("text").toString() + QStringLiteral(" — ") + ex.value("translation").toString()}});
                    }
                } else {
                    for (const QVariant &m : bm.value("matches").toList()) {
                        const QString w = m.toMap().value("word").toString();
                        if (other.size() < 4 && !other.contains(w) && foldKey(w) != foldKey(t.value("word").toString())) other << w;
                    }
                }
            }
        }
        const QString rom = t.value("sections").toList().value(0).toMap().value("blocks").toList().value(0).toMap().value("rom").toString();
        return {{"found", t.value("found")}, {"word", t.value("word")}, {"query", t.value("query")}, {"shownFor", t.value("shownFor")},
                {"syllables", rom}, {"senses", senses}, {"total", total}, {"similar", other}, {"suggestions", t.value("suggestions")},
                {"language", kThree}};
    }
    const QVariantMap e = entry(word);
    QVariantList senses;
    int total = 0;
    for (const QVariant &g : e.value("groups").toList()) {
        const QVariantMap gm = g.toMap();
        for (const QVariant &s : gm.value("senses").toList()) {
            ++total;
            if (senses.size() < 3)
                senses.append(QVariantMap{{"pos", gm.value("pos")}, {"text", s.toMap().value("definition")},
                                          {"example", s.toMap().value("examples").toStringList().value(0)}});
        }
    }
    if (senses.isEmpty()) {
        for (const QVariant &b : e.value("webster").toList()) {
            const QVariantMap bm = b.toMap();
            for (const QVariant &s : bm.value("senses").toList()) {
                ++total;
                if (senses.size() < 2) senses.append(QVariantMap{{"pos", bm.value("pos")}, {"text", plainText(s.toMap().value("html").toString())}});
            }
        }
    }
    return {{"found", e.value("found")}, {"word", e.value("word")}, {"query", e.value("query")}, {"shownFor", e.value("shownFor")},
            {"syllables", e.value("syllables")}, {"senses", senses}, {"total", total},
            {"similar", e.value("similar").toStringList().mid(0, 6)}, {"suggestions", e.value("suggestions")}};
}

QStringList Engine::suggestions(const QString &word, int limit)
{
    QStringList out;
    const QString w = word.trimmed().toLower();
    if (w.size() < 2 || w.size() > 40) return out;
    auto known = [&](const QString &c) {
        for (const char p : {'n', 'v', 'a', 'r'})
            if (m_wordnet.has(c, p)) return true;
        return !m_gcide.find(c).isEmpty();
    };
    auto add = [&](const QString &c) {
        if (out.size() < limit && c != w && !out.contains(c) && known(c)) out.append(c);
    };
    // One letter swapped, left out, wrong or extra
    for (int i = 0; i + 1 < w.size(); ++i) {
        QString c = w;
        std::swap(c[i], c[i + 1]);
        add(c);
    }
    for (int i = 0; i < w.size(); ++i) add(QString(w).remove(i, 1));
    for (int i = 0; i < w.size(); ++i)
        for (char ch = 'a'; ch <= 'z'; ++ch) {
            QString c = w;
            c[i] = QLatin1Char(ch);
            add(c);
        }
    for (int i = 0; i <= w.size(); ++i)
        for (char ch = 'a'; ch <= 'z'; ++ch) add(QString(w).insert(i, QLatin1Char(ch)));
    // Inflected forms WordNet knows ("runing" → "run" is too far; "steadfastnes" isn't)
    if (out.isEmpty() && w.size() > 4)
        for (const QVariant &v : list(w.left(w.size() - 2), limit)) add(v.toMap().value("word").toString().toLower());
    return out;
}

// ---- Other languages (FreeDict add-ons; Zirah's Urdu, Pashto and English) ------
//
// FreeDict's pairs come as add-ons into freedict/ (freedict-eng-spa.index …).
// Zirah's own Urdu, Pashto and English are in the image under ur-ps/
// (scripts/dictionary-ur-ps.py): six pairs, zirah-urd-eng … zirah-pus-urd,
// shown together as one dictionary, "zirah-three": a word in Arabic letters
// is looked up as Urdu and as Pashto, a word in Latin letters as English.

namespace
{
// One entry of Zirah's own format (scripts/dictionary-ur-ps.py):
//   HEADWORD, then @pos @note @rom @voc @ipa @forms @also @origin @src lines,
//   "# meaning", "= example | its translation | romanised", and
//   "> word | romanised | pos | meaning in English" for the other language
QVariantMap zirahBlock(const QStringList &lines)
{
    QVariantMap b;
    QVariantList senses, matches;
    QVariantMap sense;
    QVariantList examples;
    auto endSense = [&] {
        if (sense.isEmpty()) return;
        sense.insert("examples", examples);
        senses.append(sense);
        sense.clear();
        examples.clear();
    };
    b.insert("head", lines.value(0).trimmed());
    for (int i = 1; i < lines.size(); ++i) {
        const QString &l = lines[i];
        if (l.startsWith(u'@')) {
            const qsizetype sp = l.indexOf(u' ');
            if (sp < 2) continue;
            const QString key = l.mid(1, sp - 1), value = l.mid(sp + 1).trimmed();
            if (key == QLatin1String("also")) b.insert(key, value.split(QStringLiteral("، "), Qt::SkipEmptyParts));
            else b.insert(key, value);
        } else if (l.startsWith(QLatin1String("# "))) {
            endSense();
            sense.insert("text", l.mid(2).trimmed());
        } else if (l.startsWith(QLatin1String("= "))) {
            const QStringList p = l.mid(2).split(QStringLiteral(" | "));
            examples.append(QVariantMap{{"text", p.value(0).trimmed()}, {"translation", p.value(1).trimmed()}, {"rom", p.value(2).trimmed()}});
        } else if (l.startsWith(QLatin1String("> "))) {
            const QStringList p = l.mid(2).split(QStringLiteral(" | "));
            matches.append(QVariantMap{{"word", p.value(0).trimmed()}, {"rom", p.value(1).trimmed()}, {"pos", p.value(2).trimmed()},
                                       {"gloss", p.value(3).trimmed()}});
        }
    }
    endSense();
    b.insert("senses", senses);
    b.insert("matches", matches);
    return b;
}

QVariantList zirahBlocks(const QStringList &texts)
{
    QVariantList out;
    for (const QString &t : texts) {
        QStringList lines;
        for (const QString &l : t.split(u'\n')) {
            if (l.trimmed().isEmpty()) {
                if (!lines.isEmpty()) out.append(zirahBlock(lines));
                lines.clear();
            } else {
                lines << l;
            }
        }
        if (!lines.isEmpty()) out.append(zirahBlock(lines));
    }
    return out;
}
}   // namespace

bool Engine::isArabicScript(const QString &word) { return arabicScript(word); }

QVariantList Engine::languages()
{
    QVariantList out;
    // Zirah's Urdu, Pashto and English first, as one
    if (QFileInfo::exists(m_root + QStringLiteral("/ur-ps/zirah-urd-eng.index.gz"))
        || QFileInfo::exists(m_root + QStringLiteral("/ur-ps/zirah-urd-eng.index")))
        out.append(QVariantMap{{"id", kThree}, {"from", QStringLiteral("اردو · پښتو")}, {"to", QStringLiteral("English")},
                               {"fromCode", QStringLiteral("urd")}, {"toCode", QStringLiteral("eng")},
                               {"title", QStringLiteral("اردو · پښتو · English")}, {"three", true}});
    const QDir dir(m_root + QStringLiteral("/freedict"));
    for (const QFileInfo &fi : dir.entryInfoList({QStringLiteral("*.index")}, QDir::Files, QDir::Name)) {
        const QString id = fi.completeBaseName();                 // freedict-eng-spa
        const QStringList codes = id.section(u'-', -2).split(u'-');  // eng, spa
        if (codes.size() != 2) continue;
        const QString from = languageName(codes[0]), to = languageName(codes[1]);
        out.append(QVariantMap{{"id", id}, {"from", from}, {"to", to}, {"fromCode", codes[0]}, {"toCode", codes[1]},
                               {"title", from + QStringLiteral(" → ") + to}});
    }
    return out;
}

Dictd *Engine::freedict(const QString &id)
{
    static const QRegularExpression ok(QStringLiteral("^(freedict|zirah)-[a-z]{3}-[a-z]{3}$"));
    if (!ok.match(id).hasMatch()) return nullptr;
    if (auto it = m_freedict.constFind(id); it != m_freedict.cend()) return it->get();
    auto d = std::make_shared<Dictd>();
    const QString folder = id.startsWith(QLatin1String("zirah-")) ? QStringLiteral("/ur-ps/") : QStringLiteral("/freedict/");
    if (!d->open(m_root + folder + id)) return nullptr;
    m_freedict.insert(id, d);
    return d.get();
}

QStringList Engine::formsOf(const QString &code, const QString &word)
{
    auto it = m_forms.find(code);
    if (it == m_forms.end()) {
        QHash<QByteArray, QStringList> forms;
        const QByteArray data = readFile(m_root + QStringLiteral("/ur-ps/zirah-") + code + QStringLiteral(".forms.gz"));
        for (const QByteArray &line : data.split('\n')) {
            const qsizetype tab = line.indexOf('\t');
            if (tab <= 0) continue;
            QStringList &heads = forms[QByteArray::fromStdString(foldKey(QString::fromUtf8(line.left(tab))))];
            const QString head = QString::fromUtf8(line.mid(tab + 1));
            if (!heads.contains(head)) heads << head;
        }
        it = m_forms.insert(code, forms);
    }
    return it->value(QByteArray::fromStdString(foldKey(word)));
}

QVariantList Engine::listIn(const QString &id, const QString &prefix, int limit)
{
    if (id == kThree) return listThree(prefix, limit);
    QVariantList out;
    Dictd *d = freedict(id);
    if (!d) return out;
    for (const QString &w : d->startingWith(prefix, limit)) out.append(QVariantMap{{"word", w}, {"pos", QString()}, {"from", id}});
    return out;
}

// Zirah's three languages' list: Urdu and Pashto words for Arabic letters,
// English words otherwise; pos says which language has it
QVariantList Engine::listThree(const QString &prefix, int limit)
{
    const bool arabic = arabicScript(prefix);
    const QString a = arabic ? QStringLiteral("zirah-urd-eng") : QStringLiteral("zirah-eng-urd");
    const QString b = arabic ? QStringLiteral("zirah-pus-eng") : QStringLiteral("zirah-eng-pus");
    QMap<std::string, QVariantMap> merged;
    for (const QString &id : {a, b}) {
        Dictd *d = freedict(id);
        if (!d) continue;
        const QString code = id.section(u'-', 1, 1) == QLatin1String("eng") ? id.section(u'-', 2, 2) : id.section(u'-', 1, 1);
        for (const QString &w : d->startingWith(prefix, limit)) {
            QVariantMap &m = merged[foldKey(w)];
            if (m.isEmpty()) m = QVariantMap{{"word", w}, {"from", kThree}, {"langs", QStringList()}};
            QStringList langs = m.value("langs").toStringList();
            langs << code;
            m.insert("langs", langs);
        }
    }
    QVariantList out;
    for (auto it = merged.begin(); it != merged.end() && out.size() < limit; ++it) {
        QStringList names;
        for (const QString &c : it->value("langs").toStringList()) names << nativeName(c);
        it->insert("pos", arabic ? names.join(QStringLiteral(" · ")) : QString());
        if (!arabic) it->remove("langs");   // (English words: the list's own font)
        out.append(*it);
    }
    return out;
}

// {found, word, query, shownFor, title, source, kind: "zirah", three, code (the word's language),
//  strip: [{code, name, words: [{word, rom, gloss}]}],
//  sections: [{code, to, title, source, blocks: [zirahBlock …]}], suggestions}
QVariantMap Engine::zirahPair(const QString &id, const QString &word)
{
    QVariantMap out{{"query", word}, {"word", word}, {"found", false}, {"kind", QStringLiteral("zirah")}};
    Dictd *d = freedict(id);
    if (!d) return out;
    const QString from = id.section(u'-', 1, 1), to = id.section(u'-', 2, 2);
    QStringList texts = d->texts(word);
    QString head = word;
    if (texts.isEmpty() && from != QLatin1String("eng"))
        for (const QString &h : formsOf(from, word)) {
            texts = d->texts(h);
            if (!texts.isEmpty()) {
                head = h;
                out.insert("shownFor", word);
                break;
            }
        }
    const QVariantList blocks = zirahBlocks(texts);
    if (!blocks.isEmpty()) {
        out.insert("found", true);
        out.insert("word", blocks.first().toMap().value("head", head));
    }
    out.insert("sections", QVariantList{QVariantMap{{"code", from}, {"to", to}, {"source", d->shortName()},
                                                    {"title", nativeName(from) + QStringLiteral(" → ") + nativeName(to)}, {"blocks", blocks}}});
    return out;
}

namespace
{
QVariantMap stripCard(const QString &code, const QVariantList &words)
{
    return {{"code", code}, {"name", nativeName(code)}, {"words", words}};
}

// The other language's words a pair's entry offers, best first
QVariantList matchesOf(const QVariantMap &pair, int most)
{
    QVariantList out;
    for (const QVariant &s : pair.value("sections").toList())
        for (const QVariant &b : s.toMap().value("blocks").toList())
            for (const QVariant &m : b.toMap().value("matches").toList())
                if (out.size() < most) out.append(m);
    return out;
}

// A word's first meanings in English, from its own pair (Urdu → English)
QString firstMeaning(const QVariantMap &pair)
{
    for (const QVariant &s : pair.value("sections").toList())
        for (const QVariant &b : s.toMap().value("blocks").toList())
            for (const QVariant &m : b.toMap().value("senses").toList()) {
                QString t = m.toMap().value("text").toString();
                static const QRegularExpression label(QStringLiteral("^\\([^)]*\\)\\s*"));
                t.remove(label);
                return t.size() > 60 ? t.left(58).section(u' ', 0, -2) + QStringLiteral(" …") : t;
            }
    return {};
}
}   // namespace

QVariantMap Engine::entryThree(const QString &word)
{
    const QString q = word.trimmed().simplified();
    QVariantMap out{{"query", q}, {"word", q}, {"found", false}, {"kind", QStringLiteral("zirah")}, {"three", true},
                    {"title", QStringLiteral("اردو · پښتو · English")}};
    if (q.isEmpty()) return out;
    QVariantList sections, strip;
    auto add = [&](const QVariantMap &pair) {
        if (!pair.value("found").toBool()) return;
        for (const QVariant &s : pair.value("sections").toList()) sections.append(s);
    };
    if (arabicScript(q)) {
        const QVariantMap ur = zirahPair(QStringLiteral("zirah-urd-eng"), q), ps = zirahPair(QStringLiteral("zirah-pus-eng"), q);
        const QVariantMap urps = zirahPair(QStringLiteral("zirah-urd-pus"), q), psur = zirahPair(QStringLiteral("zirah-pus-urd"), q);
        const bool inUrdu = ur.value("found").toBool(), inPashto = ps.value("found").toBool();
        add(ur);
        add(ps);
        add(urps);
        add(psur);
        // The strip: the word in all three languages
        // English: the first meaning's words, Urdu's then Pashto's, each once
        QVariantList english;
        QStringList seen;
        for (const QVariantMap *pair : {&ur, &ps}) {
            if (!pair->value("found").toBool()) continue;
            static const QRegularExpression split(QStringLiteral("\\s*[,;]\\s*"));
            for (const QString &w : firstMeaning(*pair).split(split, Qt::SkipEmptyParts)) {
                const QString t = w.trimmed();
                if (t.isEmpty() || t.endsWith(QStringLiteral("…")) || seen.contains(t, Qt::CaseInsensitive) || english.size() >= 4) continue;
                seen << t;
                english.append(QVariantMap{{"word", t}});
            }
        }
        if (!english.isEmpty()) strip.append(stripCard(QStringLiteral("eng"), english));
        auto self = [](const QVariantMap &pair) {
            const QVariantMap b = pair.value("sections").toList().value(0).toMap().value("blocks").toList().value(0).toMap();
            return QVariantList{QVariantMap{{"word", b.value("head")}, {"rom", b.value("rom")}}};
        };
        strip.append(stripCard(QStringLiteral("urd"), inUrdu ? self(ur) : matchesOf(psur, 3)));
        strip.append(stripCard(QStringLiteral("pus"), inPashto ? self(ps) : matchesOf(urps, 3)));
        out.insert("code", inUrdu ? QStringLiteral("urd") : QStringLiteral("pus"));
        const QVariantMap first = inUrdu ? ur : ps;
        out.insert("word", first.value("word", q));
        if (first.contains("shownFor")) out.insert("shownFor", first.value("shownFor"));
    } else {
        const QVariantMap eu = zirahPair(QStringLiteral("zirah-eng-urd"), q), ep = zirahPair(QStringLiteral("zirah-eng-pus"), q);
        add(eu);
        add(ep);
        QString meaning;
        const QVariantList cardSenses = card(q).value("senses").toList();
        if (!cardSenses.isEmpty()) meaning = cardSenses.first().toMap().value("text").toString();
        strip.append(stripCard(QStringLiteral("eng"), {QVariantMap{{"word", eu.value("word", q)}, {"gloss", meaning}}}));
        strip.append(stripCard(QStringLiteral("urd"), matchesOf(eu, 3)));
        strip.append(stripCard(QStringLiteral("pus"), matchesOf(ep, 3)));
        out.insert("code", QStringLiteral("eng"));
        out.insert("word", eu.value("found").toBool() ? eu.value("word") : ep.value("word", q));
    }
    out.insert("found", !sections.isEmpty());
    out.insert("sections", sections);
    out.insert("strip", sections.isEmpty() ? QVariantList() : strip);
    if (sections.isEmpty()) {
        QStringList near;
        for (const QVariant &v : listThree(q.left(qMax(2, int(q.size()) - 2)), 8)) {
            const QString w = v.toMap().value("word").toString();
            if (!near.contains(w)) near << w;
        }
        out.insert("suggestions", near);
    }
    return out;
}

// {found, word, title, source, blocks: [{head, pron, pos, lines: [text]}], suggestions}
QVariantMap Engine::entryIn(const QString &id, const QString &word)
{
    if (id == kThree) return entryThree(word);
    if (id.startsWith(QLatin1String("zirah-"))) return zirahPair(id, word.trimmed().simplified());
    QVariantMap out{{"query", word}, {"word", word}, {"found", false}};
    Dictd *d = freedict(id);
    if (!d) return out;
    const QStringList codes = id.section(u'-', -2).split(u'-');
    out.insert("title", languageName(codes.value(0)) + QStringLiteral(" → ") + languageName(codes.value(1)));
    out.insert("source", d->shortName());
    QVariantList blocks;
    static const QRegularExpression pron(QStringLiteral("/+([^/]+)/+"));
    static const QRegularExpression posTag(QStringLiteral("<([^>]+)>"));
    for (const QString &t : d->texts(word)) {
        QStringList lines = t.split(u'\n');
        const QString first = lines.isEmpty() ? QString() : lines.takeFirst();
        QStringList prons;
        for (auto it = pron.globalMatch(first); it.hasNext();) prons << it.next().captured(1).trimmed();
        const auto pm = posTag.match(first);
        QString head = first;
        head.remove(pron).remove(posTag);
        QStringList body;
        for (const QString &l : lines) {
            const QString s = l.trimmed();
            if (!s.isEmpty()) body << s;
        }
        blocks.append(QVariantMap{{"head", head.simplified()}, {"pron", prons.mid(0, 2).join(QStringLiteral(", "))},
                                  {"pos", pm.hasMatch() ? pm.captured(1) : QString()}, {"lines", body}});
    }
    out.insert("found", !blocks.isEmpty());
    out.insert("blocks", blocks);
    if (blocks.isEmpty()) {
        QStringList near;
        for (const QString &w : d->startingWith(word.left(qMax(2, int(word.size()) - 2)), 6)) near << w;
        out.insert("suggestions", near);
    }
    return out;
}

}   // namespace dict
