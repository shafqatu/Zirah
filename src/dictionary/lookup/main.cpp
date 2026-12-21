// zirah-dictionary-lookup: Zirah Dictionary's words without its window, for
// the shell's Look up card (Super+Shift+D, right-click › Look up) and for
// tests. Reads only the dictionaries on this computer; never goes online.
//
//   zirah-dictionary-lookup --card WORD     the card's JSON (first meanings, IPA when eSpeak NG is here)
//   zirah-dictionary-lookup --entry WORD    everything, as the app shows it (JSON)
//   zirah-dictionary-lookup --list PREFIX   the word list (JSON)
//   zirah-dictionary-lookup --in ID WORD    a word in a language dictionary (zirah-three: Urdu, Pashto and English)
//   zirah-dictionary-lookup --list-in ID PREFIX
//   zirah-dictionary-lookup --ipa WORD      how it's said, in IPA (eSpeak NG)
//   zirah-dictionary-lookup --say WORD      say it aloud (eSpeak NG)
//   zirah-dictionary-lookup --selftest      check the dictionaries and the reading of them
#include "engine.h"
#include "speech.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>

#include <cstdio>

namespace
{
void print(const QVariant &v)
{
    const QJsonDocument doc = v.typeId() == QMetaType::QVariantList ? QJsonDocument(QJsonArray::fromVariantList(v.toList()))
                                                                     : QJsonDocument(QJsonObject::fromVariantMap(v.toMap()));
    const QByteArray out = doc.toJson(QJsonDocument::Compact);
    std::fwrite(out.constData(), 1, size_t(out.size()), stdout);
    std::fputc('\n', stdout);
}

int failures = 0;
void check(bool ok, const char *what, const QString &detail = QString())
{
    std::printf("%s %s%s%s\n", ok ? "ok  " : "FAIL", what, detail.isEmpty() ? "" : ": ", qPrintable(detail));
    if (!ok) ++failures;
}

QStringList words(const QVariantList &list, const char *key = "word")
{
    QStringList out;
    for (const QVariant &v : list) out << v.toMap().value(QLatin1String(key)).toString();
    return out;
}

int selftest()
{
    dict::Engine e;
    check(e.hasWordNet(), "WordNet is here", dict::Engine::defaultRoot());
    check(e.hasGcide(), "GCIDE is here");
    if (!e.hasWordNet() || !e.hasGcide()) return 1;

    QElapsedTimer t;
    t.start();
    QVariantMap s = e.entry(QStringLiteral("steadfast"));
    check(s.value("found").toBool(), "steadfast is found", QString::number(t.elapsed()) + QStringLiteral(" ms"));
    const QVariantList groups = s.value("groups").toList();
    check(!groups.isEmpty() && groups.first().toMap().value("pos") == QLatin1String("adjective"), "steadfast is an adjective");
    check(s.value("similar").toStringList().contains(QStringLiteral("unwavering")), "similar: unwavering", s.value("similar").toStringList().join(u','));
    check(words(s.value("family").toList()).contains(QStringLiteral("steadfastness")), "family: steadfastness", words(s.value("family").toList()).join(u','));
    check(words(s.value("family").toList()).contains(QStringLiteral("steadfastly")), "family: steadfastly");
    check(s.value("syllables").toString() == QStringLiteral("stead·fast"), "syllables", s.value("syllables").toString());
    check(!s.value("webster").toList().isEmpty(), "Webster's has it");

    QVariantMap m = e.entry(QStringLiteral("mice"));
    check(m.value("word").toString() == QLatin1String("mouse") && m.value("shownFor") == QLatin1String("mice"), "mice → mouse", m.value("word").toString());
    check(e.entry(QStringLiteral("ran")).value("word") == QLatin1String("run"), "ran → run");
    check(e.entry(QStringLiteral("better")).value("groups").toList().size() >= 2, "better: adjective and more");
    check(e.entry(QStringLiteral("stopped")).value("word") == QLatin1String("stop"), "stopped → stop");

    const QVariantMap tn = e.entry(QStringLiteral("tenacious"));
    check(tn.value("syllables").toString() == QStringLiteral("te·na·cious"), "tenacious syllables", tn.value("syllables").toString());
    check(tn.value("origin").toString().contains(QStringLiteral("Latin")), "tenacious origin says Latin", tn.value("origin").toString());
    const QVariantList web = tn.value("webster").toList();
    check(!web.isEmpty() && web.first().toMap().value("senses").toList().size() >= 6, "Webster's six meanings of tenacious");

    const QVariantMap mouse = e.entry(QStringLiteral("mouse"));
    bool oldEnglish = false, letters = false;
    for (const QVariant &b : mouse.value("webster").toList()) {
        oldEnglish = oldEnglish || b.toMap().value("origin").toString().contains(QStringLiteral("Old English"));
        letters = letters || b.toMap().value("pronunciation").toString().contains(QStringLiteral("ou"));
    }
    check(oldEnglish, "mouse: from Old English");
    check(!mouse.value("webster").toList().isEmpty() && !QJsonDocument(QJsonArray::fromVariantList(mouse.value("webster").toList())).toJson().contains("[=u]"), "no GCIDE letter codes left");

    const QVariantMap vault = e.entry(QStringLiteral("vault"));
    QStringList posList;
    for (const QVariant &g : vault.value("groups").toList()) posList << g.toMap().value("pos").toString();
    check(posList == QStringList{QStringLiteral("noun"), QStringLiteral("verb")}, "vault: noun, verb", posList.join(u','));

    const QVariantMap hot = e.entry(QStringLiteral("hot"));
    check(hot.value("opposites").toStringList().contains(QStringLiteral("cold")), "hot ↔ cold", hot.value("opposites").toStringList().join(u','));

    const QVariantMap miss = e.entry(QStringLiteral("steadfsat"));
    check(!miss.value("found").toBool() && miss.value("suggestions").toStringList().contains(QStringLiteral("steadfast")), "steadfsat → did you mean steadfast",
          miss.value("suggestions").toStringList().join(u','));

    t.restart();
    const QStringList list = words(e.list(QStringLiteral("steadf"), 50));
    check(list.contains(QStringLiteral("steadfast")) && list.contains(QStringLiteral("steadfastly")) && list.contains(QStringLiteral("steadfastness")),
          "list steadf…", list.join(u',') + QStringLiteral(" (") + QString::number(t.elapsed()) + QStringLiteral(" ms)"));
    const QStringList two = words(e.list(QStringLiteral("ice cr"), 50));
    check(two.contains(QStringLiteral("ice cream")), "list of two-word names", two.mid(0, 5).join(u','));
    check(words(e.list(QStringLiteral("abaci"), 20)).contains(QStringLiteral("abacinate")), "a word only Webster's has (abacinate)");

    const QVariantMap c = e.card(QStringLiteral("tenacious"));
    check(c.value("found").toBool() && !c.value("senses").toList().isEmpty(), "the card", c.value("senses").toList().value(0).toMap().value("text").toString());

    const QVariantList langs = e.languages();
    for (const QVariant &l : langs) {
        const QString id = l.toMap().value("id").toString();
        const QVariantList some = e.listIn(id, QStringLiteral("ho"), 5);
        check(!some.isEmpty(), qPrintable(QStringLiteral("language ") + id), words(some).join(u','));
        if (!some.isEmpty()) check(e.entryIn(id, words(some).first()).value("found").toBool(), qPrintable(QStringLiteral("entry in ") + id));
    }

    // Zirah's Urdu, Pashto and English (in the image unless it's a small test machine)
    if (!langs.isEmpty() && langs.first().toMap().value("three").toBool()) {
        auto cards = [](const QVariantMap &m) {
            QStringList out;
            for (const QVariant &c : m.value("strip").toList()) {
                QStringList ws = words(c.toMap().value("words").toList());
                out << c.toMap().value("code").toString() + QStringLiteral("=") + ws.join(u'/');
            }
            return out.join(QStringLiteral("  "));
        };
        t.restart();
        const QVariantMap water = e.entryThree(QStringLiteral("پانی"));
        check(water.value("found").toBool() && water.value("code") == QLatin1String("urd"), "پانی is Urdu", QString::number(t.elapsed()) + QStringLiteral(" ms"));
        check(cards(water).contains(QStringLiteral("water")) && cards(water).contains(QStringLiteral("اوبه")), "پانی: water, اوبه", cards(water));
        const QVariantMap en = e.entryThree(QStringLiteral("water"));
        check(cards(en).contains(QStringLiteral("پانی")) && cards(en).contains(QStringLiteral("اوبه")), "water: پانی, اوبه", cards(en));
        check(e.entryThree(QStringLiteral("كتاب")).value("found").toBool(), "Arabic kaf and yeh find کتاب");
        check(e.entryThree(QStringLiteral("کِتاب")).value("found").toBool(), "vowel marks are left out (کِتاب)");
        const QVariantMap kor = e.entryThree(QStringLiteral("کور"));
        check(kor.value("found").toBool() && cards(kor).contains(QStringLiteral("گھر")), "کور (Pashto house): گھر", cards(kor));
        const QVariantMap form = e.entryThree(QStringLiteral("کتابیں"));
        check(form.value("found").toBool() && form.value("word") == QStringLiteral("کتاب") && form.value("shownFor") == QStringLiteral("کتابیں"),
              "کتابیں → کتاب", form.value("word").toString());
        const QStringList ur = words(e.listThree(QStringLiteral("پان"), 30));
        check(ur.contains(QStringLiteral("پانی")) && ur.contains(QStringLiteral("پانچ")), "list پان…", ur.mid(0, 8).join(u','));
        const QVariantMap card = e.card(QStringLiteral("دوست"));
        check(card.value("found").toBool() && !card.value("senses").toList().isEmpty(), "card for دوست",
              card.value("senses").toList().value(0).toMap().value("text").toString());
    }

    std::printf("%d failed\n", failures);
    return failures ? 1 : 0;
}
}   // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    const QStringList args = app.arguments().mid(1);
    const QString cmd = args.value(0), arg = args.mid(1).join(u' ').left(120);
    if ((cmd == QLatin1String("--in") || cmd == QLatin1String("--list-in")) && args.size() >= 3) {
        dict::Engine e;
        const QString word = args.mid(2).join(u' ').left(120);
        if (cmd == QLatin1String("--in")) print(e.entryIn(args[1], word));
        else print(e.listIn(args[1], word, 200));
        return 0;
    }
    if (cmd == QLatin1String("--selftest")) return selftest();
    if (cmd.isEmpty() || (arg.isEmpty() && cmd != QLatin1String("--list"))) {
        std::fprintf(stderr, "usage: zirah-dictionary-lookup --card|--entry|--list|--ipa|--say WORD, or --selftest\n");
        return 2;
    }
    if (cmd == QLatin1String("--say")) return dict::Speech::say(arg) ? 0 : 1;
    if (cmd == QLatin1String("--ipa")) {
        const QString ipa = dict::Speech::ipa(arg);
        std::printf("%s\n", qPrintable(ipa));
        return ipa.isEmpty() ? 1 : 0;
    }
    dict::Engine e;
    if (cmd == QLatin1String("--list")) { print(e.list(arg, 200)); return 0; }
    if (cmd == QLatin1String("--entry")) { print(e.entry(arg)); return 0; }
    if (cmd == QLatin1String("--card")) {
        QVariantMap c = e.card(arg);
        if (c.value("found").toBool()) c.insert("ipa", dict::Speech::ipa(c.value("word").toString()));
        c.insert("speech", dict::Speech::available());
        print(c);
        return 0;
    }
    std::fprintf(stderr, "zirah-dictionary-lookup: unknown %s\n", qPrintable(cmd));
    return 2;
}
