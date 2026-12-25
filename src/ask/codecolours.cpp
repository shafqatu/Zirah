#include "codecolours.h"

#include <QColor>
#include <QFont>
#include <QTextDocument>
#include <QVariant>

void CodePainter::highlightBlock(const QString &text)
{
    // The guess (no language named) looks at the code's first lines
    if (currentBlock().blockNumber() == 0) lang = codetokens::lang(tag, document()->toPlainText().left(2000));
    int out = codetokens::Normal;
    const int in = qMax(0, previousBlockState());
    for (const codetokens::Span &sp : codetokens::colour(lang, text, in, &out)) setFormat(sp.start, sp.length, formats[sp.kind]);
    setCurrentBlockState(out);
}

void CodeColours::setDocument(QQuickTextDocument *d)
{
    if (d == m_document) return;
    m_document = d;
    delete m_painter;
    m_painter = d && d->textDocument() ? new CodePainter(d->textDocument()) : nullptr;
    apply();
    emit documentChanged();
}

void CodeColours::setLanguage(const QString &l)
{
    if (l == m_language) return;
    m_language = l;
    apply();
    emit languageChanged();
}

void CodeColours::setPalette(const QVariantMap &p)
{
    if (p == m_palette) return;
    m_palette = p;
    apply();
    emit paletteChanged();
}

void CodeColours::apply()
{
    if (!m_painter) return;
    static const char *names[6] = {"keyword", "string", "comment", "number", "type", "func"};
    const bool bold = m_palette.value(QStringLiteral("bold")).toBool();
    for (int k = 0; k < 6; ++k) {
        QTextCharFormat f;
        const QVariant v = m_palette.value(QLatin1String(names[k]));
        const QColor c = v.typeId() == QMetaType::QColor ? v.value<QColor>() : QColor(v.toString());
        if (c.isValid()) f.setForeground(c);
        if (k == codetokens::Keyword && bold) f.setFontWeight(QFont::Bold);
        if (k == codetokens::Comment) f.setFontItalic(true);
        m_painter->formats[k] = f;
    }
    m_painter->tag = m_language;
    m_painter->lang = codetokens::lang(m_language, m_painter->document()->toPlainText().left(2000));
    m_painter->rehighlight();
}
