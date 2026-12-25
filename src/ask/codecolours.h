#pragma once
// Colours on a code block's words (0.9.8; the user, 25 Dec: "also if
// possible support syntax highlights"). Laid on the block's TextEdit, whose
// text stays plain, so selecting and copying give the code exactly:
//   TextEdit { id: code; textFormat: TextEdit.PlainText; readOnly: true; selectByMouse: true
//       CodeColours { document: code.textDocument; language: "python"; palette: Look.code } }
// The rules are codetokens.h's; palette is the look's colours (keyword,
// string, comment, number, type, func) and bold: keywords in bold (Mono,
// which has one colour). Comments are slanted in every look.
#include <QObject>
#include <QPointer>
#include <QQuickTextDocument>
#include <QSyntaxHighlighter>
#include <QTextCharFormat>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include "codetokens.h"

class CodePainter : public QSyntaxHighlighter
{
public:
    explicit CodePainter(QTextDocument *doc) : QSyntaxHighlighter(doc) {}
    QString tag;
    codetokens::Lang lang;
    QTextCharFormat formats[6];

protected:
    void highlightBlock(const QString &text) override;
};

class CodeColours : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QQuickTextDocument *document READ document WRITE setDocument NOTIFY documentChanged)
    Q_PROPERTY(QString language READ language WRITE setLanguage NOTIFY languageChanged)
    Q_PROPERTY(QVariantMap palette READ palette WRITE setPalette NOTIFY paletteChanged)

public:
    explicit CodeColours(QObject *parent = nullptr) : QObject(parent) {}
    QQuickTextDocument *document() const { return m_document; }
    void setDocument(QQuickTextDocument *d);
    QString language() const { return m_language; }
    void setLanguage(const QString &l);
    QVariantMap palette() const { return m_palette; }
    void setPalette(const QVariantMap &p);

signals:
    void documentChanged();
    void languageChanged();
    void paletteChanged();

private:
    void apply();
    QPointer<QQuickTextDocument> m_document;
    QPointer<CodePainter> m_painter;
    QString m_language;
    QVariantMap m_palette;
};
