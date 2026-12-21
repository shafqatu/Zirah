#include "codecolours.h"

#include <QSet>
#include <QTextDocument>

namespace
{
// Block state: 1 inside a /* comment */ that goes on to the next line
constexpr int kInComment = 1;

const QSet<QString> &keywords()
{
    static const QSet<QString> words = {
        QStringLiteral("import"), QStringLiteral("as"), QStringLiteral("property"), QStringLiteral("readonly"), QStringLiteral("required"),
        QStringLiteral("default"), QStringLiteral("signal"), QStringLiteral("function"), QStringLiteral("component"), QStringLiteral("alias"),
        QStringLiteral("var"), QStringLiteral("let"), QStringLiteral("const"), QStringLiteral("if"), QStringLiteral("else"), QStringLiteral("for"),
        QStringLiteral("while"), QStringLiteral("do"), QStringLiteral("return"), QStringLiteral("break"), QStringLiteral("continue"),
        QStringLiteral("switch"), QStringLiteral("case"), QStringLiteral("new"), QStringLiteral("this"), QStringLiteral("true"),
        QStringLiteral("false"), QStringLiteral("null"), QStringLiteral("undefined"), QStringLiteral("typeof"), QStringLiteral("in"),
        QStringLiteral("of"), QStringLiteral("try"), QStringLiteral("catch"), QStringLiteral("finally"), QStringLiteral("throw"),
        QStringLiteral("delete"), QStringLiteral("instanceof"), QStringLiteral("void"), QStringLiteral("enum"), QStringLiteral("pragma"),
        QStringLiteral("id"), QStringLiteral("int"), QStringLiteral("real"), QStringLiteral("bool"), QStringLiteral("string"), QStringLiteral("list"),
    };
    return words;
}
}

CodeColours::CodeColours(QObject *parent) : QSyntaxHighlighter(parent) {}

void CodeColours::setDocument(QQuickTextDocument *doc)
{
    if (m_document == doc) return;
    m_document = doc;
    QSyntaxHighlighter::setDocument(doc ? doc->textDocument() : nullptr);
    emit documentChanged();
}

#define COLOUR_SETTER(name, member) \
    void CodeColours::name(const QColor &c) \
    { \
        if (member == c) return; \
        member = c; \
        emit coloursChanged(); \
        if (QSyntaxHighlighter::document()) rehighlight(); \
    }
COLOUR_SETTER(setKeyword, m_keyword)
COLOUR_SETTER(setType, m_type)
COLOUR_SETTER(setString, m_string)
COLOUR_SETTER(setComment, m_comment)
#undef COLOUR_SETTER

void CodeColours::highlightBlock(const QString &text)
{
    const int n = int(text.size());
    int i = 0;
    setCurrentBlockState(0);
    if (previousBlockState() == kInComment) {
        const int end = int(text.indexOf(QLatin1String("*/")));
        if (end < 0) { setFormat(0, n, m_comment); setCurrentBlockState(kInComment); return; }
        setFormat(0, end + 2, m_comment);
        i = end + 2;
    }
    while (i < n) {
        const QChar ch = text.at(i);
        if (ch == u'/' && i + 1 < n && text.at(i + 1) == u'/') { setFormat(i, n - i, m_comment); return; }
        if (ch == u'/' && i + 1 < n && text.at(i + 1) == u'*') {
            const int end = int(text.indexOf(QLatin1String("*/"), i + 2));
            if (end < 0) { setFormat(i, n - i, m_comment); setCurrentBlockState(kInComment); return; }
            setFormat(i, end + 2 - i, m_comment);
            i = end + 2;
            continue;
        }
        if (ch == u'"' || ch == u'\'' || ch == u'`') {
            int j = i + 1;
            while (j < n && text.at(j) != ch) j += text.at(j) == u'\\' ? 2 : 1;
            const int end = qMin(j + 1, n);
            setFormat(i, end - i, m_string);
            i = end;
            continue;
        }
        if (ch.isLetter() || ch == u'_') {
            int j = i + 1;
            while (j < n && (text.at(j).isLetterOrNumber() || text.at(j) == u'_')) ++j;
            const QString word = text.mid(i, j - i);
            // "import Zirah.Widgets": the whole line, as on the board
            if ((word == u"import" || word == u"pragma") && text.left(i).trimmed().isEmpty()) {
                const int cut = int(text.indexOf(QLatin1String("//"), j));
                setFormat(i, (cut < 0 ? n : cut) - i, m_keyword);
                i = cut < 0 ? n : cut;
                continue;
            }
            if (keywords().contains(word)) setFormat(i, j - i, m_keyword);
            else if (word.at(0).isUpper()) setFormat(i, j - i, m_type);
            i = j;
            continue;
        }
        if (ch.isDigit()) {   // 25 * 60: skip the number as one, so "x2" stays plain
            while (i < n && (text.at(i).isLetterOrNumber() || text.at(i) == u'.')) ++i;
            continue;
        }
        ++i;
    }
}
