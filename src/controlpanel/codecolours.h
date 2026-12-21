#pragma once
// Colours in the code of Control Panel's widget editor (Widgets & plugins ›
// Make a widget): keywords, types, strings and comments of QML and its
// JavaScript, in the colours the page gives for the look. Only the look of the
// text changes; the text itself doesn't.
#include <QColor>
#include <QPointer>
#include <QQmlEngine>
#include <QQuickTextDocument>
#include <QSyntaxHighlighter>

class CodeColours : public QSyntaxHighlighter
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QQuickTextDocument *document READ document WRITE setDocument NOTIFY documentChanged)
    Q_PROPERTY(QColor keywordColor MEMBER m_keyword WRITE setKeyword NOTIFY coloursChanged)
    Q_PROPERTY(QColor typeColor MEMBER m_type WRITE setType NOTIFY coloursChanged)
    Q_PROPERTY(QColor stringColor MEMBER m_string WRITE setString NOTIFY coloursChanged)
    Q_PROPERTY(QColor commentColor MEMBER m_comment WRITE setComment NOTIFY coloursChanged)

  public:
    explicit CodeColours(QObject *parent = nullptr);

    QQuickTextDocument *document() const { return m_document; }
    void setDocument(QQuickTextDocument *doc);
    void setKeyword(const QColor &c);
    void setType(const QColor &c);
    void setString(const QColor &c);
    void setComment(const QColor &c);

  signals:
    void documentChanged();
    void coloursChanged();

  protected:
    void highlightBlock(const QString &text) override;

  private:
    QPointer<QQuickTextDocument> m_document;
    QColor m_keyword = QColor("#7C3AED"), m_type = QColor("#1D4ED8"), m_string = QColor("#15803D"), m_comment = QColor("#64748B");
};
