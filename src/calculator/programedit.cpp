#include "programedit.h"

#include <QRegularExpression>
#include <QTextDocument>

class ProgramMarks::Highlighter : public QSyntaxHighlighter
{
  public:
    Highlighter(ProgramMarks *owner, QTextDocument *doc) : QSyntaxHighlighter(doc), m_owner(owner) {}

  protected:
    void highlightBlock(const QString &text) override
    {
        static const QRegularExpression words(QStringLiteral(
            R"(\b(function|end|endfunction|for|endfor|while|endwhile|if|elseif|else|endif|break|continue|return)\b)"));
        const bool bad = m_owner->m_errorLine > 0 && currentBlock().blockNumber() + 1 == m_owner->m_errorLine;
        const QColor shown = bad ? m_owner->m_glass : m_owner->m_ink;
        QTextCharFormat plain;
        plain.setForeground(m_owner->m_keywordsOnly ? QColor(Qt::transparent) : shown);
        setFormat(0, int(text.size()), plain);
        QTextCharFormat bold = plain;
        bold.setFontWeight(QFont::Bold);
        bold.setForeground(shown);
        QTextCharFormat faint = plain;
        if (!bad && !m_owner->m_keywordsOnly) faint.setForeground(m_owner->m_faint);

        // %{ … %} blocks: a line of just %{ opens one, a line of just %} closes it
        const QString trimmed = text.trimmed();
        const bool inBlock = previousBlockState() == 1;
        if (inBlock || trimmed == QLatin1String("%{")) {
            setFormat(0, int(text.size()), faint);
            setCurrentBlockState(trimmed == QLatin1String("%}") ? 0 : 1);
            return;
        }
        setCurrentBlockState(0);

        // Where a comment starts: % or # outside "…" and '…' (a ' after a name, ) ] or ' is a transpose)
        qsizetype comment = -1;
        QChar quote;
        for (qsizetype i = 0; i < text.size(); ++i) {
            const QChar ch = text[i];
            if (!quote.isNull()) {
                if (ch == quote) quote = QChar();
                continue;
            }
            if (ch == u'"') { quote = ch; continue; }
            if (ch == u'\'') {
                qsizetype j = i - 1;
                while (j >= 0 && text[j] == u' ') --j;
                const bool transpose = j >= 0 && j == i - 1 && (text[j].isLetterOrNumber() || text[j] == u')' || text[j] == u']' || text[j] == u'\'' || text[j] == u'_' || text[j] == u'.');
                if (!transpose) quote = ch;
                continue;
            }
            if (ch == u'%' || ch == u'#') { comment = i; break; }
        }
        const QString code = comment >= 0 ? text.left(comment) : text;
        for (auto it = words.globalMatch(code); it.hasNext();) {
            const auto m = it.next();
            setFormat(int(m.capturedStart()), int(m.capturedLength()), bold);
        }
        if (comment >= 0) setFormat(int(comment), int(text.size() - comment), faint);
    }

  private:
    ProgramMarks *m_owner;
};

ProgramMarks::ProgramMarks(QObject *parent) : QObject(parent)
{
    connect(this, &ProgramMarks::styleChanged, this, [this] {
        if (m_highlighter) m_highlighter->rehighlight();
    });
}

void ProgramMarks::setDocument(QQuickTextDocument *document)
{
    if (document == m_document) return;
    m_document = document;
    delete m_highlighter.data();
    if (document && document->textDocument()) m_highlighter = new Highlighter(this, document->textDocument());
    emit documentChanged();
}
