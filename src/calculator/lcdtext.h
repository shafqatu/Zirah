#pragma once
// What the Calculator's LCDs show, drawn with QPainter so they stay crisp at
// any device pixel ratio:
//   DotText    words in the dots of a dot-matrix line: the text is drawn
//              small in a pixel font and each lit pixel becomes a square dot
//              (unlit dots show faintly). Scripts a 9-dot font can't carry
//              (Arabic, Chinese, Devanagari…) are written as plain text in
//              the LCD's ink instead.
//   SegDigits  a number in seven-segment places, each with its unlit
//              segments faint ("ghosts"); a point or comma sits at a place's
//              foot and takes no place of its own.
//   LcdGrain   the fine dot pattern of a big LCD, over what it shows.
#include <QColor>
#include <QQuickPaintedItem>

class DotText : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString text MEMBER m_text NOTIFY changed)
    Q_PROPERTY(QColor ink MEMBER m_ink NOTIFY changed)
    Q_PROPERTY(qreal ghost MEMBER m_ghost NOTIFY changed)        // how faint the unlit dots are
    Q_PROPERTY(bool ghosts MEMBER m_ghosts NOTIFY changed)       // show the unlit dots at all
    Q_PROPERTY(int rows MEMBER m_rows NOTIFY changed)            // the line's height, in dots
    Q_PROPERTY(int pixels MEMBER m_pixels NOTIFY changed)        // the font's size in dots (0: rows); for a pixel font, its own size
    Q_PROPERTY(qreal pitch MEMBER m_pitch NOTIFY changed)        // one dot and its gap, in pixels
    Q_PROPERTY(QString family MEMBER m_family NOTIFY changed)
    Q_PROPERTY(QString fallbackFamily MEMBER m_fallbackFamily NOTIFY changed)   // for plain text
    Q_PROPERTY(bool bold MEMBER m_bold NOTIFY changed)
    Q_PROPERTY(int align MEMBER m_align NOTIFY changed)          // Qt.AlignLeft, Qt.AlignRight, Qt.AlignHCenter

  public:
    explicit DotText(QQuickItem *parent = nullptr);
    void paint(QPainter *painter) override;

  signals:
    void changed();

  private:
    QString m_text, m_family = QStringLiteral("DejaVu Sans Mono"), m_fallbackFamily;
    QColor m_ink = QColor(0x18, 0x22, 0x0F);
    qreal m_ghost = 0.06, m_pitch = 2.4;
    bool m_ghosts = true, m_bold = false;
    int m_rows = 9, m_pixels = 0, m_align = Qt::AlignLeft;
};

class SegDigits : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString text MEMBER m_text NOTIFY changed)        // digits, - E r o … and . , at a place's foot
    Q_PROPERTY(int digits MEMBER m_digits NOTIFY changed)        // places, filled from the right
    Q_PROPERTY(QColor ink MEMBER m_ink NOTIFY changed)
    Q_PROPERTY(qreal ghost MEMBER m_ghost NOTIFY changed)
    Q_PROPERTY(qreal slant MEMBER m_slant NOTIFY changed)

  public:
    explicit SegDigits(QQuickItem *parent = nullptr);
    void paint(QPainter *painter) override;

  signals:
    void changed();

  private:
    QString m_text = QStringLiteral("0");
    int m_digits = 10;
    QColor m_ink = QColor(0x18, 0x22, 0x0F);
    qreal m_ghost = 0.07, m_slant = 0.10;
};

class LcdGrain : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(qreal pitch MEMBER m_pitch NOTIFY changed)
    Q_PROPERTY(qreal strength MEMBER m_strength NOTIFY changed)

  public:
    explicit LcdGrain(QQuickItem *parent = nullptr);
    void paint(QPainter *painter) override;

  signals:
    void changed();

  private:
    qreal m_pitch = 3, m_strength = 0.05;
};
