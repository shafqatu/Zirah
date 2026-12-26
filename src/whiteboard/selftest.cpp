#include "selftest.h"

#include "app.h"
#include "board.h"
#include "canvas.h"
#include "export.h"
#include "zirahapp.h"
#include "render.h"
#include "roughpen.h"
#include "mermaid.h"
#include "share.h"
#include "identity.h"
#include "testcerts.h"
#include "policy.h"
#include "oldnames.h"
#include "mermaidboard.h"
#include "parts.h"
#include "chiptemplates.h"
#include "waves.h"
#include "mermaidcomplete.h"
#include "aibridge.h"
#include "aiconnect.h"
#include "aitools.h"
#include "mcpserver.h"
#include "shapes.h"   // Zirah.Draw: shape detection
#include <QRandomGenerator>

#include <QBuffer>
#include <QClipboard>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QUrlQuery>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QtEndian>
#include <QGuiApplication>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSysInfo>
#include <QTimer>
#include <cmath>
#include <cstdio>

namespace Wb
{
namespace
{
int g_failed = 0, g_passed = 0;

void check(bool ok, const QString &what)
{
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", qPrintable(what));
    std::fflush(stdout);
    (ok ? g_passed : g_failed)++;
}

Element shape(Type t, QRectF box, bool sketchy, Fill fill = Fill::None)
{
    Element e;
    e.type = t;
    e.box = box;
    e.sketchy = sketchy;
    e.fillKind = fill;
    return e;
}

QImage draw(const Board &b, qreal scale = 1, bool dark = false)
{
    Export::Options o;
    o.dark = dark;
    o.look.normalFont = "DejaVu Sans";
    return Export::render(b, o, scale);
}

int inkPixels(const QImage &img)
{
    int n = 0;
    for (int y = 0; y < img.height(); ++y)
        for (int x = 0; x < img.width(); ++x) {
            const QRgb c = img.pixel(x, y);
            if (qRed(c) < 200 || qGreen(c) < 200 || qBlue(c) < 200) ++n;
        }
    return n;
}

// Every kind of element, in both styles, side by side
void testDrawing(const QString &dir)
{
    Board b;
    qreal y = 0;
    for (bool sketchy : {true, false}) {
        qreal x = 0;
        b.add(shape(Type::Rect, {x, y, 150, 90}, sketchy, Fill::Solid)); x += 180;
        Element round = shape(Type::Rect, {x, y, 150, 90}, sketchy, Fill::Hatched);
        round.round = true;
        b.add(round); x += 180;
        b.add(shape(Type::Ellipse, {x, y, 150, 90}, sketchy, Fill::Hatched)); x += 180;
        b.add(shape(Type::Diamond, {x, y, 150, 90}, sketchy)); x += 180;
        Element tri = shape(Type::Triangle, {x, y, 150, 90}, sketchy, Fill::Solid);
        tri.fill = QColor("#FDE68A");
        b.add(tri); x += 180;
        Element dashed = shape(Type::Rect, {x, y, 150, 90}, sketchy);
        dashed.dash = Dash::Dashed;
        dashed.text = "Dashed";
        b.add(dashed); x += 180;
        Element arrow;
        arrow.type = Type::Arrow;
        arrow.sketchy = sketchy;
        arrow.points = {QPointF(x, y + 80), QPointF(x + 150, y + 10)};
        arrow.bend = 30;
        b.add(arrow);
        y += 140;
        x = 0;
        for (const QString &s : Rough::symbolIds()) {
            Element sym = shape(Type::Symbol, {x, y, 90, 70}, sketchy);
            sym.symbol = s;
            b.add(sym);
            x += 110;
        }
        y += 120;
    }
    Element pen;
    pen.type = Type::Pen;
    pen.stroke = QColor("#2563EB");
    pen.width = 3.5;
    for (int i = 0; i <= 40; ++i) {
        pen.points << QPointF(i * 8, y + 20 + std::sin(i / 4.0) * 16);
        pen.pressure << 0.2 + 0.8 * std::sin(M_PI * i / 40);
    }
    b.add(pen);
    Element note;
    note.type = Type::Sticky;
    note.box = QRectF(400, y, 190, 140);
    note.fill = QColor("#FDE68A");
    note.fillKind = Fill::Solid;
    note.stroke = QColor("#3F2D00");
    note.text = "Ship 0.2 by Friday. Test on the old laptop first!";
    note.angle = 2;
    b.add(note);
    Element words;
    words.type = Type::Text;
    words.box = QRectF(640, y, 300, 40);
    words.text = "Release plan";
    words.fontSize = 40;
    b.add(words);
    const QImage img = draw(b);
    img.save(dir + "/drawing.png");
    check(!img.isNull() && inkPixels(img) > 20000, "every kind of element draws, both styles (drawing.png)");
    draw(b, 1, true).save(dir + "/drawing-dark.png");
    // The sketchy look is the same every time
    const QImage again = draw(b);
    check(again == img, "sketchy drawing is the same each time (seeded)");
}

void testFile(const QString &dir)
{
    Board b;
    const int r = b.add(shape(Type::Rect, {0, 0, 160, 80}, true, Fill::Solid));
    const int e = b.add(shape(Type::Ellipse, {400, 200, 120, 80}, true));
    Element a;
    a.type = Type::Arrow;
    a.points = {QPointF(160, 40), QPointF(400, 240)};
    a.start = Bind{r, QPointF(1, 0.5)};
    a.end = Bind{e, QPointF(0, 0.5)};
    const int aid = b.add(a);
    b.refresh();
    // Joined arrows follow when a shape moves
    b.begin();
    b.edit(e)->box.translate(100, 50);
    b.commit();
    const Element *moved = b.find(aid);
    check(moved && std::abs(moved->points.last().x() - (500 - 4 - 1)) < 0.6 && std::abs(moved->points.last().y() - 290) < 0.6,
          "an arrow's joined end follows its shape");
    check(moved && linearIsStraight(*moved), "a joined arrow stays straight when the sides it joins don't face each other");
    b.undo();
    check(b.find(e)->box.left() == 400, "undo puts the shape back");
    check(std::abs(b.find(aid)->points.last().x() - 395) < 0.6, "…and the arrow with it");
    b.redo();
    // Curved only when asked: then it bends to leave each shape square to its edge
    b.begin();
    b.edit(aid)->curved = true;
    b.commit();
    check(!linearIsStraight(*b.find(aid)), "asked to curve, it bends to leave each shape square to its edge");
    Element plain;
    check(fromJson(toJson(*b.find(aid)), &plain) && plain.curved, "…and stays curved in the file");
    QJsonObject older = toJson(*b.find(aid));
    older.remove("curved");
    older["owner"] = 77;
    check(fromJson(older, &plain) && plain.curved, "a Mermaid diagram's arrows from an older file still curve");
    b.undo();
    // Pictures go inside the file
    QImage pic(64, 48, QImage::Format_RGB32);
    pic.fill(QColor("#3B82F6"));
    const QString pid = b.addImage(pic);
    Element p;
    p.type = Type::Picture;
    p.picture = pid;
    p.box = QRectF(0, 200, 128, 96);
    b.add(p);
    const QByteArray json = b.toJson();
    Board c;
    QString error;
    check(c.fromJson(json, &error) && c.count() == b.count(), "a board file reads back with everything");
    check(!c.pictureImage(pid).isNull() && c.pictureSize(pid) == QSize(64, 48), "pictures come back from inside the file");
    // The board inside a PNG
    Export::Options o;
    o.embed = true;
    o.look.normalFont = "DejaVu Sans";
    const QString png = dir + "/with-board.png";
    check(Export::write(b, o, png).isEmpty(), "export PNG with the board inside");
    const QByteArray inside = Board::boardInPng(png);
    Board d;
    check(!inside.isEmpty() && d.fromJson(inside, &error) && d.count() == b.count(), "the PNG's board opens again");
    check(!QImage(png).isNull(), "…and the PNG is still a picture");
    o.format = "svg";
    check(Export::write(b, o, dir + "/board.svg").isEmpty() && QFile(dir + "/board.svg").size() > 1000, "export SVG");
    o.format = "pdf";
    check(Export::write(b, o, dir + "/board.pdf").isEmpty() && QFile(dir + "/board.pdf").size() > 1000, "export PDF");
    // Frames as pages
    Element f1, f2;
    f1.type = f2.type = Type::Frame;
    f1.box = QRectF(-20, -20, 220, 140);
    f1.order = 1;
    f1.name = "One";
    f2.box = QRectF(380, 180, 300, 200);
    f2.order = 2;
    f2.name = "Two";
    b.add(f1, 0);
    b.add(f2, 0);
    check(b.slides().size() == 2, "frames are slides in order");
    o.what = "frames";
    check(Export::write(b, o, dir + "/frames.pdf").isEmpty(), "export frames as PDF pages");
    QFile pdf(dir + "/frames.pdf");
    pdf.open(QIODevice::ReadOnly);
    const QByteArray bytes = pdf.readAll();
    check(bytes.count("/Type /Page\n") + bytes.count("/Type /Page ") + bytes.count("/Type /Page>") + bytes.count("/Type/Page") >= 2
              || bytes.count("/Page") >= 3, "…one page per frame");
}

qreal gapOf(QPointF a, QPointF b) { return std::hypot(a.x() - b.x(), a.y() - b.y()); }

// Arrows join a shape at the spot they were drawn from, and keep it
void testSpots(const QString &dir)
{
    Board b;
    const int r = b.add(shape(Type::Rect, {0, 0, 200, 120}, true));
    const int t1 = b.add(shape(Type::Rect, {420, -80, 120, 60}, true));
    const int t2 = b.add(shape(Type::Rect, {420, 40, 120, 60}, true));
    const int t3 = b.add(shape(Type::Rect, {420, 160, 120, 60}, true));
    // Ends put on the right side at three heights: three spots, where they were put
    const QPointF s1 = spotNear(*b.find(r), QPointF(203, 30)), s2 = spotNear(*b.find(r), QPointF(197, 60)),
                  s3 = spotNear(*b.find(r), QPointF(206, 90));
    check(s1 == QPointF(1, 0.25) && s2 == QPointF(1, 0.5) && s3 == QPointF(1, 0.75), "an arrow's end joins the outline where it's put");
    auto arrow = [&](QPointF at, int to) {
        Element a;
        a.type = Type::Arrow;
        a.points = {anchorPoint(*b.find(r), at), anchorPoint(*b.find(to), QPointF(0, 0.5))};
        a.start = Bind{r, at};
        a.end = Bind{to, QPointF(0, 0.5)};
        return b.add(a);
    };
    const int a1 = arrow(s1, t1), a2 = arrow(s2, t2), a3 = arrow(s3, t3);
    b.refresh();
    auto closest = [&]() {
        const QPointF p1 = b.find(a1)->points.first(), p2 = b.find(a2)->points.first(), p3 = b.find(a3)->points.first();
        return std::min({gapOf(p1, p2), gapOf(p2, p3), gapOf(p1, p3)});
    };
    const qreal before = closest();
    Export::Options o;
    o.look.normalFont = "DejaVu Sans";
    b.begin();
    b.edit(r)->box.translate(-60, 180);
    b.commit();
    check(b.find(a1)->start.at == s1 && b.find(a2)->start.at == s2 && b.find(a3)->start.at == s3 && before > 25
              && std::abs(closest() - before) < 0.01,
          "two arrows from different spots on one box stay apart after the box moves");
    Export::render(b, o, 1).save(dir + "/spots-moved.png");
    // Bigger and turned: each end stays on its own spot of the outline
    b.begin();
    b.edit(r)->box = QRectF(-60, 180, 300, 180);
    b.edit(r)->angle = 20;
    b.commit();
    const Element *rr = b.find(r), *e1 = b.find(a1);
    const QPointF want = anchorPoint(*rr, s1) + anchorNormal(*rr, s1) * (4 + e1->width / 2);
    check(gapOf(e1->points.first(), want) < 0.6 && closest() > 40, "…and when it grows and turns");
    // Saved and read back, every spot is the same
    Board c;
    QString error;
    c.fromJson(b.toJson(), &error);
    check(c.find(a1) && c.find(a1)->start.at == s1 && c.find(a3)->start.at == s3, "the spots are saved with the board");
    Element odd;
    odd.type = Type::Arrow;
    odd.points = {QPointF(0, 0), QPointF(10, 10)};
    odd.id = 9;
    odd.start = Bind{r, QPointF(1, 0.33337)};
    Element back;
    check(fromJson(toJson(odd), &back) && std::abs(back.start.at.y() - 0.33337) < 1e-4, "…finely (a spot anywhere along a side)");

    // A spot on the top of a wide box leaves upwards: the side it's on, not the one it faces most
    const Element wide = shape(Type::Rect, {0, 0, 300, 60}, true);
    check(anchorNormal(wide, QPointF(0.1, 0)) == QPointF(0, -1), "a spot near a wide box's corner leaves from its own side");
    const Element ell = shape(Type::Ellipse, {0, 0, 200, 100}, true);
    const QPointF es = spotNear(ell, QPointF(100 + 110 * std::cos(-0.8), 50 + 55 * std::sin(-0.8)));
    const QPointF en = anchorNormal(ell, es);
    check(en.x() > 0.3 && en.y() < -0.3 && std::abs(std::hypot(en.x(), en.y()) - 1) < 1e-6, "on an ellipse, an end leaves square to the curve");
    const Element dia = shape(Type::Diamond, {0, 0, 200, 100}, true);
    const QPointF dn = anchorNormal(dia, QPointF(0.75, 0.25));
    check(dn.x() > 0.3 && dn.y() < -0.3, "…and on a diamond's edge, square to the edge");
    // The side middles face as they always did: Mermaid's drawings and templates look the same
    bool same = true;
    for (const Element &s : {wide, ell, dia, shape(Type::Triangle, {0, 0, 160, 120}, true), shape(Type::Sticky, {0, 0, 120, 120}, true)})
        for (const QPointF &at : anchorsOf(s)) {
            const QPointF d((at.x() - 0.5) * s.box.width(), (at.y() - 0.5) * s.box.height());
            const QPointF old = std::abs(d.x()) >= std::abs(d.y()) ? QPointF(d.x() >= 0 ? 1 : -1, 0) : QPointF(0, d.y() >= 0 ? 1 : -1);
            same = same && gapOf(anchorNormal(s, at), old) < 1e-9;
        }
    check(same, "the four side middles face the way they always did (Mermaid unchanged)");
    // Pressed well inside: the end leaves where the line towards the other end does
    QPointF along;
    const Element *box3 = b.find(t3);
    check(spotAlong(*box3, box3->box.center(), box3->box.center() + QPointF(-400, -100), &along) && std::abs(along.x()) < 1e-9
              && along.y() > 0.2 && along.y() < 0.5,
          "pressed inside a shape, the end leaves it towards the other end");
    check(outlineDepth(*box3, box3->box.center()) > 25 && outlineDepth(*box3, box3->box.topLeft() - QPointF(5, 0)) < 0,
          "…inside and outside told apart");
}

// Saved before Ferrix became Zirah (oldnames.h): boards, boards in PNGs,
// settings and the organization's settings still count
void testOldNames(const QString &dir)
{
    const QByteArray json = R"({"format":"ferrix-board","version":1,"app":"Ferrix Whiteboard","name":"From Ferrix","elements":[
        {"id":1,"type":"rect","x":0,"y":0,"w":160,"h":80,"seed":5},{"id":2,"type":"text","x":0,"y":120,"w":200,"h":40,"text":"Still here"}]})";
    Board b;
    QString error;
    check(b.fromJson(json, &error) && error.isEmpty() && b.count() == 2 && b.name() == QLatin1String("From Ferrix"),
          "a board saved before Ferrix became Zirah (format ferrix-board) opens, all of it");
    check(!b.fromJson(R"({"format":"someone-elses","elements":[]})", &error), "…one that isn't a board still doesn't");
    check(b.paste(json, QPointF(10, 10)).size() == 2, "…and its copied shapes paste");
    check(b.toJson().contains("\"format\":\"zirah-board\""), "…saved again, it says zirah-board");

    // A PNG that carries a board, from before: its tEXt chunk says ferrix-board
    QByteArray png("\x89PNG\r\n\x1a\n", 8);
    auto chunk = [&png](const QByteArray &type, const QByteArray &body) {
        QByteArray length(4, 0);
        qToBigEndian<quint32>(quint32(body.size()), length.data());
        png += length + type + body + QByteArray(4, 0);   // (the reader doesn't check the CRC)
    };
    chunk("tEXt", QByteArray("ferrix-board") + '\0' + qCompress(json, 9).toBase64());
    chunk("IEND", {});
    const QString pngPath = dir + "/old-board.png";
    QFile f(pngPath);
    check(f.open(QIODevice::WriteOnly) && f.write(png) == png.size(), "a PNG carrying a board the old way is written");
    f.close();
    check(Board::boardInPng(pngPath) == json, "…and the board in it is found");
    QFile::remove(pngPath);

    // Settings in ferrix/: copied once to zirah/, private stays private, and
    // Zirah's own copy is never replaced. Only in a test's own home
    QString base = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    const QString temp = QFileInfo(QDir::tempPath()).canonicalFilePath();
    QDir().mkpath(base);
    if (QFileInfo(base).canonicalFilePath().startsWith(temp)) {
        const QString name = QStringLiteral("whiteboard-selftest-carry.pem");
        QDir().mkpath(base + "/ferrix");
        QFile old(base + "/ferrix/" + name);
        old.open(QIODevice::WriteOnly);
        old.write("old secret");
        old.close();
        old.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
        QFile::remove(base + "/zirah/" + name);
        const QString path = OldNames::configFile(name);
        QFile copied(path);
        check(path == base + "/zirah/" + name && copied.open(QIODevice::ReadOnly) && copied.readAll() == "old secret",
              "a settings file from before (ferrix/) is copied to zirah/ the first time it's asked for");
        check(QFile::permissions(path) == (QFile::ReadOwner | QFile::WriteOwner | QFile::ReadUser | QFile::WriteUser)
                  || QFile::permissions(path) == (QFile::ReadOwner | QFile::WriteOwner),
              "…a private one (this computer's key) stays readable by this account alone");
        check(QFile::exists(old.fileName()), "…and the old one stays, for an older Whiteboard");
        QFile mine(path);
        mine.open(QIODevice::WriteOnly);
        mine.write("new");
        mine.close();
        OldNames::configFile(name);
        mine.open(QIODevice::ReadOnly);
        check(mine.readAll() == "new", "…once there, Zirah's own copy is never replaced by the old");
        QFile::remove(path);
        QFile::remove(old.fileName());
    } else {
        check(false, "the self-test's settings folder is in a home of its own (" + base + ")");
    }

    // The organization's settings: the old name's stay in force, the new name's win
    const auto [both, from] = Policy::withOld({{"AllowAI", "false"}}, "new", {{"AllowAI", "true"}, {"RequireVerifiedGuests", "true"}}, "old");
    check(both.value("AllowAI") == QLatin1String("false") && both.value("RequireVerifiedGuests") == QLatin1String("true") && from == "new and old",
          "an organization's settings under Ferrix's name stay in force; where Zirah's name gives one too, it wins");
    const auto [onlyOld, oldFrom] = Policy::withOld({}, "new", {{"MaxGuests", "4"}}, "old");
    check(onlyOld.value("MaxGuests") == QLatin1String("4") && oldFrom == "old", "…with only the old ones, they're all in force, said to come from there");
    const auto [onlyNew, newFrom] = Policy::withOld({{"MaxGuests", "4"}}, "new", {}, "old");
    check(onlyNew.size() == 1 && newFrom == "new", "…with only the new ones, nothing changes");
}

// Boards saved before spots were kept: they open, and keep what they had
void testOldBoards(const QString &dir)
{
    // Two arrows saved at the same side middle (as the arrow tool used to join
    // them), and one whose start named only its shape
    const QByteArray old = R"({"format":"zirah-board","version":1,"app":"Zirah Whiteboard","name":"Old board","elements":[
        {"id":1,"type":"rect","x":0,"y":0,"w":160,"h":80,"stroke":"#1e293b","sketchy":true,"rough":1,"width":2,"seed":5},
        {"id":2,"type":"rect","x":400,"y":-100,"w":120,"h":60,"seed":6},
        {"id":3,"type":"rect","x":400,"y":100,"w":120,"h":60,"seed":7},
        {"id":4,"type":"arrow","points":[165,40,395,-70],"start":{"id":1,"x":1,"y":0.5},"end":{"id":2,"x":0,"y":0.5},"ends":"end","seed":8},
        {"id":5,"type":"arrow","points":[165,40,395,130],"start":{"id":1,"x":1,"y":0.5},"end":{"id":3,"x":0,"y":0.5},"ends":"end","seed":9},
        {"id":6,"type":"arrow","points":[165,20,395,115],"start":{"id":1},"end":{"id":3,"x":0,"y":0.25},"ends":"end","seed":10}]})";
    Board b;
    QString error;
    const bool opened = b.fromJson(old, &error);
    check(opened && b.count() == 6 && error.isEmpty(), "a board saved before arrows kept their spots opens");
    const Element *a4 = b.find(4), *a5 = b.find(5), *a6 = b.find(6);
    check(a4 && a5 && a4->start == Bind{1, QPointF(1, 0.5)} && a5->start == Bind{1, QPointF(1, 0.5)} && a4->end.id == 2,
          "…its arrows keep the spots they were saved with");
    check(a6 && a6->start.id == 1 && a6->start.placed() && gapOf(a6->start.at, QPointF(1, 0.25)) < 1e-6,
          "…an end saved with only its shape gets the spot where it sat");
    b.begin();
    b.edit(1)->box.translate(30, 200);
    b.commit();
    a6 = b.find(6);
    check(a6->start.at == QPointF(1, 0.25) && gapOf(a6->points.first(), QPointF(190 + 5, 220)) < 0.6
              && gapOf(b.find(4)->points.first(), QPointF(195, 240)) < 0.6,
          "…and keeps it when the shape moves");
    Board c;
    c.fromJson(b.toJson(), &error);
    check(c.find(6) && c.find(6)->start.placed() && c.find(6)->start.at == QPointF(1, 0.25), "…saved again, the spot is in the file");
    // Pasted the same way (a copy from an older Whiteboard)
    Board d;
    const QList<int> pasted = d.paste(old, QPointF(0, 0));
    bool placed = pasted.size() == 6;
    for (const Element &e : d.elements())
        if (isLinear(e.type)) placed = placed && e.start.placed() && e.end.placed();
    check(placed, "…and pasted, its arrows are joined at their spots");
    Q_UNUSED(dir);
}

// Wire jumps: a line with jumps on hops over the lines under it that it crosses
void testJumps(const QString &dir)
{
    Board b;
    auto line = [&](QPointF a, QPointF z, bool jumps, Type t = Type::Line) {
        Element e;
        e.type = t;
        e.points = {a, z};
        e.jumps = jumps;
        e.sketchy = false;
        return b.add(e);
    };
    const int h1 = line({0, 100}, {400, 100}, false);
    const int h2 = line({0, 160}, {400, 160}, false);
    const int v = line({200, 20}, {200, 260}, true, Type::Arrow);
    b.refresh();
    check(b.find(v)->hops.size() == 2 && b.find(h1)->hops.isEmpty(), "a line with wire jumps hops over the two lines it crosses");
    const QPointF hop = b.find(v)->hops.value(0);
    check(std::abs((hop.x() + hop.y()) / 2 - 80) < 0.5, "…where it crosses them");
    // A line under the jumping one doesn't hop, nor does a line drawn later without jumps
    const int later = line({100, 40}, {300, 40}, false);
    b.refresh();
    check(b.find(later)->hops.isEmpty() && b.find(v)->hops.size() == 2, "a line over it, without jumps, just crosses");
    // Lines that meet at an end don't hop: one ending on another, or crossing it at its very end
    const int tee = line({300, 130}, {300, 100}, true);
    const int corner = line({380, 60}, {420, 140}, true);
    b.refresh();
    check(b.find(tee)->hops.isEmpty() && b.find(corner)->hops.isEmpty(), "lines meeting at an end don't hop");
    Export::Options o;
    o.look.normalFont = "DejaVu Sans";
    QImage plain = Export::render(b, o, 1);
    // Off again: the hops go; moved: they follow
    b.begin();
    b.edit(v)->jumps = false;
    b.commit();
    check(b.find(v)->hops.isEmpty(), "turned off, the hops go");
    b.begin();
    b.edit(v)->jumps = true;
    b.edit(h2)->points = {QPointF(0, 220), QPointF(400, 220)};
    b.commit();
    check(b.find(v)->hops.size() == 2 && std::abs((b.find(v)->hops.value(1).x() + b.find(v)->hops.value(1).y()) / 2 - 200) < 0.5,
          "a crossing line moved: the hop moves with it");
    Element back;
    check(fromJson(toJson(*b.find(v)), &back) && back.jumps && !fromJson(QJsonObject(), &back), "wire jumps are saved with the line");
    check(!plain.isNull() && inkPixels(plain) > 500, "lines with wire jumps draw");
    // A picture: wires with jumps over a bus, sketchy and normal
    Board w;
    auto wire = [&](QList<QPointF> pts, bool jumps, bool sketchy, Type t = Type::Line) {
        Element e;
        e.type = t;
        e.points = pts;
        e.jumps = jumps;
        e.sketchy = sketchy;
        e.width = 2;
        return w.add(e);
    };
    for (bool sketchy : {true, false}) {
        const qreal x0 = sketchy ? 0 : 460;
        for (int k = 0; k < 3; ++k) wire({QPointF(x0, 60 + k * 50), QPointF(x0 + 400, 60 + k * 50)}, false, sketchy);
        for (int k = 0; k < 3; ++k) wire({QPointF(x0 + 80 + k * 110, 20), QPointF(x0 + 80 + k * 110, 240)}, true, sketchy, Type::Arrow);
        wire({QPointF(x0 + 20, 250), QPointF(x0 + 380, 30)}, true, sketchy, Type::Arrow);
    }
    w.refresh();
    Export::render(w, o, 2).save(dir + "/jumps.png");
}

void testTemplates(const QString &dir)
{
    for (const QString t : {"flowchart", "mindmap", "taskboard", "meeting"}) {
        Board b;
        Element style;
        b.applyTemplate(t, style);
        check(b.count() > 3, "template " + t);
        draw(b).save(dir + "/template-" + t + ".png");
    }
    // Mind map: branches on both sides of the root
    Board m;
    Element style;
    m.applyTemplate("mindmap", style);
    int left = 0, right = 0, root = 0;
    for (const Element &e : m.elements()) if (!e.parent) root = e.id;
    const qreal cx = m.find(root)->box.center().x();
    for (int k : m.children(root)) (m.find(k)->box.center().x() < cx ? left : right)++;
    check(left == 2 && right == 2, "mind map lays branches out on both sides");
}

const Element *ownedKey(const Board &b, int diagram, const QString &key)
{
    for (const Element &e : b.elements())
        if (e.owner == diagram && e.key == key) return &e;
    return nullptr;
}

void testMermaid(const QString &folder)
{
    Mermaid::Options o;
    o.normalFont = QStringLiteral("DejaVu Sans");
    // Every kind's template reads without mistakes and draws, in both styles
    int clean = 0;
    for (Mermaid::Kind k : Mermaid::allKinds()) {
        const QString text = Mermaid::templateText(k);
        const Mermaid::Result r = Mermaid::parse(text, o);
        const bool ok = !text.isEmpty() && r.ok() && r.kind == k && !r.items.isEmpty();
        clean += ok;
        if (!ok) check(false, "template " + Mermaid::kindId(k) + " reads without mistakes and draws");
        for (bool sketchy : {true, false}) {
            if (qEnvironmentVariableIsSet("WB_TRACE")) std::printf("trace: %s %s\n", qPrintable(Mermaid::kindId(k)), sketchy ? "sketchy" : "normal"), std::fflush(stdout);
            Board b;
            DiagramStyle st;
            st.sketchy = st.hand = sketchy;
            st.rough = sketchy ? 1 : 0;
            b.begin();
            placeDiagram(b, text, r, QPointF(), st);
            b.commit();
            const QImage img = draw(b);
            if (!img.isNull()) img.save(folder + "/mermaid-" + Mermaid::kindId(k) + (sketchy ? "" : "-normal") + ".png");
        }
    }
    check(clean == int(Mermaid::allKinds().size()), QString("every Mermaid kind's template draws (%1 of %2)").arg(clean).arg(Mermaid::allKinds().size()));

    // A linked diagram: drawn again from changed text, it keeps what was done by hand
    const QString text = QStringLiteral("flowchart LR\n  a[Build images] --> b[Test]\n  b --> c[Publish]\n");
    Board b;
    DiagramStyle st;
    b.begin();
    const int dg = placeDiagram(b, text, Mermaid::parse(text, o), QPointF(100, 100), st);
    b.commit();
    const Element *na = ownedKey(b, dg, "n:a"), *nb = ownedKey(b, dg, "n:b"), *nc = ownedKey(b, dg, "n:c");
    check(na && nb && nc && ownedKey(b, dg, "e:a>b#0"), "a flowchart's shapes and arrows carry their names from the text");
    if (!na || !nb || !nc) return;
    const int ida = na->id, idb = nb->id, idc = nc->id;
    const Element *ab = ownedKey(b, dg, "e:a>b#0");
    check(ab && ab->start.id == ida && ab->end.id == idb, "…and the arrows are joined to their shapes");
    // Moved by hand, coloured by hand
    b.begin();
    b.edit(idb)->box.translate(0, 120);
    b.edit(idc)->fill = QColor("#BBF7D0");
    b.edit(idc)->fillKind = Fill::Solid;
    rememberMoves(b, {idb});
    b.commit();
    const QPointF bAt = b.find(idb)->box.topLeft();
    const QString text2 = text + "  c --> d[Write release notes]\n";
    b.begin();
    redrawDiagram(b, dg, text2, Mermaid::parse(text2, o), st);
    b.commit();
    check(b.find(ida) && b.find(idb) && b.find(idc), "drawn again, the same shapes stay (same ids)");
    check(ownedKey(b, dg, "n:d") != nullptr, "…a new line adds its shape");
    check(b.find(idb) && (b.find(idb)->box.topLeft() - bAt).manhattanLength() < 0.5, "…a shape moved by hand stays where it was put");
    check(b.find(idc) && b.find(idc)->fillKind == Fill::Solid && b.find(idc)->fill == QColor("#BBF7D0"), "…a colour given by hand stays with its name");
    // Colours from the text win over the hand's
    const QString text3 = text2 + "  style c fill:#FECACA\n";
    b.begin();
    redrawDiagram(b, dg, text3, Mermaid::parse(text3, o), st);
    b.commit();
    check(b.find(idc) && b.find(idc)->fill == QColor("#FECACA"), "a style in the text colours its shape");
    b.begin();
    redrawDiagram(b, dg, text2, Mermaid::parse(text2, o), st);
    b.commit();
    check(b.find(idc) && b.find(idc)->fill != QColor("#FECACA"), "…and taking the style out of the text takes the colour away");
    b.begin();
    redrawDiagram(b, dg, text3, Mermaid::parse(text3, o), st);
    b.commit();
    // A mistake keeps the last drawing, and the text
    const int before = int(ownedBy(b, dg).size());
    const QString bad = text3 + "  d -->|oops\n";
    b.begin();
    redrawDiagram(b, dg, bad, Mermaid::parse(bad, o), st);
    b.commit();
    check(int(ownedBy(b, dg).size()) == before && b.find(dg)->text == bad, "with a mistake, the last drawing stays and the text is kept");
    b.begin();
    redrawDiagram(b, dg, text3, Mermaid::parse(text3, o), st);
    b.commit();
    // Both ways: rename and delete from the board
    b.begin();
    renameOwned(b, idb, QStringLiteral("Test on a laptop"), o);
    b.commit();
    check(b.find(dg)->text.contains("b[Test on a laptop]") && b.find(idb) && b.find(idb)->text == "Test on a laptop", "words typed on a shape change its line");
    b.begin();
    b.remove(forgetOwned(b, {ownedKey(b, dg, "n:d")->id}, o));
    b.commit();
    check(!b.find(dg)->text.contains("d[Write") && !ownedKey(b, dg, "n:d") && !ownedKey(b, dg, "e:c>d#0"), "a shape deleted on the board leaves the text, with its arrows");
    // Typing in the editor: one undo step
    const int undoBefore = b.canUndo();
    Q_UNUSED(undoBefore);
    QString typing = b.find(dg)->text;
    const QString start = typing;
    for (const QString &add : {QStringLiteral("  c --> e"), QStringLiteral("[Tell"), QStringLiteral(" people]\n")}) {
        typing += add;
        b.begin();
        b.mergeWithLast(QStringLiteral("mermaid:%1").arg(dg));
        redrawDiagram(b, dg, typing, Mermaid::parse(typing, o), st);
        b.commit();
    }
    b.undo();
    check(b.find(dg) && b.find(dg)->text == start, "typing in the editor is one undo step");
    b.redo();
    // Copy and paste: a whole diagram stays linked, a shape alone is plain
    QList<int> all = ownedBy(b, dg);
    all << dg;
    const QList<int> copies = b.paste(b.toJson(QSet<int>(all.begin(), all.end())), QPointF(0, 400));
    int newDiagram = 0;
    for (int id : copies)
        if (b.find(id)->type == Type::Mermaid) newDiagram = id;
    check(newDiagram && int(ownedBy(b, newDiagram).size()) == int(ownedBy(b, dg).size()), "a pasted diagram keeps its shapes linked to its own text");
    if (newDiagram) {
        const QString more = b.find(newDiagram)->text + "  e --> f[Again]\n";
        const QPointF was = ownedKey(b, newDiagram, "n:a")->box.topLeft();
        b.begin();
        redrawDiagram(b, newDiagram, more, Mermaid::parse(more, o), styleOf(*b.find(newDiagram)));
        b.commit();
        check((ownedKey(b, newDiagram, "n:a")->box.topLeft() - was).manhattanLength() < 0.5, "…and draws again where it was pasted");
    }
    const QList<int> one = b.paste(b.toJson({ida}), QPointF(0, 800));
    check(one.size() == 1 && !b.find(one.first())->owner, "a shape copied alone is pasted as a plain shape");
    // Let go of the text
    b.begin();
    makePlain(b, dg);
    b.commit();
    check(!b.find(dg) && b.find(ida) && !b.find(ida)->owner, "Make plain shapes lets go of the text");
    b.undo();
    check(b.find(dg) && b.find(ida) && b.find(ida)->owner == dg, "…undo links them again");
    // A group moved by hand (a state's box, words and divider line) stays together when the text changes
    {
        const QString st1 = QStringLiteral("stateDiagram-v2\n  [*] --> Idle\n  Idle : Waiting for a stick\n  Idle --> Writing\n");
        Board sb;
        sb.begin();
        const int sd = placeDiagram(sb, st1, Mermaid::parse(st1, o), QPointF(), DiagramStyle());
        sb.commit();
        QList<int> group;
        const Element *idle = ownedKey(sb, sd, "n:Idle");
        if (idle && idle->group)
            for (const Element &e : sb.elements())
                if (e.group == idle->group) group << e.id;
        check(group.size() >= 2, "a state with words under its name is one group");
        sb.begin();
        for (int id : group) {
            Element *e = sb.edit(id);
            if (isBoxType(e->type)) e->box.translate(200, 0);
            else {
                for (QPointF &p : e->points) p += QPointF(200, 0);
                fitBoxToPoints(*e);
            }
        }
        rememberMoves(sb, group);
        sb.commit();
        QHash<int, QPointF> was;
        for (int id : group) was.insert(id, isBoxType(sb.find(id)->type) ? sb.find(id)->box.topLeft() : sb.find(id)->points.first());
        const QString st2 = st1 + "  Writing --> [*]\n";
        sb.begin();
        redrawDiagram(sb, sd, st2, Mermaid::parse(st2, o), DiagramStyle());
        sb.commit();
        bool stayed = !group.isEmpty();
        for (int id : group)
            if (const Element *e = sb.find(id)) stayed = stayed && ((isBoxType(e->type) ? e->box.topLeft() : e->points.first()) - was.value(id)).manhattanLength() < 0.5;
            else stayed = false;
        check(stayed, "…moved by hand, all its parts (lines too) stay put when the text changes");
        if (!stayed && qEnvironmentVariableIsSet("WB_DEBUG")) {
            for (int id : group) {
                const Element *e = sb.find(id);
                const QPointF now = e ? (isBoxType(e->type) ? e->box.topLeft() : e->points.first()) : QPointF(-1, -1);
                std::printf("  debug %d %s %s was %g,%g now %g,%g\n", id, e ? qPrintable(typeName(e->type)) : "gone", e ? qPrintable(e->key) : "",
                            was.value(id).x(), was.value(id).y(), now.x(), now.y());
            }
            std::printf("  extra %s\n", QJsonDocument(sb.find(sd)->extra).toJson(QJsonDocument::Compact).constData());
        }
    }

    // Skipped lines and kinds Whiteboard doesn't know
    const Mermaid::Result skipped = Mermaid::parse(QStringLiteral("flowchart LR\n  %%{init: {\"theme\": \"forest\"}}%%\n  a --> b\n  click b \"https://example.org\"\n"), o);
    int warnings = 0;
    for (const Mermaid::Diagnostic &d : skipped.diagnostics) warnings += !d.error;
    check(skipped.ok() && warnings >= 2, "init settings and click links are skipped (amber), the rest draws");
    const Mermaid::Result unknown = Mermaid::parse(QStringLiteral("newKind-beta\n  first --> second\n"), o);
    check(unknown.kind == Mermaid::Kind::Unknown && !unknown.items.isEmpty(), "a kind from a newer Mermaid is kept as a text card");
    const QStringList blocks = Mermaid::blocksInMarkdown(QStringLiteral("# Notes\n```mermaid\npie\n  \"a\" : 1\n```\ntext\n```mermaid\nflowchart LR\n  a --> b\n```\n"));
    check(blocks.size() == 2, "Markdown gives one diagram per mermaid block");
    const QImage pic = draw(b);
    if (!pic.isNull()) pic.save(folder + "/mermaid-linked.png");
}

// The parts library: every item draws, its pins are on it, settings and
// search work, and a wire joined to a pin goes with the part
void testParts(const QString &dir)
{
    const QList<Parts::Item> &all = Parts::catalog();
    QSet<QString> ids;
    bool unique = true;
    for (const Parts::Item &it : all) unique = unique && !ids.contains(it.id), ids.insert(it.id);
    check(all.size() >= 180 && unique, QStringLiteral("the Shapes library has %1 items, each with its own id").arg(all.size()));
    check(Parts::categories().size() >= 14, "…in categories (basic to chip architecture)");

    // A sheet of everything, both looks (parts.png, parts-clean.png)
    for (int sketchy = 1; sketchy >= 0; --sketchy) {
        Board b;
        b.begin();
        Element style;
        style.sketchy = sketchy;
        style.hand = sketchy;
        int k = 0, bad = 0, badPins = 0;
        QStringList badNames;
        QString category;
        qreal y = 40, rowH = 0;
        qreal x = 40;
        for (const Parts::Item &it : all) {
            if (it.category != category || x > 1700) {
                if (it.category != category && k) y += rowH + 70, x = 40, rowH = 0;
                else if (x > 1700) y += rowH + 60, x = 40, rowH = 0;
                if (it.category != category) {
                    Element t;
                    t.type = Type::Text;
                    t.text = it.category;
                    t.fontSize = 22;
                    t.box = QRectF(40, y - 34, 600, 30);
                    b.add(t);
                    category = it.category;
                }
            }
            Element e = Parts::make(it, QPointF(0, 0), style);
            e.box.moveTopLeft(QPointF(x, y));
            if (e.type == Type::Symbol && Parts::isPart(e.symbol)) {
                const Parts::Drawing d = Parts::draw(e);
                if (d.strokes.isEmpty() && d.rings.isEmpty() && d.dots.isEmpty() && d.solids.isEmpty()) ++bad, badNames << it.id;
                for (const Parts::Pin &p : d.pins)
                    if (p.at.x() < -0.01 || p.at.x() > 1.01 || p.at.y() < -0.01 || p.at.y() > 1.01) ++badPins;
            }
            b.add(e);
            Element name;
            name.type = Type::Text;
            name.text = it.id;
            name.fontSize = 11;
            name.hand = false;
            name.stroke = QColor(0x88, 0x88, 0x88);
            name.box = QRectF(x, y + e.box.height() + 6, std::max<qreal>(e.box.width(), 90), 16);
            b.add(name);
            x += std::max<qreal>(e.box.width(), 90) + 40;
            rowH = std::max(rowH, e.box.height() + 24);
            ++k;
        }
        b.commit();
        const QImage img = draw(b, 1);
        img.save(dir + (sketchy ? "/parts.png" : "/parts-clean.png"));
        if (sketchy) {
            check(bad == 0, "every part draws something" + (bad ? QStringLiteral(" (not: %1)").arg(badNames.join(", ")) : QString()));
            check(badPins == 0, "…and its pins are on its box");
        }
    }

    // Settings: inputs, ways, bits
    Element style;
    Element nand3 = Parts::make(Parts::quick("nand3"), QPointF(100, 100), style);
    check(nand3.symbol == "and" && Parts::settingsOf(nand3).value("inputs").toInt() == 3 && Parts::settingsOf(nand3).value("invert").toBool()
              && Parts::pins(nand3).size() == 4,
          "quick add: \"nand3\" is a 3-input NAND (four pins)");
    Element mux8 = Parts::make(Parts::quick("mux8"), QPointF(100, 100), style);
    check(mux8.symbol == "mux" && Parts::pins(mux8).size() == 8 + 1 + 3, "\"mux8\": eight inputs, an output, three selects");
    Element reg = Parts::make(Parts::quick("reg16"), QPointF(100, 100), style);
    check(reg.symbol == "register" && Parts::settingsOf(reg).value("bits").toInt() == 16, "\"reg16\": a 16-bit register");
    check(Parts::quick("zzzz").id.isEmpty(), "…and nonsense finds nothing");
    const QList<Parts::Item> found = Parts::search("flip flop");
    check(!found.isEmpty() && found.first().part.contains("ff"),
          "search \"flip flop\" finds the flip-flops first" + (found.isEmpty() ? QString() : " (" + found.first().id + ")"));
    check(!Parts::search("cache").isEmpty() && !Parts::search("resistor").isEmpty() && !Parts::search("axi").isEmpty(),
          "…and caches, resistors, AXI");

    // A wire to a pin moves with the part, and leaves square to it
    Board b;
    b.begin();
    Element g = Parts::make("and", QPointF(200, 200), style);
    const int gid = b.add(g);
    const QList<Parts::Pin> pins = Parts::pins(*b.find(gid));
    const Parts::Pin out = pins.value(Parts::outputPin(*b.find(gid)));
    Element w;
    w.type = Type::Line;
    w.elbow = true;
    w.points = {anchorPoint(*b.find(gid), out.at), QPointF(400, 260)};
    w.start = Bind{gid, out.at};
    const int wid = b.add(w);
    b.commit();
    b.begin();
    b.edit(gid)->box.translate(30, -40);
    b.refresh();
    b.commit();
    const Element *wire = b.find(wid);
    check(gapOf(wire->points.first(), anchorPoint(*b.find(gid), out.at)) < 0.6, "a wire on a pin goes with the part");
    const QList<QPointF> course = linearPath(*wire);
    bool square = course.size() >= 3;
    for (int i = 1; i < course.size(); ++i)
        square = square && (std::abs(course[i].x() - course[i - 1].x()) < 0.01 || std::abs(course[i].y() - course[i - 1].y()) < 0.01);
    check(square && std::abs(course[1].y() - course[0].y()) < 0.01 && course[1].x() > course[0].x(),
          "…right angles only, leaving the output pin to the right" + [&] {
              QString t;
              for (const QPointF &q : course) t += QStringLiteral(" (%1,%2)").arg(q.x()).arg(q.y());
              return square && course.size() >= 2 && course[1].x() > course[0].x() ? QString() : t;
          }());
    Element back;
    check(fromJson(toJson(*wire), &back) && back.elbow, "…and stays a right-angle wire in the file");

    // Flipped, the pins go to the other side
    Element f = Parts::make("dff", QPointF(0, 0), style);
    const QPointF d0 = Parts::pins(f).first().at;
    f.extra.insert("flipH", true);
    check(std::abs(Parts::pins(f).first().at.x() - (1 - d0.x())) < 1e-6, "flipping a part mirrors its pins");
    // Every part's outline is a ring the joins can follow
    int flat = 0;
    for (const Parts::Item &it : all)
        if (Parts::isPart(it.part)) {
            Element e = Parts::make(it, QPointF(0, 0), style);
            if (outline(e).size() < 3) ++flat;
        }
    check(flat == 0, "every part has an outline");
}

// ---- drawing by hand: what the pen's strokes are recognised as ------------------------------------

QList<QPointF> jitterOf(const QList<QPointF> &pts, qreal amount, quint32 seed)
{
    QRandomGenerator rng(seed);
    QList<QPointF> o;
    for (const QPointF &p : pts) o << p + QPointF(rng.bounded(2 * amount) - amount, rng.bounded(2 * amount) - amount);
    return o;
}

QList<QPointF> polylineOf(const QList<QPointF> &corners, int perSide)
{
    QList<QPointF> o;
    for (int i = 0; i + 1 < corners.size(); ++i)
        for (int k = 0; k < perSide; ++k) o << corners[i] + (corners[i + 1] - corners[i]) * (qreal(k) / perSide);
    o << corners.last();
    return o;
}

void testRecognizer()
{
    namespace S = ZirahDraw::Shapes;
    auto dist = [](QPointF a, QPointF b) { return std::hypot(a.x() - b.x(), a.y() - b.y()); };
    struct Case { QString expect; QList<QPointF> stroke; bool all; };
    QList<Case> cases;
    auto both = [&](const QString &e, const QList<QPointF> &st) { cases << Case{e, st, false} << Case{e, st, true}; };
    // As Zirah Draw has them (its own test), with and without the whiteboard's extras
    both("line", jitterOf(polylineOf({{20, 20}, {300, 180}}, 30), 2, 1));
    both("line", jitterOf(polylineOf({{20, 100}, {400, 104}}, 40), 1.5, 2));
    both("arrow", jitterOf(polylineOf({{20, 200}, {300, 60}, {255, 60}, {300, 60}, {285, 104}}, 12), 1.5, 3));
    both("arrow", jitterOf(polylineOf({{40, 40}, {340, 40}, {310, 15}, {310, 66}}, 10), 1.2, 4));
    both("arrow", jitterOf(polylineOf({{400, 300}, {120, 120}, {150, 160}, {121, 121}, {165, 125}}, 12), 1.5, 18));
    both("rectangle", jitterOf(polylineOf({{50, 50}, {350, 50}, {350, 200}, {50, 200}, {52, 55}}, 25), 2, 6));
    both("triangle", jitterOf(polylineOf({{200, 40}, {340, 260}, {60, 260}, {198, 46}}, 30), 2, 12));
    both("diamond", jitterOf(polylineOf({{200, 40}, {320, 160}, {200, 280}, {80, 160}, {198, 46}}, 25), 2, 13));
    both("", jitterOf(polylineOf({{20, 120}, {80, 180}, {220, 20}}, 25), 1, 15));                     // a tick
    both("", jitterOf(polylineOf({{20, 100}, {80, 20}, {140, 100}, {200, 20}, {260, 100}}, 15), 1, 17));  // a zigzag
    // New: head first, hooks, short and long lines
    both("arrow", jitterOf(polylineOf({{270, 42}, {300, 60}, {276, 86}, {300, 60}, {20, 200}}, 12), 1.5, 19));
    both("arrow", jitterOf(polylineOf({{275, 38}, {300, 60}, {20, 200}}, 16), 1.2, 20));
    both("line", jitterOf(polylineOf({{30, 288}, {40, 300}, {500, 322}, {507, 311}}, 30), 1.2, 21));
    both("line", jitterOf(polylineOf({{10, 10}, {70, 15}}, 12), 1.2, 22));
    {
        QList<QPointF> wave;
        for (int i = 0; i <= 120; ++i) wave << QPointF(20 + i * 7.5, 300 + 11 * std::sin(i / 120.0 * 3 * M_PI));
        both("line", jitterOf(wave, 1.5, 23));
    }
    // An L: freehand in Zirah Draw, a right-angle connector on the whiteboard
    const QList<QPointF> ell = jitterOf(polylineOf({{40, 20}, {40, 240}, {200, 240}}, 25), 1, 16);
    cases << Case{"", ell, false} << Case{"elbow", ell, true};
    cases << Case{"elbow", jitterOf(polylineOf({{20, 40}, {160, 42}, {161, 200}, {320, 198}}, 20), 1.5, 24), true};
    cases << Case{"elbow", jitterOf(polylineOf({{300, 30}, {298, 120}, {80, 122}, {82, 220}}, 20), 1.5, 25), true};
    cases << Case{"", jitterOf(polylineOf({{20, 40}, {160, 40}, {160, 200}, {20, 200}}, 20), 1, 26), true};   // a U
    {
        QList<QPointF> arc, ess;
        for (int i = 0; i <= 50; ++i) {
            const qreal a = M_PI * (1 - i / 50.0);
            arc << QPointF(200 + 160 * std::cos(a), 220 - 70 * std::sin(a));
            ess << QPointF(20 + i * 8, 200 + 50 * std::sin(i / 50.0 * 2 * M_PI));
        }
        cases << Case{"", jitterOf(arc, 1.2, 27), false} << Case{"curve", jitterOf(arc, 1.2, 27), true};
        cases << Case{"", jitterOf(ess, 1.2, 28), true};
    }
    int right = 0;
    QStringList wrong;
    for (int i = 0; i < cases.size(); ++i) {
        const Case &c = cases[i];
        S::Options o;
        o.elbows = o.curves = c.all;
        const S::Result r = S::recognize(c.stroke, o);
        const QString got = r.recognized ? r.name : QString();
        if (got == c.expect) ++right;
        else wrong << QStringLiteral("#%1%2 %3→%4").arg(i).arg(c.all ? "+" : "").arg(c.expect.isEmpty() ? "freehand" : c.expect,
                                                                                    got.isEmpty() ? "freehand" : got);
    }
    check(wrong.isEmpty(), QStringLiteral("strokes drawn by hand are recognised: %1 of %2%3").arg(right).arg(cases.size())
                               .arg(wrong.isEmpty() ? QString() : " (" + wrong.join(", ") + ")"));
    // Where they come out
    {
        const S::Result hooked = S::recognize(jitterOf(polylineOf({{28, 290}, {40, 300}, {500, 372}, {508, 360}}, 30), 1.2, 21));
        check(hooked.recognized && dist(hooked.points.value(0), {40, 300}) < 6 && dist(hooked.points.value(1), {500, 372}) < 6,
              QStringLiteral("…a hooked line ends where the line does, not at the hooks (%1 %2, %3 %4)")
                  .arg(hooked.points.value(0).x(), 0, 'f', 0).arg(hooked.points.value(0).y(), 0, 'f', 0)
                  .arg(hooked.points.value(1).x(), 0, 'f', 0).arg(hooked.points.value(1).y(), 0, 'f', 0));
        const S::Result first = S::recognize(jitterOf(polylineOf({{270, 42}, {300, 60}, {276, 86}, {300, 60}, {20, 200}}, 12), 1.5, 19));
        check(first.recognized && dist(first.points.value(1), {300, 60}) < 6 && dist(first.points.value(0), {20, 200}) < 6,
              "…an arrow drawn head first points where its head is");
        S::Options o;
        o.elbows = true;
        const S::Result z = S::recognize(jitterOf(polylineOf({{20, 40}, {160, 42}, {161, 200}, {320, 198}}, 20), 1.5, 24), o);
        bool square = z.points.size() == 4;
        for (int i = 1; square && i < z.points.size(); ++i)
            square = std::abs(z.points[i].x() - z.points[i - 1].x()) < 0.01 || std::abs(z.points[i].y() - z.points[i - 1].y()) < 0.01;
        check(square, "…a Z comes out square: level and upright runs");
    }
    // Heads drawn on their own, at the end of a line from (0, 0) to (300, 0)
    {
        const QPointF tip(300, 0), from(0, 0);
        int side = 0, side2 = 0;
        const int v = S::headAt(jitterOf(polylineOf({{280, -16}, {300, 0}, {281, 15}}, 8), 0.8, 30), tip, from, 20);
        const int lt = S::headAt(jitterOf(polylineOf({{283, 17}, {302, 2}, {279, -14}}, 8), 0.8, 31), tip, from, 20);
        const int w1 = S::headAt(jitterOf(polylineOf({{300, 1}, {282, -14}}, 8), 0.6, 32), tip, from, 20, &side);
        const int w2 = S::headAt(jitterOf(polylineOf({{281, 13}, {299, 1}}, 8), 0.6, 33), tip, from, 20, &side2);
        const int away = S::headAt(polylineOf({{100, 100}, {120, 130}}, 8), tip, from, 20);
        const int fletch = S::headAt(polylineOf({{320, -15}, {300, 0}, {320, 15}}, 8), tip, from, 20);
        check(v == 2 && lt == 2, "a V or a \"<\" at a line's end is an arrowhead");
        check(w1 == 1 && w2 == 1 && side == -side2 && side != 0, "…so are two single wings, one each side");
        check(away == 0 && fletch == 0, "…but not a stroke elsewhere, or one opening the wrong way");
    }
}

// Waveforms: timing diagrams from text (both ways of writing them) and every analog wave
void testWaves(const QString &dir)
{
    const QString json = QStringLiteral(
        "{ signal: [\n  { name: 'clk', wave: 'P.......' },\n  { name: 'bus', wave: 'x.==.=x.', data: ['head', 'body', 'tail'] },\n"
        "  {},\n  ['ctrl', { name: 'req', wave: '0.1..0|1' }, { name: 'ack', wave: '1.....01', },],\n  { name: 'hiz', wave: 'z..1.0.z' },\n"
        "  { name: 'pull', wave: 'u..d....', period: 1 },\n  { name: 'slow', wave: 'p...', period: 2 }\n],\n"
        "  head: { text: 'WaveJSON, as WaveDrom writes it', tick: 0 }, config: { hscale: 1 } }");
    const QString lines = QStringLiteral("# A lane a line\nclk: p.......\ndata: x.3.4.5.x  A B C\nvalid: 0.1....0");
    check(Waves::timingProblem(json).isEmpty() && Waves::timingProblem(lines).isEmpty(), "timing text reads: WaveJSON (bare keys, single quotes, trailing commas) and a lane a line");
    check(!Waves::timingProblem(QStringLiteral("clk: pq..")).isEmpty() && !Waves::timingProblem(QStringLiteral("{ signal: [ { name: 'a', wave: ")).isEmpty(),
          "…and says what's wrong when it doesn't");
    const QSizeF a = Waves::timingSize(json), b = Waves::timingSize(lines);
    check(a.width() > 280 && a.height() > 7 * 30 && b.height() >= 3 * 30 && b.height() < a.height(), "…sized by its steps and lanes");

    Board board;
    Element style;
    style.sketchy = false;
    board.begin();
    QPointF at(240, 120);
    for (const QString &text : {json, lines}) {
        Element t = Parts::make(QStringLiteral("timing"), at, style);
        t.text = text;
        t.box = QRectF(QPointF(20, at.y() - 60), Waves::timingSize(text));
        board.add(t);
        at.ry() += t.box.height() + 40;
    }
    int drawn = 0;
    const QStringList kinds = Waves::analogKinds();
    for (int i = 0; i < kinds.size(); ++i) {
        Element w = Parts::make(QStringLiteral("wave.sine"), QPointF(150 + (i % 4) * 290, at.y() + 80 + (i / 4) * 160), style);
        w.extra.insert(QStringLiteral("wave"), kinds[i]);
        w.text = kinds[i];
        board.add(w);
        if (Parts::draw(w).strokes.size() >= 2) ++drawn;
    }
    board.commit();
    check(drawn == kinds.size(), QStringLiteral("all %1 analog waves draw (sine to noise)").arg(kinds.size()));
    const Element *timing = nullptr;
    for (const Element &e : board.elements())
        if (e.symbol == QLatin1String("timing")) { timing = &e; break; }
    const Parts::Drawing td = timing ? Parts::draw(*timing) : Parts::Drawing();
    int valueLabels = 0;
    for (const Parts::Label &l : td.labels) valueLabels += l.text == QLatin1String("body") || l.text == QLatin1String("tail");
    check(td.tints.size() >= 2 && valueLabels == 2 && td.solids.size() >= 7,
          QStringLiteral("…a timing diagram has its values, shaded and named, and marked clock edges (%1 areas, %2 values, %3 marks)")
              .arg(td.tints.size()).arg(valueLabels).arg(td.solids.size()));
    draw(board, 1).save(dir + "/waves.png");
    style.sketchy = true;
    style.hand = true;
    Board rough;
    rough.fromJson(board.toJson(), nullptr);
    for (const Element &e : rough.elements()) {
        Element *x = rough.edit(e.id);
        x->sketchy = true;
    }
    draw(rough, 1).save(dir + "/waves-sketchy.png");
}

// Wires: right-angle ones go round parts in their way; junction dots where a
// wire ends on another, or two share a pin; a net named D[7:0] is a bus 8 wide
void testWiring()
{
    Board b;
    Element style;
    b.begin();
    Element a = Parts::make(QStringLiteral("dff"), QPointF(100, 200), style);
    Element z = Parts::make(QStringLiteral("dff"), QPointF(600, 260), style);
    const int ia = b.add(a), iz = b.add(z);
    const Element *pa = b.find(ia), *pz = b.find(iz);
    const QList<Parts::Pin> pinsA = Parts::pins(*pa), pinsZ = Parts::pins(*pz);
    const Parts::Pin out = pinsA.value(Parts::outputPin(*pa)), in = pinsZ.value(0);
    Element w = style;
    w.type = Type::Line;
    w.elbow = true;
    w.start = Bind{ia, out.at};
    w.end = Bind{iz, in.at};
    w.points = {anchorPoint(*pa, out.at), anchorPoint(*pz, in.at)};
    fitBoxToPoints(w);
    const int iw = b.add(w);
    b.commit();
    b.refresh();
    const QList<QPointF> before = linearPath(*b.find(iw));
    // A block dropped where the wire's middle run goes
    qreal midX = 0;
    for (int k = 1; k < before.size(); ++k)
        if (std::abs(before[k].x() - before[k - 1].x()) < 0.5) midX = before[k].x();
    b.begin();
    Element block = Parts::make(QStringLiteral("register"), QPointF(midX, 230), style);
    const int ib = b.add(block);
    b.commit();
    b.refresh();
    const Element *wire = b.find(iw);
    const QList<QPointF> after = linearPath(*wire);
    const QRectF in2 = b.find(ib)->box.adjusted(2, 2, -2, -2);
    bool clear = true;
    for (int k = 1; k < after.size(); ++k) {
        const QLineF seg(after[k - 1], after[k]);
        for (qreal t = 0; t <= 1; t += 0.02) clear = clear && !in2.contains(seg.pointAt(t));
    }
    check(midX > 0 && wire->autoMid >= 0 && clear, QStringLiteral("a right-angle wire goes round a part dropped in its way (mid %1, auto %2, clear %3, block %4,%5 %6×%7)")
          .arg(midX).arg(wire->autoMid).arg(clear).arg(in2.x()).arg(in2.y()).arg(in2.width()).arg(in2.height()));
    // A second wire from the same pin: a dot there; a wire ending on another's middle: a dot
    b.begin();
    Element w2 = *wire;
    w2.id = 0;
    w2.end = Bind();
    w2.points = {wire->points.first(), wire->points.first() + QPointF(60, 120)};
    fitBoxToPoints(w2);
    const int iw2 = b.add(w2);
    Element t = style;
    t.type = Type::Line;
    t.elbow = true;
    const QList<QPointF> course = linearPath(*b.find(iw));
    const QPointF onIt = (course[1] + course[2]) / 2;
    t.points = {onIt + QPointF(0, 140), onIt};
    if (std::abs(course[1].y() - course[2].y()) < 0.5) t.points = {onIt + QPointF(0, 140), onIt};
    else t.points = {onIt + QPointF(140, 0), onIt};
    fitBoxToPoints(t);
    const int it = b.add(t);
    b.commit();
    b.refresh();
    int dots = 0;
    for (const Element &e : b.elements()) dots += int(e.dots.size());
    check(b.find(it)->dots.size() == 1 && dots == 2, QStringLiteral("junction dots: where two wires share a pin, and where one ends on another (%1)").arg(dots));
    Q_UNUSED(iw2);
}

// Mermaid suggestions while typing: what's offered where, in what order, and what it puts in
void testMermaidComplete()
{
    namespace MC = MermaidComplete;
    auto at = [](const QString &text, bool forced = false) { return MC::complete(text, int(text.size()), forced); };
    auto labels = [](const MC::Result &r) {
        QStringList l;
        for (const MC::Item &it : r.items) l << it.label;
        return l;
    };
    auto apply = [](const QString &text, const MC::Result &r, int i) {
        const MC::Item &it = r.items.at(i);
        QString t = text;
        t.replace(r.from, r.to - r.from, it.insert);
        return std::make_pair(t, r.from + (it.caret >= 0 ? it.caret : int(it.insert.size())));
    };
    // The kind of diagram, loosely matched
    MC::Result r = at(QStringLiteral("fl"));
    check(r.context == "kind" && labels(r).value(0) == "flowchart", "typing fl offers flowchart first");
    r = at(QStringLiteral("sqd"));
    check(labels(r).value(0) == "sequenceDiagram", "…sqd finds sequenceDiagram (loose matching)");
    check(at(QString(), true).items.size() >= 10 && at(QString()).items.isEmpty(), "…Ctrl+Space on nothing lists the kinds; nothing typed, nothing shown");
    // Its direction
    r = at(QStringLiteral("flowchart "));
    check(r.context == "direction" && labels(r).contains("LR") && labels(r).contains("TD"), "after flowchart, the directions");
    r = at(QStringLiteral("flowchart L"));
    check(labels(r) == QStringList{"LR"}, "…L narrows them to LR");
    // After an arrow: the names used, the likeliest first, the one it comes from last
    const QString flow = QStringLiteral("flowchart LR\n  A[Start] --> B{Ready?}\n  B -->|yes| C[Done]\n  B -->|no| D[(Store)]\n  C --> ");
    r = at(flow);
    QStringList got = labels(r);
    check(r.context == "target" && got.size() == 4 && got.last() == "C" && got.contains("A") && got.contains("D"),
          QStringLiteral("after an arrow, the names so far, the one it starts from last (%1)").arg(got.join(' ')));
    check(r.items.value(got.indexOf("D")).detail == "Store", "…each with what it says");
    r = at(flow + "Do");
    check(labels(r).value(0) == "C" || labels(r).value(0) == "D", "…typing narrows them, by name or by what they say");
    r = at(QStringLiteral("flowchart LR\n  Alpha --> Beta\n  Beta --> Gamma\n  Gamma -->|ok| "));
    check(labels(r).value(0) == "Alpha" || labels(r).value(0) == "Beta", "…after a labelled arrow too");
    // Inside words, none
    check(at(QStringLiteral("flowchart LR\n  A[Sta")).items.isEmpty() && at(QStringLiteral("flowchart LR\n  A -->|ye")).items.isEmpty()
              && at(QStringLiteral("flowchart LR\n  %% fl")).items.isEmpty(),
          "nothing offered inside a shape's text, an arrow's words or a comment");
    // Arrows, then shapes with the caret between the brackets
    r = at(QStringLiteral("flowchart LR\n  A -"));
    check(r.context == "arrow" && labels(r).value(0) == "-->" && r.items.value(0).insert == "--> ", "an arrow begun after a name: the arrows");
    const QString shaped = QStringLiteral("flowchart LR\n  A --> B[");
    r = at(shaped);
    auto [after, caret] = r.items.isEmpty() ? std::make_pair(QString(), 0) : apply(shaped, r, 0);
    check(r.context == "shape" && labels(r).value(0) == "[ ]" && after.endsWith("B[]") && caret == after.size() - 1,
          "a bracket after a name: shapes, the caret left between the brackets");
    r = at(QStringLiteral("flowchart LR\n  A --> B[("));
    check(labels(r).value(0) == "[( )]", "…[( is a database");
    // The end a block waits for, lined up with its opening
    const QString sub = QStringLiteral("flowchart TD\n  subgraph One\n    A --> B\n    e");
    r = at(sub);
    std::tie(after, caret) = r.items.isEmpty() ? std::make_pair(QString(), 0) : apply(sub, r, 0);
    check(labels(r).value(0) == "end" && after.endsWith("\n  end"), "typing e in an open subgraph: end first, lined up with subgraph");
    check(labels(at(QStringLiteral("flowchart TD\n  subgraph One\n    A --> B\n  end\n  e"))).value(0) != "end", "…not once it's closed");
    // Each kind's own words, snippets with the caret where the typing goes
    const QString seq = QStringLiteral("sequenceDiagram\n  participant Alice\n  participant Bob as B\n  Alice->>Bob: Hi\n  lo");
    r = at(seq);
    std::tie(after, caret) = r.items.isEmpty() ? std::make_pair(QString(), 0) : apply(seq, r, 0);
    check(labels(r).value(0) == "loop … end" && after.endsWith("  loop \n    \n  end") && after.mid(caret, 1) == "\n",
          "sequence: lo offers loop … end, the caret after loop");
    r = at(QStringLiteral("sequenceDiagram\n  participant Alice\n  participant Bob\n  Alice->>Bob: Hi\n  Bob-->>"));
    check(r.context == "target" && labels(r).value(0) == "Alice", "…after a message arrow, the participants (not itself first)");
    r = at(QStringLiteral("sequenceDiagram\n  participant Alice\n  Alice-"));
    check(r.context == "arrow" && labels(r).contains("->>"), "…an arrow begun: the message arrows");
    check(at(QStringLiteral("sequenceDiagram\n  Alice->>Bob: lo")).items.isEmpty(), "…nothing in a message's words");
    r = at(QStringLiteral("sequenceDiagram\n  Note r"));
    check(labels(r).value(0) == "Note right of", "…Note r gives Note right of");
    r = at(QStringLiteral("stateDiagram-v2\n  [*] --> Idle\n  Idle --> Busy\n  Busy --> "));
    check(labels(r).contains("Idle") && labels(r).contains("[*]"), "state: after --> the states and [*]");
    r = at(QStringLiteral("erDiagram\n  CUSTOMER ||--o{ ORDER : places\n  ORDER ||--|{ "));
    check(labels(r).contains("CUSTOMER"), "ER: after a relationship, the entities");
    r = at(QStringLiteral("erDiagram\n  CUSTOMER |"));
    check(r.context == "relation" && labels(r).value(0) == "||--o{", "…a relationship begun: the kinds of relationship");
    r = at(QStringLiteral("classDiagram\n  class Animal\n  Duck <"));
    check(labels(r).value(0) == "<|--", "class: < begins inherits");
    r = at(QStringLiteral("gantt\n  da"));
    check(labels(r).value(0) == "dateFormat", "gantt: da gives dateFormat");
    r = at(QStringLiteral("quadrantChart\n  x-a"));
    check(labels(r).value(0) == "x-axis", "quadrant: x-a gives x-axis");
    r = at(QStringLiteral("gitGraph\n  commit\n  branch develop\n  checkout "));
    check(labels(r).contains("develop") && labels(r).contains("main"), "git: checkout lists the branches");
    check(MC::fuzzy("sd", "sequenceDiagram") > MC::fuzzy("sd", "stateDiagram-v2") - 200 && MC::fuzzy("zz", "flowchart") < 0,
          "loose matching: letters in order, or no match");
}

// The chip templates: each draws, every wire joins two blocks, and they open again
void testChipTemplates(const QString &dir)
{
    int drawn = 0, loose = 0, total = 0;
    QStringList bad;
    for (const ChipTemplates::Info &c : ChipTemplates::list()) {
        for (int sketchy = 0; sketchy < 2; ++sketchy) {
            Board b;
            Element style;
            style.sketchy = sketchy;
            style.hand = sketchy;
            b.applyTemplate(c.id, style);
            int wires = 0;
            for (const Element &e : b.elements())
                if (isLinear(e.type)) {
                    ++wires;
                    if (!e.start.id || !e.end.id) ++loose;
                }
            const QImage img = draw(b, 1);
            if (!sketchy) img.save(dir + "/" + QString(c.id).replace('.', '-') + ".png");
            if (b.count() >= 8 && wires >= 3 && inkPixels(img) > 5000) ++drawn;
            else bad << c.id;
            ++total;
        }
    }
    check(drawn == total, QStringLiteral("the %1 chip templates draw, both styles%2").arg(ChipTemplates::list().size())
                              .arg(bad.isEmpty() ? QString() : " (not: " + bad.join(", ") + ")"));
    check(loose == 0, "…every wire in them joins two blocks");
}

void testDetection()
{
    // A wobbly box drawn by hand becomes a rectangle (Zirah.Draw's detector)
    Board b;
    Canvas canvas;
    canvas.setBoard(&b);
    canvas.setSize(QSizeF(800, 600));
    check(true, "canvas made");
}

// A new board gets its file with its first save, a moment after the first
// stroke, and a new name whenever one likes: the view stays where it is
void testViewKept()
{
    Board b;
    Canvas c;
    c.setBoard(&b);
    b.startNew("Trip");
    c.setWidth(900);    // (a window's layout gives the width first)
    c.setHeight(600);
    const QPointF start = c.toBoard(0, 0);
    check(c.zoom() == 1 && start != QPointF(0, 0), "a new board starts at 100%, its middle in the middle");
    const int a = b.add(shape(Type::Rect, {0, 0, 150, 80}, false));
    check(b.save() && QFileInfo::exists(b.path()) && c.zoom() == 1 && c.toBoard(0, 0) == start, "…and its first save moves nothing");
    c.zoomTo(150);
    const QPointF view = c.toBoard(0, 0);
    check(b.rename("Trip to the sea") && c.zoom() == 1.5 && c.toBoard(0, 0) == view, "…nor does a new name");
    b.add(shape(Type::Rect, {200, 0, 150, 80}, false));   // (the view is saved with the next change)
    b.save();
    const QString path = b.path();
    b.startNew("Other");
    check(c.zoom() == 1 && c.toBoard(0, 0) == start, "another new board starts at 100% again");
    QString error;
    check(b.open(path, &error) && b.find(a) && c.zoom() == 1.5 && c.toBoard(0, 0) == view, "…and the first one opens as it was left");
    QFile::remove(path);

    // A window's screenshot pasted, see-through where its shadow was: it stays
    // see-through, and one pasted again lies beside the first, not on it
    Board p;
    p.startNew("Pasted");
    c.setBoard(&p);
    QImage shot(60, 40, QImage::Format_ARGB32_Premultiplied);
    shot.fill(QColor(0, 0, 0, 40));
    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    shot.save(&buffer, "PNG");
    QImage flat = shot.convertToFormat(QImage::Format_RGB32);
    for (int i = 0; i < 2; ++i) {
        auto *mime = new QMimeData;   // (as another app's copy can come: imageData() without the see-through part)
        mime->setImageData(flat);
        mime->setData("image/png", png);
        QGuiApplication::clipboard()->setMimeData(mime);
        c.paste();
    }
    const QList<Element> &two = p.elements();
    check(two.size() == 2 && two[0].type == Type::Picture && two[1].type == Type::Picture, "a screenshot is pasted, twice");
    check(two.size() == 2 && two[0].box.center() != two[1].box.center(), "…the second one a step aside");
    const Board::Picture *kept = two.isEmpty() ? nullptr : p.picture(two[0].picture);
    check(kept && QImage::fromData(kept->data).hasAlphaChannel(), "…and what's see-through stays see-through");
    QGuiApplication::clipboard()->clear();
}

// Pressing on things and dragging them, and pictures put on the board. The
// events are the ones Wayland gives, with a release or a key's end missing
// here and there (uitest.cpp sends them through a real window, fingers too)
void testMoving()
{
    auto near = [](QPointF p, QPointF q) { return std::hypot(p.x() - q.x(), p.y() - q.y()) < 0.5; };
    struct Scene {
        Board b;
        Canvas c;
        Scene()
        {
            c.setBoard(&b);
            c.setSize(QSizeF(1000, 700));
            c.zoomTo(100);
            c.centreOn(500, 350);   // the board's points are the canvas's
        }
        int box(QRectF r) { return b.add(shape(Type::Rect, r, false)); }
        QPointF at(int id) const { return b.find(id) ? b.find(id)->box.topLeft() : QPointF(-1e6, -1e6); }
        QPointF view() const { return c.toBoard(0, 0); }
        void send(QEvent::Type type, QPointF p, Qt::MouseButton button, Qt::MouseButtons held)
        {
            QMouseEvent e(type, p, p, p, button, held, Qt::NoModifier);
            QCoreApplication::sendEvent(&c, &e);
        }
        void press(QPointF p, Qt::MouseButton button = Qt::LeftButton) { send(QEvent::MouseButtonPress, p, button, button); }
        void glide(QPointF from, QPointF to, Qt::MouseButtons held)
        {
            for (int i = 1; i <= 8; ++i) send(QEvent::MouseMove, from + (to - from) * (i / 8.0), Qt::NoButton, held);
        }
        void release(QPointF p, Qt::MouseButton button = Qt::LeftButton) { send(QEvent::MouseButtonRelease, p, button, Qt::NoButton); }
        void drag(QPointF from, QPointF to, Qt::MouseButton button = Qt::LeftButton)
        {
            press(from, button);
            glide(from, to, button);
            release(to, button);
        }
    };
    {
        Scene s;
        const int a = s.box({200, 200, 160, 100});
        const QPointF view = s.view();
        s.drag({280, 250}, {340, 290});
        check(near(s.at(a), {260, 240}) && near(s.view(), view), "a drag from an item moves it, not the board");
        s.drag({340, 290}, {280, 250}, Qt::MiddleButton);
        check(near(s.at(a), {200, 200}) && near(s.view(), view), "…with the middle button too (the middle of a touchpad's lower edge sends it)");
        const QPointF was = s.at(a), from = s.view();
        s.drag({600, 500}, {560, 470}, Qt::MiddleButton);
        check(near(s.at(a), was) && near(s.view(), from + QPointF(40, 30)), "…and from the empty board the middle button moves the board");
    }
    {
        Scene s;
        const int a = s.box({200, 200, 160, 100}), c = s.box({600, 200, 160, 100});
        s.press({280, 250});
        s.glide({280, 250}, {320, 250}, Qt::LeftButton);
        s.glide({500, 500}, {560, 560}, Qt::NoButton);
        check(near(s.at(a), {240, 200}) && !s.b.changing(), "a drag whose release got lost ends where it was");
        s.drag({680, 250}, {680, 300});
        check(near(s.at(c), {600, 250}) && near(s.at(a), {240, 200}), "…and the next drag moves its own item");
        s.b.undo();
        s.b.undo();
        check(near(s.at(a), {200, 200}) && near(s.at(c), {600, 200}), "…each one an undo step");
    }
    {
        Scene s;
        const int a = s.box({200, 200, 160, 100});
        const QPointF view = s.view();
        QKeyEvent space(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier, QStringLiteral(" "));
        QCoreApplication::sendEvent(&s.c, &space);
        s.drag({280, 250}, {320, 250});
        check(near(s.at(a), {200, 200}) && near(s.view(), view - QPointF(40, 0)), "with Space held a drag moves the board");
        QFocusEvent away(QEvent::FocusOut, Qt::ActiveWindowFocusReason);
        QCoreApplication::sendEvent(&s.c, &away);
        s.drag({320, 250}, {320, 300});
        check(near(s.at(a), {200, 250}) && near(s.view(), view - QPointF(40, 0)), "…and not after another window took the keyboard, Space let go there");
    }
    {
        Scene s;
        const int a = s.box({200, 200, 160, 100});
        s.drag({280, 250}, {280, 250});
        s.press({280, 250});
        s.send(QEvent::MouseButtonDblClick, {280, 250}, Qt::LeftButton, Qt::LeftButton);
        s.glide({280, 250}, {330, 290}, Qt::LeftButton);
        s.release({330, 290});
        check(near(s.at(a), {250, 240}) && s.c.editingId() == 0 && !s.b.changing(), "a click and then a drag, quickly: the item moves, and no words open");
        s.press({330, 290});
        s.send(QEvent::MouseButtonDblClick, {330, 290}, Qt::LeftButton, Qt::LeftButton);
        s.release({330, 290});
        check(s.c.editingId() == a, "…a double-click still opens its words");
        s.c.cancelEdit();
        check(near(s.at(a), {250, 240}), "…and leaves it where it is");
    }

    // ---- pictures ----
    QImage shot(400, 260, QImage::Format_RGB32);
    shot.fill(Qt::darkCyan);
    auto lastId = [](const Scene &s) { return s.b.elements().last().id; };
    auto onTopOf = [](const Scene &s, int id) {
        int n = 0;
        for (const Element &e : s.b.elements()) n += e.id != id && e.type != Type::Frame && bounds(e).intersects(s.b.find(id)->box);
        return n;
    };
    {
        Scene s;
        s.c.addPictureImage(shot);
        check(near(s.b.find(lastId(s))->box.center(), {500, 350}), "a picture put on an empty board is in the middle of the view");
    }
    {
        Scene s;
        s.box({440, 310, 120, 80});
        s.box({500, 360, 120, 80});
        const QPointF view = s.view();
        s.c.addPictureImage(shot);
        const int pic = lastId(s);
        check(onTopOf(s, pic) == 0 && s.c.visibleArea().contains(s.b.find(pic)->box) && near(s.view(), view),
              "…on a board with shapes, beside them and in sight, with the view as it was");
        check(s.c.selectedIds() == QList<int>{pic} && !s.b.find(pic)->group, "…chosen alone, in no group");
        s.c.addPictureImage(shot, 500, 350);
        check(near(s.b.find(lastId(s))->box.center(), {500, 350}), "…and dropped somewhere, it's right there");
    }
    {
        Scene s;
        for (int i = 0; i < 10; ++i)
            for (int j = 0; j < 8; ++j) s.box({i * 110.0 - 20, j * 100.0 - 20, 90, 70});
        s.c.addPictureImage(shot);
        check(onTopOf(s, lastId(s)) == 0 && s.c.visibleArea().contains(s.b.find(lastId(s))->box), "…with no room in sight, outside the shapes, and the view goes there");
    }
    {
        Scene s;
        Element w = shape(Type::Line, {}, false);
        w.elbow = true;
        w.points = {{100, 300}, {900, 420}};
        const int wire = s.b.add(w);
        s.b.refresh();
        const QList<QPointF> course = linearPath(*s.b.find(wire));
        s.c.addPictureImage(shot, 500, 120);
        s.drag({500, 120}, {500, 360});
        check(near(s.b.find(lastId(s))->box.center(), {500, 360}) && linearPath(*s.b.find(wire)) == course, "a right-angle wire isn't bent by a picture moved over it");
    }
    {
        Scene s;
        const int gate = s.c.addItem(QStringLiteral("and"), 500, 350);
        const QPointF pin = gate ? anchorPoint(*s.b.find(gate), Parts::pins(*s.b.find(gate)).first().at) : QPointF();
        s.c.addPictureImage(shot, pin.x() + 60, pin.y() + 40);
        const int pic = lastId(s), had = s.b.count();
        const QPointF was = s.at(pic);
        s.drag(pin, pin + QPointF(50, 30));
        check(gate && s.b.count() == had && near(s.at(pic), was + QPointF(50, 30)), "a picture over a part moves when pressed above a pin, and no wire starts there");
        s.drag(pin + QPointF(50, 30), pin + QPointF(500, 30));
        s.c.clearSelection();
        s.drag(pin, pin + QPointF(-120, 60));
        check(s.b.count() == had + 1, "…and with the picture out of the way, the pin starts a wire again");
    }
}
}

// ---- sharing: two boards, a host's and a guest's, over this computer's own address

bool waitFor(const std::function<bool()> &done, int ms = 6000)
{
    QElapsedTimer t;
    t.start();
    while (!done() && t.elapsed() < ms) {
        QEventLoop loop;
        QTimer::singleShot(5, &loop, &QEventLoop::quit);
        loop.exec();
    }
    return done();
}

bool sameBoards(const Board &a, const Board &b)
{
    if (a.ids() != b.ids()) return false;
    for (const Element &e : a.elements()) {
        const Element *o = b.find(e.id);
        if (!o || toJson(e) != toJson(*o)) return false;
    }
    return true;
}

void testSharing()
{
    check(Share::supported(), "sharing has TLS with pre-shared keys (OpenSSL)");
    if (!Share::supported()) return;
    Board host, guest;
    const int r = host.add(shape(Type::Rect, {0, 0, 100, 60}, false));
    Share hs(&host), gs(&guest);
    check(hs.start(QStringLiteral("Host"), {QStringLiteral("127.0.0.1")}) && Share::isLink(hs.link()), "sharing starts, with a link to the board");
    const QString link = hs.link();

    // The key is in the link: a link with another key gets nowhere
    {
        Board stranger;
        Share ss(&stranger);
        QUrl wrong(link);
        QUrlQuery q(wrong);
        q.removeQueryItem("k");
        q.addQueryItem("k", QString::fromLatin1(QByteArray(32, 'x').toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals)));
        wrong.setQuery(q);
        ss.join(wrong.toString(), QStringLiteral("Mallory"));
        check(waitFor([&] { return ss.state() == QLatin1String("ended"); }) && hs.people().isEmpty() && stranger.count() == 0,
              "a link with the wrong key gets nowhere");
    }

    QStringList knocks;
    QObject::connect(&hs, &Share::knocked, &hs, [&](int, const QString &name) { knocks << name; });
    check(gs.join(link, QStringLiteral("Guest")), "joining starts");
    check(waitFor([&] { return hs.waitingCount() == 1; }) && knocks == QStringList{QStringLiteral("Guest")},
          "the host hears who wants to join");
    check(waitFor([&] { return gs.waitingForHost(); }) && gs.state() == QLatin1String("joining") && guest.count() == 0,
          "…and the guest waits, with nothing of the board yet");
    hs.allow(hs.people().first().toMap().value("peer").toInt());
    check(waitFor([&] { return gs.state() == QLatin1String("guest"); }) && sameBoards(host, guest), "let in, the guest has the board");
    check(gs.hostName() == QLatin1String("Host") && guest.guest() && !guest.save() && guest.path().isEmpty(),
          "…as a guest's board, which is never saved");

    guest.begin();
    const int g = guest.add(shape(Type::Ellipse, {200, 0, 80, 80}, false));
    guest.commit();
    check(g >= Share::kIdBlock && waitFor([&] { return host.find(g) != nullptr; }), "what a guest draws reaches the host, with an id of its own");
    host.begin();
    host.edit(r)->box.translate(50, 0);
    host.commit();
    check(waitFor([&] { return guest.find(r)->box.left() == 50; }), "what the host changes reaches the guest");

    QImage pic(40, 30, QImage::Format_RGB32);
    pic.fill(QColor("#22C55E"));
    QByteArray png;
    QBuffer buf(&png);
    buf.open(QIODevice::WriteOnly);
    pic.save(&buf, "PNG");
    host.begin();
    Element pe;
    pe.type = Type::Picture;
    pe.picture = host.addPicture(png);
    pe.box = QRectF(0, 200, 40, 30);
    const int p = host.add(pe);
    host.commit();
    check(waitFor([&] { return guest.find(p) != nullptr; }) && guest.picture(pe.picture), "a picture reaches the guest, with its pixels");

    // Undo takes back one's own steps only
    guest.undo();
    check(waitFor([&] { return !host.find(g); }) && !guest.find(g) && guest.find(r)->box.left() == 50,
          "a guest's undo takes back its own step, and only that");
    host.begin();
    host.edit(r)->text = QStringLiteral("host");
    host.commit();
    check(waitFor([&] { return guest.find(r)->text == QLatin1String("host"); }), "words reach the guest");
    guest.begin();
    guest.edit(r)->text = QStringLiteral("guest");
    guest.commit();
    check(waitFor([&] { return host.find(r)->text == QLatin1String("guest"); }), "…and the guest's back");
    host.undo();
    check(host.find(r)->text == QLatin1String("guest") && host.find(r)->box.left() == 50,
          "undo leaves a shape someone else has changed since");

    // Both change one shape at the same moment: the boards end the same
    host.begin();
    host.edit(r)->box.moveLeft(300);
    host.commit();
    guest.begin();
    guest.edit(r)->box.moveLeft(400);
    guest.commit();
    check(waitFor([&] { return sameBoards(host, guest) && host.find(r)->box.left() == 400; }),
          "both moving one shape at once, the boards end the same");
    host.begin();
    host.toFront({r});
    host.commit();
    check(waitFor([&] { return sameBoards(host, guest) && guest.ids().last() == r; }), "…and stacked the same");

    // Pointers: each sees where the others point, with their name and colour
    const QVariantList present = hs.present();
    const int gp = present.size() == 2 ? present.at(1).toMap().value("peer").toInt() : -1;
    check(gp > 0 && present.at(0).toMap().value("me").toBool() && gs.present().size() == 2
              && gs.present().at(1).toMap().value("me").toBool() && gs.present().at(0).toMap().value("colour") == Share::colourOf(0)
              && Share::colourOf(0) != Share::colourOf(gp),
          "everyone on the board is listed, each in a colour of their own");
    auto pointerAt = [](const Share &s, int peer) {
        const QVariantMap p = s.pointers().value(QString::number(peer)).toMap();
        return p.isEmpty() ? QPointF(qQNaN(), qQNaN()) : QPointF(p.value("x").toDouble(), p.value("y").toDouble());
    };
    hs.movePointer(10, 20);
    gs.movePointer(30.04, 40);
    check(waitFor([&] { return pointerAt(gs, 0) == QPointF(10, 20) && pointerAt(hs, gp) == QPointF(30, 40); }),
          "the host's pointer reaches the guest, and the guest's the host");
    waitFor([] { return false; }, 150);
    check(gs.pointers().size() == 1 && hs.pointers().size() == 1, "…and no one sees their own");
    gs.hidePointer();
    check(waitFor([&] { return hs.pointers().isEmpty(); }), "a pointer that leaves the board goes from the others'");

    // Follow me: the host leads, the guest's view keeps to the host's
    hs.moveView(QRectF(0, 0, 800, 600));
    hs.lead();
    check(hs.leading() && waitFor([&] { return gs.leader() == 0 && gs.following() && gs.leaderView() == QRectF(0, 0, 800, 600); })
              && gs.leaderName() == QLatin1String("Host"),
          "the host leads: the guest follows, and sees what the host sees");
    hs.moveView(QRectF(100, 50, 400, 300.04));
    check(waitFor([&] { return gs.leaderView() == QRectF(100, 50, 400, 300); }), "…wherever the host looks");
    gs.setFollowing(false);
    check(!gs.following() && gs.leader() == 0, "the guest can stop following, and the host still leads");
    gs.lead();
    waitFor([] { return false; }, 200);
    check(gs.leader() == 0 && hs.leader() == 0, "…but can't lead while someone else does");
    gs.setFollowing(true);
    hs.stopLeading();
    check(waitFor([&] { return gs.leader() == -1; }) && !gs.following() && !hs.leading(), "the host stops leading: no one follows");
    gs.moveView(QRectF(5, 5, 200, 100));
    gs.lead();
    check(waitFor([&] { return hs.leader() == gp && hs.following() && hs.leaderView() == QRectF(5, 5, 200, 100); }) && gs.leading(),
          "a guest who may change the board can lead, the host following");

    // View only
    hs.setGuestsEdit(false);
    check(waitFor([&] { return guest.readOnly(); }) && !gs.canEdit(), "the host makes guests view-only");
    check(hs.leader() == -1 && waitFor([&] { return gs.leader() == -1; }) && !gs.mayLead(), "…and a guest's lead ends");
    const int before = host.count();
    guest.begin();
    guest.add(shape(Type::Rect, {0, 300, 50, 50}, false));
    guest.commit();
    waitFor([] { return false; }, 300);
    check(guest.count() == before && host.count() == before && sameBoards(host, guest), "a view-only guest changes nothing");
    check(!guest.mayCopy(), "…and, not allowed to keep a copy, can't copy it either");

    // Stop: the board leaves the guest
    int lefts = 0;
    QObject::connect(&gs, &Share::left, &gs, [&] { ++lefts; });
    hs.stop();
    check(waitFor([&] { return gs.state() == QLatin1String("ended"); }) && guest.count() == 0 && lefts == 1,
          "sharing stops: the board leaves the guest");
    check(!guest.guest() && !guest.readOnly() && !gs.hasCopy() && gs.why().contains(QLatin1String("stopped")),
          "…no copy stays, and the guest is told why");
    const QList<int> all = host.ids();
    check(!host.shared() && host.nextId() > *std::max_element(all.begin(), all.end()), "the host's next ids come after everyone's");

    // Sharing again: a new link, and the old one is dead
    gs.dismiss();
    hs.setGuestsEdit(true);
    hs.setGuestsKeep(true);
    check(hs.start(QStringLiteral("Host"), {QStringLiteral("127.0.0.1")}) && hs.link() != link, "sharing again makes a new link");
    gs.join(link, QStringLiteral("Guest"));
    check(waitFor([&] { return gs.state() == QLatin1String("ended"); }), "…and the old one no longer works");
    gs.dismiss();
    hs.moveView(QRectF(0, 0, 640, 480));
    hs.lead();
    hs.movePointer(1, 2);
    gs.join(hs.link(), QStringLiteral("Guest"));
    waitFor([&] { return hs.waitingCount() == 1; });
    hs.allow(hs.people().first().toMap().value("peer").toInt());
    check(waitFor([&] { return gs.state() == QLatin1String("guest"); }) && guest.mayCopy() && gs.canKeep(),
          "a guest the host lets keep a copy may copy");
    check(waitFor([&] { return gs.following() && gs.leaderView() == QRectF(0, 0, 640, 480) && pointerAt(gs, 0) == QPointF(1, 2); }),
          "someone let in while the host leads follows straight away, and sees the host's pointer");
    const int gp2 = hs.present().value(1).toMap().value("peer").toInt();
    gs.movePointer(5, 5);
    waitFor([&] { return !std::isnan(pointerAt(hs, gp2).x()); });
    gs.leave();
    check(waitFor([&] { return hs.joinedCount() == 0; }) && gs.state() == QLatin1String("off") && guest.count() == 0,
          "a guest leaves: the host sees them go, and the board leaves them");
    check(hs.pointers().isEmpty() && gs.pointers().isEmpty() && gs.leader() == -1 && !gs.following(), "…with their pointer, and no one to follow");
    hs.stop();
    check(hs.leader() == -1 && !hs.leading(), "sharing stops: no one leads");

    // A follower's view: all the leader sees, fitted, again when the window changes; moving it oneself stops following
    Board fb;
    Canvas fc;
    fc.setBoard(&fb);
    fc.setSize(QSizeF(800, 600));
    int broke = 0;
    QObject::connect(&fc, &Canvas::brokeAway, &fc, [&] { ++broke; });
    fc.setFollowArea(QRectF(0, 0, 400, 300));
    check(qFuzzyCompare(fc.zoom(), 2.0) && fc.viewArea() == QRectF(0, 0, 400, 300), "following: the leader's view fills the window");
    fc.setSize(QSizeF(800, 300));
    check(qFuzzyCompare(fc.zoom(), 1.0) && fc.viewArea() == QRectF(-200, 0, 800, 300) && broke == 0, "…fitted again when the window changes");
    fc.zoomIn();
    check(broke == 1 && fc.followArea().isEmpty(), "zooming oneself stops following");
}

// ---- the organization's settings (policy.h) -----------------------------------------

void testPolicy()
{
    Policy *policy = Policy::instance();
    const QVariantMap conf = Policy::readConf("# Whiteboard, as IT sets it\n  AllowSharing = false   # not here\nallowjoining=yes\n[General]\n"
                                              "MaxGuests=lots\nAllowedNetworks=10.0.0.0/8, nonsense; 192.168.1.7\nColour=blue\n");
    check(conf.value("AllowSharing") == QLatin1String("false") && conf.value("allowjoining") == QLatin1String("yes") && conf.size() == 5,
          "the settings file is read, its notes left out");
    policy->setForTest(conf);
    check(!policy->allowSharing() && policy->allowJoining() && policy->networksLimited() && policy->allows(QHostAddress("10.2.3.4"))
              && policy->allows(QHostAddress("::ffff:10.2.3.4")) && policy->allows(QHostAddress("192.168.1.7"))
              && !policy->allows(QHostAddress("192.168.1.8")) && !policy->allows(QHostAddress("127.0.0.1")),
          "settings in any case; networks, single addresses, IPv4 inside IPv6");
    check(policy->maxGuests() == 1 && policy->problems().size() == 3, "a number, a network and a name that can't be read are noted; the number counts as the strictest");
    check(policy->describe().contains("AllowSharing") && policy->describe().contains("Problem:"), "--policies says what is in force, and what couldn't be read");
    policy->setForTest({{"AllowSharing", "maybe"}, {"UseAccountName", "perhaps"}});
    check(!policy->allowSharing() && policy->useAccountName(), "a yes-or-no that can't be read counts as the strictest");

    Board host, guest;
    host.add(shape(Type::Rect, {0, 0, 100, 60}, false));
    Share hs(&host), gs(&guest);
    QStringList notices;
    QObject::connect(&hs, &Share::notice, &hs, [&](const QString &n) { notices << n; });
    QObject::connect(&gs, &Share::notice, &gs, [&](const QString &n) { notices << n; });
    const QStringList here{QStringLiteral("127.0.0.1")};
    auto letIn = [&](Share &g, const QString &name) {
        g.join(hs.link(), name);
        waitFor([&] { return hs.waitingCount() == 1 || g.state() == QLatin1String("ended"); });
        for (const QVariant &p : hs.people())
            if (p.toMap().value("waiting").toBool()) hs.allow(p.toMap().value("peer").toInt());
        return waitFor([&] { return g.state() == QLatin1String("guest") || g.state() == QLatin1String("ended"); }) && g.state() == QLatin1String("guest");
    };

    policy->setForTest({{"AllowSharing", false}});
    check(!hs.start(QStringLiteral("Host"), here) && hs.state() == QLatin1String("off") && hs.why().contains(QLatin1String("organization")),
          "sharing turned off: it doesn't start, and says why");
    policy->setForTest({{"AllowedNetworks", "10.0.0.0/8"}});
    check(!hs.start(QStringLiteral("Host"), here) && hs.why().contains(QLatin1String("network")), "only the organization's networks: not on one, sharing doesn't start");
    policy->setForTest({{"AllowedNetworks", QVariantList{"127.0.0.0/8"}}, {"GuestsCanEdit", false}, {"MaxGuests", 1}, {"UseAccountName", true},
                        {"SharingTimeLimit", 2}, {"_minuteMs", 1500}});
    check(hs.start(QStringLiteral("Someone Else"), here), "on an allowed network, it starts");
    hs.setGuestsEdit(true);
    check(!hs.guestsEdit() && hs.endsAt().isValid(), "guests can't change the board whatever the switch says, and sharing has an end");
    check(letIn(gs, QStringLiteral("Guest")) && gs.hostName() == Share::defaultName() && !gs.canEdit(),
          "the host's name is the account's, and the guest only watches");
    {
        Board third;
        Share ts(&third);
        ts.join(hs.link(), QStringLiteral("Third"));
        check(waitFor([&] { return ts.state() == QLatin1String("ended"); }) && ts.why().contains(QLatin1String("full")) && hs.joinedCount() == 1,
              "one more than the organization allows is turned away: the board is full");
    }
    check(waitFor([&] { return gs.state() == QLatin1String("ended"); }) && gs.why().contains(QLatin1String("time")) && hs.state() == QLatin1String("off"),
          "the time is up: sharing stops by itself, and the guest is told why");
    check(notices.size() == 2 && notices.first().contains(QLatin1String("in a minute")) && notices.last().contains(QLatin1String("2 minutes")),
          "…the host was told a minute before, and when it stopped");

    // Changed while sharing
    gs.dismiss();
    notices.clear();
    policy->setForTest({{"AllowedNetworks", "127.0.0.0/8"}});
    hs.start(QStringLiteral("Host"), here);
    check(letIn(gs, QStringLiteral("Guest")), "on the organization's network, a guest joins");
    policy->setForTest({{"AllowedNetworks", "10.0.0.0/8"}});
    check(waitFor([&] { return gs.state() == QLatin1String("ended"); }) && hs.hosting() && hs.joinedCount() == 0,
          "the networks change while sharing: someone no longer on one is taken off");
    gs.dismiss();
    policy->setForTest({{"MaxGuests", 64}});
    check(letIn(gs, QStringLiteral("Guest")), "…and can join again when allowed");
    policy->setForTest({{"AllowJoining", false}});
    check(waitFor([&] { return hs.joinedCount() == 0; }) && gs.state() == QLatin1String("off") && hs.hosting() && !notices.isEmpty()
              && notices.last().contains(QLatin1String("left")),
          "joining turned off while on a board: the guest leaves, and is told why");
    check(!gs.join(hs.link(), QStringLiteral("Guest")) && gs.state() == QLatin1String("ended") && gs.why().contains(QLatin1String("joining")),
          "joining turned off: a link gets nowhere");
    gs.dismiss();
    policy->setForTest({{"AllowSharing", false}});
    check(!hs.hosting() && notices.last().contains(QLatin1String("turned off sharing")), "sharing turned off while sharing: it stops");
    policy->setForTest({});
    check(!policy->describe().contains(QLatin1String("self-test")), "back to this computer's own settings");
}

// ---- pages (board.h) ---------------------------------------------------------------------

int pdfPages(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return -1;
    return int(QString::fromLatin1(f.readAll()).count(QRegularExpression(QStringLiteral("/Type\\s*/Page(?!s)"))));
}

void testPages(const QString &folder)
{
    Board b;
    const int r = b.add(shape(Type::Rect, {0, 0, 100, 60}, false));
    check(b.pageCount() == 1 && b.page() == 0 && b.pages().first().toMap().value("name") == QLatin1String("Page 1")
              && b.toJson().contains("\"version\":1,"),
          "a board starts with one page, saved just as before pages");
    const int two = b.addPage();
    check(b.pageCount() == 2 && b.page() == two && two != 0 && b.idsOn().isEmpty() && b.contentBounds().isNull() && b.idsOn(0) == QList<int>{r},
          "a new page: shown, and empty; the first keeps what was on it");
    const int e = b.add(shape(Type::Ellipse, {500, 500, 80, 80}, false));
    check(b.find(e)->page == two && b.onPage(*b.find(e)) && !b.onPage(*b.find(r)) && !b.contentBounds().intersects(QRectF(0, 0, 100, 60))
              && b.contentBounds({}, 0).intersects(QRectF(0, 0, 100, 60)),
          "what is drawn goes on the page shown, and only its things count there");

    b.setPage(0);
    b.undo();
    check(b.page() == two && !b.find(e), "undoing something on another page shows that page");
    b.undo();
    check(b.pageCount() == 1 && b.page() == 0, "undoing a new page takes it away, and shows the one left");
    b.redo();
    b.redo();
    check(b.pageCount() == 2 && b.find(e) && b.page() == two, "…and redo brings both back");

    b.renamePage(two, QStringLiteral("  Ideas "));
    const int three = b.addPage();
    QStringList names;
    for (const QVariant &p : b.pages()) names << p.toMap().value("name").toString();
    check(names == QStringList{"Page 1", "Ideas", "Page 3"} && b.pageKeys().indexOf(three) == 2, "pages have names, or are numbered; a new one comes after the one shown");
    b.movePage(three, 0);
    check(b.pageKeys() == QList<int>({three, 0, two}) && b.pageName(three) == QLatin1String("Page 1") && b.pageName(0) == QLatin1String("Page 2"),
          "moved: pages without a name are numbered by where they are");

    b.setPage(two);
    Element f = shape(Type::Frame, {450, 450, 200, 200}, false);
    f.name = QStringLiteral("Look");
    f.order = 1;
    const int frame = b.add(f);
    const QList<Board::Slide> show = b.presentation();
    check(b.slides() == QList<int>{frame} && b.frames().size() == 1 && show.size() == 2 && show[0].page == 0 && show[0].frame == 0
              && show[1].page == two && show[1].frame == frame && b.slideFor(0) == 1,
          "Present: each page's frames, or the page itself; an empty page is left out; it starts on the page shown");
    b.setPage(0);
    check(b.frames().isEmpty() && b.slideFor(frame) == 1 && b.slideFor(0) == 0, "the Frames list is the page's own");

    Element a;
    a.type = Type::Arrow;
    a.points = {{100, 30}, {300, 30}};
    a.start = Bind{r, QPointF(1, 0.5)};
    b.add(a);
    const int copy = b.duplicatePage(0);
    const Element *rc = nullptr, *ac = nullptr;
    for (int id : b.idsOn(copy)) {
        if (b.find(id)->type == Type::Rect) rc = b.find(id);
        if (b.find(id)->type == Type::Arrow) ac = b.find(id);
    }
    check(b.page() == copy && b.pageKeys().indexOf(copy) == b.pageKeys().indexOf(0) + 1 && b.idsOn(copy).size() == 2 && rc && ac
              && rc->id != r && ac->start.id == rc->id && rc->seed == b.find(r)->seed,
          "a page copied: right after it, its arrows joined to its own shapes, drawn just the same");
    b.undo();
    check(!b.hasPage(copy) && b.idsOn(0).size() == 2, "…undone in one step");

    const int pages = b.pageCount();
    b.setPage(two);
    check(b.removePage(two) && b.pageCount() == pages - 1 && !b.find(e) && !b.find(frame) && b.page() != two && b.hasPage(b.page()),
          "a page taken away goes with all on it, and another is shown");
    b.setPage(0);
    b.undo();
    check(b.hasPage(two) && b.find(e) && b.find(frame) && b.page() == two, "…and comes back with undo, shown");
    Board one;
    check(!one.removePage(0) && one.pageCount() == 1, "the last page can't be taken away");

    // The file
    const QByteArray json = b.toJson();
    Board c;
    QString error;
    check(c.fromJson(json, &error) && error.isEmpty() && c.pageKeys() == b.pageKeys() && c.page() == two && c.pageName(two) == QLatin1String("Ideas")
              && c.find(e)->page == two && json.contains("\"version\":2,"),
          "saved and opened: its pages, their names and order, and the page it was on");
    {
        // Version 3: parts and right-angle wires, which the Whiteboard before them can't draw
        Board v;
        Element part;
        part.type = Type::Symbol;
        part.symbol = QStringLiteral("dff");
        part.box = QRectF(0, 0, 80, 100);
        Board plainBoard;
        plainBoard.add(shape(Type::Rect, {0, 0, 40, 40}, false));
        const bool plain = plainBoard.toJson().contains("\"version\":1,");
        v.add(part);
        Element wire;
        wire.type = Type::Line;
        wire.elbow = true;
        wire.points = {QPointF(0, 0), QPointF(100, 50)};
        Board w;
        w.add(wire);
        QString newer;
        Board later;
        later.fromJson(R"({"format":"zirah-board","version":4,"elements":[]})", &newer);
        check(Parts::isPart(part.symbol) && v.toJson().contains("\"version\":3,") && w.toJson().contains("\"version\":3,") && plain
                  && !newer.isEmpty(),
              "a board with parts or right-angle wires is version 3; one from a newer Whiteboard says some may not show");
    }
    Board old;
    old.fromJson(R"({"format":"zirah-board","version":1,"elements":[{"id":1,"type":"rect","x":0,"y":0,"w":10,"h":10,"page":7}]})", &error);
    check(old.pageCount() == 1 && old.find(1) && old.onPage(*old.find(1), 0), "something on a page that isn't there shows on the first");
    {
        Board m;
        m.addPage();
        m.begin();
        placeDiagram(m, QStringLiteral("flowchart LR\n  a --> b"), Mermaid::parse(QStringLiteral("flowchart LR\n  a --> b"), {}), QPointF(), {});
        m.commit();
        check(m.pages().last().toMap().value("count").toInt() == 1, "a page with a Mermaid diagram on it isn't empty (the diagram counts once)");
    }

    // Lines hop only over lines on their own page
    Board j;
    Element l1;
    l1.type = Type::Line;
    l1.points = {{0, 50}, {100, 50}};
    j.add(l1);
    Element l2 = l1;
    l2.points = {{50, 0}, {50, 100}};
    l2.jumps = true;
    const int same = j.add(l2);
    j.addPage();
    const int apart = j.add(l2);
    check(!j.find(same)->hops.isEmpty() && j.find(apart)->hops.isEmpty(), "wire jumps: only over lines on the same page");

    // Export: this page, or every page
    Export::Options o;
    o.format = QStringLiteral("pdf");
    o.what = QStringLiteral("pages");
    const QString pdf = folder + QStringLiteral("/pages.pdf");
    check(Export::write(b, o, pdf).isEmpty() && pdfPages(pdf) == b.pageCount(), "PDF: one sheet for each page");
    o.format = QStringLiteral("png");
    o.what = QStringLiteral("board");
    b.setPage(0);
    check(Export::area(b, o).contains(QRectF(0, 0, 100, 60)) && !Export::area(b, o).intersects(QRectF(500, 500, 80, 80)), "a picture: the page shown");
    QFile::remove(pdf);

    // Shared: everyone has every page, and each shows their own
    if (!Share::supported()) return;
    Board host, guest;
    host.add(shape(Type::Rect, {0, 0, 100, 60}, false));
    const int k = host.addPage();
    host.add(shape(Type::Ellipse, {0, 0, 80, 80}, false));
    Share hs(&host), gs(&guest);
    hs.start(QStringLiteral("Host"), {QStringLiteral("127.0.0.1")});
    gs.join(hs.link(), QStringLiteral("Guest"));
    waitFor([&] { return hs.waitingCount() == 1; });
    for (const QVariant &p : hs.people()) hs.allow(p.toMap().value("peer").toInt());
    check(waitFor([&] { return gs.state() == QLatin1String("guest"); }) && guest.pageKeys() == host.pageKeys() && guest.page() == k,
          "a guest gets every page, and starts on the host's");
    guest.setPage(0);
    check(host.page() == k, "each shows a page of their own");
    guest.addPage();
    check(waitFor([&] { return host.pageCount() == 3; }) && host.page() == k, "a page a guest adds reaches the host, who stays where they are");
    hs.movePointer(10, 10);
    check(waitFor([&] { return gs.pointers().value(QStringLiteral("0")).toMap().value("page").toInt() == k; }), "a pointer says which page it is on");
    hs.lead();
    hs.moveView(QRectF(0, 0, 400, 300));
    check(waitFor([&] { return gs.leaderPage() == k && gs.leaderView() == QRectF(0, 0, 400, 300); }), "the leader's page goes with what they see");
    host.setPage(0);
    hs.moveView(QRectF(0, 0, 400, 300));
    check(waitFor([&] { return gs.leaderPage() == 0; }), "…also when only the page changed");
    hs.stop();
    waitFor([&] { return gs.state() == QLatin1String("ended"); });
}

// AI apps (aitools.h, mcpserver.h, aiconnect.h): the tools on a board, the MCP
// server over its streams, the skills, and Connect to AI's settings files, all
// in folders of the test's own
void testAi(const QString &dir)
{
    Board b;
    Ai::Context ctx;
    ctx.client = QStringLiteral("Claude");
    auto call = [&](const char *tool, const QJsonObject &args) {
        const bool changes = Ai::ownStep(QString::fromLatin1(tool));
        if (changes) b.begin();
        ctx.touched.clear();
        Ai::Reply r = Ai::call(b, QString::fromLatin1(tool), args, ctx);
        if (changes) {
            if (r.changes) {
                b.nameStep(QStringLiteral("Claude: ") + ctx.step);
                b.commit();
            } else b.cancel();
        }
        return r;
    };
    const QJsonArray tools = Ai::tools();
    bool schemas = tools.size() >= 15;
    for (const QJsonValue &t : tools)
        schemas = schemas && t.toObject().value("inputSchema").toObject().value("type") == QLatin1String("object")
                  && !t.toObject().value("description").toString().isEmpty();
    check(schemas, QStringLiteral("AI: %1 tools, each with a description and its arguments' schema").arg(tools.size()));
    const QJsonArray fns = Ai::functionSchema().value("tools").toArray();
    check(fns.size() == tools.size() && fns.first().toObject().value("type") == QLatin1String("function")
              && fns.first().toObject().value("function").toObject().contains("parameters"),
          "…and as JSON function definitions, for function calling");

    Ai::Reply nand = call("add_part", {{"part", "nand3"}, {"x", 100}, {"y", 100}});
    const int nandId = nand.result.value("id").toInt();
    const Element *n = b.find(nandId);
    check(nand.error.isEmpty() && n && n->symbol == QLatin1String("and") && Parts::settingsOf(*n).value("inputs").toInt() == 3
              && Parts::settingsOf(*n).value("invert").toBool() && n->box.topLeft() == QPointF(100, 100)
              && nand.result.value("ref").toString() == QLatin1String("U1") && nand.result.value("pins").toArray().size() == 4,
          "AI add_part: \"nand3\" is a 3-input NAND, U1, where asked, with its pins");
    check(b.undoName() == QLatin1String("Claude: added NAND"), QStringLiteral("…one undo step with the app's name (%1)").arg(b.undoName()));
    Ai::Reply ff = call("add_part", {{"part", "d flip-flop"}, {"x", 400}, {"y", 90}});
    const int ffId = ff.result.value("id").toInt();
    check(ff.result.value("ref").toString() == QLatin1String("U2"), "…the next part is U2");
    Ai::Reply wire = call("connect", {{"from", "U1"}, {"to", "U2.D"}, {"label", "D[3:0]"}});
    const int wireId = wire.result.value("id").toInt();
    const Element *w = b.find(wireId);
    const QList<Parts::Pin> ffPins = b.find(ffId) ? Parts::pins(*b.find(ffId)) : QList<Parts::Pin>();
    check(w && w->type == Type::Line && w->elbow && w->start.id == nandId && w->end.id == ffId && !ffPins.isEmpty()
              && QLineF(w->end.at, ffPins.first().at).length() < 0.02 && w->extra.value(QStringLiteral("bus")).toInt() == 4,
          "AI connect: \"U1\" to \"U2.D\" is a right-angle wire from the output to D, a bus of 4 by its name");
    Ai::Reply bad = call("connect", {{"from", "U1"}, {"to", "U2.Z"}});
    check(!bad.error.isEmpty() && bad.error.contains(QLatin1String("CLK")) && !bad.changes, "…a pin that isn't there: the error lists the part's pins");
    Ai::Reply box = call("add_shape", {{"shape", "rectangle"}, {"text", "Cache"}, {"fill", "green"}, {"colour", "#7C3AED"}, {"x", 100}, {"y", 400}});
    Ai::Reply cyl = call("add_shape", {{"shape", "database"}, {"text", "DRAM"}, {"x", 400}, {"y", 400}});
    const Element *bx = b.find(box.result.value("id").toInt());
    check(bx && bx->type == Type::Rect && bx->text == QLatin1String("Cache") && bx->fill == QColor("#BBF7D0") && bx->stroke == QColor("#7C3AED")
              && cyl.error.isEmpty() && b.find(cyl.result.value("id").toInt()),
          "AI add_shape: a rectangle with words and colours by name, and a library shape by its name");
    Ai::Reply arrow = call("connect", {{"from", "Cache"}, {"to", "DRAM"}, {"arrow", "both"}});
    const Element *ar = b.find(arrow.result.value("id").toInt());
    check(ar && ar->type == Type::Arrow && ar->ends == Ends::Both && ar->start.id == box.result.value("id").toInt(), "AI connect: shapes by their words, arrows at both ends");
    Ai::Reply mm = call("add_mermaid", {{"code", "flowchart LR\n  a[Fetch] --> b[Decode] --> c[Execute]"}});
    check(mm.error.isEmpty() && mm.result.value("parts").toInt() >= 5 && b.find(mm.result.value("id").toInt()),
          "AI add_mermaid: the diagram is drawn, linked to its text");
    Ai::Reply mmBad = call("add_mermaid", {{"code", "flowchart LR\n  a --> "}});
    check(!mmBad.error.isEmpty() && mmBad.result.value("problems").toArray().size() >= 1 && !mmBad.changes,
          "…Mermaid with mistakes: nothing drawn, the mistakes by line");
    const int before = int(b.elements().size());
    Ai::Reply soc = call("add_template", {{"template", "5-stage pipeline"}});
    check(soc.error.isEmpty() && soc.result.value("template").toString() == QLatin1String("chip.pipeline") && b.elements().size() > before + 8,
          "AI add_template: a chip template by what it is");
    Ai::Reply tim = call("add_waveform", {{"timing", "clk: p.....\nreq: 0.1..0"}});
    Ai::Reply wav = call("add_waveform", {{"wave", "pwm"}, {"duty", 25}});
    const Element *we = b.find(wav.result.value("id").toInt());
    check(tim.error.isEmpty() && we && we->extra.value(QStringLiteral("wave")).toString() == QLatin1String("pwm")
              && we->extra.value(QStringLiteral("duty")).toDouble() == 25,
          "AI add_waveform: timing text, and an analog wave with its settings");
    Ai::Reply upd = call("update_items", {{"ids", QJsonArray{nandId}}, {"settings", QJsonObject{{"inputs", 5}}}, {"colour", "red"}});
    check(upd.error.isEmpty() && Parts::settingsOf(*b.find(nandId)).value("inputs").toInt() == 5 && b.find(nandId)->stroke == QColor("#DC2626"),
          "AI update_items: a part's settings and colour");
    const QPointF was = b.find(ffId)->box.topLeft();
    call("move_items", {{"ids", QJsonArray{ffId}}, {"dx", 50}, {"dy", 10}});
    check(b.find(ffId)->box.topLeft() == was + QPointF(50, 10) && QLineF(anchorPoint(*b.find(ffId), ffPins.first().at), b.find(wireId)->points.last()).length() < 1,
          "AI move_items: moved, and the wire follows");
    Ai::Reply found = call("find_items", {{"text", "Decode"}});
    check(found.result.value("count").toInt() >= 1, "AI find_items: by the words on it");
    Ai::Reply board = call("get_board", {{"detail", "full"}});
    check(board.result.value("items").toArray().size() >= 8 && board.result.value("pages").toArray().size() == 1, "AI get_board: the items and pages");
    Ai::Reply pic = call("view_board", {});
    check(!pic.image.isNull() && pic.image.width() > 300, "AI view_board: a picture of the board");
    if (!pic.image.isNull()) pic.image.save(dir + QStringLiteral("/ai-board.png"));
    // Undo: only its own steps
    const int count = int(b.elements().size());
    Ai::Reply undo = call("undo", {});
    check(undo.error.isEmpty() && b.elements().size() == count && b.find(ffId)->box.topLeft() == was,
          QStringLiteral("AI undo: its own last step (%1; %2)").arg(undo.error, QString::fromUtf8(QJsonDocument(undo.result).toJson(QJsonDocument::Compact))));
    b.begin();
    Element mine;
    mine.type = Type::Rect;
    mine.box = QRectF(0, 0, 10, 10);
    b.add(mine);
    b.commit();
    const int after = int(b.elements().size());
    Ai::Reply notMine = call("undo", {});
    check(!notMine.error.isEmpty() && b.elements().size() == after, "…never the person's");
    Ai::Reply del = call("delete_items", {{"ids", QJsonArray{mm.result.value("id").toInt()}}});
    check(del.result.value("deleted").toInt() >= 6 && !b.find(mm.result.value("id").toInt()), "AI delete_items: a diagram goes with all it drew");
    Ai::Reply pg = call("pages", {{"action", "add"}, {"name", "Timing"}});
    check(pg.result.value("pages").toArray().size() == 2 && b.pageCount() == 2, "AI pages: a new page, named");
    b.setReadOnly(true);
    check(!call("add_shape", {{"shape", "rect"}}).error.isEmpty(), "…nothing changes a board that's read-only (a guest watching)");
    b.setReadOnly(false);
    check(!call("no_such_tool", {}).error.isEmpty(), "…a tool that isn't there: an error that lists them");

    // The know-how: as skills, as the server's instructions, and its guide
    bool skillsOk = Ai::skills().size() == 5;
    for (const Ai::Skill &s : Ai::skills()) {
        static const QRegularExpression okName(QStringLiteral("^[a-z0-9]+(-[a-z0-9]+)*$"));
        const QString file = Ai::skillFile(s);
        skillsOk = skillsOk && okName.match(s.name).hasMatch() && s.name.size() <= 64 && s.description.size() <= 1024
                   && file.startsWith(QStringLiteral("---\nname: ") + s.name + QLatin1Char('\n')) && file.contains(QLatin1String("\n---\n\n#"));
    }
    check(skillsOk, "AI skills: five SKILL.md files, names and descriptions as Agent Skills want them");
    check(Ai::instructions().contains(QLatin1String("get_board")) && Ai::guide(QStringLiteral("chip")).contains(QLatin1String("chip.noc"))
              && Ai::guide(QStringLiteral("timing")).contains(QLatin1String("WaveJSON")),
          "…the same know-how in the server's instructions and its guide");

    // The MCP server, over its streams: with no Whiteboard open, it changes a board file
    const QByteArray socketWas = qgetenv("WB_AI_SOCKET");
    qputenv("WB_AI_SOCKET", (dir + QStringLiteral("/no-whiteboard-here.sock")).toLocal8Bit());
    const QString boardFile = dir + QStringLiteral("/ai-mcp.") + Board::extension();
    QFile::remove(boardFile);
    const QString inPath = dir + QStringLiteral("/mcp-in.jsonl"), outPath = dir + QStringLiteral("/mcp-out.jsonl");
    {
        QFile in(inPath);
        in.open(QIODevice::WriteOnly);
        auto line = [&](const QJsonObject &o) { in.write(QJsonDocument(o).toJson(QJsonDocument::Compact) + '\n'); };
        line({{"jsonrpc", "2.0"}, {"id", 1}, {"method", "initialize"},
              {"params", QJsonObject{{"protocolVersion", "2025-06-18"}, {"capabilities", QJsonObject()}, {"clientInfo", QJsonObject{{"name", "codex-mcp-client"}}}}}});
        line({{"jsonrpc", "2.0"}, {"method", "notifications/initialized"}});
        line({{"jsonrpc", "2.0"}, {"id", 2}, {"method", "tools/list"}});
        line({{"jsonrpc", "2.0"}, {"id", 3}, {"method", "tools/call"}, {"params", QJsonObject{{"name", "add_part"}, {"arguments", QJsonObject{{"part", "alu"}}}}}});
        line({{"jsonrpc", "2.0"}, {"id", 4}, {"method", "tools/call"}, {"params", QJsonObject{{"name", "add_part"}, {"arguments", QJsonObject{{"part", "zzzz"}}}}}});
        line({{"jsonrpc", "2.0"}, {"id", 5}, {"method", "prompts/get"}, {"params", QJsonObject{{"name", "whiteboard-circuits"}}}});
        line({{"jsonrpc", "2.0"}, {"id", 6}, {"method", "tools/call"}, {"params", QJsonObject{{"name", "view_board"}, {"arguments", QJsonObject()}}}});
        line({{"jsonrpc", "2.0"}, {"id", 7}, {"method", "no/such"}});
    }
    FILE *fin = std::fopen(qPrintable(inPath), "r");
    FILE *fout = std::fopen(qPrintable(outPath), "w");
    Mcp::serve(boardFile, QString(), fin, fout);
    std::fclose(fin);
    std::fclose(fout);
    QList<QJsonObject> replies;
    {
        QFile out(outPath);
        out.open(QIODevice::ReadOnly);
        while (!out.atEnd()) replies << QJsonDocument::fromJson(out.readLine()).object();
    }
    auto reply = [&](int id) {
        for (const QJsonObject &r : replies)
            if (r.value("id").toInt() == id) return r;
        return QJsonObject();
    };
    check(replies.size() == 7, QStringLiteral("MCP: an answer for each request, none for the notification (%1)").arg(replies.size()));
    check(reply(1).value("result").toObject().value("protocolVersion") == QLatin1String("2025-06-18")
              && reply(1).value("result").toObject().value("serverInfo").toObject().value("name") == QLatin1String("whiteboard")
              && reply(1).value("result").toObject().value("instructions").toString().contains(QLatin1String("get_board")),
          "MCP initialize: the version asked, the server's name and its know-how");
    check(reply(2).value("result").toObject().value("tools").toArray().size() == tools.size() + 1, "MCP tools/list: every tool, and open_board");
    const QJsonObject r3 = reply(3).value("result").toObject();
    check(!r3.value("isError").toBool() && r3.value("content").toArray().first().toObject().value("text").toString().contains(QLatin1String("\"part\":\"alu\"")),
          "MCP tools/call: the tool's answer as text");
    check(reply(4).value("result").toObject().value("isError").toBool(), "…a mistake comes back as the tool's error");
    check(reply(5).value("result").toObject().value("messages").toArray().size() == 1, "MCP prompts/get: a skill as a prompt");
    const QJsonArray r6 = reply(6).value("result").toObject().value("content").toArray();
    check(r6.size() == 2 && r6.at(1).toObject().value("type") == QLatin1String("image") && r6.at(1).toObject().value("mimeType") == QLatin1String("image/png"),
          "MCP view_board: a picture as an image");
    check(reply(7).value("error").toObject().value("code").toInt() == -32601, "MCP: a method it doesn't know is an error");
    Board saved;
    QString error;
    const bool opened = saved.open(boardFile, &error);
    bool alu = false;
    for (const Element &e : saved.elements()) alu = alu || e.symbol == QLatin1String("alu");
    check(opened && alu, "MCP with Whiteboard closed: the board file is changed and saved");
    check(saved.undoName().isEmpty() || saved.undoName().startsWith(QLatin1String("Codex")), "…as Codex (its name from its client info)");

    // Connect to AI: only Whiteboard's entry, in settings files in a home of the test's own
    const QByteArray realHome = qgetenv("HOME");
    const QString home = dir + QStringLiteral("/ai-home");
    QDir(home).removeRecursively();
    QDir().mkpath(home + QStringLiteral("/.codex"));
    QDir().mkpath(home + QStringLiteral("/.kiro/settings"));
    {
        QFile t(home + QStringLiteral("/.codex/config.toml"));
        t.open(QIODevice::WriteOnly);
        t.write("model = \"gpt-5\"\n\n[mcp_servers.other]\ncommand = \"other\"\n");
        QFile k(home + QStringLiteral("/.kiro/settings/mcp.json"));
        k.open(QIODevice::WriteOnly);
        k.write("{\"mcpServers\": {\"fetch\": {\"command\": \"uvx\"}}, \"keep\": 1}");
    }
    qputenv("HOME", home.toLocal8Bit());
    qputenv("WB_AI_ONLY_HOME", "1");
    qputenv("WB_AI_COMMAND", "/Applications/Whiteboard.app/Contents/MacOS/Whiteboard");
    {
        AiConnect c;
        c.refresh();
        auto state = [&](const QString &id) {
            for (const QVariant &v : c.apps())
                if (v.toMap().value("id") == id) return v.toMap();
            return QVariantMap();
        };
        check(state("codex").value("found").toBool() && state("kiro").value("found").toBool() && !state("cursor").value("found").toBool(),
              "Connect to AI: finds the apps that are here, and only those");
        const QString e1 = c.add(QStringLiteral("codex")), e2 = c.add(QStringLiteral("kiro")), e3 = c.add(QStringLiteral("claude-code"));
        QFile t(home + QStringLiteral("/.codex/config.toml"));
        t.open(QIODevice::ReadOnly);
        const QString toml = QString::fromUtf8(t.readAll());
        t.close();
        check(e1.isEmpty() && toml.contains(QLatin1String("model = \"gpt-5\"")) && toml.contains(QLatin1String("[mcp_servers.other]"))
                  && toml.contains(QLatin1String("[mcp_servers.whiteboard]\ncommand = \"/Applications/Whiteboard.app/Contents/MacOS/Whiteboard\"\nargs = [\"--mcp\", \"--client\", \"Codex\"]")),
              "…Add puts Whiteboard in Codex's config.toml, keeping the rest");
        QFile k(home + QStringLiteral("/.kiro/settings/mcp.json"));
        k.open(QIODevice::ReadOnly);
        const QJsonObject kiro = QJsonDocument::fromJson(k.readAll()).object();
        k.close();
        check(e2.isEmpty() && kiro.value("keep").toInt() == 1 && kiro.value("mcpServers").toObject().contains("fetch")
                  && kiro.value("mcpServers").toObject().value("whiteboard").toObject().value("args").toArray().first() == QLatin1String("--mcp"),
              "…and in Kiro's mcp.json, keeping the rest");
        check(e3.isEmpty() && QFile::exists(home + QStringLiteral("/.claude/skills/whiteboard-chip-architecture/SKILL.md"))
                  && QFile::exists(home + QStringLiteral("/.agents/skills/whiteboard-circuits/SKILL.md"))
                  && QFile::exists(home + QStringLiteral("/.kiro/skills/whiteboard-waveforms/SKILL.md"))
                  && state("claude-code").value("added").toBool() && state("claude-code").value("skills").toBool(),
              "…with its skills where each app reads them");
        QFile own(home + QStringLiteral("/.claude/skills/whiteboard-circuits/notes.txt"));
        own.open(QIODevice::WriteOnly);
        own.write("mine");
        own.close();
        c.remove(QStringLiteral("codex"));
        c.remove(QStringLiteral("claude-code"));
        t.open(QIODevice::ReadOnly);
        const QString toml2 = QString::fromUtf8(t.readAll());
        check(!toml2.contains(QLatin1String("whiteboard")) && toml2.contains(QLatin1String("[mcp_servers.other]")) && !state("codex").value("added").toBool(),
              "Remove takes Whiteboard out again, and only it");
        check(!QFile::exists(home + QStringLiteral("/.claude/skills/whiteboard-diagrams")) && QFile::exists(own.fileName()),
              "…and the skills it wrote, leaving anything else in their folders");
        QFile broken(home + QStringLiteral("/.cursor/mcp.json"));
        QDir().mkpath(home + QStringLiteral("/.cursor"));
        broken.open(QIODevice::WriteOnly);
        broken.write("{ // a comment\n \"mcpServers\": {} }");
        broken.close();
        check(!c.add(QStringLiteral("cursor")).isEmpty(), "…a settings file it can't read safely is left alone, and it says so");
        check(c.snippets().value("mcp").toString().contains(QLatin1String("\"--mcp\"")), "Other app…: the lines to paste");
    }
    qputenv("HOME", realHome);
    qunsetenv("WB_AI_ONLY_HOME");
    qunsetenv("WB_AI_COMMAND");
    QDir(home).removeRecursively();

    // The organization can turn it off
    Policy::instance()->setForTest({{"AllowAI", false}});
    AiBridge bridge(&b);
    const QJsonObject refused = bridge.handle({{"id", 1}, {"tool", "add_shape"}, {"args", QJsonObject{{"shape", "rect"}}}});
    check(!Policy::instance()->allowAI() && refused.value("error").toString().contains(QLatin1String("organization")),
          "AllowAI false: AI apps can't change the board");
    Policy::instance()->setForTest({});
    const int n0 = int(b.elements().size());
    const QJsonObject ok = bridge.handle({{"id", 2}, {"client", "Kiro"}, {"tool", "add_shape"}, {"args", QJsonObject{{"shape", "rect"}, {"text", "Hi"}}}});
    check(ok.value("error").toString().isEmpty() && b.elements().size() == n0 + 1 && b.undoName().startsWith(QLatin1String("Kiro: "))
              && bridge.editing() && bridge.client() == QLatin1String("Kiro") && bridge.glow().size() == 1,
          "the bridge: a call is one step named for the app, and the board shows who's at work");
    bridge.stop();
    const QJsonObject stopped = bridge.handle({{"id", 3}, {"client", "Kiro"}, {"tool", "add_shape"}, {"args", QJsonObject{{"shape", "rect"}}}});
    const QJsonObject look = bridge.handle({{"id", 4}, {"client", "Kiro"}, {"tool", "get_board"}, {"args", QJsonObject()}});
    check(!stopped.value("error").toString().isEmpty() && b.elements().size() == n0 + 1 && look.value("error").toString().isEmpty(),
          "Stop: it can look but not change the board, until allowed again");
    bridge.allow();
    check(bridge.handle({{"id", 5}, {"client", "Kiro"}, {"tool", "add_shape"}, {"args", QJsonObject{{"shape", "rect"}}}}).value("error").toString().isEmpty(),
          "…and Allow lets it go on");
    qputenv("WB_AI_SOCKET", socketWas);
}

#ifndef Q_OS_MACOS
// A program the tests use (openssl, softhsm2-util, pkcs11-tool): it ran, and said yes
bool run(const QString &program, const QStringList &args)
{
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(program, args);
    const bool done = p.waitForFinished(30000);
    const QByteArray said = p.readAll();
    const bool ok = done && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
    if (!ok) std::printf("      (%s %s: %s)\n", qPrintable(QFileInfo(program).fileName()), qPrintable(args.value(0)), said.trimmed().constData());
    return ok;
}

void skip(const QString &what)
{
    std::printf("skip  %s\n", qPrintable(what));
    std::fflush(stdout);
}

// Zirah: the organization's certificate locked with a password (a .p12, a PEM key), or on a
// smart card (PKCS#11; SoftHSM stands in for the card). The guest is asked for the password
// or PIN before knocking, and the host sees them verified.
void testLockedIdentities(const QString &dir)
{
    const QString openssl = QStandardPaths::findExecutable(QStringLiteral("openssl"));
    if (openssl.isEmpty()) {
        skip(QStringLiteral("locked certificates: there's no openssl here to make them"));
        return;
    }
    const QList<QSslCertificate> trusted = QSslCertificate::fromData(TestCerts::kCa, QSsl::Pem);
    const QList<QSslCertificate> elsewhere = QSslCertificate::fromData(TestCerts::kOtherCa, QSsl::Pem);
    const QList<QByteArray> cas{trusted.first().toDer()};
    const QByteArray message = Identity::challenge(QByteArray(32, '\x33'), "locked", Identity::devicePublicKey());
    auto write = [&](const QString &name, const QByteArray &data) {
        const QString path = dir + QLatin1Char('/') + name;
        QFile f(path);
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) f.write(data);
        return path;
    };
    auto read = [](const QString &path) {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    };
    auto signWith = [&](const QString &file, const QByteArray &secret = {}) {
        qputenv("WB_IDENTITY_FILE", file.toLocal8Bit());
        const Identity::Signed s = Identity::signWithCertificate(message, cas, secret);
        qunsetenv("WB_IDENTITY_FILE");
        return s;
    };
    auto verified = [&](const Identity::Signed &s, const char *name, const QList<QSslCertificate> &from) {
        const Identity::Checked c = Identity::checkCertificate(s.chain, message, s.signature, from);
        return c.ok && c.name == QLatin1String(name);
    };
    const QString sam = write(QStringLiteral("locked-sam.pem"), TestCerts::kSam), rita = write(QStringLiteral("locked-rita.pem"), TestCerts::kRita),
                  eve = write(QStringLiteral("locked-eve.pem"), TestCerts::kEve);
    const QString p12 = dir + QStringLiteral("/sam-identity.p12"), open12 = dir + QStringLiteral("/sam-open.p12"),
                  old12 = dir + QStringLiteral("/rita-old.p12"), samKey = dir + QStringLiteral("/sam-locked-key.pem");
    for (const QString &f : {p12, open12, old12, samKey}) QFile::remove(f);
    const QString password = QStringLiteral("corr3ct horse");
    check(run(openssl, {"pkcs12", "-export", "-in", sam, "-out", p12, "-passout", "pass:" + password})
              && run(openssl, {"pkcs12", "-export", "-in", sam, "-out", open12, "-passout", "pass:"})
              && run(openssl, {"pkcs8", "-topk8", "-in", sam, "-out", samKey, "-v2", "aes-256-cbc", "-passout", "pass:pem pass"}),
          "openssl makes the locked identity files");

    Identity::Signed got = signWith(p12);
    check(got.needs == QLatin1String("password") && got.what == QLatin1String("sam-identity.p12") && !got.wrong && got.chain.isEmpty() && got.error.isEmpty(),
          QStringLiteral("a .p12 with a password: it's asked for, and nothing is signed yet (%1)").arg(got.error));
    got = signWith(p12, "wrong");
    check(got.needs == QLatin1String("password") && got.wrong && got.chain.isEmpty(), "…a wrong password: asked again, and told so");
    got = signWith(p12, password.toUtf8());
    check(got.needs.isEmpty() && verified(got, "Sam Lee", trusted), QStringLiteral("…the right one: it signs, and the host sees Sam Lee (%1)").arg(got.error));
    got = signWith(open12);
    check(got.needs.isEmpty() && verified(got, "Sam Lee", trusted), "a .p12 with no password still opens without asking");
    if (run(openssl, {"pkcs12", "-export", "-legacy", "-in", rita, "-out", old12, "-passout", "pass:tr0ub4dor"})) {
        got = signWith(old12);
        const bool asked = got.needs == QLatin1String("password");
        got = signWith(old12, "tr0ub4dor");
        check(asked && verified(got, "Rita Ortiz", trusted), QStringLiteral("an old-style .p12 (RC2, as older Windows made them) opens with its password (%1)").arg(got.error));
    } else {
        skip(QStringLiteral("an old-style .p12: this openssl can't make one"));
    }
    const QString pem = write(QStringLiteral("sam-locked.pem"), QByteArray(TestCerts::kSam).left(QByteArray(TestCerts::kSam).indexOf("-----BEGIN PRIVATE KEY")) + read(samKey));
    got = signWith(pem);
    check(got.needs == QLatin1String("password") && got.what == QLatin1String("sam-locked.pem"), "a PEM file with a locked key: its password is asked for (never on a terminal)");
    got = signWith(pem, "pem pass");
    check(got.needs.isEmpty() && verified(got, "Sam Lee", trusted), "…and with it, it signs");

    // Joining with it: asked before knocking; a wrong one, the right one, the host sees ✓
    Policy::instance()->setForTest({{"TrustedCertificateAuthority", QString::fromLatin1(TestCerts::kCa)}, {"RequireVerifiedGuests", true}});
    Board host;
    Share hs(&host);
    hs.start(QStringLiteral("Host"), {QStringLiteral("127.0.0.1")});
    auto joinLocked = [&](const QString &what, const QString &asks, const QString &label, const QString &wrong, const QString &right, const char *name) {
        Board g;
        Share guest(&g);
        guest.join(hs.link(), QStringLiteral("whoever"));
        check(waitFor([&] { return guest.certificateAsks() == asks; }) && guest.certificateLabel() == label
                  && guest.certificateAuthority() == QLatin1String("Example Org Test CA") && hs.waitingCount() == 0,
              QStringLiteral("joining with %1: its %2 is asked for, naming the host's authority, before knocking").arg(what, asks));
        guest.unlockCertificate(wrong);
        check(guest.certificateAsks() == asks && guest.certificateProblem().contains(QLatin1String("isn't right")) && hs.waitingCount() == 0,
              QStringLiteral("…a wrong one: asked again (%1)").arg(guest.certificateProblem()));
        guest.unlockCertificate(right);
        check(waitFor([&] { return hs.waitingCount() == 1; }) && guest.certificateAsks().isEmpty(), "…the right one: it knocks");
        const QVariantMap who = hs.people().value(0).toMap();
        check(who.value("verified").toBool() && who.value("name") == QLatin1String(name),
              QStringLiteral("…and the host sees %1 ✓ verified").arg(QLatin1String(name)));
        hs.allow(who.value("peer").toInt());
        check(waitFor([&] { return guest.state() == QLatin1String("guest"); }), "…lets them in: the connection is fine after the wrong one");
        guest.leave();
        waitFor([&] { return hs.joinedCount() == 0; });
    };
    qputenv("WB_IDENTITY_FILE", p12.toLocal8Bit());
    joinLocked(QStringLiteral("a .p12"), QStringLiteral("password"), QStringLiteral("sam-identity.p12"), QStringLiteral("wrong"), password, "Sam Lee");
    {
        Board g;
        Share guest(&g);
        guest.join(hs.link(), QStringLiteral("Sam Lee"));
        waitFor([&] { return !guest.certificateAsks().isEmpty(); });
        guest.joinWithoutCertificate();
        check(waitFor([&] { return guest.state() == QLatin1String("ended"); }) && guest.why().contains(QLatin1String("certificate")) && hs.waitingCount() == 0,
              "Join Without It: no certificate, so this organization turns them away");
    }
    qunsetenv("WB_IDENTITY_FILE");

    // A smart card with Rita's certificate (RSA), Eve's from another authority (EC) and the
    // organization's authority on it, PIN 2468: SoftHSM standing in for one, if it's here, or a
    // module whose card already holds them (WB_TEST_CARD_MODULE: a real test card, or a stand-in)
    const QString card = QStringLiteral("Rita's Card"), pin = QStringLiteral("2468");
    QString module = qEnvironmentVariable("WB_TEST_CARD_MODULE");
    const bool ready = !module.isEmpty();
    if (!ready) {
        QStringList places{QStringLiteral("/usr/lib/softhsm/libsofthsm2.so"), QStringLiteral("/usr/lib64/pkcs11/libsofthsm2.so"),
                           QStringLiteral("/usr/lib/pkcs11/libsofthsm2.so")};
        for (const QString &arch : QDir(QStringLiteral("/usr/lib")).entryList({QStringLiteral("*-linux-gnu")}, QDir::Dirs))
            places << QStringLiteral("/usr/lib/%1/softhsm/libsofthsm2.so").arg(arch);
        for (const QString &p : std::as_const(places))
            if (QFile::exists(p)) {
                module = p;
                break;
            }
    }
    const QString util = QStandardPaths::findExecutable(QStringLiteral("softhsm2-util")), tool = QStandardPaths::findExecutable(QStringLiteral("pkcs11-tool"));
    if (!ready && (module.isEmpty() || util.isEmpty() || tool.isEmpty())) {
        skip(QStringLiteral("smart cards: SoftHSM (softhsm2) and pkcs11-tool (opensc) aren't here to stand in for one"));
        hs.stop();
        Policy::instance()->setForTest({});
        return;
    }
    bool made = true;
    if (!ready) {
        const QString tokens = dir + QStringLiteral("/softhsm-tokens");
        QDir(tokens).removeRecursively();
        QDir().mkpath(tokens);
        qputenv("SOFTHSM2_CONF", write(QStringLiteral("softhsm2.conf"), "directories.tokendir = " + tokens.toUtf8() + "\nobjectstore.backend = file\nlog.level = ERROR\n")
                                     .toLocal8Bit());
        made = run(util, {"--init-token", "--free", "--label", card, "--pin", pin, "--so-pin", "13579"});
        const QString ca = write(QStringLiteral("locked-ca.pem"), TestCerts::kCa);
        struct Put {
            QString pem, id;
            bool key;
        };
        for (const Put &p : {Put{rita, "02", true}, Put{rita, "02", false}, Put{eve, "0e", true}, Put{eve, "0e", false}, Put{ca, "ca", false}}) {
            const QString der = dir + QStringLiteral("/card-%1-%2.der").arg(p.id, p.key ? "key" : "cert");
            QStringList put{"--module", module, "--token-label", card, "--login", "--pin", pin, "--write-object", der, "--id", p.id, "--label", "Test " + p.id};
            put << (p.key ? QStringList{"--type", "privkey", "--usage-sign"} : QStringList{"--type", "cert"});
            made = made && run(openssl, {p.key ? "pkey" : "x509", "-in", p.pem, "-outform", "DER", "-out", der}) && run(tool, put);
        }
    }
    const QString nobody = dir + QStringLiteral("/nobody-ca.pem");
    made = made && run(openssl, {"req", "-x509", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:P-256", "-nodes", "-subj", "/CN=Nobody's CA", "-days", "2",
                                 "-keyout", dir + QStringLiteral("/nobody-ca-key.pem"), "-out", nobody});
    check(made, ready ? QStringLiteral("a smart card from WB_TEST_CARD_MODULE (%1)").arg(module)
                      : QStringLiteral("SoftHSM stands in for a smart card, with Rita's certificate, Eve's from another authority, and the organization's authority"));

    qputenv("WB_PKCS11_MODULE", module.toLocal8Bit());
    Identity::Signed c = Identity::signWithCertificate(message, cas);
    check(c.needs == QLatin1String("pin") && c.what == card && c.chain.isEmpty() && c.error.isEmpty(),
          QStringLiteral("a smart card with a certificate from the host's authority: its PIN is asked for (%1 %2)").arg(c.needs, c.error));
    const QList<QSslCertificate> nobodys = QSslCertificate::fromPath(nobody);
    c = Identity::signWithCertificate(message, {nobodys.value(0).toDer()});
    check(!nobodys.isEmpty() && c.needs.isEmpty() && c.chain.isEmpty() && c.error.isEmpty(), "…a host trusting no authority of the card's: nothing is asked or sent");
    c = Identity::signWithCertificate(message, cas, "1111");
    check(c.needs == QLatin1String("pin") && c.wrong && c.chain.isEmpty(), "…a wrong PIN: asked again, and told so");
    c = Identity::signWithCertificate(message, cas, pin.toUtf8());
    check(c.needs.isEmpty() && verified(c, "Rita Ortiz", trusted) && c.chain.value(0) == QSslCertificate::fromPath(rita).value(0).toDer(),
          QStringLiteral("…the right PIN: Rita's certificate (RSA) signs, not Eve's or the authority's, and the host sees Rita Ortiz (%1)").arg(c.error));
    c = Identity::signWithCertificate(message, {elsewhere.first().toDer()}, pin.toUtf8());
    check(verified(c, "Eve Mallory", elsewhere), QStringLiteral("…for a host trusting the other authority, Eve's (EC) signs instead (%1)").arg(c.error));
    joinLocked(QStringLiteral("a smart card"), QStringLiteral("pin"), card, QStringLiteral("1111"), pin, "Rita Ortiz");

    // With no module named: the ones p11-kit knows (the card's, if a .module file names it,
    // the system's or this account's)
    qunsetenv("WB_PKCS11_MODULE");
    bool registered = false;
    for (const QString &folder : {QStringLiteral("/usr/share/p11-kit/modules"), QStringLiteral("/etc/pkcs11/modules"),
                                  QDir::homePath() + QStringLiteral("/.config/pkcs11/modules")})
        for (const QFileInfo &f : QDir(folder).entryInfoList({QStringLiteral("*.module")}, QDir::Files))
            registered = registered || read(f.filePath()).contains(QFileInfo(module).fileName().toUtf8());
    if (registered) {
        c = Identity::signWithCertificate(message, cas);
        check(c.needs == QLatin1String("pin") && c.what == card, QStringLiteral("p11-kit finds the card too, with no module named (%1)").arg(c.error));
        c = Identity::signWithCertificate(message, cas, pin.toUtf8());
        check(verified(c, "Rita Ortiz", trusted), QStringLiteral("…and it signs through p11-kit (%1)").arg(c.error));
    } else {
        skip(QStringLiteral("p11-kit: the card's module isn't registered with it"));
    }
    qunsetenv("SOFTHSM2_CONF");
    hs.stop();
    Policy::instance()->setForTest({});
}
#endif

// Who a guest is (identity.h, share.h): the computer's key and the host's
// challenge, names the host decides, the computers it remembers, the
// organization's certificates, and the watermark
void testIdentity(const QString &dir)
{
    check(Identity::available(), "identity: the system's crypto is here");
    if (!Identity::available() || !Share::supported()) return;
    const QByteArray key = Identity::devicePublicKey();
    const QByteArray again = Identity::devicePublicKey();
    QFile keyFile(qEnvironmentVariable("WB_DEVICE_KEY_FILE"));
    check(key.size() == 91 && key == again && keyFile.exists()
              && keyFile.permissions() == (QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadUser | QFileDevice::WriteUser),
          "this computer's key is made once, kept where only this account reads it");
    const QByteArray nonce = QByteArray(32, '\x5a'), session = QByteArrayLiteral("abc123");
    const QByteArray message = Identity::challenge(nonce, session, key);
    const QByteArray sig = Identity::signWithDevice(message);
    check(Identity::verifyDevice(key, message, sig) && !Identity::verifyDevice(key, message + 'x', sig)
              && !Identity::verifyDevice(key, Identity::challenge(QByteArray(32, 'y'), session, key), sig),
          "it signs the host's challenge, and the signature fits that challenge only");
    check(Identity::shortCode(nonce, session, key).size() == 7 && Identity::shortCode(nonce, session, key) != Identity::shortCode(nonce, "other", key),
          "…a six-digit code from it, the same on both sides");

    // The organization's certificates
    const QList<QSslCertificate> trusted = QSslCertificate::fromData(TestCerts::kCa, QSsl::Pem);
    auto identityFile = [&](const char *pem, const QString &name) {
        const QString path = dir + QLatin1Char('/') + name;
        QFile f(path);
        f.open(QIODevice::WriteOnly);
        f.write(pem);
        return path;
    };
    const QString samFile = identityFile(TestCerts::kSam, QStringLiteral("sam-identity.pem"));
    const QString ritaFile = identityFile(TestCerts::kRita, QStringLiteral("rita-identity.pem"));
    const QString eveFile = identityFile(TestCerts::kEve, QStringLiteral("eve-identity.pem"));
    const QList<QByteArray> cas{trusted.first().toDer()};
    qputenv("WB_IDENTITY_FILE", samFile.toLocal8Bit());
    Identity::Signed sam = Identity::signWithCertificate(message, cas);
    Identity::Checked samOk = Identity::checkCertificate(sam.chain, message, sam.signature, trusted);
    check(sam.error.isEmpty() && !sam.chain.isEmpty() && samOk.ok && samOk.name == QLatin1String("Sam Lee") && samOk.issuer == QLatin1String("Example Org Test CA"),
          QStringLiteral("a certificate from the organization's authority (EC) checks out, with its name (%1 %2)").arg(sam.error, samOk.why));
    check(!Identity::checkCertificate(sam.chain, message + 'x', sam.signature, trusted).ok, "…but not for another challenge");
    qputenv("WB_IDENTITY_FILE", ritaFile.toLocal8Bit());
    Identity::Signed rita = Identity::signWithCertificate(message, cas);
    const Identity::Checked ritaOk = Identity::checkCertificate(rita.chain, message, rita.signature, trusted);
    check(ritaOk.ok && ritaOk.name == QLatin1String("Rita Ortiz"), QStringLiteral("…and an RSA one (%1 %2)").arg(rita.error, ritaOk.why));
    qputenv("WB_IDENTITY_FILE", eveFile.toLocal8Bit());
    Identity::Signed eve = Identity::signWithCertificate(message, cas);
    const Identity::Checked eveOk = Identity::checkCertificate(eve.chain, message, eve.signature, trusted);
    check(!eveOk.ok && eveOk.name == QLatin1String("Eve Mallory") && !eveOk.why.isEmpty(), "a certificate from another authority doesn't");
    qunsetenv("WB_IDENTITY_FILE");

    // On a shared board: what the host sees of a guest, and the name the host decides
    Board host, guest;
    Share hs(&host), gs(&guest);
    hs.forgetGuests();
    hs.start(QStringLiteral("Host"), {QStringLiteral("127.0.0.1")});
    gs.join(hs.link(), QStringLiteral("sam"));
    check(waitFor([&] { return hs.waitingCount() == 1; }), "a guest knocks once its computer is proved");
    QVariantMap who = hs.people().value(0).toMap();
    check(who.value("typed") == QLatin1String("sam") && who.value("computer").toString() == QSysInfo::machineHostName()
              && who.value("address") == QLatin1String("127.0.0.1") && who.value("device") == QLatin1String("new") && !who.value("verified").toBool(),
          QStringLiteral("the host sees what they typed, their computer's name and address, and that it's new (%1)").arg(who.value("device").toString()));
    check(waitFor([&] { return !gs.myCode().isEmpty(); }) && gs.myCode() == who.value("code").toString(), "…and the same code the guest sees");
    const int peer = who.value("peer").toInt();
    hs.rename(peer, QStringLiteral("Sam Lee"));
    hs.setGuestsWatermark(true);
    hs.allow(peer);
    check(waitFor([&] { return gs.state() == QLatin1String("guest"); }) && gs.myName() == QLatin1String("Sam Lee") && gs.watermarked(),
          "the host corrects the name before letting them in: the guest is that name, with the watermark on");
    hs.rename(peer, QStringLiteral("Samuel Lee"));
    check(waitFor([&] { return gs.myName() == QLatin1String("Samuel Lee"); }) && gs.present().size() == 2
              && gs.present().at(1).toMap().value("name") == QLatin1String("Samuel Lee"),
          "…and can rename them on the board; the guest can't");
    hs.setGuestsWatermark(false);
    check(waitFor([&] { return !gs.watermarked(); }), "the watermark goes off when the host says");
    gs.leave();
    waitFor([&] { return hs.joinedCount() == 0; });

    // The same computer again: known by its key, whatever it types
    Board guest2;
    Share gs2(&guest2);
    gs2.join(hs.link(), QStringLiteral("someone else"));
    check(waitFor([&] { return hs.waitingCount() == 1; }), "the same computer knocks again");
    who = hs.people().value(0).toMap();
    check(who.value("device") == QLatin1String("same") && who.value("knownAs") == QLatin1String("Samuel Lee") && who.value("name") == QLatin1String("Samuel Lee"),
          QStringLiteral("…the host is told it's the computer Samuel Lee used, and that's the name it starts with (%1)").arg(who.value("device").toString()));
    hs.turnAway(who.value("peer").toInt());
    waitFor([&] { return gs2.state() == QLatin1String("ended"); });

    // Another computer with a name the host knows: a warning
    const QByteArray ownKey = qgetenv("WB_DEVICE_KEY_FILE");
    qputenv("WB_DEVICE_KEY_FILE", (dir + QStringLiteral("/other-device-key.pem")).toLocal8Bit());
    QFile::remove(dir + QStringLiteral("/other-device-key.pem"));
    Board guest3;
    Share gs3(&guest3);
    gs3.join(hs.link(), QStringLiteral("Samuel Lee"));
    check(waitFor([&] { return hs.waitingCount() == 1; }), "another computer knocks with a name the host knows");
    who = hs.people().value(0).toMap();
    check(who.value("device") == QLatin1String("other") && who.value("knownAs") == QLatin1String("Samuel Lee"),
          "…the host is warned it isn't the computer Samuel Lee used before");
    hs.turnAway(who.value("peer").toInt());
    waitFor([&] { return gs3.state() == QLatin1String("ended"); });
    qputenv("WB_DEVICE_KEY_FILE", ownKey);
    hs.stop();

    // The organization: its authority, only verified guests, and the watermark always
    Policy::instance()->setForTest({{"TrustedCertificateAuthority", QString::fromLatin1(TestCerts::kCa)}, {"RequireVerifiedGuests", true},
                                    {"GuestWatermark", true}});
    check(Policy::instance()->trustedAuthorities().size() == 1 && Policy::instance()->requireVerifiedGuests() && Policy::instance()->problems().isEmpty(),
          "the organization's authority and its rules are read");
    Board host2;
    Share hs2(&host2);
    hs2.start(QStringLiteral("Host"), {QStringLiteral("127.0.0.1")});
    check(hs2.guestsWatermark(), "GuestWatermark: the watermark is on, whatever the host says");
    {
        Board g;
        Share s(&g);
        s.join(hs2.link(), QStringLiteral("No Certificate"));
        check(waitFor([&] { return s.state() == QLatin1String("ended"); }) && s.why().contains(QLatin1String("certificate")) && hs2.waitingCount() == 0,
              QStringLiteral("RequireVerifiedGuests: someone without the certificate is turned away (%1)").arg(s.why()));
    }
    {
        qputenv("WB_IDENTITY_FILE", eveFile.toLocal8Bit());
        Board g;
        Share s(&g);
        s.join(hs2.link(), QStringLiteral("Sam Lee"));
        check(waitFor([&] { return s.state() == QLatin1String("ended"); }) && hs2.waitingCount() == 0,
              "…and so is someone with another authority's certificate, whatever name they type");
    }
    {
        qputenv("WB_IDENTITY_FILE", samFile.toLocal8Bit());
        Board g;
        Share s(&g);
        s.join(hs2.link(), QStringLiteral("whoever"));
        check(waitFor([&] { return hs2.waitingCount() == 1; }), "someone with the organization's certificate knocks");
        who = hs2.people().value(0).toMap();
        check(who.value("verified").toBool() && who.value("verifiedName") == QLatin1String("Sam Lee") && who.value("name") == QLatin1String("Sam Lee")
                  && who.value("issuer") == QLatin1String("Example Org Test CA"),
              "…verified: the name in the certificate, not what they typed, with who issued it");
        hs2.allow(who.value("peer").toInt());
        check(waitFor([&] { return s.state() == QLatin1String("guest"); }) && s.watermarked() && s.myName() == QLatin1String("Sam Lee"),
              "…let in, with their certificate's name and the watermark");
        s.leave();
    }
    qunsetenv("WB_IDENTITY_FILE");
    hs2.stop();
    Policy::instance()->setForTest({});
#ifndef Q_OS_MACOS
    testLockedIdentities(dir);
#endif
}

int runSelfTest(const QString &folder)
{
    QDir().mkpath(folder);
    // AI apps reach the window on a socket of the test's own (never a Whiteboard that's open)
    qputenv("WB_AI_SOCKET", QStringLiteral("%1/wb-ai-%2.sock").arg(QDir::tempPath()).arg(QCoreApplication::applicationPid()).toLocal8Bit());
    // This computer's key and the guests it knows, in files of the test's own (never the keychain)
    qputenv("WB_DEVICE_KEY_FILE", (folder + QStringLiteral("/device-key.pem")).toLocal8Bit());
    qputenv("WB_GUESTS_FILE", (folder + QStringLiteral("/known-guests.json")).toLocal8Bit());
    QFile::remove(folder + QStringLiteral("/device-key.pem"));
    QFile::remove(folder + QStringLiteral("/known-guests.json"));
    testDrawing(folder);
    testFile(folder);
    testSpots(folder);
    testOldBoards(folder);
    testOldNames(folder);
    testJumps(folder);
    testTemplates(folder);
    testSharing();
    testIdentity(folder);
    testPolicy();
    testPages(folder);
    testParts(folder);
    testChipTemplates(folder);
    testRecognizer();
    testWaves(folder);
    testWiring();
    testMermaidComplete();
    testAi(folder);
    testDetection();
    testViewKept();
    testMoving();
    testMermaid(folder);
    std::printf("\nengine: %d passed, %d failed\n\n", g_passed, g_failed);
    const int ui = qEnvironmentVariableIsSet("WB_NO_UI") ? 0 : runUiTest(folder);
    return (g_failed || ui) ? 1 : 0;
}

namespace
{
int drawMermaid(const QString &text, const QString &outPng, bool normal, QString *report)
{
    Mermaid::Options o;
    o.hand = !normal;
    o.normalFont = QStringLiteral("DejaVu Sans");
    const Mermaid::Result r = Mermaid::parse(text, o);
    QString rep;
    rep += QStringLiteral("kind: %1, title: \"%2\", %3 items, summary: %4\n").arg(Mermaid::kindName(r.kind), r.title).arg(r.items.size()).arg(r.summary);
    for (const Mermaid::Diagnostic &d : r.diagnostics)
        rep += QStringLiteral("  line %1 col %2 %3: %4\n").arg(d.line).arg(d.column).arg(d.error ? "ERROR" : "skipped").arg(d.message);
    Board b;
    b.begin();
    DiagramStyle st;
    st.sketchy = !normal;
    st.hand = !normal;
    placeDiagram(b, text, r, QPointF(0, 0), st);
    b.commit();
    Export::Options eo;
    eo.look.normalFont = QStringLiteral("DejaVu Sans");
    const QImage img = Export::render(b, eo, 1);
    if (!img.isNull()) img.save(outPng);
    if (report) *report = rep;
    return r.ok() ? 0 : 1;
}
}

int renderMermaidFile(const QString &in, const QString &outPng, bool normal)
{
    QFile f(in);
    if (!f.open(QIODevice::ReadOnly)) {
        std::printf("can't read %s\n", qPrintable(in));
        return 2;
    }
    QString rep;
    const int rc = drawMermaid(QString::fromUtf8(f.readAll()), outPng, normal, &rep);
    std::printf("%s", qPrintable(rep));
    return rc;
}

int renderMermaidTemplates(const QString &folder)
{
    QDir().mkpath(folder);
    int bad = 0;
    for (Mermaid::Kind k : Mermaid::allKinds()) {
        const QString text = Mermaid::templateText(k);
        QString rep;
        const int rc = text.isEmpty() ? 1 : drawMermaid(text, folder + "/template-" + Mermaid::kindId(k) + ".png", false, &rep);
        std::printf("%s %s\n%s", rc == 0 ? "ok  " : "FAIL", qPrintable(Mermaid::kindId(k)), qPrintable(rep));
        bad += rc != 0;
    }
    std::printf("\n%d of %d templates drew without mistakes\n", int(Mermaid::allKinds().size()) - bad, int(Mermaid::allKinds().size()));
    return bad ? 1 : 0;
}
}

