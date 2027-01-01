#pragma once
// For pictures (zirahapp.cpp's snapshot hook): ZIRAH_SNAPSHOT_OVERLAPS=FILE
// writes what collides in the window at the moment of the picture, so a run
// of pictures at many sizes, scales and languages can be checked by a script
// and not by eye alone (out/…/tools in a worktree read it):
//
//   text-text      two shown words over each other
//   text-icon      words over an icon or a picture that isn't theirs
//   text-control   words over a button, field or switch that isn't theirs
//   control-control two controls over each other
//   past-card      words running out of the card, tile or panel they're on
//   broken-word    a word longer than its line, so it's broken in two (or runs
//                  past its box): German's and Finnish's long words in a tile
//
// Only what is shown counts: visible, not see-through, inside every clipping
// parent and the window. Items on different layers (a sheet, menu or floating
// sidebar over the page: an ancestor with z 50 or more) aren't compared. Two
// where a solid card painted after one of them covers where they meet get
// "under-" before the kind: a sheet's card over the page behind it is meant,
// a card over words beside it on the page is not (look at those).
// Each line: kind, then for each item its words or type and its box (x,y,w,h
// in the window's points), tab-separated.
#include <QColor>
#include <QFile>
#include <QFont>
#include <QFontMetricsF>
#include <QList>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRectF>
#include <QString>
#include <QTextStream>
#include <algorithm>
#include <initializer_list>

namespace zirah::snapshotcheck {

struct Found {
    QQuickItem *item;
    QRectF box;        // what is painted, clipped to what is shown
    QRectF card;       // the nearest card it sits on (empty: none)
    QString what;      // its words, or its type
    qreal layer;       // the highest z at or above 50 among its ancestors
    int kind;          // 0 words, 1 icon, 2 control
    int order;         // when it is painted
    QString broken;    // a word longer than its line (empty: none)
};

// The first word longer than a wrapping Text's line (plain words only)
inline QString brokenWord(const QQuickItem *item, const QString &text)
{
    if (!item->inherits("QQuickText") || text.contains(u'<')) return {};
    const int wrap = item->property("wrapMode").toInt();   // 1 WordWrap, 3 WrapAnywhere, 4 Wrap
    if (wrap != 1 && wrap != 3 && wrap != 4) return {};
    const qreal line = item->width() - item->property("leftPadding").toReal() - item->property("rightPadding").toReal();
    if (line < 8) return {};
    const QFontMetricsF m(item->property("font").value<QFont>());
    for (const QString &w : text.split(u' ', Qt::SkipEmptyParts))
        if (m.horizontalAdvance(w) > line + 0.5) return w;
    return {};
}

// A solid card: what is under it doesn't show
struct Cover {
    QQuickItem *item;
    QRectF box;
    int order;
};

inline QString typeName(const QQuickItem *item)
{
    QString name = QString::fromLatin1(item->metaObject()->className());
    const int cut = name.indexOf(QLatin1String("_QML"));
    return cut > 0 ? name.left(cut) : name;
}

inline bool isOneOf(const QString &type, std::initializer_list<const char *> names)
{
    for (const char *n : names)
        if (type == QLatin1String(n)) return true;
    return false;
}

inline bool isCard(const QQuickItem *item, const QString &type)
{
    if (isOneOf(type, {"Panel", "Tile", "Glass", "Card", "MenuCard", "Hero", "Deep", "IconTile"})) return true;
    if (!item->inherits("QQuickRectangle") || item->width() < 40 || item->height() < 22) return false;
    const QColor fill = item->property("color").value<QColor>();
    QObject *border = item->property("border").value<QObject *>();
    const qreal bw = border ? border->property("width").toReal() : 0;
    return fill.alphaF() > 0.02 || bw > 0;
}

inline bool isIcon(const QString &type)
{
    return isOneOf(type, {"PathIcon", "FxIcon", "AppIcon", "FileIcon", "IconBox", "BarIcon", "Avatar", "DoctorIcon",
                          "WeatherGlyph", "QQuickImage", "StickPic", "SsdPic", "LaptopPic", "Token"});
}

inline bool isControl(const QString &type)
{
    return isOneOf(type, {"PushButton", "FButton", "FSwitch", "Field", "Dropdown", "MenuButton", "Segmented", "Toggle",
                          "ValueSlider", "SideButton", "Btn", "IconBtn", "IconButton", "TitleTool", "TitlePill", "CheckBox",
                          "Radio", "Switch", "Slider", "ComboBox", "LcdButton", "CalcKey"});
}

// The painted box of a Text, TextInput or TextEdit in its own coordinates
inline QRectF paintedBox(const QQuickItem *item)
{
    const qreal w = item->width(), h = item->height();
    qreal cw = item->property("contentWidth").toReal(), ch = item->property("contentHeight").toReal();
    if (item->inherits("QQuickTextInput")) cw = std::min(cw, w);
    const int ha = item->property("effectiveHorizontalAlignment").toInt();
    const int va = item->property("verticalAlignment").toInt();
    // (the words sit inside the item's padding)
    const qreal l = item->property("leftPadding").toReal(), r = item->property("rightPadding").toReal();
    const qreal t = item->property("topPadding").toReal(), b = item->property("bottomPadding").toReal();
    const qreal x = (ha & Qt::AlignRight) ? w - r - cw : (ha & Qt::AlignHCenter) ? l + (w - l - r - cw) / 2 : l;
    const qreal y = (va & Qt::AlignBottom) ? h - b - ch : (va & Qt::AlignVCenter) ? t + (h - t - b - ch) / 2 : t;
    QRectF box(x, y, cw, ch);
    if (item->clip()) box = box.intersected(QRectF(0, 0, w, h));
    return box;
}

inline void collect(QQuickItem *item, QRectF shown, qreal opacity, qreal layer, QRectF card, QList<Found> &out,
                    QList<Cover> &covers, int &order)
{
    if (!item || !item->isVisible()) return;
    opacity *= item->opacity();
    if (opacity < 0.05) return;
    const int mine = order++;
    if (item->z() >= 50) layer = std::max(layer, item->z());
    const QRectF own = item->mapRectToScene(QRectF(0, 0, item->width(), item->height()));
    const QString type = typeName(item);
    const bool words = item->inherits("QQuickText") || item->inherits("QQuickTextInput") || item->inherits("QQuickTextEdit");
    if (words) {
        // (a password box's words stay out of the file)
        const bool hidden = item->inherits("QQuickTextInput") && item->property("echoMode").toInt() != 0;
        const QString text = hidden ? QStringLiteral("(hidden words)") : item->property("text").toString().simplified();
        const QRectF box = item->mapRectToScene(paintedBox(item)).intersected(shown);
        if (!text.isEmpty() && box.width() > 1 && box.height() > 1)
            out.append({item, box, card, text.left(60), layer, 0, mine, hidden ? QString() : brokenWord(item, text)});
    } else if (isIcon(type) || isControl(type)) {
        const QRectF box = own.intersected(shown);
        if (box.width() > 1 && box.height() > 1) out.append({item, box, card, type, layer, isIcon(type) ? 1 : 2, mine, QString()});
    }
    if (isCard(item, type)) {
        card = own.intersected(shown);
        if (item->inherits("QQuickRectangle") && opacity >= 0.9 && item->property("color").value<QColor>().alphaF() >= 0.9)
            covers.append({item, card, mine});
    }
    if (item->clip()) shown = shown.intersected(own);
    if (shown.isEmpty()) return;
    // (in the order they are painted: by z, then as written)
    auto children = item->childItems();
    std::stable_sort(children.begin(), children.end(), [](QQuickItem *a, QQuickItem *b) { return a->z() < b->z(); });
    for (QQuickItem *child : std::as_const(children)) collect(child, shown, opacity, layer, card, out, covers, order);
}

inline QString box(const QRectF &r)
{
    return QStringLiteral("%1,%2,%3,%4").arg(qRound(r.x())).arg(qRound(r.y())).arg(qRound(r.width())).arg(qRound(r.height()));
}

inline void write(QQuickWindow *window, const QString &path)
{
    QList<Found> all;
    QList<Cover> covers;
    int order = 0;
    collect(window->contentItem(), QRectF(0, 0, window->width(), window->height()), 1.0, 0, QRectF(), all, covers, order);
    QStringList lines;
    auto related = [](const Found &a, const Found &b) { return a.item->isAncestorOf(b.item) || b.item->isAncestorOf(a.item); };
    // A solid card painted after the first of the two, over where they meet
    auto covered = [&covers](const Found &a, const Found &b, const QRectF &both) {
        const Found &first = a.order < b.order ? a : b;
        for (const Cover &c : std::as_const(covers))
            if (c.order > first.order && !c.item->isAncestorOf(first.item) && c.box.contains(both)) return true;
        return false;
    };
    for (int i = 0; i < all.size(); ++i) {
        const Found &a = all[i];
        // Words running out of their card (by more than two points)
        if (a.kind == 0 && !a.card.isEmpty() && !a.card.adjusted(-2, -2, 2, 2).contains(a.box))
            lines << QStringLiteral("past-card\t%1\t%2\tcard\t%3").arg(a.what, box(a.box), box(a.card));
        if (!a.broken.isEmpty())
            lines << QStringLiteral("broken-word\t%1\t%2\tword\t%3").arg(a.what, box(a.box), a.broken.left(40));
        for (int j = i + 1; j < all.size(); ++j) {
            const Found &b = all[j];
            if (a.layer != b.layer || (a.kind != 0 && b.kind != 0 && (a.kind == 1 || b.kind == 1))) continue;
            const QRectF both = a.box.intersected(b.box);
            if (both.width() < 3 || both.height() < 3 || related(a, b)) continue;
            // The same words twice in the same place (a measuring twin, a cross-fade)
            if (a.kind == 0 && b.kind == 0 && a.what == b.what && (a.box.center() - b.box.center()).manhattanLength() < 3) continue;
            const Found &w = a.kind == 0 ? a : b;
            const Found &o = a.kind == 0 ? b : a;
            const char *kind = a.kind == 0 && b.kind == 0 ? "text-text" : o.kind == 1 ? "text-icon" : w.kind == 0 ? "text-control" : "control-control";
            lines << QStringLiteral("%1%2\t%3\t%4\t%5\t%6").arg(covered(a, b, both) ? QStringLiteral("under-") : QString(),
                                                              QLatin1String(kind), w.what, box(w.box), o.what, box(o.box));
        }
    }
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return;
    QTextStream outStream(&file);
    outStream << "# " << window->width() << "x" << window->height() << " " << all.size() << " items, " << lines.size() << " found\n";
    for (const QString &l : std::as_const(lines).mid(0, 200)) outStream << l << "\n";
}

} // namespace zirah::snapshotcheck
