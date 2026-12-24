#pragma once
// The Program tab's editor marks: keywords bold, % and # comments (and
// %{ … %} blocks) faint, and the line a mistake is on in the glass's colour,
// for the inverted bar QML draws under it. Attach it to a TextEdit:
//   ProgramMarks { document: editor.textDocument; ink: …; faint: …; glass: …; errorLine: … }
#include <QColor>
#include <QPointer>
#include <QQmlEngine>
#include <QQuickTextDocument>
#include <QSyntaxHighlighter>

class ProgramMarks : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QQuickTextDocument *document READ document WRITE setDocument NOTIFY documentChanged)
    Q_PROPERTY(QColor ink MEMBER m_ink NOTIFY styleChanged)
    Q_PROPERTY(QColor faint MEMBER m_faint NOTIFY styleChanged)
    Q_PROPERTY(QColor glass MEMBER m_glass NOTIFY styleChanged)
    Q_PROPERTY(int errorLine MEMBER m_errorLine NOTIFY styleChanged)    // 1-based, 0: none
    // Only the keywords, the rest see-through: for a copy laid a pixel to the right, which
    // makes them bold (IBM 3270 has no bold face, and Qt doesn't thicken a fixed-width font)
    Q_PROPERTY(bool keywordsOnly MEMBER m_keywordsOnly NOTIFY styleChanged)

  public:
    explicit ProgramMarks(QObject *parent = nullptr);
    QQuickTextDocument *document() const { return m_document; }
    void setDocument(QQuickTextDocument *document);

    QColor ink() const { return m_ink; }
    QColor faint() const { return m_faint; }
    QColor glass() const { return m_glass; }
    int errorLine() const { return m_errorLine; }

  signals:
    void documentChanged();
    void styleChanged();

  private:
    class Highlighter;
    QPointer<QQuickTextDocument> m_document;
    QPointer<QSyntaxHighlighter> m_highlighter;   // (the document owns it)
    QColor m_ink = Qt::black, m_faint = Qt::gray, m_glass = Qt::white;
    int m_errorLine = 0;
    bool m_keywordsOnly = false;
};
