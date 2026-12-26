// New boards from a template (board WhiteboardMore › Templates): a flowchart,
// a mind map, a task board and meeting notes, each drawn in the chosen style.
#include "board.h"
#include "chiptemplates.h"
#include "render.h"

#include <QDate>
#include <QLocale>

namespace Wb
{
namespace
{
const QColor kLightBlue(0xBF, 0xDB, 0xFE), kLightGreen(0xBB, 0xF7, 0xD0), kLightAmber(0xFD, 0xE6, 0x8A),
    kLightRed(0xFE, 0xCA, 0xCA), kLightViolet(0xE9, 0xD5, 0xFF), kRed(0xDC, 0x26, 0x26), kSlate(0x47, 0x55, 0x69);
}

void Board::applyTemplate(const QString &name, const Element &style)
{
    if (name.isEmpty() || name == QLatin1String("blank")) return;
    begin();
    if (ChipTemplates::build(*this, name, style)) {
        commit();
        return;
    }
    auto shape = [&](Type t, QRectF box, const QString &text, Fill fill = Fill::None, QColor fillColour = QColor()) {
        Element e = style;
        e.id = 0;
        e.seed = 0;
        e.type = t;
        e.box = box;
        e.text = text;
        e.fillKind = fill;
        if (fillColour.isValid()) e.fill = fillColour;
        e.points.clear();
        e.parent = 0;
        e.group = 0;
        e.angle = 0;
        e.fontSize = 24;
        return e;
    };
    auto words = [&](QPointF at, const QString &text, qreal size, QColor colour = QColor(), bool bold = false) {
        Element e = style;
        e.id = 0;
        e.seed = 0;
        e.type = Type::Text;
        e.text = text;
        e.fontSize = size;
        e.fillKind = Fill::None;
        if (colour.isValid()) e.stroke = colour;
        Q_UNUSED(bold);
        // Sized to its words in the board's own type (the canvas fits it again with the theme's)
        e.box = QRectF(at, Renderer::measure(text, Renderer::font(e, Look()), 0));
        return add(e);
    };
    auto arrow = [&](int from, QPointF fromAt, int to, QPointF toAt, QColor colour = QColor()) {
        Element e = style;
        e.id = 0;
        e.seed = 0;
        e.type = Type::Arrow;
        e.fillKind = Fill::None;
        e.ends = Ends::End;
        e.text.clear();
        e.dash = Dash::Solid;
        if (colour.isValid()) e.stroke = colour;
        e.start = Bind{from, fromAt};
        e.end = Bind{to, toAt};
        const Element *a = find(from), *b = find(to);
        e.points = {a ? anchorPoint(*a, fromAt) : QPointF(), b ? anchorPoint(*b, toAt) : QPointF()};
        return add(e);
    };
    const QPointF L(0, 0.5), R(1, 0.5), T(0.5, 0), B(0.5, 1);

    if (name == QLatin1String("flowchart")) {
        words({40, 40}, tr("Flowchart"), 56, QColor(), true);
        const int start = add(shape(Type::Ellipse, {50, 166, 140, 68}, tr("Start", "noun"), Fill::Hatched, kLightBlue));
        const int s1 = add(shape(Type::Rect, {240, 168, 170, 64}, tr("First step"), Fill::Solid, kLightBlue));
        const int s2 = add(shape(Type::Rect, {470, 168, 170, 64}, tr("Next step")));
        const int dec = add(shape(Type::Diamond, {680, 144, 160, 112}, tr("Works?"), Fill::Hatched, kLightAmber));
        const int done = add(shape(Type::Rect, {900, 168, 150, 64}, tr("Done"), Fill::Solid, kLightGreen));
        Element fixE = shape(Type::Rect, {685, 330, 150, 60}, tr("Fix it"));
        fixE.stroke = kRed;
        const int fix = add(fixE);
        arrow(start, R, s1, L);
        arrow(s1, R, s2, L);
        arrow(s2, R, dec, L);
        arrow(dec, R, done, L);
        arrow(dec, B, fix, T);
        arrow(fix, L, s2, B, kRed);
        words({852, 166}, tr("yes"), 20, kSlate);
        words({772, 276}, tr("no"), 20, kSlate);
    } else if (name == QLatin1String("mindmap")) {
        Element root = shape(Type::Ellipse, {-96, -44, 192, 88}, tr("Main idea"), Fill::Solid, kLightAmber);
        root.width = 2.4;
        root.fontSize = 30;
        const int r = add(root);
        const QList<QColor> colours = {kLightBlue, kLightRed, kLightGreen, kLightViolet};
        const QStringList names = {tr("First idea"), tr("Second idea"), tr("Third idea"), tr("Fourth idea")};
        int first = 0;
        for (int i = 0; i < 4; ++i) {
            const bool right = i % 2 == 0;
            Element n = shape(Type::Rect, {right ? 200.0 : -340.0, -100.0 + i * 50, 140, 44}, names[i], Fill::Solid, colours[i]);
            n.parent = r;
            n.fontSize = 25;
            const int id = add(n);
            if (i == 0) first = id;
        }
        for (const QString &kid : {tr("A detail"), tr("Another detail")}) {
            Element k = shape(Type::Rect, {420, 0, 160, 34}, kid);
            k.parent = first;
            k.width = 1.25;
            k.fontSize = 22;
            add(k);
        }
        layoutMind(r);
    } else if (name == QLatin1String("taskboard")) {
        const QStringList heads = {tr("To do"), tr("Doing"), tr("Done")};
        for (int c = 0; c < 3; ++c) {
            words({20.0 + c * 300, 0}, heads[c], 40, QColor(), true);
            if (c > 0) {
                Element line = shape(Type::Line, {}, QString());
                line.points = {QPointF(c * 300 - 10, 0), QPointF(c * 300 - 10, 560)};
                add(line);
            }
        }
        auto note = [&](QPointF at, const QString &text, QColor colour, qreal tilt) {
            Element s = shape(Type::Sticky, QRectF(at, QSizeF(220, 140)), text, Fill::Solid, colour);
            s.stroke = QColor(0x3F, 0x2D, 0x00);
            s.hand = true;
            s.sketchy = false;
            s.angle = tilt;
            add(s);
        };
        note({30, 80}, tr("Write the plan"), kLightAmber, -1.5);
        note({30, 250}, tr("Book the room"), kLightAmber, 1.2);
        note({330, 80}, tr("Draw the icons"), kLightBlue, 1.8);
        note({630, 80}, tr("Pick a name"), kLightGreen, -1);
    } else if (name == QLatin1String("meeting")) {
        words({0, 0}, tr("Meeting notes"), 56, QColor(), true);
        words({4, 76}, QLocale().toString(QDate::currentDate(), QLocale::LongFormat), 20, kSlate);
        words({0, 130}, tr("Agenda"), 36, QColor(), true);
        words({10, 182}, tr("•  First point\n•  Second point\n•  Third point"), 24);
        words({440, 130}, tr("Notes"), 36, QColor(), true);
        Element area = shape(Type::Rect, {440, 182, 400, 220}, QString());
        area.dash = Dash::Dashed;
        area.stroke = kSlate;
        add(area);
        words({0, 440}, tr("Actions", "meeting notes: the to-dos agreed on"), 36, QColor(), true);
        for (int i = 0; i < 3; ++i) {
            Element box = shape(Type::Rect, {6, 496.0 + i * 46, 22, 22}, QString());
            box.width = 1.5;
            add(box);
            words({44, 490.0 + i * 46}, i == 0 ? tr("Who does what, by when") : QStringLiteral("…"), 24);
        }
    }
    commit();
}
}
