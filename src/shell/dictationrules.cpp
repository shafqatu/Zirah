// SPDX-License-Identifier: GPL-3.0-or-later
#include "dictationrules.h"

#include <QCoreApplication>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace Dictation {

const QList<Rule> &rules()
{
    // What a person says, in English; translators write their language's
    // (Translations: src/language/translations/<language>/shell.json)
    static const QList<Rule> list{
        {"newline", QT_TRANSLATE_NOOP3("VoiceTyping", "new line|next line",
                                       "Voice typing: what someone says to start a new line. The ways to say it in your language, lower case, with | between them (no spaces around |).")},
        {"paragraph", QT_TRANSLATE_NOOP3("VoiceTyping", "new paragraph|next paragraph",
                                         "Voice typing: what someone says to start a new paragraph. The ways to say it, with | between them.")},
        {"period", QT_TRANSLATE_NOOP3("VoiceTyping", "full stop|period",
                                      "Voice typing: what someone says to type a full stop (.). The ways to say it, with | between them.")},
        {"comma", QT_TRANSLATE_NOOP3("VoiceTyping", "comma",
                                     "Voice typing: what someone says to type a comma (,). The ways to say it, with | between them.")},
        {"question", QT_TRANSLATE_NOOP3("VoiceTyping", "question mark",
                                        "Voice typing: what someone says to type a question mark (?). The ways to say it, with | between them.")},
        {"scratch", QT_TRANSLATE_NOOP3("VoiceTyping", "scratch that|delete that",
                                       "Voice typing: what someone says to take the last sentence away again. The ways to say it, with | between them.")},
        {"shorter", QT_TRANSLATE_NOOP3("VoiceTyping", "make it shorter|shorter please",
                                       "Voice typing (Tidied): what someone says to have the professor make what they said shorter. The ways to say it, with | between them.")},
        {"polite", QT_TRANSLATE_NOOP3("VoiceTyping", "more polite|make it more polite",
                                      "Voice typing (Tidied): what someone says to have the professor make what they said more polite. The ways to say it, with | between them.")},
        {"list", QT_TRANSLATE_NOOP3("VoiceTyping", "as a list|make it a list",
                                    "Voice typing (Tidied): what someone says to have the professor write what they said as a list. The ways to say it, with | between them.")},
        {"fillers", QT_TRANSLATE_NOOP3("VoiceTyping", "um|umm|uh|uhh|erm|er|hmm|mm|ah",
                                       "Voice typing: the filler sounds people make while thinking, which are never typed. Your language's, with | between them.")},
        {"doubles", QT_TRANSLATE_NOOP3("VoiceTyping", "that that|had had",
                                       "Voice typing: a word said twice in a row is typed once, except these pairs, which are right twice. Your language's, with | between them; write - if your language has none.")},
    };
    return list;
}

namespace {

QString plainWord(const QString &w)
{
    qsizetype a = 0, b = w.size();
    while (a < b && (w.at(a).isPunct() || w.at(a).isSymbol())) ++a;
    while (b > a && (w.at(b - 1).isPunct() || w.at(b - 1).isSymbol())) --b;
    return w.mid(a, b - a).toLower();
}

QStringList plainWords(const QString &phrase)
{
    QStringList out;
    for (const QString &w : phrase.split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
        const QString p = plainWord(w);
        if (!p.isEmpty()) out << p;
    }
    return out;
}

QString ruleText(const Words &words, const char *id)
{
    for (const Rule &r : rules())
        if (qstrcmp(r.id, id) == 0) return words ? words(r.text.source, r.text.comment) : QString();
    return {};
}

QList<QStringList> forms(const Words &words, const char *id)
{
    QList<QStringList> out;
    for (const QString &alt : ruleText(words, id).split(QLatin1Char('|'), Qt::SkipEmptyParts)) {
        const QStringList w = plainWords(alt);
        if (!w.isEmpty()) out << w;
    }
    return out;
}

const QString kSentenceEnds = QStringLiteral(".?!\u2026\u3002\uFF1F\uFF01\u061F\u06D4\u0964");

bool endsSentence(const QString &s)
{
    for (qsizetype i = s.size() - 1; i >= 0; --i) {
        const QChar c = s.at(i);
        if (c == QLatin1Char('\n')) return true;
        if (c.isSpace()) continue;
        return kSentenceEnds.contains(c);
    }
    return true;   // nothing before: a sentence starts
}

void chopSpaces(QString &s)
{
    while (!s.isEmpty() && s.back() == QLatin1Char(' ')) s.chop(1);
}

void chopMarks(QString &s, const QString &marks)
{
    chopSpaces(s);
    while (!s.isEmpty() && marks.contains(s.back())) s.chop(1);
}

QString capitalised(const QString &w)
{
    if (w.isEmpty() || !w.at(0).isLower()) return w;
    return w.at(0).toUpper() + w.mid(1);
}

void scratchLastSentence(QString &all)
{
    while (!all.isEmpty() && all.back().isSpace()) all.chop(1);
    while (!all.isEmpty() && kSentenceEnds.contains(all.back())) all.chop(1);
    qsizetype k = all.size() - 1;
    while (k >= 0 && !kSentenceEnds.contains(all.at(k)) && all.at(k) != QLatin1Char('\n')) --k;
    all.truncate(k + 1);
}

bool allDigits(const QString &w)
{
    return !w.isEmpty() && std::all_of(w.cbegin(), w.cend(), [](QChar c) { return c.isDigit(); });
}

}   // namespace

Step apply(const QString &before, const QString &heard, Mode mode, bool terminal, const Words &words)
{
    Step step;
    QString all = before;
    const QStringList said = heard.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    const auto addWord = [&](QString w, bool cap) {
        if (cap) w = capitalised(w);
        if (!all.isEmpty() && !all.back().isSpace()) all += QLatin1Char(' ');
        all += w;
    };

    if (mode == Mode::AsHeard) {
        for (const QString &w : said) addWord(w, false);
        if (terminal) all.replace(QLatin1Char('\n'), QLatin1Char(' '));
        step.text = all;
        return step;
    }

    struct Command {
        QString kind;
        QList<QStringList> forms;
    };
    QList<Command> commands;
    for (const char *id : {"newline", "paragraph", "period", "comma", "question", "scratch"})
        commands.append({QString::fromLatin1(id), forms(words, id)});
    if (mode == Mode::Tidied)
        for (const char *id : {"shorter", "polite", "list"}) commands.append({QString::fromLatin1(id), forms(words, id)});
    QSet<QString> fillers;
    for (const QStringList &f : forms(words, "fillers"))
        if (f.size() == 1) fillers.insert(f.first());
    QSet<QString> doubles;
    for (const QStringList &f : forms(words, "doubles"))
        if (f.size() == 2) doubles.insert(f.join(QLatin1Char(' ')));

    bool capNext = false;
    QString lastPlain;
    for (qsizetype i = 0; i < said.size();) {
        // A command: the longest that matches here
        qsizetype best = 0;
        QString kind;
        for (const Command &c : std::as_const(commands)) {
            for (const QStringList &f : c.forms) {
                const qsizetype n = f.size();
                if (n <= best || i + n > said.size()) continue;
                bool same = true;
                for (qsizetype k = 0; k < n && same; ++k) same = plainWord(said.at(i + k)) == f.at(k);
                if (same) { best = n; kind = c.kind; }
            }
        }
        if (best > 0) {
            if (kind == QLatin1String("period") || kind == QLatin1String("comma") || kind == QLatin1String("question")) {
                // Whisper's own mark before it gives way ("world, full stop." → "world.")
                chopMarks(all, QStringLiteral(",.;:!?\u2026"));
                if (!all.isEmpty() && !all.back().isSpace())
                    all += kind == QLatin1String("period") ? QLatin1Char('.') : kind == QLatin1String("comma") ? QLatin1Char(',') : QLatin1Char('?');
                capNext = kind != QLatin1String("comma");
            } else if (kind == QLatin1String("newline") || kind == QLatin1String("paragraph")) {
                // Never in a terminal: a new line there is Enter
                if (!terminal) {
                    chopMarks(all, QStringLiteral(",;:"));
                    all += kind == QLatin1String("newline") ? QStringLiteral("\n") : QStringLiteral("\n\n");
                    capNext = true;
                }
            } else if (kind == QLatin1String("scratch")) {
                scratchLastSentence(all);
                capNext = endsSentence(all);
            } else {
                step.request = kind;
            }
            lastPlain.clear();
            i += best;
            continue;
        }

        const QString w = said.at(i);
        const QString p = plainWord(w);
        ++i;
        if (!p.isEmpty() && fillers.contains(p)) {
            // "Um, so we…": the next word starts the sentence the filler started
            if (w.at(0).isUpper() && endsSentence(all)) capNext = true;
            // "I went, uh, to": the comma before it goes too
            if (w.endsWith(QLatin1Char(',')) && all.endsWith(QLatin1Char(','))) all.chop(1);
            continue;
        }
        if (!p.isEmpty() && p == lastPlain && !doubles.contains(lastPlain + QLatin1Char(' ') + p) && !allDigits(p)) {
            // Said twice: once is typed, with the second one's mark
            const QChar end = w.back();
            if ((end.isPunct()) && !all.isEmpty() && !all.back().isPunct()) all += end;
            continue;
        }
        addWord(w, capNext);
        capNext = false;
        lastPlain = p;
    }
    if (terminal) all.replace(QLatin1Char('\n'), QLatin1Char(' '));
    step.text = all;
    return step;
}

int countWords(const QString &text)
{
    int n = 0;
    for (const QString &w : text.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts))
        if (std::any_of(w.cbegin(), w.cend(), [](QChar c) { return c.isLetterOrNumber(); })) ++n;
    return n;
}

}   // namespace Dictation
