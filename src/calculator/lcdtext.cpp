#include "lcdtext.h"

#include <QFontMetrics>
#include <QHash>
#include <QImage>
#include <QPainter>
#include <QPolygonF>
#include <cmath>

namespace
{
// Text a small dot font carries: Latin, Greek and Cyrillic letters, digits and signs
bool dotsCanCarry(const QString &text)
{
    for (QChar ch : text) {
        switch (ch.script()) {
        case QChar::Script_Common:
        case QChar::Script_Inherited:
        case QChar::Script_Latin:
        case QChar::Script_Greek:
        case QChar::Script_Cyrillic:
            break;
        default:
            return false;
        }
    }
    return true;
}
} // namespace

// ---- DotText ---------------------------------------------------------------------

DotText::DotText(QQuickItem *parent) : QQuickPaintedItem(parent)
{
    setAntialiasing(false);
    connect(this, &DotText::changed, this, [this] {
        setImplicitHeight((m_rows + 3) * m_pitch);
        update();
    });
    setImplicitHeight((m_rows + 3) * m_pitch);
}

void DotText::paint(QPainter *p)
{
    if (m_pitch <= 0.5) return;
    const int cols = int(std::floor(width() / m_pitch)), lines = int(std::floor(height() / m_pitch));
    if (cols < 1 || lines < 1) return;
    const qreal d = m_pitch * 0.82;
    p->setPen(Qt::NoPen);

    if (m_ghosts) {
        QColor g = m_ink;
        g.setAlphaF(m_ghost);
        p->setBrush(g);
        for (int y = 0; y < lines; ++y)
            for (int x = 0; x < cols; ++x) p->drawRect(QRectF(x * m_pitch, y * m_pitch, d, d));
    }
    if (m_text.isEmpty()) return;

    if (!dotsCanCarry(m_text)) {
        // Plain text in the ink, as tall as the dots would be
        QFont f(m_fallbackFamily);
        f.setPixelSize(std::max(9, int(std::round(m_rows * m_pitch * 0.92))));
        f.setBold(m_bold);
        p->setRenderHint(QPainter::Antialiasing, true);
        p->setRenderHint(QPainter::TextAntialiasing, true);
        p->setFont(f);
        p->setPen(m_ink);
        const QFontMetrics fm(f);
        const QString shown = fm.elidedText(m_text, m_align & Qt::AlignRight ? Qt::ElideLeft : Qt::ElideRight, int(width()));
        p->drawText(QRectF(0, 0, width(), std::min(height(), m_rows * m_pitch * 1.5)), int(m_align) | Qt::AlignVCenter, shown);
        return;
    }

    QFont f(m_family);
    f.setPixelSize(m_pixels > 0 ? m_pixels : m_rows);
    f.setBold(m_bold);
    f.setStyleStrategy(QFont::StyleStrategy(QFont::NoAntialias | QFont::PreferBitmap));
    f.setHintingPreference(QFont::PreferFullHinting);
    const QFontMetrics fm(f);
    QString shown = m_text;
    if (fm.horizontalAdvance(shown) > cols)
        shown = fm.elidedText(shown, m_align & Qt::AlignRight ? Qt::ElideLeft : Qt::ElideRight, cols);
    const int w = fm.horizontalAdvance(shown);
    const int x0 = (m_align & Qt::AlignRight) ? cols - w - 1 : ((m_align & Qt::AlignHCenter) ? (cols - w) / 2 : 0);

    QImage img(cols, lines, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    {
        QPainter ip(&img);
        ip.setRenderHint(QPainter::TextAntialiasing, false);
        ip.setFont(f);
        ip.setPen(Qt::black);
        // a pixel font sits on its own baseline, its descenders in the last rows
        const int base = m_pixels > 0 ? std::min(fm.ascent(), lines - fm.descent()) : int(std::round(m_rows * 0.95));
        ip.drawText(x0, base, shown);
    }
    p->setBrush(m_ink);
    for (int y = 0; y < lines; ++y) {
        const QRgb *row = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < cols; ++x)
            if (qAlpha(row[x]) > 100) p->drawRect(QRectF(x * m_pitch, y * m_pitch, d, d));
    }
}

// ---- SegDigits -------------------------------------------------------------------

SegDigits::SegDigits(QQuickItem *parent) : QQuickPaintedItem(parent)
{
    setAntialiasing(true);
    connect(this, &SegDigits::changed, this, [this] { update(); });
}

void SegDigits::paint(QPainter *p)
{
    // segments a b c d e f g of each character
    static const QHash<QChar, QString> map = {
        {u'0', QStringLiteral("abcdef")}, {u'1', QStringLiteral("bc")}, {u'2', QStringLiteral("abdeg")}, {u'3', QStringLiteral("abcdg")},
        {u'4', QStringLiteral("bcfg")}, {u'5', QStringLiteral("acdfg")}, {u'6', QStringLiteral("acdefg")}, {u'7', QStringLiteral("abc")},
        {u'8', QStringLiteral("abcdefg")}, {u'9', QStringLiteral("abcdfg")}, {u'-', QStringLiteral("g")}, {QChar(0x2212), QStringLiteral("g")},
        {u'E', QStringLiteral("adefg")}, {u'r', QStringLiteral("eg")}, {u'o', QStringLiteral("cdeg")}, {u'C', QStringLiteral("adef")},
        {u'A', QStringLiteral("abcefg")}, {u'F', QStringLiteral("aefg")}, {u'H', QStringLiteral("bcefg")}, {u'L', QStringLiteral("def")},
        {u'P', QStringLiteral("abefg")}, {u'n', QStringLiteral("ceg")}, {u'u', QStringLiteral("cde")}, {u'b', QStringLiteral("cdefg")},
        {u'd', QStringLiteral("bcdeg")}, {u'h', QStringLiteral("cefg")}, {u't', QStringLiteral("defg")}, {u'y', QStringLiteral("bcdfg")},
        {u'S', QStringLiteral("acdfg")}, {u'_', QStringLiteral("d")}};

    struct Place
    {
        QChar ch = u' ';
        bool dot = false, comma = false;
    };
    QList<Place> places;
    for (QChar ch : m_text) {
        if ((ch == u'.' || ch == u',') && !places.isEmpty()) {
            (ch == u'.' ? places.last().dot : places.last().comma) = true;
            continue;
        }
        places << Place{ch};
    }
    const int n = std::max(1, m_digits);
    while (places.size() < n) places.prepend(Place{});
    places = places.mid(places.size() - n);

    const qreal W = width(), H = height();
    const qreal pitch = W / n;
    // A comma's tail hangs below the digits: leave it room
    const qreal cellW = std::min(pitch / 1.28, H / 1.124 * 0.56);
    const qreal cellH = cellW / 0.56;
    const qreal th = cellW * 0.17, g = th * 0.18, m = cellH / 2;
    const qreal top = H - cellH - th * 1.3;
    QColor ghost = m_ink;
    ghost.setAlphaF(m_ghost);
    p->setRenderHint(QPainter::Antialiasing, true);
    p->setPen(Qt::NoPen);

    for (int i = 0; i < n; ++i) {
        const Place &pl = places[i];
        const QString on = map.value(pl.ch);
        const qreal x0 = i * pitch + (pitch - cellW * 1.28);
        auto poly = [&](std::initializer_list<QPointF> pts) {
            QPolygonF out;
            for (const QPointF &q : pts) out << QPointF(x0 + q.x() + (cellH - q.y()) * m_slant, top + q.y());
            return out;
        };
        auto seg = [&](QChar s, const QPolygonF &shape) {
            p->setBrush(on.contains(s) ? m_ink : ghost);
            p->drawPolygon(shape);
        };
        const qreal w = cellW, h = cellH;
        seg(u'a', poly({{g + th / 2, th / 2}, {g + th, 0}, {w - g - th, 0}, {w - g - th / 2, th / 2}, {w - g - th, th}, {g + th, th}}));
        seg(u'g', poly({{g + th / 2, m}, {g + th, m - th / 2}, {w - g - th, m - th / 2}, {w - g - th / 2, m}, {w - g - th, m + th / 2}, {g + th, m + th / 2}}));
        seg(u'd', poly({{g + th / 2, h - th / 2}, {g + th, h - th}, {w - g - th, h - th}, {w - g - th / 2, h - th / 2}, {w - g - th, h}, {g + th, h}}));
        seg(u'f', poly({{th / 2, g + th / 2}, {th, g + th}, {th, m - g - th / 2}, {th / 2, m - g}, {0, m - g - th / 2}, {0, g + th}}));
        seg(u'b', poly({{w - th / 2, g + th / 2}, {w, g + th}, {w, m - g - th / 2}, {w - th / 2, m - g}, {w - th, m - g - th / 2}, {w - th, g + th}}));
        seg(u'e', poly({{th / 2, m + g}, {th, m + g + th / 2}, {th, h - g - th}, {th / 2, h - g - th / 2}, {0, h - g - th}, {0, m + g + th / 2}}));
        seg(u'c', poly({{w - th / 2, m + g}, {w, m + g + th / 2}, {w, h - g - th}, {w - th / 2, h - g - th / 2}, {w - th, h - g - th}, {w - th, m + g + th / 2}}));
        // the point, and a comma's tail
        p->setBrush(pl.dot || pl.comma ? m_ink : ghost);
        p->drawPolygon(poly({{w + th * 0.55, h - th}, {w + th * 1.55, h - th}, {w + th * 1.55, h}, {w + th * 0.55, h}}));
        if (pl.comma) {
            p->setBrush(m_ink);
            p->drawPolygon(poly({{w + th * 1.05, h}, {w + th * 1.55, h}, {w + th * 0.6, h + th * 1.3}, {w + th * 0.3, h + th * 1.3}}));
        }
    }
}

// ---- LcdGrain --------------------------------------------------------------------

LcdGrain::LcdGrain(QQuickItem *parent) : QQuickPaintedItem(parent)
{
    setAntialiasing(false);
    connect(this, &LcdGrain::changed, this, [this] { update(); });
}

void LcdGrain::paint(QPainter *p)
{
    if (m_pitch < 1.5) return;
    p->setPen(Qt::NoPen);
    p->setBrush(QColor::fromRgbF(1, 1, 1, std::min(1.0, m_strength * 1.6)));
    for (qreal x = 0; x < width(); x += m_pitch) p->drawRect(QRectF(x, 0, 1, height()));
    for (qreal y = 0; y < height(); y += m_pitch) p->drawRect(QRectF(0, y, width(), 1));
}
