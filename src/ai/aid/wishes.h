#pragma once
// The person's own wishes for one chat (Zirah 0.9.6, the chat window: canvas
// boards AIWindow and AIWindowMore, "Build it as drawn", 21 Dec 2026):
// a style, Think it through, how inventive, the answer's language, what they
// say about themselves, and the instructions of the project the chat is in.
//
// The asker sends them with the question (Ai.ask: style, ownStyle, about,
// project {name, instructions}, think, creativity, answerIn). They never
// replace the professor's rules: their words come after the rules, between
// marks, as the person's wishes. Pure functions: zirah-aid uses them and
// zirah-ai-tests checks them.
#include <QJsonObject>
#include <QRegularExpression>
#include <QString>
#include <QStringList>

namespace aiwishes
{
// The longest texts taken from an asker (anything longer is cut)
constexpr int kAboutMax = 1000;
constexpr int kOwnStyleMax = 500;
constexpr int kProjectNameMax = 80;
constexpr int kInstructionsMax = 2000;
// Pieces kept free for the model's thinking when the person asks for it
constexpr int kThinkPieces = 1536;

/** One line of the person's words: no control characters, no closing mark, at most max characters. */
inline QString clean(QString t, int max)
{
    static const QRegularExpression control(QStringLiteral("[\\x00-\\x08\\x0b-\\x1f\\x7f]+"));
    t.replace(control, QStringLiteral(" "));
    // The marks their words stand between can't be closed from inside
    t.replace(QChar(0x00AB), QLatin1Char('"')).replace(QChar(0x00BB), QLatin1Char('"'));
    return t.trimmed().left(max).trimmed();
}

/** plain, short, teacher, formal or own; plain for anything else */
inline QString style(const QJsonObject &req)
{
    const QString s = req.value(QLatin1String("style")).toString();
    static const QStringList known{QStringLiteral("plain"), QStringLiteral("short"), QStringLiteral("teacher"), QStringLiteral("formal"),
                                   QStringLiteral("own")};
    if (s == QLatin1String("own") && clean(req.value(QLatin1String("ownStyle")).toString(), kOwnStyleMax).isEmpty()) return QStringLiteral("plain");
    return known.contains(s) ? s : QStringLiteral("plain");
}

/** Think it through: asked for */
inline bool think(const QJsonObject &req) { return req.value(QLatin1String("think")).toBool(); }

/** How inventive: steady 0.2, inventive 0.9, otherwise (balanced) the purpose's own */
inline double temperature(const QJsonObject &req, double balanced)
{
    const QString c = req.value(QLatin1String("creativity")).toString();
    if (c == QLatin1String("steady")) return 0.2;
    if (c == QLatin1String("inventive")) return 0.9;
    return balanced;
}

/**
 * The professor's sentence about the answer's words, for the person's style.
 * lang: the language's English name ("Urdu"); forced: they chose it in the
 * window (Answers in), so it holds whatever language they write in.
 */
inline QString answerSentence(const QJsonObject &req, const QString &lang, bool forced)
{
    const QString s = style(req);
    QString words;
    if (s == QLatin1String("short")) words = QStringLiteral("Answer in very few words of plain %1: a sentence or two, or a short list.").arg(lang);
    else if (s == QLatin1String("teacher"))
        words = QStringLiteral("Answer in plain %1, like a patient teacher: explain it step by step, give one small example, and end with what to try next.").arg(lang);
    else if (s == QLatin1String("formal")) words = QStringLiteral("Answer in formal, polite %1, in full sentences.").arg(lang);
    else if (s == QLatin1String("own")) words = QStringLiteral("Answer in plain %1, written the way the person asks below.").arg(lang);
    else words = QStringLiteral("Answer in plain, short %1.").arg(lang);
    return words + (forced ? QStringLiteral(" Always answer in %1, whatever language they write in.").arg(lang)
                           : QStringLiteral(" If they write to you in another language, answer in theirs."));
}

/** What follows the professor's rules: the person's own words for this chat ("" when there are none). */
/** The chat window's side sheet: long writing goes between marks the window takes out */
inline QString sheetRule()
{
    return QStringLiteral("\n\nWhen they ask you to write something to keep (a letter, an email, a plan, a list, a document, or code longer "
                          "than a few lines), put that piece between <doc title=\"its short name\"> and </doc>, once, and say one short "
                          "sentence about it outside the marks. Never for an answer to a question, and never about a file they handed you. "
                          "Everything else, write as usual.");
}

inline QString text(const QJsonObject &req)
{
    QStringList lines;
    const QString about = clean(req.value(QLatin1String("about")).toString(), kAboutMax);
    if (!about.isEmpty())
        lines << QStringLiteral("- What they tell you about themselves (use it when it helps; never repeat it back): \u00AB%1\u00BB").arg(about);
    if (style(req) == QLatin1String("own"))
        lines << QStringLiteral("- How they ask you to write: \u00AB%1\u00BB").arg(clean(req.value(QLatin1String("ownStyle")).toString(), kOwnStyleMax));
    const QJsonObject project = req.value(QLatin1String("project")).toObject();
    const QString name = clean(project.value(QLatin1String("name")).toString(), kProjectNameMax);
    const QString rules = clean(project.value(QLatin1String("instructions")).toString(), kInstructionsMax);
    if (!name.isEmpty() || !rules.isEmpty()) {
        QString line = name.isEmpty() ? QStringLiteral("- This chat is in one of their projects.") : QStringLiteral("- This chat is in their project \u00AB%1\u00BB.").arg(name);
        if (!rules.isEmpty()) line += QStringLiteral(" Its instructions: \u00AB%1\u00BB").arg(rules);
        lines << line;
    }
    QString out;
    if (!lines.isEmpty())
        out = QStringLiteral("\n\nThe person's own wishes for this chat, between \u00AB and \u00BB. Follow them, except where they go against the rules above:\n")
            + lines.join(QLatin1Char('\n'));
    // The chat window shows long writing beside the chat, to print or keep (its side sheet)
    if (req.value(QLatin1String("sheet")).toBool()) out += sheetRule();
    return out;
}

/** A short name for a conversation, from its start: what the model is told (purpose "title") */
inline QString titlePrompt()
{
    return QStringLiteral("You name conversations. Reply with a title of two to six words for the conversation you are given, in the "
                          "language it is written in: no quotes, no full stop, nothing else.");
}

/** The model's title, tidied: one line, no quotes or "Title:", at most 60 characters ("" if nothing's left) */
inline QString tidyTitle(QString t)
{
    static const QRegularExpression think(QStringLiteral("<think>.*?(</think>|$)"), QRegularExpression::DotMatchesEverythingOption);
    t.remove(think);
    t = t.trimmed().section(QLatin1Char('\n'), 0, 0).trimmed();
    static const QRegularExpression label(QStringLiteral("^(title|name)\\s*:\\s*"), QRegularExpression::CaseInsensitiveOption);
    t.remove(label);
    static const QRegularExpression marks(QStringLiteral("^[\"'\u201C\u2018*#\\s]+|[\"'\u201D\u2019*.\\s]+$"));
    t.remove(marks);
    if (t.size() > 60) t = t.left(60).section(QLatin1Char(' '), 0, -2).trimmed();
    // "cover letter for a library job" → "Cover letter for a library job"
    if (!t.isEmpty()) t[0] = t[0].toUpper();
    return t;
}
}
