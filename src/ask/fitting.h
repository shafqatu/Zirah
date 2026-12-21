#pragma once
// What the professor reads of the files handed over for one question (the
// chat window, canvas board AIWindow "Files"; a project's files too, board
// AIWindowMore "Projects": "What the professor reads for each question").
// The model reads about 16,000 letters at once besides the conversation:
// files that fit go in whole; a file too long for its share gives only its
// parts that share the most words with the question, in their own order
// ("Parts that match"). Pure functions: AskApp uses them, zirah-ask-tests
// checks them.
#include <QList>
#include <QRegularExpression>
#include <QSet>
#include <QString>
#include <QStringList>

#include <algorithm>

namespace fitting
{
struct File
{
    QString name;
    QStringList parts;     // a PDF's pages, a deck's slides, a book's chapters; one part for the rest
    QString partWord;      // "page", "slide"… : each part's place is said ("[page 3]") when there are several
};

struct Fit
{
    QString how;           // whole | parts | none (no room left)
    QString text;          // what goes to the model
    int chars = 0;         // its length
    int total = 0;         // the whole file's length
};

// The marks between parts left out
inline QString gap() { return QStringLiteral("\n[…]\n"); }

/** A text's words that say what it's about: lower case, letters and digits, three or more (two in scripts without spaces' short words) */
inline QSet<QString> words(const QString &text)
{
    static const QSet<QString> common{
        QStringLiteral("the"), QStringLiteral("and"), QStringLiteral("for"), QStringLiteral("are"), QStringLiteral("but"), QStringLiteral("not"),
        QStringLiteral("you"), QStringLiteral("your"), QStringLiteral("with"), QStringLiteral("this"), QStringLiteral("that"), QStringLiteral("these"),
        QStringLiteral("those"), QStringLiteral("what"), QStringLiteral("which"), QStringLiteral("where"), QStringLiteral("when"), QStringLiteral("who"),
        QStringLiteral("how"), QStringLiteral("why"), QStringLiteral("can"), QStringLiteral("could"), QStringLiteral("should"), QStringLiteral("would"),
        QStringLiteral("does"), QStringLiteral("did"), QStringLiteral("has"), QStringLiteral("have"), QStringLiteral("had"), QStringLiteral("was"),
        QStringLiteral("were"), QStringLiteral("will"), QStringLiteral("from"), QStringLiteral("into"), QStringLiteral("about"), QStringLiteral("there"),
        QStringLiteral("their"), QStringLiteral("them"), QStringLiteral("they"), QStringLiteral("then"), QStringLiteral("than"), QStringLiteral("all"),
        QStringLiteral("any"), QStringLiteral("each"), QStringLiteral("some"), QStringLiteral("its"), QStringLiteral("it's"), QStringLiteral("our"),
        QStringLiteral("out"), QStringLiteral("let"), QStringLiteral("me"), QStringLiteral("please"), QStringLiteral("tell"), QStringLiteral("file"),
        QStringLiteral("files"), QStringLiteral("say"), QStringLiteral("says"), QStringLiteral("said")};
    static const QRegularExpression split(QStringLiteral("[^\\p{L}\\p{N}']+"));
    QSet<QString> out;
    for (QString w : text.toLower().split(split, Qt::SkipEmptyParts)) {
        while (w.endsWith(QLatin1Char('\''))) w.chop(1);
        if (w.startsWith(QLatin1Char('\''))) w.remove(0, 1);
        const bool latin = !w.isEmpty() && w.at(0).unicode() < 0x250;
        if (w.size() < (latin ? 3 : 2) || common.contains(w)) continue;
        // "seeds" and "seed", "planting" and "plant": a rough stem for English
        if (latin && w.size() > 4 && w.endsWith(QLatin1Char('s')) && !w.endsWith(QLatin1String("ss"))) w.chop(1);
        if (latin && w.size() > 6 && w.endsWith(QLatin1String("ing"))) w.chop(3);
        out.insert(w);
    }
    return out;
}

/** A file's text whole: its parts, each said where it is when there are several */
inline QString wholeText(const File &f)
{
    if (f.parts.size() <= 1 || f.partWord.isEmpty()) return f.parts.join(QStringLiteral("\n\n")).trimmed();
    QStringList out;
    for (int i = 0; i < f.parts.size(); ++i)
        if (!f.parts.at(i).trimmed().isEmpty()) out << QStringLiteral("[%1 %2]\n%3").arg(f.partWord).arg(i + 1).arg(f.parts.at(i).trimmed());
    return out.join(QStringLiteral("\n\n"));
}

struct Piece
{
    int order = 0;
    QString text;
    double score = 0;
};

/** A file cut into pieces of about 300–900 letters, at blank lines, then at sentence ends */
inline QList<Piece> pieces(const File &f)
{
    static const QRegularExpression para(QStringLiteral("\\n\\s*\\n"));
    static const QRegularExpression sentenceEnd(QStringLiteral("[.!?\u06D4\u3002]\\s"));
    QList<Piece> out;
    int order = 0;
    for (int p = 0; p < f.parts.size(); ++p) {
        const QString where = f.parts.size() > 1 && !f.partWord.isEmpty() ? QStringLiteral("[%1 %2] ").arg(f.partWord).arg(p + 1) : QString();
        QString cur;
        auto flush = [&] {
            if (!cur.trimmed().isEmpty()) out.append({order++, where + cur.trimmed(), 0});
            cur.clear();
        };
        for (QString block : f.parts.at(p).split(para, Qt::SkipEmptyParts)) {
            block = block.trimmed();
            while (block.size() > 900) {
                // At a sentence's end before 900, else at a space, else just there
                qsizetype cut = -1;
                for (auto it = sentenceEnd.globalMatch(block.left(900)); it.hasNext();) cut = it.next().capturedEnd();
                if (cut < 300) cut = block.left(900).lastIndexOf(QLatin1Char(' '));
                if (cut < 300) cut = 900;
                if (!cur.isEmpty()) flush();
                cur = block.left(cut);
                flush();
                block = block.mid(cut).trimmed();
            }
            if (cur.size() + block.size() > 900) flush();
            cur += (cur.isEmpty() ? QString() : QStringLiteral("\n\n")) + block;
            if (cur.size() >= 300) flush();
        }
        flush();
    }
    return out;
}

/** The parts of one file that share the most words with the question, in their own order, within room letters */
inline QString matching(const File &f, const QSet<QString> &asked, int room)
{
    QList<Piece> list = pieces(f);
    if (list.isEmpty() || room <= 0) return {};
    bool any = false;
    for (Piece &p : list) {
        const QSet<QString> has = words(p.text);
        for (const QString &w : asked) p.score += has.contains(w) ? 1 : 0;
        any = any || p.score > 0;
        // The start says what the file is (a title, who it's from)
        if (p.order == 0) p.score += 0.5;
    }
    // Nothing in common: its start, as much as fits
    QList<Piece> byScore = list;
    if (any)
        std::stable_sort(byScore.begin(), byScore.end(), [](const Piece &a, const Piece &b) { return a.score > b.score; });
    QList<Piece> chosen;
    int used = 0;
    for (const Piece &p : std::as_const(byScore)) {
        if (any && p.score <= 0) break;
        const int cost = int(p.text.size()) + int(gap().size());
        if (used + cost > room) {
            if (!any) break;     // the start: in one piece, nothing skipped
            continue;
        }
        chosen.append(p);
        used += cost;
    }
    std::sort(chosen.begin(), chosen.end(), [](const Piece &a, const Piece &b) { return a.order < b.order; });
    QStringList out;
    int last = -1;
    for (const Piece &p : std::as_const(chosen)) {
        if (last >= 0 && p.order != last + 1) out << QStringLiteral("[…]");
        else if (last < 0 && p.order > 0) out << QStringLiteral("[…]");
        out << p.text;
        last = p.order;
    }
    if (!chosen.isEmpty() && last < list.last().order) out << QStringLiteral("[…]");
    return out.join(QStringLiteral("\n\n"));
}

/**
 * What goes to the model from each file, within room letters for them all:
 * the shorter ones whole while they fit their share, the rest their parts
 * that match the question, sharing what's left equally.
 */
inline QList<Fit> fit(const QList<File> &files, const QString &question, int room)
{
    QList<Fit> out(files.size());
    QList<QString> whole(files.size());
    int sum = 0;
    for (int i = 0; i < files.size(); ++i) {
        whole[i] = wholeText(files.at(i));
        out[i].total = int(whole[i].size());
        sum += out[i].total;
    }
    QList<int> order(files.size());
    for (int i = 0; i < order.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return out[a].total < out[b].total; });
    const QSet<QString> asked = words(question);
    int left = qMax(0, room);
    for (int k = 0; k < order.size(); ++k) {
        const int i = order.at(k);
        const int share = left / int(order.size() - k);
        Fit &f = out[i];
        if (sum <= room || f.total <= share) {
            f.how = QStringLiteral("whole");
            f.text = whole[i];
        } else if (share < 200) {
            f.how = QStringLiteral("none");
        } else {
            f.how = QStringLiteral("parts");
            f.text = matching(files.at(i), asked, share);
            if (f.text.isEmpty()) f.how = QStringLiteral("none");
        }
        f.chars = int(f.text.size());
        left -= f.chars;
    }
    return out;
}
}
