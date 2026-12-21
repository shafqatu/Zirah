#pragma once
// Scrolling capture: joins screens of the same area, taken as the person (or
// Zirah) scrolls, into one tall picture.
//
// Each new frame is compared with the last one joined, row by row (a hash per
// row). Rows that stay exactly the same at the top and the bottom are a fixed
// header and footer: the header is kept once at the top, the footer once at
// the bottom. In between, the frame is matched against the last one at every
// vertical offset; the offset where (nearly) all rows with something in them
// agree is how far it scrolled, and the new rows at the bottom are added.
// The right edge is left out of the match, because a scroll bar moves there.
#include <QImage>
#include <QList>
#include <QSize>
#include <QVector>

class Stitcher
{
  public:
    enum Step {
        First,    // the first frame
        Joined,   // new rows were added
        Same,     // nothing scrolled
        Up,       // scrolled back up: nothing new (keeps waiting at the bottom)
        Lost,     // no match: scrolled too far at once, or the content changed
        Full,     // the picture reached its largest height
    };

    explicit Stitcher(int maxHeight = 30000, int previewWidth = 240);
    Step add(const QImage &frame);

    QImage result() const;           // header + body + footer
    QImage preview(int maxRows = 1600) const;   // previewWidth wide, the bottom part
    int frames() const { return m_frames; }     // frames joined (the first one included)
    int screens() const;             // the picture's height in frame heights, rounded up
    QSize size() const;              // of result(), in pixels
    int lastRows() const { return m_lastRows; }
    int header() const { return m_header.height(); }
    int footer() const { return m_footer.height(); }
    int lastOffset() const { return m_lastOffset; }

  private:
    struct Rows {
        QVector<quint64> full, band;   // whole row; row without the scroll-bar edge
        QVector<char> plain;           // one colour across the band (blank space)
    };
    Rows hashRows(const QImage &f) const;
    QImage scaledStrip(const QImage &strip) const;

    int m_maxHeight, m_previewWidth;
    QImage m_first, m_prev;
    Rows m_prevRows;
    bool m_split = false;            // the first frame has been cut into header + body
    QImage m_header, m_footer;
    QList<QImage> m_body;
    int m_bodyHeight = 0;
    int m_endRow = 0;                // where the joined body ends, in the last frame's rows
    QImage m_pHeader, m_pFooter;     // the same, at preview width
    QList<QImage> m_pBody;
    int m_frames = 0, m_lastRows = 0, m_lastOffset = 0;
};
