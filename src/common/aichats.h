#pragma once
// Whole chats in the person's AI history (Zirah 0.9.6, the chat window:
// canvas boards AIWindow and AIWindowMore). Pure helpers: AiHistory
// (aihistory.cpp) keeps the chats, and zirah-ask-tests checks these.
//
// A chat, opened: {id, title, created, t, starred, project, options: {style,
// think, creativity, answerIn}, turns: [{q, at, files: [{name, kind, size,
// info, how, text}], shown, versions: [{answer, thinking, thinkMs, model,
// modelName, ms, suggestions[], used, did[], stopped, status, why}]}]}
//
// Answers kept one by one (before 0.9.6, and by the professor's card in the
// top bar) open as chats of one turn.
#include <QDateTime>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

namespace aichats
{
// The chat window's "Keep chats for": a day, a week, a month, or until the
// person deletes them (-1); Control Panel's "not kept" is 0
constexpr int kUntilDeleted = -1;

/** When an entry goes by itself (0: never): starred chats and chats in a project stay until deleted */
inline qint64 deletesAt(qint64 t, int keepDays, bool keep)
{
    if (keep || keepDays < 0) return 0;
    return t + qint64(qMax(keepDays, 0)) * 86400;
}

/** Does an index entry go now? */
inline bool goesNow(const QVariantMap &e, int keepDays, qint64 now)
{
    if (e.value(QStringLiteral("keep")).toBool()) return false;
    if (keepDays == 0) return true;
    const qint64 at = e.value(QStringLiteral("deletesAt")).toLongLong();
    return at > 0 && at <= now;
}

/** A name from the first question: its first words, at most about 48 characters */
inline QString titleFrom(const QString &question)
{
    QString q = question.simplified();
    if (q.size() <= 48) return q;
    q = q.left(48);
    const qsizetype space = q.lastIndexOf(QLatin1Char(' '));
    return (space > 20 ? q.left(space) : q).trimmed() + QStringLiteral("…");
}

/** An answer kept on its own, as a chat of one turn */
inline QVariantMap chatFromAnswer(const QVariantMap &e)
{
    QVariantList files;
    for (const QVariant &v : e.value(QStringLiteral("handed")).toList()) {
        const QVariantMap h = v.toMap();
        files.append(QVariantMap{{"name", h.value(QStringLiteral("label"))}, {"kind", h.value(QStringLiteral("kind")).toString() == QLatin1String("file") ? QStringLiteral("text") : QStringLiteral("selection")},
                                 {"size", h.value(QStringLiteral("size"))}, {"text", h.value(QStringLiteral("text"))}, {"how", QStringLiteral("whole")}});
    }
    const QVariantMap version{{"answer", e.value(QStringLiteral("answer"))}, {"model", e.value(QStringLiteral("model"))},
                              {"modelName", e.value(QStringLiteral("modelName"))}, {"ms", e.value(QStringLiteral("ms"))},
                              {"suggestions", e.value(QStringLiteral("suggestions"))}, {"used", e.value(QStringLiteral("used"))}};
    const QString q = e.value(QStringLiteral("question")).toString();
    const qint64 t = e.value(QStringLiteral("t")).toLongLong();
    return {{"id", e.value(QStringLiteral("id"))}, {"title", titleFrom(q)}, {"created", t}, {"t", t}, {"starred", false}, {"project", QString()},
            {"source", e.value(QStringLiteral("source"))}, {"single", true},
            {"turns", QVariantList{QVariantMap{{"q", q}, {"at", t}, {"files", files}, {"shown", 0}, {"versions", QVariantList{version}}}}}};
}

/** The words of a chat, for search: its name, questions and the answers shown */
inline QString wordsOf(const QVariantMap &chat)
{
    QStringList w{chat.value(QStringLiteral("title")).toString()};
    for (const QVariant &v : chat.value(QStringLiteral("turns")).toList()) {
        const QVariantMap t = v.toMap();
        w << t.value(QStringLiteral("q")).toString();
        const QVariantList versions = t.value(QStringLiteral("versions")).toList();
        const int shown = qBound(0, t.value(QStringLiteral("shown")).toInt(), qMax(0, int(versions.size()) - 1));
        if (!versions.isEmpty()) w << versions.at(shown).toMap().value(QStringLiteral("answer")).toString();
    }
    return w.join(QLatin1Char('\n'));
}

/** A line of text around the first place the words are found, at most about room characters ("" if not found) */
inline QString snippetAround(const QString &text, const QString &words, int room = 90)
{
    const QString flat = text.simplified();
    const qsizetype at = flat.indexOf(words.simplified(), 0, Qt::CaseInsensitive);
    if (at < 0 || words.trimmed().isEmpty()) return {};
    qsizetype from = qMax(qsizetype(0), at - room / 3);
    if (from > 0) {
        const qsizetype space = flat.indexOf(QLatin1Char(' '), from);
        if (space >= 0 && space < at) from = space + 1;
    }
    QString out = flat.mid(from, room);
    if (from + room < flat.size()) out = out.section(QLatin1Char(' '), 0, -2) + QStringLiteral("…");
    return (from > 0 ? QStringLiteral("…") : QString()) + out;
}

/** What the sidebar and the Chats page show of a chat (no answers' words beyond a line) */
inline QVariantMap summary(const QVariantMap &chat)
{
    const QVariantList turns = chat.value(QStringLiteral("turns")).toList();
    QString first, line;
    if (!turns.isEmpty()) {
        first = turns.first().toMap().value(QStringLiteral("q")).toString();
        const QVariantList versions = turns.last().toMap().value(QStringLiteral("versions")).toList();
        line = versions.isEmpty() ? first : versions.last().toMap().value(QStringLiteral("answer")).toString();
    }
    QString title = chat.value(QStringLiteral("title")).toString().trimmed();
    if (title.isEmpty()) title = titleFrom(first);
    return {{"id", chat.value(QStringLiteral("id"))}, {"title", title}, {"t", chat.value(QStringLiteral("t"))},
            {"created", chat.value(QStringLiteral("created"))}, {"starred", chat.value(QStringLiteral("starred")).toBool()},
            {"project", chat.value(QStringLiteral("project")).toString()}, {"turns", int(turns.size())},
            {"line", line.simplified().left(140)}};
}

/** The day group a chat goes under in the sidebar: today, yesterday, week, month (this month), or "yyyy-MM" */
inline QString groupOf(qint64 t, const QDate &today)
{
    const QDate d = QDateTime::fromSecsSinceEpoch(t).date();
    if (d >= today) return QStringLiteral("today");
    if (d == today.addDays(-1)) return QStringLiteral("yesterday");
    if (d > today.addDays(-7)) return QStringLiteral("week");
    if (d.year() == today.year() && d.month() == today.month()) return QStringLiteral("month");
    return d.toString(QStringLiteral("yyyy-MM"));
}
}
