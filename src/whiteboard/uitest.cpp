// The real Whiteboard window, driven by synthetic pointer, tablet and keys
// (part of --selftest). Pictures of each step go to the test folder.
#include "aibridge.h"
#include "app.h"
#include "board.h"
#include "canvas.h"
#include "export.h"
#include "zirahapp.h"
#include "mermaidboard.h"
#include "mermaidedit.h"
#include "parts.h"
#include <QRandomGenerator>
#include "policy.h"
#include "testcerts.h"

#include <QClipboard>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeySequence>
#include <QPointer>
#include <QProcess>
#include <QJsonArray>
#include <QPointingDevice>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTimer>
#include <cmath>
#include <cstdio>
#include <functional>
#include <qpa/qwindowsysteminterface.h>

namespace Wb
{
namespace
{
using Sync = QWindowSystemInterface::SynchronousDelivery;
int g_failed = 0, g_passed = 0;
QString g_dir;

void check(bool ok, const QString &what)
{
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", qPrintable(what));
    std::fflush(stdout);
    (ok ? g_passed : g_failed)++;
}

void wait(int ms)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

struct Driver {
    QQuickWindow *win = nullptr;
    Canvas *canvas = nullptr;
    QPointF origin;      // the canvas's top-left in the window

    QPointF at(QPointF p) const { return origin + p; }
    void mouse(QPointF p, Qt::MouseButtons state, Qt::MouseButton button, QEvent::Type type, Qt::KeyboardModifiers mods = {})
    {
        const QPointF w = at(p);
        QWindowSystemInterface::handleMouseEvent<Sync>(win, w, win->mapToGlobal(w), state, button, type, mods);
    }
    void move(QPointF p, Qt::KeyboardModifiers mods = {}) { mouse(p, Qt::NoButton, Qt::NoButton, QEvent::MouseMove, mods); }
    void click(QPointF p, Qt::KeyboardModifiers mods = {})
    {
        move(p, mods);
        mouse(p, Qt::LeftButton, Qt::LeftButton, QEvent::MouseButtonPress, mods);
        mouse(p, Qt::NoButton, Qt::LeftButton, QEvent::MouseButtonRelease, mods);
        wait(20);
    }
    void doubleClick(QPointF p)
    {
        click(p);
        mouse(p, Qt::LeftButton, Qt::LeftButton, QEvent::MouseButtonPress);
        mouse(p, Qt::LeftButton, Qt::LeftButton, QEvent::MouseButtonDblClick);
        mouse(p, Qt::NoButton, Qt::LeftButton, QEvent::MouseButtonRelease);
        wait(30);
    }
    void path(const QList<QPointF> &pts, Qt::KeyboardModifiers mods = {})
    {
        move(pts.first(), mods);
        mouse(pts.first(), Qt::LeftButton, Qt::LeftButton, QEvent::MouseButtonPress, mods);
        for (const QPointF &p : pts) mouse(p, Qt::LeftButton, Qt::NoButton, QEvent::MouseMove, mods);
        mouse(pts.last(), Qt::NoButton, Qt::LeftButton, QEvent::MouseButtonRelease, mods);
        wait(30);
    }
    void drag(QPointF a, QPointF b, Qt::KeyboardModifiers mods = {}, int steps = 12)
    {
        QList<QPointF> pts;
        for (int i = 0; i <= steps; ++i) pts << a + (b - a) * (qreal(i) / steps);
        path(pts, mods);
    }
    void key(const QString &combo, const QString &text = QString())
    {
        const QKeyCombination k = QKeySequence(combo)[0];
        QWindowSystemInterface::handleKeyEvent<Sync>(win, QEvent::KeyPress, int(k.key()), k.keyboardModifiers(), text);
        QWindowSystemInterface::handleKeyEvent<Sync>(win, QEvent::KeyRelease, int(k.key()), k.keyboardModifiers(), text);
        wait(20);
    }
    void type(const QString &text)
    {
        for (const QChar ch : text) {
            QWindowSystemInterface::handleKeyEvent<Sync>(win, QEvent::KeyPress, 0, Qt::NoModifier, QString(ch));
            QWindowSystemInterface::handleKeyEvent<Sync>(win, QEvent::KeyRelease, 0, Qt::NoModifier, QString(ch));
        }
        wait(20);
    }
    // (lost: the pen's release never comes)
    void tablet(const QList<QPointF> &pts, const QList<qreal> &pressure, bool lost = false)
    {
        const QPointingDevice *pen = nullptr;
        for (const QInputDevice *d : QInputDevice::devices())
            if (d->type() == QInputDevice::DeviceType::Stylus) pen = static_cast<const QPointingDevice *>(d);
        if (!pen) {
            auto *dev = new QPointingDevice("Test pen", 9001, QInputDevice::DeviceType::Stylus, QPointingDevice::PointerType::Pen,
                                            QInputDevice::Capability::Position | QInputDevice::Capability::Pressure, 1, 3);
            QWindowSystemInterface::registerInputDevice(dev);
            pen = dev;
        }
        for (int i = 0; i < pts.size(); ++i) {
            const QPointF w = at(pts[i]);
            const Qt::MouseButtons buttons = i == pts.size() - 1 && !lost ? Qt::NoButton : Qt::LeftButton;
            QWindowSystemInterface::handleTabletEvent(win, pen, w, win->mapToGlobal(w), buttons, pressure[i], 0, 0, 0, 0, 0);
            QWindowSystemInterface::flushWindowSystemEvents();
        }
        wait(30);
    }
    void shot(const QString &name)
    {
        wait(60);
        win->grabWindow().save(g_dir + "/ui-" + name + ".png");
    }
};

QList<QPointF> wobblyLoop(QPointF c, qreal rx, qreal ry, bool box)
{
    QList<QPointF> pts;
    for (int i = 0; i <= 160; ++i) {
        const qreal a = -M_PI / 2 + 2 * M_PI * 1.03 * i / 160;
        qreal x = std::cos(a), y = std::sin(a);
        if (box) {   // a square-ish loop: push towards the corners
            const qreal m = std::max(std::abs(x), std::abs(y));
            x /= m;
            y /= m;
        }
        pts << c + QPointF(x * rx + std::sin(i * 0.7) * 2.5, y * ry + std::cos(i * 0.9) * 2.5);
    }
    return pts;
}

const Element *lastOf(const Board *b, Type t)
{
    const Element *found = nullptr;
    for (const Element &e : b->elements())
        if (e.type == t) found = &e;
    return found;
}

qreal gapOf(QPointF a, QPointF b) { return std::hypot(a.x() - b.x(), a.y() - b.y()); }

int countOf(const Board *b, Type t)
{
    int n = 0;
    for (const Element &e : b->elements()) n += e.type == t;
    return n;
}

void setLook(const QString &theme, bool dark)
{
    const QString path = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/zirah/shell.json";
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    f.open(QIODevice::WriteOnly | QIODevice::Truncate);
    f.write(QJsonDocument(QJsonObject{{"theme", theme}, {"dark", dark}, {"night", dark}}).toJson());
    f.close();
}
const Element *byKey(const Board *b, int diagram, const QString &key)
{
    for (const Element &e : b->elements())
        if (e.owner == diagram && e.key == key) return &e;
    return nullptr;
}

QString textOf(const Board *b, int diagram)
{
    const Element *d = b->find(diagram);
    return d ? d->text : QString();
}

// ---- Mermaid suggestions while typing: kinds, directions, names after an arrow, shapes, end ----
void mermaidCompleteUi(Driver &d, QObject *root, WhiteboardApp *app, Board *b)
{
    app->newBoard(QString());
    wait(200);
    auto *ed = root->findChild<MermaidEditor *>("mermaidEditor");
    auto *panel = root->findChild<QQuickItem *>("mermaidPanel");
    if (!ed || !panel) return;
    d.click(QPointF(600, 380));
    d.key("M");
    d.key("M");
    wait(400);
    const int dg = ed->diagramId();
    QQuickItem *list = nullptr;
    for (QQuickItem *it : panel->findChildren<QQuickItem *>(QStringLiteral("suggestions"))) list = it;
    check(dg && list, "the editor has a suggestion list");
    if (!dg || !list) return;
    auto shown = [&]() {
        wait(120);
        return list->isVisible();
    };
    auto items = [&]() {
        const QVariantMap s = list->parentItem()->property("suggestions").toMap();
        QStringList l;
        for (const QVariant &v : s.value("items").toList()) l << v.toMap().value("label").toString();
        return l;
    };
    // (what's in the editor now: the board has it a moment later)
    QQuickItem *area = list->parentItem();
    auto text = [&]() {
        QObject *edit = area ? area->property("edit").value<QObject *>() : nullptr;
        return edit ? edit->property("text").toString() : textOf(b, dg);
    };
    d.key("Ctrl+A");
    d.type("flo");
    check(shown() && items().value(0) == "flowchart", "typing flo: flowchart offered first");
    d.shot("mm-ac-01-kind");
    d.key("Tab");
    {
        QObject *edit = area->property("edit").value<QObject *>();
        check(shown() && items().contains("LR"), QStringLiteral("…Tab takes it, and the directions follow (%1 | %2 | focus %3)")
              .arg(text().left(30), items().join(' ')).arg(edit && edit->property("activeFocus").toBool()));
    }
    d.type("L");
    check(shown() && items() == QStringList{"LR"}, "…L narrows them");
    d.key("Return");
    wait(500);
    check(text().startsWith("flowchart LR") && !list->isVisible(), "…Return takes LR");
    d.key("Return");
    d.type("  start[Start] --> check{Ready?}");
    check(!list->isVisible(), "the list goes away inside a shape's words");
    d.key("Return");
    d.type("  check -->|yes| ship[Ship it]");
    d.key("Return");
    d.type("  ship --> ");
    check(shown() && items().value(0) == "check" && items().value(1) == "start" && items().last() == "ship",
          QStringLiteral("after an arrow: the names so far, the most used first, the one it's from last (%1)").arg(items().join(' ')));
    d.shot("mm-ac-02-names");
    d.key("Down");
    d.key("Return");
    wait(500);
    check(text().contains("  ship --> start"), "…Down and Return take the next one");
    d.key("Return");
    d.type("  check -->|no| fix(");
    check(shown() && items().value(0) == "( )", "a bracket after a new name: the shapes");
    d.shot("mm-ac-03-shapes");
    d.key("Down");
    d.key("Tab");
    wait(200);
    d.type("Fix it");
    wait(500);
    check(text().contains("fix((Fix it))"), QStringLiteral("…a shape taken leaves the caret between its brackets (%1)").arg(text().section('\n', -1)));
    d.key("End");
    d.key("Return");
    d.type("  subgraph Team");
    d.key("Return");
    d.type("    ");
    d.key("Ctrl+Space");
    const bool asked = shown() && items().value(0) == "end";
    d.key("Escape");
    check(asked && !list->isVisible() && panel->isVisible(), "Ctrl+Space on a new line lists what can go there; Escape closes it, and leaves the editor open");
    d.type("fix --> ship");
    if (shown()) d.key("Escape");
    d.key("Return");
    d.type("    e");
    check(shown() && items().value(0) == "end", QStringLiteral("in an open subgraph, e offers end first (%1 | %2)").arg(items().join(' '), text()));
    d.shot("mm-ac-04-end");
    d.key("Return");
    wait(600);
    check(text().endsWith("\n  end"), "…lined up with its subgraph");
    check(ed->errorCount() == 0, "what was typed with the suggestions draws with no mistakes");
    d.shot("mm-ac-05-done");
    d.key("Escape");
    wait(200);
}

// ---- Mermaid: the menu, the editor, the block, both-way edits, templates, paste ------------------
void mermaidUi(Driver &d, QObject *root, WhiteboardApp *app, Board *b)
{
    app->newBoard(QString());
    wait(200);
    auto *ed = root->findChild<MermaidEditor *>("mermaidEditor");
    auto *menu = root->findChild<QQuickItem *>("mermaidMenu");
    auto *panel = root->findChild<QQuickItem *>("mermaidPanel");
    auto *bar = root->findChild<QQuickItem *>("diagramBar");
    auto *sheet = root->findChild<QQuickItem *>("mermaidSheet");
    auto *chip = root->findChild<QQuickItem *>("pastedChip");
    check(ed && menu && panel && bar && sheet && chip, "the Mermaid pieces are in the window");
    if (!ed || !menu || !panel || !bar || !sheet || !chip) return;

    d.click(QPointF(600, 380));
    d.key("M");
    check(menu->isVisible(), "M opens the Mermaid menu");
    d.shot("mm-01-menu");
    d.key("M");
    wait(400);
    const int dg = ed->diagramId();
    check(dg && !menu->isVisible(), "…M again starts a new diagram, its text in the editor");
    check(panel->isVisible() && panel->width() > 400, "the editor docks beside the board");
    const int shapes = int(ownedBy(*b, dg).size());
    check(shapes == 5, QString("the starter flowchart is drawn: 3 shapes, 2 arrows (got %1)").arg(shapes));

    // Typing draws
    d.key("Ctrl+End");
    d.key("Return");
    d.type("  done --> review[Review it]");
    wait(600);
    check(int(ownedBy(*b, dg).size()) == shapes + 2, "typing a line draws its shape and arrow");
    check(textOf(b, dg).contains("review[Review it]"), "…and the board keeps the text");
    check(byKey(b, dg, "n:review") && byKey(b, dg, "n:review")->text == "Review it", "…with its words");
    d.shot("mm-02-typed");

    // A mistake: marked, and the last good drawing stays
    d.key("Return");
    d.type("  review -->|yes");
    wait(600);
    check(ed->errorCount() >= 1 && ed->firstErrorLine() == 6, QString("a label that never ends is a mistake on line 6 (%1 on %2)").arg(ed->errorCount()).arg(ed->firstErrorLine()));
    check(int(ownedBy(*b, dg).size()) == shapes + 2, "…and the board keeps the last drawing that worked");
    d.shot("mm-03-mistake");
    for (int i = 0; i < 17; ++i) d.key("Backspace");
    wait(600);
    check(ed->errorCount() == 0, "…put right, the mark goes");
    const QString typed = textOf(b, dg);

    // Typing was one undo step
    d.key("Escape");
    d.canvas->undo();
    check(!b->find(dg) || !textOf(b, dg).contains("review"), "one undo takes back the typing (not one key at a time)");
    d.canvas->redo();
    check(textOf(b, dg) == typed, "…redo brings it back");

    // On the board: the whole diagram, then one of its shapes
    const Element *step = byKey(b, dg, "n:step");
    check(step != nullptr, "the shapes carry their names from the text");
    if (!step) return;
    const int stepId = step->id;
    QRectF r = d.canvas->itemRectOf(stepId);
    d.canvas->clearSelection();
    d.click(QPointF(r.center().x(), r.center().y()));
    check(d.canvas->diagramWhole(), "a click on a diagram takes all of it");
    wait(120);
    check(bar->isVisible(), "…and shows its toolbar");
    d.shot("mm-04-block");
    wait(600);   // not a double-click
    d.click(r.center());
    wait(600);
    check(!d.canvas->diagramWhole() && d.canvas->selectionCount() == 1 && d.canvas->selectedIds().value(0) == stepId,
          "a second click takes just that shape");
    if (qEnvironmentVariableIsSet("WB_DEBUG"))
        std::printf("debug: before drag sel %d editing %d tool %s r %g,%g\n", int(d.canvas->selectionCount()), d.canvas->editingId(), qPrintable(d.canvas->tool()), r.center().x(), r.center().y());
    d.drag(r.center(), r.center() + QPointF(170, 0));
    if (qEnvironmentVariableIsSet("WB_DEBUG")) d.shot("mm-debug-drag");
    const QPointF moved = b->find(stepId)->box.topLeft();
    check(b->find(dg)->extra.value("pins").toObject().contains("n:step"), "a shape moved by hand is remembered");
    if (qEnvironmentVariableIsSet("WB_DEBUG")) {
        std::printf("debug: step at %g,%g; extra %s\n", moved.x(), moved.y(), QJsonDocument(b->find(dg)->extra).toJson(QJsonDocument::Compact).constData());
        for (int o : ownedBy(*b, dg)) if (const Element *e = b->find(o)) std::printf("  %d %s %s group %d\n", o, qPrintable(typeName(e->type)), qPrintable(e->key), e->group);
    }
    ed->typed(textOf(b, dg) + "\n  start --> done");
    ed->flush();
    wait(100);
    check(b->find(stepId) && (b->find(stepId)->box.topLeft() - moved).manhattanLength() < 1, "…and stays put when the text changes");

    // Both ways: words typed on a shape, a shape deleted
    d.canvas->selectIds({stepId});
    d.canvas->editText(stepId);
    d.canvas->finishEdit("Build it");
    check(textOf(b, dg).contains("step[Build it]"), "words typed on a shape rename it in the text");
    check(ed->text().contains("step[Build it]"), "…and the editor shows it");
    const Element *review = byKey(b, dg, "n:review");
    if (review) {
        d.canvas->selectIds({review->id});
        d.canvas->deleteSelected();
        check(!textOf(b, dg).contains("review"), "deleting a shape takes its lines out of the text");
        d.canvas->undo();
        check(textOf(b, dg).contains("review"), "…undone, they're back");
    }

    // Style, and the editor below
    d.canvas->setDiagramStyle(dg, false);
    check(byKey(b, dg, "n:start") && !byKey(b, dg, "n:start")->sketchy, "Normal draws it in the normal style");
    d.canvas->selectDiagram(dg);
    d.shot("mm-05-normal");
    d.canvas->setDiagramStyle(dg, true);
    app->set("mermaidPlace", "below");
    wait(300);
    check(panel->width() > panel->height(), "the editor can sit below the board");
    d.shot("mm-06-below");
    app->set("mermaidPlace", "side");

    // Copy as Mermaid, make plain shapes, undo links them again
    d.canvas->copyDiagramText(dg);
    check(QGuiApplication::clipboard()->text() == textOf(b, dg), "Copy as Mermaid puts the text on the clipboard");
    d.canvas->makeDiagramPlain(dg);
    check(!b->find(dg) && b->find(stepId) && !b->find(stepId)->owner, "Make plain shapes lets go of the text");
    d.canvas->undo();
    check(b->find(dg) && b->find(stepId) && b->find(stepId)->owner == dg, "…one undo links them again");

    // Templates: the gallery, a preview, added
    QMetaObject::invokeMethod(root, "mermaidChosen", Q_ARG(QVariant, QVariant(QStringLiteral("template"))));
    wait(500);
    check(sheet->isVisible(), "From a template… opens the gallery");
    d.shot("mm-07-gallery");
    sheet->setProperty("chosen", "sequence");
    QMetaObject::invokeMethod(sheet, "preview");
    wait(400);
    d.shot("mm-08-preview");
    const int before = countOf(b, Type::Mermaid);
    QMetaObject::invokeMethod(sheet, "add");
    wait(500);
    check(countOf(b, Type::Mermaid) == before + 1 && ed->diagramId() && ed->diagramId() != dg, "Add to board draws it and opens its text");
    d.shot("mm-09-added");

    // Ctrl+V of Mermaid text: a diagram, or words instead
    ed->close();
    wait(200);
    QGuiApplication::clipboard()->setText(QStringLiteral("pie title Where the image goes\n  \"Desktop\" : 40\n  \"Apps\" : 35\n  \"Kernel\" : 25\n"));
    d.canvas->clearSelection();
    d.click(QPointF(200, 500));
    d.key("Ctrl+V");
    wait(200);
    check(countOf(b, Type::Mermaid) == before + 2, "pasting Mermaid text makes a diagram");
    check(chip->isVisible(), "…with Paste as text instead");
    d.shot("mm-10-pasted");
    d.canvas->pasteAsTextInstead();
    const Element *words = lastOf(b, Type::Text);
    check(countOf(b, Type::Mermaid) == before + 1 && words && words->text.startsWith("pie title"), "Paste as text instead gives the words");

    // A kind Whiteboard doesn't know: kept as a card
    const int card = d.canvas->addDiagram("newKind-beta\n  first --> second\n");
    check(card && byKey(b, card, "card") != nullptr, "a kind from a newer Mermaid is kept as a text card");

    // The editor in other looks
    ed->open(dg);
    d.canvas->selectDiagram(dg);
    for (const auto &[theme, dark] : {std::pair<QString, bool>{"Frosted", true}, {"Mono", false}, {"Unix Classic", false}}) {
        setLook(theme, dark);
        wait(700);
        d.shot("mm-theme-" + QString(theme).replace(' ', '-').toLower() + (dark ? "-dark" : ""));
    }
    setLook("Frosted", false);
    wait(400);
    ed->close();
}
}

// ---- arrows keep the spots they're drawn from ---------------------------------------------
// One box, three arrows drawn with the arrow tool from three spots on its right
// side to three other boxes; then the box is moved. Pictures of the board go to
// arrows-drawn.png and arrows-moved.png.
void arrowsUi(Driver &d, WhiteboardApp *app, Board *b)
{
    app->newBoard(QString());
    d.win->requestActivate();
    wait(200);
    d.click(QPointF(900, 60));
    // The default style (earlier steps changed it), in the normal style both before and after
    d.canvas->setDefaults(QVariantMap{{"style", "normal"}});
    auto box = [&](QRectF r, const QString &words) {
        d.key("R");
        d.drag(r.topLeft(), r.bottomRight());
        const Element *e = lastOf(b, Type::Rect);
        if (!e) return 0;
        const int id = e->id;
        b->begin();
        b->edit(id)->text = words;
        b->commit();
        return id;
    };
    const int hub = box(QRectF(160, 180, 170, 150), QStringLiteral("Router"));
    const int t1 = box(QRectF(560, 110, 140, 60), QStringLiteral("Laptop"));
    const int t2 = box(QRectF(560, 250, 140, 60), QStringLiteral("Phone"));
    const int t3 = box(QRectF(560, 390, 140, 60), QStringLiteral("Printer"));
    if (!hub || !t1 || !t2 || !t3) {
        check(false, "four boxes for the arrows");
        return;
    }
    // Pointing with the arrow tool: the spot it would join, and well inside, the whole outline
    d.key("A");
    d.move(QPointF(329, 228));
    d.shot("arrows-hover-edge");
    d.move(QPointF(245, 255));
    d.shot("arrows-hover-inside");
    QList<int> arrows;
    const QList<std::pair<qreal, int>> drawn = {{210, t1}, {255, t2}, {300, t3}};
    for (const auto &[y, to] : drawn) {
        d.key("A");
        const QRectF tr = d.canvas->itemRectOf(to);
        d.drag(QPointF(328, y), QPointF(tr.left() + 10, tr.center().y()));
        const Element *a = lastOf(b, Type::Arrow);
        if (a && !arrows.contains(a->id)) arrows << a->id;
    }
    bool joined = arrows.size() == 3;
    for (int id : arrows) joined = joined && b->find(id)->start.id == hub && b->find(id)->end.id != 0;
    check(joined, "three arrows drawn from one box to three others join both ends");
    auto apart = [&]() {
        qreal closest = 1e9;
        for (int i = 0; i < arrows.size(); ++i)
            for (int j = i + 1; j < arrows.size(); ++j)
                closest = std::min(closest, std::hypot(b->find(arrows[i])->points.first().x() - b->find(arrows[j])->points.first().x(),
                                                       b->find(arrows[i])->points.first().y() - b->find(arrows[j])->points.first().y()));
        return closest;
    };
    check(joined && apart() > 25, QStringLiteral("…each from the spot it was drawn from, apart (closest %1 px)").arg(apart(), 0, 'f', 1));
    Export::Options o;
    o.look.normalFont = QStringLiteral("DejaVu Sans");
    o.scale = 1;
    Export::render(*b, o, 1).save(g_dir + "/arrows-drawn.png");
    QList<QPointF> spots;
    for (int id : arrows) spots << b->find(id)->start.at;
    // Move the box down and to the left: the arrows go with it, each from its own spot
    d.key("V");
    const QRectF hr = d.canvas->itemRectOf(hub);
    d.drag(hr.center(), hr.center() + QPointF(-40, 170));
    const Element *h = b->find(hub);
    bool kept = joined && h && h->box.top() > 0;
    for (int i = 0; kept && i < arrows.size(); ++i) {
        const Element *a = b->find(arrows[i]);
        const QPointF n = anchorNormal(*h, a->start.at);
        const QPointF want = anchorPoint(*h, a->start.at) + n * (4 + a->width / 2);
        kept = a->start.id == hub && a->start.at == spots[i] && std::hypot(a->points.first().x() - want.x(), a->points.first().y() - want.y()) < 0.6;
    }
    check(kept, "the box moved, each arrow keeps its own spot on it");
    check(joined && apart() > 25, QStringLiteral("…and they stay apart (closest %1 px)").arg(apart(), 0, 'f', 1));
    Export::render(*b, o, 1).save(g_dir + "/arrows-moved.png");
    d.shot("arrows-moved");
    // Drawn from the very spot another arrow starts at, the two share it
    if (joined) {
        const QPointF from = d.canvas->toItem(b->find(arrows[0])->points.first().x(), b->find(arrows[0])->points.first().y());
        d.key("A");
        const QRectF tr = d.canvas->itemRectOf(t2);
        d.drag(from, QPointF(tr.left() + 10, tr.center().y() + 12));
        const Element *a = lastOf(b, Type::Arrow);
        check(a && a->id != arrows[0] && a->start.id == hub && a->start.at == b->find(arrows[0])->start.at,
              "an arrow drawn from the spot another starts at shares it");
        // Wire jumps from the Style card: it hops over the arrow it crosses
        if (a) {
            const int fourth = a->id;
            d.canvas->selectIds({fourth});
            d.canvas->setStyle("jumps", "on");
            check(b->find(fourth)->jumps && b->find(fourth)->hops.size() == 1, "Wire jumps: the arrow hops over the one it crosses");
            d.shot("arrows-wire-jumps");
            Export::render(*b, o, 1).save(g_dir + "/arrows-jumps.png");
        }
    }
    d.key("V");
}

// ---- sharing: the app's window as the host, then as a guest (other ends in this process)
// Zoom is on the board only (bottom right); its figure opens the zoom menu
void zoomUi(Driver &d, QObject *root)
{
    QObject *figure = root->findChild<QObject *>(QStringLiteral("zoomFigure"));
    auto openMenu = [&]() -> QQuickItem * {
        for (QQuickItem *i : root->findChildren<QQuickItem *>())
            if (QString::fromLatin1(i->metaObject()->className()).startsWith(QLatin1String("ContextMenu")) && i->isVisible()) return i;
        return nullptr;
    };
    check(figure && !openMenu(), "the zoom figure is on the board");
    if (!figure) return;
    QMetaObject::invokeMethod(figure, "openMenu");
    wait(120);
    QQuickItem *menu = openMenu();
    check(menu && menu->property("entries").toList().size() == 4, "…and opens Zoom In, Zoom Out, Actual Size, Show Everything");
    d.shot("38-zoom-menu");
    if (menu) QMetaObject::invokeMethod(menu, "close");
    wait(80);
}

// ---- pages: the sidebar, its menu, renaming, going between them ------------------------------
// The Shapes library in the sidebar, parts with pins, wires between them
// ---- drawing lines and arrows by hand: hooks, heads drawn after, right angles, curves ----
QList<QPointF> byHand(const QList<QPointF> &corners, int perSide, qreal shake, quint32 seed)
{
    QRandomGenerator rng(seed);
    QList<QPointF> o;
    for (int i = 0; i + 1 < corners.size(); ++i)
        for (int k = 0; k < perSide; ++k) {
            const QPointF p = corners[i] + (corners[i + 1] - corners[i]) * (qreal(k) / perSide);
            o << p + QPointF(rng.bounded(2 * shake) - shake, rng.bounded(2 * shake) - shake);
        }
    o << corners.last();
    return o;
}

void detectUi(Driver &d, QObject *root, Board *b)
{
    auto run = [&](const char *id) {
        QMetaObject::invokeMethod(root, "run", Q_ARG(QVariant, QVariant(QString::fromLatin1(id))));
        wait(150);
    };
    auto newest = [&]() -> const Element * {
        const Element *last = nullptr;
        for (const Element &e : b->elements())
            if (e.page == b->page() && e.type != Type::Page && (!last || e.id > last->id)) last = &e;
        return last;
    };
    auto count = [&](Type t) {
        int n = 0;
        for (const Element &e : b->elements()) n += e.page == b->page() && e.type == t;
        return n;
    };
    // A tool picked while a window covers the board: the window goes, and the keyboard is the board's
    run("new");
    QQuickItem *sheet = root->findChild<QQuickItem *>(QStringLiteral("newSheet"));
    const bool shown = sheet && sheet->isVisible();
    QMetaObject::invokeMethod(root, "pickTool", Q_ARG(QVariant, QVariant(QStringLiteral("rect"))));
    wait(50);
    check(shown && !sheet->isVisible() && d.canvas->tool() == "rect" && d.canvas->hasActiveFocus(),
          "a tool picked while New board is open closes it and is ready to draw");
    d.canvas->setTool(QStringLiteral("select"));
    run("newPage");
    wait(200);
    d.origin = d.canvas->mapToScene(QPointF(0, 0));
    d.canvas->setDetectShapes(true);
    d.canvas->setTool(QStringLiteral("select"));
    d.click(QPointF(600, 40));
    // Two boxes to draw between
    d.key("R");
    d.drag(QPointF(330, 160), QPointF(470, 240));
    const Element *ra = lastOf(b, Type::Rect);
    const int boxA = ra ? ra->id : -1;
    d.key("R");
    d.drag(QPointF(780, 160), QPointF(920, 240));
    const Element *rb = lastOf(b, Type::Rect);
    const int boxB = rb ? rb->id : -1;
    check(ra && rb && boxA != boxB, QStringLiteral("two boxes to draw between (tool %1)").arg(d.canvas->tool()));
    d.shot("53a-boxes");
    if (!ra || !rb || boxA == boxB) return;
    d.key("R");
    d.drag(QPointF(780, 300), QPointF(920, 380));
    const Element *rc = lastOf(b, Type::Rect);
    const int boxC = rc ? rc->id : -1;
    d.key("Escape");
    d.key("P");

    // A line from one box to the other, with a hook where the pen lifted: a line, joined to both
    d.path(byHand({{474, 198}, {772, 206}, {766, 196}}, 40, 1.4, 41));
    wait(60);
    const Element *line = newest();
    const int lineId = line ? line->id : 0;
    check(line && line->type == Type::Line && line->start.id == boxA && line->end.id == boxB,
          "a hooked line drawn between two boxes becomes a line joined to both");
    // A V drawn at its end: the line becomes an arrow (the same line, the V gone)
    if (!lineId) return;
    const int pens = count(Type::Pen);
    const QPointF tip = d.canvas->toItem(b->find(lineId)->points.last().x(), b->find(lineId)->points.last().y());
    d.path(byHand({tip + QPointF(-18, -14), tip + QPointF(1, 0), tip + QPointF(-17, 15)}, 8, 0.6, 42));
    wait(60);
    line = b->find(lineId);
    check(line && line->type == Type::Arrow && line->ends == Ends::End && line->end.id == boxB && count(Type::Pen) == pens,
          "a V drawn at the line's end makes it an arrow");
    d.shot("53-head-merged");
    // …and one at the other end, a double arrow
    if (!line) return;
    const QPointF tail = d.canvas->toItem(line->points.first().x(), line->points.first().y());
    d.path(byHand({tail + QPointF(18, -14), tail + QPointF(-1, 0), tail + QPointF(17, 15)}, 8, 0.6, 43));
    wait(60);
    line = b->find(lineId);
    check(line && line->ends == Ends::Both, "…a V at the other end, a double arrow");
    d.key("Ctrl+Z");
    line = b->find(lineId);
    check(line && line->ends == Ends::End && count(Type::Pen) == pens + 1, "…and Ctrl+Z gives the V back as drawn");
    d.key("Ctrl+Shift+Z");

    // A free line, then two wings drawn one at a time
    d.path(byHand({{340, 440}, {600, 490}}, 30, 1.2, 44));
    wait(60);
    const Element *free = newest();
    const int freeId = free && free->type == Type::Line ? free->id : 0;
    if (freeId) {
        const QPointF e = d.canvas->toItem(free->points.last().x(), free->points.last().y());
        d.path(byHand({e, e + QPointF(-20, -8)}, 6, 0.4, 45));
        wait(60);
        check(b->find(freeId)->type == Type::Line, "one wing alone waits");
        d.path(byHand({e + QPointF(-14, 14), e + QPointF(0, 1)}, 6, 0.4, 46));
        wait(60);
    }
    check(freeId && b->find(freeId)->type == Type::Arrow && b->find(freeId)->ends == Ends::End,
          "two wings drawn one after the other make an arrow");

    // An arrow drawn head first, in one stroke
    d.path(byHand({{700, 430}, {730, 450}, {706, 474}, {730, 450}, {440, 610}}, 10, 1.0, 47));
    wait(60);
    const Element *headFirst = newest();
    const QPointF hf = headFirst && headFirst->type == Type::Arrow ? d.canvas->toItem(headFirst->points.last().x(), headFirst->points.last().y()) : QPointF();
    check(headFirst && headFirst->type == Type::Arrow && gapOf(hf, QPointF(730, 450)) < 8, "an arrow drawn head first points where its head is");

    // An L from under one box to the side of another: a right-angle line, joined to both
    d.path(byHand({{400, 244}, {401, 340}, {772, 341}}, 30, 1.0, 48));
    wait(60);
    const Element *ell = newest();
    check(ell && ell->type == Type::Line && ell->elbow && ell->start.id == boxA && ell->end.id == boxC && linearPath(*ell).size() >= 3,
          "an L drawn between boxes becomes a right-angle line, joined to both");
    // A bow: a curved line
    {
        QList<QPointF> arc;
        for (int i = 0; i <= 40; ++i) {
            const qreal a = M_PI * (1 - i / 40.0);
            arc << QPointF(900 + 110 * std::cos(a), 620 - 60 * std::sin(a));
        }
        d.path(byHand(arc, 1, 0.8, 49));
        wait(60);
    }
    const Element *bow = newest();
    check(bow && bow->type == Type::Line && bow->bend != 0, "a bow becomes a curved line");
    d.shot("54-lines-by-hand");

    // Keep as drawn, on the chip
    d.path(wobblyLoop(QPointF(1020, 470), 50, 34, false));
    wait(60);
    QQuickItem *chip = root->findChild<QQuickItem *>(QStringLiteral("detectedChip"));
    const bool tidied = newest() && newest()->type == Type::Ellipse;
    d.shot("55-keep-as-drawn");
    if (chip && chip->isVisible()) {
        const QPointF right = chip->mapToScene(QPointF(chip->width() - 30, chip->height() / 2)) - d.origin;
        d.click(right);
        wait(100);
    }
    check(tidied && chip && newest() && newest()->type == Type::Pen && !chip->isVisible(),
          "the chip's Keep as drawn gives the drawing back");
    d.key("Escape");
    QMetaObject::invokeMethod(root, "goToPageAt", Q_ARG(QVariant, QVariant(0)));
    wait(200);
}

// ---- waveforms: a timing diagram written as text, an analog wave set from the card ----
void wavesUi(Driver &d, QObject *root, Board *b)
{
    auto run = [&](const char *id) {
        QMetaObject::invokeMethod(root, "run", Q_ARG(QVariant, QVariant(QString::fromLatin1(id))));
        wait(150);
    };
    run("newPage");
    wait(200);
    d.origin = d.canvas->mapToScene(QPointF(0, 0));
    d.canvas->setTool(QStringLiteral("select"));
    const int tid = d.canvas->addItem(QStringLiteral("timing"), 380, 200, {});
    const Element *t = b->find(tid);
    check(t && t->symbol == QLatin1String("timing"), "a timing diagram goes on the board");
    if (!t) return;
    const qreal wasW = t->box.width();
    // Double-click: its text, beside it, ready to type in
    const QPointF mid = d.canvas->toItem(t->box.center().x(), t->box.center().y());
    d.doubleClick(mid);
    wait(250);
    QQuickItem *text = root->findChild<QQuickItem *>(QStringLiteral("waveText"));
    check(text && text->isVisible() && text->hasActiveFocus(), "double-clicking it puts the caret in its text");
    if (text && text->hasActiveFocus()) {
        d.key("Ctrl+End");
        d.key("Return");
        d.type(QStringLiteral("rdy: 1.0...1...0..."));
        wait(200);
    }
    t = b->find(tid);
    check(t && t->text.endsWith(QLatin1String("rdy: 1.0...1...0...")) && t->box.width() > wasW + 20,
          "typing a longer lane redraws it, and it grows to fit");
    d.shot("56-timing-text");
    d.key("Escape");
    d.canvas->forceActiveFocus();
    // An analog wave: the card's pictures pick which
    const int wid = d.canvas->addItem(QStringLiteral("wave.sine"), 380, 470, {});
    wait(150);
    QQuickItem *kinds = root->findChild<QQuickItem *>(QStringLiteral("waveKinds"));
    QQuickItem *square = nullptr;
    if (kinds) {
        std::function<void(QQuickItem *)> walk = [&](QQuickItem *it) {
            if (!square && it->property("tip").toString() == QLatin1String("Square")) square = it;
            for (QQuickItem *c : it->childItems()) walk(c);
        };
        walk(kinds);
    }
    check(kinds && kinds->isVisible() && square, "an analog wave's card shows the waves as pictures");
    if (square) {
        d.click(square->mapToScene(QPointF(square->width() / 2, square->height() / 2)) - d.origin);
        wait(150);
    }
    const Element *w = b->find(wid);
    check(w && w->extra.value(QStringLiteral("wave")).toString() == QLatin1String("square"), "…and clicking one changes it");
    d.shot("57-analog-wave");
    QMetaObject::invokeMethod(root, "goToPageAt", Q_ARG(QVariant, QVariant(0)));
    wait(200);
}

// ---- wiring: quick add at the pointer, a wire from a pin, its net name, dots, going round ----
void wiringUi(Driver &d, QObject *root, Board *b)
{
    auto run = [&](const char *id) {
        QMetaObject::invokeMethod(root, "run", Q_ARG(QVariant, QVariant(QString::fromLatin1(id))));
        wait(150);
    };
    run("newPage");
    wait(200);
    d.origin = d.canvas->mapToScene(QPointF(0, 0));
    d.canvas->setTool(QStringLiteral("select"));
    auto newest = [&](const QString &symbol) -> const Element * {
        const Element *found = nullptr;
        for (const Element &e : b->elements())
            if (e.page == b->page() && e.symbol == symbol) found = &e;
        return found;
    };
    // "/" where the pointer is, "nand3", Return
    const QPointF spot(300, 230);
    d.move(spot + QPointF(20, 20));
    wait(80);
    d.move(spot);
    wait(80);
    d.canvas->forceActiveFocus();
    d.key("/", "/");
    wait(250);
    QQuickItem *qa = root->findChild<QQuickItem *>(QStringLiteral("quickAdd"));
    check(qa && qa->isVisible(), "/ opens quick add by the pointer");
    d.type(QStringLiteral("nand3"));
    wait(250);
    d.shot("58-quick-add");
    d.key("Return");
    wait(250);
    const Element *nand = newest(QStringLiteral("and"));
    const QPointF at = nand ? d.canvas->toItem(nand->box.center().x(), nand->box.center().y()) : QPointF();
    check(nand && Parts::settingsOf(*nand).value("inputs").toInt() == 3 && Parts::settingsOf(*nand).value("invert").toBool()
              && QLineF(at, spot).length() < 30 && qa && !qa->isVisible(),
          QStringLiteral("…typing nand3 and Return puts a 3-input NAND there (%1 away)").arg(QLineF(at, spot).length()));
    if (!nand) return;
    const int nandId = nand->id;
    // A flip-flop, lower and to the right; a wire dragged from the NAND's output pin to its D
    const int ffId = d.canvas->addItem(QStringLiteral("dff"), 720, 380, {});
    wait(150);
    auto pinAt = [&](int id, int index) {
        const Element *e = b->find(id);
        const QList<Parts::Pin> pins = Parts::pins(*e);
        const QPointF p = anchorPoint(*e, pins.value(index).at);
        return d.canvas->toItem(p.x(), p.y());
    };
    const QPointF out = pinAt(nandId, Parts::outputPin(*b->find(nandId))), dIn = pinAt(ffId, 0);
    d.move(out);
    wait(80);
    d.drag(out, dIn, {}, 16);
    wait(200);
    const Element *wire = nullptr;
    for (const Element &e : b->elements())
        if (e.page == b->page() && e.type == Type::Line && e.start.id == nandId) wire = &e;
    check(wire && wire->elbow && wire->end.id == ffId, "a wire dragged from a pin to a pin joins them, at right angles");
    if (!wire) return;
    const int wireId = wire->id;
    // Its net name: D[7:0] makes it a bus eight wide
    d.canvas->selectIds({wireId});
    wait(200);
    QQuickItem *name = root->findChild<QQuickItem *>(QStringLiteral("wireName"));
    check(name && name->isVisible(), "a wire's card has its net name");
    if (name) {
        d.click(name->mapToScene(QPointF(name->width() / 2, name->height() / 2)) - d.origin);
        d.type(QStringLiteral("D[7:0]"));
        d.key("Return");
        wait(200);
    }
    wire = b->find(wireId);
    check(wire && wire->text == QLatin1String("D[7:0]") && wire->extra.value(QStringLiteral("bus")).toInt() == 8,
          "…D[7:0] names it and makes it a bus 8 wide");
    // A second wire from the same pin: a dot where they meet
    d.canvas->forceActiveFocus();
    d.key("Escape");
    d.move(out);
    wait(80);
    d.drag(out, out + QPointF(120, -130), {}, 14);
    wait(200);
    int dots = 0;
    for (const Element &e : b->elements())
        if (e.page == b->page()) dots += int(e.dots.size());
    check(dots == 1, QStringLiteral("two wires from one pin: a junction dot (%1)").arg(dots));
    // A register dropped on the wire's upright run: the wire goes round it
    QList<QPointF> course = linearPath(*b->find(wireId));
    QPointF upright;
    for (int k = 1; k < course.size(); ++k)
        if (std::abs(course[k].x() - course[k - 1].x()) < 0.5) upright = (course[k] + course[k - 1]) / 2;
    const QPointF drop = d.canvas->toItem(upright.x(), upright.y());
    const int regId = d.canvas->addItem(QStringLiteral("register"), drop.x(), drop.y(), {});
    wait(200);
    course = linearPath(*b->find(wireId));
    const QRectF in = b->find(regId)->box.adjusted(3, 3, -3, -3);
    bool clear = true;
    for (int k = 1; k < course.size(); ++k)
        for (qreal t = 0; t <= 1; t += 0.02) clear = clear && !in.contains(QLineF(course[k - 1], course[k]).pointAt(t));
    check(!upright.isNull() && clear, "a part put on a right-angle wire's way: the wire goes round it");
    d.canvas->selectIds({});
    wait(150);
    d.shot("59-wiring");
    QMetaObject::invokeMethod(root, "goToPageAt", Q_ARG(QVariant, QVariant(0)));
    wait(200);
}

// AI apps: an MCP server as an AI app starts it, changing the board in the
// window; the bot's sign, Stop and Allow; Connect to AI… in a home of the test's own
void aiUi(Driver &d, QObject *root, WhiteboardApp *app, Board *b)
{
    auto run = [&](const char *id) {
        QMetaObject::invokeMethod(root, "run", Q_ARG(QVariant, QVariant(QString::fromLatin1(id))));
        wait(200);
    };
    // (by the items' tree: a Repeater's rows aren't QObject children)
    std::function<QQuickItem *(QQuickItem *, const QString &)> item = [&](QQuickItem *in, const QString &name) -> QQuickItem * {
        if (in->objectName() == name) return in;
        for (QQuickItem *c : in->childItems())
            if (QQuickItem *f = item(c, name)) return f;
        return nullptr;
    };
    auto byName = [&](const char *name) { return item(d.win->contentItem(), QString::fromLatin1(name)); };
    auto shown = [&](const char *name) {
        QQuickItem *i = byName(name);
        return i && i->isVisible() && i->opacity() > 0;
    };
    run("newPage");
    d.canvas->zoomTo(60);
    wait(200);
    AiBridge *ai = app->ai();
    check(ai->listening(), "AI apps can reach the board, on a socket of this account's only");
    QProcess mcp;
    mcp.setProgram(QCoreApplication::applicationFilePath());
    mcp.setArguments({QStringLiteral("--mcp")});
    mcp.setProcessChannelMode(QProcess::SeparateChannels);
    mcp.start();
    check(mcp.waitForStarted(5000), "an AI app starts Whiteboard's MCP server");
    int seq = 0;
    auto rpc = [&](const QString &method, const QJsonObject &params) -> QJsonObject {
        mcp.write(QJsonDocument(QJsonObject{{"jsonrpc", "2.0"}, {"id", ++seq}, {"method", method}, {"params", params}}).toJson(QJsonDocument::Compact) + '\n');
        QElapsedTimer t;
        t.start();
        while (!mcp.canReadLine() && t.elapsed() < 30000) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            mcp.waitForReadyRead(5);
        }
        return QJsonDocument::fromJson(mcp.readLine()).object().value("result").toObject();
    };
    auto call = [&](const char *tool, const QJsonObject &args) {
        const QJsonObject r = rpc(QStringLiteral("tools/call"), {{"name", QString::fromLatin1(tool)}, {"arguments", args}});
        wait(60);
        return r;
    };
    auto text = [](const QJsonObject &r) { return r.value("content").toArray().first().toObject().value("text").toString(); };
    rpc(QStringLiteral("initialize"), {{"protocolVersion", "2025-06-18"}, {"capabilities", QJsonObject()}, {"clientInfo", QJsonObject{{"name", "claude-ai"}}}});
    const QRectF view = d.canvas->visibleArea();
    const int before = int(b->elements().size());
    const QJsonObject t = call("add_template", {{"template", "chip.multicore"}});
    check(!t.value("isError").toBool() && b->elements().size() > before + 10 && b->undoName().startsWith(QLatin1String("Claude: placed")),
          QStringLiteral("Claude places a template on the board in the window, one undo step in its name (%1)").arg(b->undoName()));
    QRectF placed;
    for (const Element &e : b->elements())
        if (e.page == b->page() && e.type != Type::Page) placed = placed.isNull() ? bounds(e) : placed.united(bounds(e));
    check(view.contains(placed.center()) && QLineF(placed.center(), view.center()).length() < 40, QStringLiteral("…where the person is looking (view %1,%2 %3×%4; placed %5,%6 %7×%8)")
                                       .arg(view.x()).arg(view.y()).arg(view.width()).arg(view.height())
                                       .arg(placed.x()).arg(placed.y()).arg(placed.width()).arg(placed.height()));
    const QJsonObject p1 = call("add_part", {{"part", "nand2"}, {"x", view.left() + 40}, {"y", view.top() + 40}});
    const QJsonObject p2 = call("add_part", {{"part", "dff"}, {"x", view.left() + 260}, {"y", view.top() + 30}});
    const int id1 = QJsonDocument::fromJson(text(p1).toUtf8()).object().value("id").toInt();
    const int id2 = QJsonDocument::fromJson(text(p2).toUtf8()).object().value("id").toInt();
    call("connect", {{"from", QJsonObject{{"id", id1}}}, {"to", QJsonObject{{"id", id2}, {"pin", "D"}}}});
    wait(150);
    check(ai->editing() && ai->client() == QLatin1String("Claude") && !ai->glow().isEmpty(), "while it works: the bot's name and what it changed");
    QQuickItem *pillText = root->findChild<QQuickItem *>(QStringLiteral("botPillText"));
    check(shown("botPill") && shown("botSign") && pillText && pillText->property("text").toString().startsWith(QLatin1String("Claude is changing the board")),
          QStringLiteral("…a bot at work with its name, and “%1”").arg(pillText ? pillText->property("text").toString() : QString()));
    d.shot("60-ai-editing");
    setLook("Frosted", true);
    wait(700);
    d.shot("60-ai-editing-dark");
    setLook("Frosted", false);
    wait(400);
    // Stop
    QQuickItem *stop = root->findChild<QQuickItem *>(QStringLiteral("botStop"));
    if (stop) d.click(stop->mapToScene(QPointF(stop->width() / 2, stop->height() / 2)) - d.origin);
    wait(200);
    const int n = int(b->elements().size());
    const QJsonObject refused = call("add_shape", {{"shape", "rectangle"}, {"text", "Not now"}});
    check(ai->stopped() && refused.value("isError").toBool() && text(refused).contains(QLatin1String("Stop")) && b->elements().size() == n
              && !shown("botPill") && shown("botStopped"),
          "Stop: its changes are refused, and the board says so");
    d.shot("61-ai-stopped");
    QQuickItem *allow = root->findChild<QQuickItem *>(QStringLiteral("botAllow"));
    if (allow) d.click(allow->mapToScene(QPointF(allow->width() / 2, allow->height() / 2)) - d.origin);
    wait(150);
    const QJsonObject again = call("add_shape", {{"shape", "sticky"}, {"text", "Allowed again"}});
    check(!ai->stopped() && !again.value("isError").toBool() && b->elements().size() == n + 1, "Allow: it can change the board again");
    const QJsonObject look = call("view_board", {});
    check(look.value("content").toArray().size() == 2, "it can look at the board as a picture");
    const QJsonObject undo = call("undo", {});
    check(!undo.value("isError").toBool() && b->elements().size() == n, "it can take back its own step");
    {
        // The person draws something
        b->begin();
        Element mine;
        mine.type = Type::Ellipse;
        mine.page = b->page();
        mine.box = QRectF(view.left() + 500, view.top() + 60, 80, 60);
        b->add(mine);
        b->commit();
    }
    wait(100);
    const QJsonObject notMine = call("undo", {});
    check(notMine.value("isError").toBool() && b->elements().size() == n + 1 && !b->undoName().startsWith(QLatin1String("Claude")), "…never the person's");
    mcp.closeWriteChannel();
    mcp.waitForFinished(5000);
    for (int k = 0; k < 60 && ai->editing(); ++k) wait(100);
    check(!ai->editing() && !shown("botPill"), "a few seconds after, the sign fades");

    // Connect to AI…, in a home of the test's own (test.sh gives one)
    const QString home = QDir::homePath();
    qputenv("WB_AI_ONLY_HOME", "1");
    QDir().mkpath(home + QStringLiteral("/.codex"));
    QDir().mkpath(home + QStringLiteral("/.claude"));
    QDir().mkpath(home + QStringLiteral("/.kiro"));
    run("connectAI");
    wait(300);
    check(shown("aiSheet") && shown("aiApp_claude-code") && shown("aiApp_codex") && shown("aiApp_kiro") && !shown("aiApp_cursor"),
          "Connect to AI: the AI apps that are here");
    QQuickItem *add = byName("aiAdd_claude-code");
    if (add) d.click(add->mapToScene(QPointF(add->width() / 2, add->height() / 2)) - d.origin);
    wait(250);
    QFile cfg(home + QStringLiteral("/.claude.json"));
    cfg.open(QIODevice::ReadOnly);
    const QJsonObject server = QJsonDocument::fromJson(cfg.readAll()).object().value("mcpServers").toObject().value("whiteboard").toObject();
    check(server.value("command").toString() == QCoreApplication::applicationFilePath() && server.value("args").toArray().first() == QLatin1String("--mcp")
              && QFile::exists(home + QStringLiteral("/.claude/skills/whiteboard-diagrams/SKILL.md")),
          "…one click on Add puts Whiteboard and its skills into Claude Code");
    d.shot("62-connect-ai");
    setLook("Frosted", true);
    wait(700);
    d.shot("62-connect-ai-dark");
    setLook("Frosted", false);
    wait(400);
    QQuickItem *other = root->findChild<QQuickItem *>(QStringLiteral("aiOtherButton"));
    if (other) d.click(other->mapToScene(QPointF(other->width() / 2, other->height() / 2)) - d.origin);
    wait(250);
    check(shown("aiOther"), "Other App…: the lines to paste");
    d.shot("63-connect-ai-other");
    QObject *sheet = root->findChild<QObject *>(QStringLiteral("aiSheet"));
    QMetaObject::invokeMethod(sheet, "close");
    wait(100);
    // The organization turns it off
    Policy::instance()->setForTest({{"AllowAI", false}});
    wait(100);
    run("connectAI");
    wait(200);
    check(!ai->listening() && shown("aiBarred") && !shown("aiApps"), "AllowAI false: no AI app reaches the board, and Connect to AI says why");
    d.shot("64-ai-barred");
    QMetaObject::invokeMethod(sheet, "close");
    Policy::instance()->setForTest({});
    wait(150);
    check(ai->listening(), "…and back on when the organization allows it");
    qunsetenv("WB_AI_ONLY_HOME");
    d.canvas->zoomTo(100);
    QMetaObject::invokeMethod(root, "goToPageAt", Q_ARG(QVariant, QVariant(0)));
    wait(200);
}

void partsUi(Driver &d, QObject *root, Board *b)
{
    auto run = [&](const char *id) {
        QMetaObject::invokeMethod(root, "run", Q_ARG(QVariant, QVariant(QString::fromLatin1(id))));
        wait(200);
    };
    auto findVisible = [&](const std::function<bool(QQuickItem *)> &want) -> QQuickItem * {
        QQuickItem *found = nullptr;
        std::function<void(QQuickItem *)> walk = [&](QQuickItem *it) {
            if (found || !it->isVisible()) return;
            if (want(it)) { found = it; return; }
            for (QQuickItem *c : it->childItems()) walk(c);
        };
        walk(d.win->contentItem());
        return found;
    };
    auto centreOf = [&](QQuickItem *i) { return i->mapToScene(QPointF(i->width() / 2, i->height() / 2)) - d.origin; };
    auto onItem = [&](QPointF board) { return d.canvas->toItem(board.x(), board.y()); };
    run("newPage");
    d.canvas->setTool("select");
    QQuickItem *lib = root->findChild<QQuickItem *>(QStringLiteral("shapesLibrary"));
    QQuickItem *button = findVisible([](QQuickItem *i) { return i->property("tip").toString() == QLatin1String("Shapes"); });
    check(button && lib && !lib->isVisible(), "the toolbar has a Shapes button");
    if (!button || !lib) return;
    d.click(centreOf(button));
    wait(300);
    d.origin = d.canvas->mapToScene(QPointF(0, 0));
    check(lib->isVisible() && d.origin.x() > 200, "…which opens the Shapes library in the sidebar, beside the board");
    d.shot("43-shapes");

    // Search, and Return puts the best match
    QQuickItem *search = root->findChild<QQuickItem *>(QStringLiteral("shapeSearch"));
    if (search) d.click(centreOf(search));
    d.key("Ctrl+A");
    d.type(QStringLiteral("nand3"));
    wait(300);
    d.shot("44-shapes-search");
    d.key("Return");
    wait(150);
    const Element *nand = lastOf(b, Type::Symbol);
    check(nand && nand->symbol == "and" && Parts::settingsOf(*nand).value("inputs").toInt() == 3 && Parts::settingsOf(*nand).value("invert").toBool(),
          "typing \"nand3\" and Return puts a 3-input NAND in the middle");
    check(nand && nand->extra.value("ref").toString() == "U1", "…numbered U1");
    const int nandId = nand ? nand->id : 0;

    // A shape dragged from the library lands where it's let go
    if (search) {
        d.click(centreOf(search));
        d.key("Ctrl+A");
        d.type(QStringLiteral("d flip"));
        wait(300);
    }
    QQuickItem *tile = findVisible([](QQuickItem *i) { return i->property("item").toString() == QLatin1String("dff"); });
    const QPointF dropAt = d.canvas->toItem(nand ? nand->box.right() + 220 : 400, nand ? nand->box.center().y() + 40 : 300);
    if (tile) d.drag(centreOf(tile), dropAt, {}, 24);
    wait(150);
    const Element *dff = lastOf(b, Type::Symbol);
    check(tile && dff && dff->symbol == "dff" && gapOf(onItem(dff->box.center()), dropAt) < 3, "a flip-flop dragged from the library lands where it's let go");
    check(dff && dff->extra.value("ref").toString() == "U2", "…numbered U2");
    const int dffId = dff ? dff->id : 0;
    run("everything");

    // A wire from the NAND's output to the flip-flop's D, drawn from the pin with the select tool
    if (nandId && dffId) {
        const Element *n = b->find(nandId), *f = b->find(dffId);
        const QList<Parts::Pin> np = Parts::pins(*n), fp = Parts::pins(*f);
        const Parts::Pin out = np.value(Parts::outputPin(*n)), din = fp.value(0);
        const QPointF from = onItem(anchorPoint(*n, out.at)), to = onItem(anchorPoint(*f, din.at));
        d.move(from);
        wait(100);
        d.shot("45-pin-hover");
        d.drag(from, to, {}, 16);
        wait(120);
        const Element *w = lastOf(b, Type::Line);
        check(w && w->elbow && w->start.id == nandId && w->start.at == out.at && w->end.id == dffId && w->end.at == din.at,
              "dragging from a pin draws a right-angle wire to the other pin");
        const int wid = w ? w->id : 0;
        d.canvas->clearSelection();
        d.shot("46-wire");
        // The flip-flop moved down: the wire goes with it, square
        const QRectF fr = d.canvas->itemRectOf(dffId);
        d.drag(fr.center() + QPointF(0, 10), fr.center() + QPointF(0, 90));
        f = b->find(dffId);
        w = b->find(wid);
        check(w && f && gapOf(w->points.last(), anchorPoint(*f, din.at)) < 0.6, "moving a part takes its wires along");
        const QList<QPointF> course = w ? linearPath(*w) : QList<QPointF>();
        bool square = course.size() >= 3;
        for (int i = 1; i < course.size(); ++i)
            square = square && (std::abs(course[i].x() - course[i - 1].x()) < 0.01 || std::abs(course[i].y() - course[i - 1].y()) < 0.01);
        check(square, "…still right angles only");
        d.shot("47-wire-moved");

        // Turning and flipping
        d.canvas->selectIds({dffId});
        d.key("Ctrl+R");
        check(b->find(dffId)->angle == 90, "Ctrl+R turns a part a quarter");
        d.key("Ctrl+Z");
        d.key("Shift+H");
        check(b->find(dffId)->extra.value("flipH").toBool(), "Shift+H flips it");
        d.key("Ctrl+Z");
        check(!b->find(dffId)->extra.value("flipH").toBool() && b->find(dffId)->angle == 0, "…both undone");

        // Settings: a fourth input
        d.canvas->selectIds({nandId});
        d.canvas->setPartSetting(QStringLiteral("inputs"), 4);
        check(Parts::pins(*b->find(nandId)).size() == 5, "a gate's inputs can be changed");
        wait(200);
        d.shot("47b-part-settings");
        QQuickItem *settings = root->findChild<QQuickItem *>(QStringLiteral("partSettings"));
        check(settings && settings->isVisible(), "…in the style card's Part settings");
    }

    // A part dropped on a wire goes into it
    {
        Element line;
        line.type = Type::Line;
        line.points = {QPointF(0, 500), QPointF(500, 500)};
        b->begin();
        const int lid = b->add(line);
        b->commit();
        run("everything");
        const int linesBefore = countOf(b, Type::Line);
        const QPointF at = d.canvas->toItem(250, 500);
        const int buf = d.canvas->addItem(QStringLiteral("buffer"), at.x(), at.y());
        const Element *l = b->find(lid);
        check(buf && countOf(b, Type::Line) == linesBefore + 1 && l->end.id == buf && lastOf(b, Type::Line)->start.id == buf,
              "a buffer dropped on a wire goes into it");
        d.shot("48-inline");
    }

    // S: the library, searching
    d.click(QPointF(40, 40));
    d.canvas->clearSelection();
    d.key("S");
    wait(200);
    QQuickItem *input = search ? search->property("input").value<QQuickItem *>() : nullptr;
    check(lib->isVisible() && input && input->hasActiveFocus(), "S opens the library, ready to search");
    if (search) {
        d.key("Ctrl+A");
        d.type(QStringLiteral("cache"));
        wait(300);
        d.shot("49-shapes-cache");
    }
    // A chip template: a new page, search "soc", drag the tile in; it all comes, wired and selected
    run("newPage");
    if (search) {
        d.click(centreOf(search));
        d.key("Ctrl+A");
        d.type(QStringLiteral("system on chip"));
        wait(300);
    }
    QQuickItem *chip = findVisible([](QQuickItem *i) { return i->property("templateName").toString() == QLatin1String("chip.soc"); });
    d.shot("51-chip-search");
    const QPointF chipAt(d.canvas->width() / 2, d.canvas->height() / 2);
    if (chip) d.drag(centreOf(chip), chipAt, {}, 24);
    wait(300);
    int parts = 0, joined = 0, onPage = 0;
    for (const Element &e : b->elements()) {
        if (e.page != b->page() || e.type == Type::Page) continue;
        ++onPage;
        if (e.type == Type::Symbol) ++parts;
        if (isLinear(e.type) && e.start.id && e.end.id) ++joined;
    }
    const int selected = d.canvas->property("selectionCount").toInt();
    check(chip && parts >= 25 && joined >= 20 && selected == onPage,
          QStringLiteral("the SoC template drags in whole: %1 blocks, %2 wires, %3 of %4 selected").arg(parts).arg(joined).arg(selected).arg(onPage));
    run("everything");
    wait(300);
    d.shot("52-chip-soc");
    // Still editable: a block moves and its wires follow
    const Element *gpu = nullptr;
    for (const Element &e : b->elements())
        if (e.type == Type::Symbol && e.text == QLatin1String("GPU")) gpu = &e;
    if (gpu) {
        const int gid = gpu->id;
        int wire = 0;
        QPointF before;
        for (const Element &e : b->elements())
            if (isLinear(e.type) && e.start.id == gid) { wire = e.id; before = e.points.first(); }
        d.canvas->selectIds(QVariantList{gid});
        d.canvas->forceActiveFocus();
        for (int i = 0; i < 6; ++i) d.key("Shift+Up");
        wait(150);
        const Element *w = b->find(wire);
        check(w && std::abs(w->points.first().y() - before.y() + 60) < 1, "…and stays editable: a block moved takes its wires along");
        run("undo");
    }
    run("shapes");
    d.origin = d.canvas->mapToScene(QPointF(0, 0));
    check(!lib->isVisible(), "the Shapes button again closes it");

    // A narrow window: the lesser tools go in a menu, the rest still fit
    const QSize was = d.win->size();
    d.win->resize(800, was.height());
    wait(400);
    QQuickItem *more = root->findChild<QQuickItem *>(QStringLiteral("moreTools"));
    QQuickItem *present = root->findChild<QQuickItem *>(QStringLiteral("presentButton"));
    QQuickItem *detect = root->findChild<QQuickItem *>(QStringLiteral("detectButton"));
    const qreal detectRight = detect ? detect->mapToScene(QPointF(detect->width(), 0)).x() : 1e9;
    const qreal presentLeft = present ? present->mapToScene(QPointF(0, 0)).x() : 0;
    check(more && more->isVisible() && detectRight + 8 < presentLeft, "a narrow window: More Tools, and nothing overlaps");
    d.shot("50-narrow");
    d.win->resize(was);
    wait(400);
    d.origin = d.canvas->mapToScene(QPointF(0, 0));
    QMetaObject::invokeMethod(root, "goToPageAt", Q_ARG(QVariant, QVariant(0)));
    wait(200);
}

void pagesUi(Driver &d, QObject *root, Board *b)
{
    auto run = [&](const char *id) {
        QMetaObject::invokeMethod(root, "run", Q_ARG(QVariant, QVariant(QString::fromLatin1(id))));
        wait(150);
    };
    auto goTo = [&](int key) {
        QMetaObject::invokeMethod(root, "goToPage", Q_ARG(QVariant, QVariant(key)));
        wait(120);
    };
    auto shown = [&](const char *className) -> QQuickItem * {
        for (QQuickItem *i : root->findChildren<QQuickItem *>())
            if (QString::fromLatin1(i->metaObject()->className()).startsWith(QLatin1String(className)) && i->isVisible()) return i;
        return nullptr;
    };
    // Window points, through the driver (which counts from the board)
    auto clickOn = [&](QQuickItem *i, QPointF local, bool twice = false) {
        const QPointF p = i->mapToScene(local) - d.origin;
        if (twice) d.doubleClick(p);
        else d.click(p);
        wait(150);
    };
    QQuickItem *panel = root->findChild<QQuickItem *>(QStringLiteral("pagesPanel"));
    QQuickItem *toggle = root->findChild<QQuickItem *>(QStringLiteral("pagesToggle"));
    QQuickItem *list = root->findChild<QQuickItem *>(QStringLiteral("pageList"));
    auto entry = [&](int i) {
        QQuickItem *item = nullptr;
        if (list) QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, item), Q_ARG(int, i));
        return item;
    };
    const int first = b->page();
    check(panel && toggle && list && !panel->isVisible() && b->pageCount() == 1, "one page: no Pages sidebar");
    if (!panel || !toggle || !list) return;
    clickOn(toggle, QPointF(toggle->width() / 2, toggle->height() / 2));
    check(panel->isVisible() && d.canvas->mapToScene(QPointF()).x() >= panel->width() - 1, "the Pages button shows the sidebar, beside the board");
    d.shot("39-pages-one");

    run("newPage");
    const int two = b->page();
    check(b->pageCount() == 2 && two != first && b->idsOn().isEmpty(), "New Page: a second page, empty, and shown");
    Element note;
    note.type = Type::Sticky;
    note.box = QRectF(-260, -110, 220, 170);
    note.fill = QColor(0xFE, 0xF0, 0x8A);
    note.text = QStringLiteral("Launch plan\n· pricing\n· the demo");
    b->add(note);
    Element ring;
    ring.type = Type::Ellipse;
    ring.box = QRectF(20, -100, 220, 150);
    ring.text = QStringLiteral("Week 1");
    b->add(ring);
    b->renamePage(two, QStringLiteral("Launch"));
    run("newPage");
    const int three = b->page();
    goTo(two);
    d.canvas->showEverything();
    check(b->pageCount() == 3 && b->page() == two && b->pageKeys().indexOf(three) == 2, "a third page, after the one shown");
    d.shot("40-pages");

    QQuickItem *top = entry(0);
    if (top) clickOn(top, QPointF(top->width() / 2, 40));
    check(top && b->page() == first, "clicking a page in the sidebar shows it");

    QQuickItem *second = entry(1);
    QQuickItem *more = second ? second->findChild<QQuickItem *>(QStringLiteral("pageMore")) : nullptr;
    if (second) d.move(second->mapToScene(QPointF(second->width() / 2, 40)) - d.origin);
    wait(120);
    check(more && more->isVisible(), "pointing at a page shows its ⋯");
    if (more) clickOn(more, QPointF(more->width() / 2, more->height() / 2));
    QQuickItem *menu = shown("ContextMenu");
    const QVariantList entries = menu ? menu->property("entries").toList() : QVariantList();
    check(entries.size() == 7 && entries.first().toMap().value("id") == QLatin1String("pageRename"), "…which opens the page's menu");
    d.shot("41-page-menu");
    if (menu) QMetaObject::invokeMethod(menu, "close");
    wait(100);

    QQuickItem *third = entry(2);
    if (third) clickOn(third, QPointF(60, third->height() - 10), true);
    QQuickItem *field = third ? third->findChild<QQuickItem *>(QStringLiteral("pageName")) : nullptr;
    check(field && field->isVisible(), "double-clicking a page's name renames it");
    d.type(QStringLiteral("Notes"));
    d.key(QStringLiteral("Return"));
    wait(100);
    check(b->pageName(three) == QLatin1String("Notes"), "…to what is typed");

    goTo(first);
    run("nextPage");
    check(b->page() == two, "Next Page");
    run("previousPage");
    check(b->page() == first, "Previous Page");

    root->setProperty("menuPage", three);
    run("pageDelete");
    check(b->pageCount() == 2 && !b->hasPage(three), "an empty page is deleted straight away");
    root->setProperty("menuPage", two);
    run("pageDelete");
    QQuickItem *ask = shown("ConfirmDialog");
    check(ask && b->pageCount() == 2, "…one with things on it asks first");
    d.shot("42-delete-page");
    if (ask) QMetaObject::invokeMethod(ask, "close");
    wait(100);

    run("pages");
    check(!panel->isVisible() && b->pageCount() == 2, "the Pages button hides the sidebar; the pages stay");
    goTo(first);

    // A Mermaid diagram stays on its page: clicking the same spot on another page doesn't pick it
    const int diagram = d.canvas->addDiagram(QStringLiteral("flowchart TD\n  a[Start] --> b[One]\n  a --> c[Two]\n"));
    const QRectF spot = d.canvas->itemRectOf(diagram);
    d.canvas->clearSelection();
    goTo(two);
    const QPointF room = spot.topLeft() + QPointF(spot.width() * 0.08, spot.height() * 0.12);   // beside Start, above One: empty
    d.click(room);   // the diagram's empty room, were it here
    wait(150);
    check(d.canvas->property("diagramBox").toRectF().isEmpty() && !d.canvas->property("diagramWhole").toBool(),
          "a click on another page where a diagram is on this one doesn't pick the diagram (nor show its frame)");
    d.shot("40b-pages-no-other-diagram");
    goTo(first);
    d.click(room);
    wait(150);
    check(d.canvas->property("diagramWhole").toBool(), "…on its own page, the same click does");
    d.canvas->clearSelection();
}

// An item by objectName under another, Repeater rows included (they aren't QObject children)
QQuickItem *byName(QObject *in, const QString &name)
{
    auto *at = qobject_cast<QQuickItem *>(in);
    if (auto *w = qobject_cast<QQuickWindow *>(in)) at = w->contentItem();
    if (!at) return nullptr;
    if (at->objectName() == name) return at;
    for (QQuickItem *c : at->childItems())
        if (QQuickItem *f = byName(c, name)) return f;
    return nullptr;
}

void sharingUi(Driver &d, QObject *root, WhiteboardApp *app, Board *b)
{
    Share *share = app->share();
    auto run = [&](const char *id) {
        QMetaObject::invokeMethod(root, "run", Q_ARG(QVariant, QVariant(QString::fromLatin1(id))));
        wait(150);
    };
    auto until = [](const std::function<bool()> &done, int ms = 6000) {
        for (int t = 0; t < ms && !done(); t += 20) wait(20);
        return done();
    };
    QObject *shareSheet = root->findChild<QObject *>(QStringLiteral("shareSheet"));
    QObject *joinSheet = root->findChild<QObject *>(QStringLiteral("joinSheet"));
    if (!shareSheet || !joinSheet) {
        check(false, "the Share and Join sheets are in the window");
        return;
    }
    app->newBoard("mindmap");
    wait(200);
    run("share");
    check(shareSheet->property("visible").toBool() && share->state() == QLatin1String("off"), "Share… opens the Share sheet");
    d.shot("20-share");
    check(share->start(QStringLiteral("Ada"), {QStringLiteral("127.0.0.1")}), "sharing starts from the sheet's window");
    wait(150);
    d.shot("21-sharing");

    Board sb, lb;
    Share sam(&sb), lee(&lb);
    sam.join(share->link(), QStringLiteral("Sam"));
    check(until([&] { return share->waitingCount() == 1; }), "someone asks to join");
    wait(100);
    {
        QQuickItem *row = byName(root, QStringLiteral("person_0"));
        QQuickItem *who = row ? byName(row, QStringLiteral("personWho")) : nullptr;
        QQuickItem *status = row ? byName(row, QStringLiteral("personStatus")) : nullptr;
        const QString code = share->people().value(0).toMap().value("code").toString();
        check(who && status && who->property("text").toString().contains(QStringLiteral("127.0.0.1"))
                  && status->property("text").toString().contains(QStringLiteral("First time from this computer"))
                  && code.size() == 7 && who->property("text").toString().contains(QString(code).replace(QLatin1Char(' '), QChar(0xA0))),
              QStringLiteral("…shown with their computer and address, that it's new, and the code (%1 | %2)")
                  .arg(who ? who->property("text").toString() : QString(), status ? status->property("text").toString() : QString()));
        check(until([&] { return sam.myCode() == code; }), "…the guest sees the same code");
    }
    d.shot("22-sharing-knock");
    QMetaObject::invokeMethod(shareSheet, "close");
    lee.join(share->link(), QStringLiteral("Lee"));
    check(until([&] { return root->property("knocking").toList().size() == 1; }), "with the sheet shut, a knock shows over the board");
    wait(100);
    d.shot("23-knock-banner");
    {
        // The knock card: the host corrects the name and lets them in
        QQuickItem *card = byName(root, QStringLiteral("knock_0"));
        QQuickItem *field = card ? byName(card, QStringLiteral("knockName")) : nullptr;
        QQuickItem *letIn = card ? byName(card, QStringLiteral("knockLetIn")) : nullptr;
        check(field && letIn && field->property("text").toString() == QLatin1String("Lee"), "the knock card offers the name they typed");
        if (field && letIn) {
            field->setProperty("text", QStringLiteral("Lee Chan"));
            QMetaObject::invokeMethod(letIn, "clicked");
        }
        check(until([&] { return lee.state() == QLatin1String("guest"); }) && lee.myName() == QLatin1String("Lee Chan"),
              "…corrected before letting them in, it's the guest's name on the board");
    }
    for (const QVariant &p : share->people()) share->allow(p.toMap().value("peer").toInt());
    check(until([&] { return sam.state() == QLatin1String("guest") && lee.state() == QLatin1String("guest"); })
              && root->property("knocking").toList().isEmpty() && sb.count() == b->count(),
          "let in, both have the board and the knock goes");
    sb.begin();
    Element e;
    e.type = Type::Ellipse;
    e.box = QRectF(-200, 200, 140, 90);
    e.text = QStringLiteral("Sam's idea");
    const int samsId = sb.add(e);
    sb.commit();
    check(until([&] { return b->find(samsId) && lb.find(samsId); }), "what a guest draws shows on the host's board and the other guest's");
    d.canvas->showEverything();
    d.shot("24-host-sees-guest");

    // Pointers, with names; Follow me
    auto *layer = root->findChild<QQuickItem *>(QStringLiteral("pointers"));
    QObject *pill = root->findChild<QObject *>(QStringLiteral("followPill"));
    QObject *edge = root->findChild<QObject *>(QStringLiteral("followEdge"));
    auto shownPointers = [&] {
        int n = 0;
        if (layer)
            for (QQuickItem *i : layer->childItems()) n += i->isVisible() && !i->property("name").toString().isEmpty();
        return n;
    };
    const QRectF idea = b->find(samsId) ? b->find(samsId)->box : QRectF();
    sam.movePointer(idea.right() - 10, idea.bottom() - 12);
    lee.movePointer(idea.left() - 120, idea.top() - 60);
    check(layer && pill && edge && until([&] { return shownPointers() == 2; }), "the guests' pointers show on the board, with their names");
    check(pill->property("visible").toBool() && pill->property("people").toList().size() == 3 && pill->property("action").toString() == QLatin1String("Follow Me"),
          "…and who's here, with Follow Me");
    wait(120);
    d.shot("29-pointers");
    QMetaObject::invokeMethod(pill, "act");
    check(share->leading() && until([&] { return sam.following() && lee.following() && !sam.leaderView().isEmpty(); }),
          "Follow Me: the guests follow the window");
    const QRectF mine = d.canvas->viewArea();
    check(until([&] { return std::abs(sam.leaderView().x() - mine.x()) < 0.2 && std::abs(sam.leaderView().width() - mine.width()) < 0.2; }),
          "…seeing what the window sees");
    check(pill->property("status").toString() == QLatin1String("Everyone is following you") && edge->property("visible").toBool(),
          "…which says so, edged in its colour");
    wait(80);
    d.shot("30-leading");
    QMetaObject::invokeMethod(pill, "act");
    check(until([&] { return sam.leader() == -1; }) && !share->leading(), "Stop: no one follows");
    const QRectF samSees(idea.left() - 40, idea.top() - 40, idea.width() + 80, idea.height() + 80);
    sam.moveView(samSees);
    sam.lead();
    check(until([&] { return share->following() && d.canvas->followArea() == samSees; }), "a guest leads: the window follows");
    const QRectF seen = d.canvas->viewArea();
    check(seen.contains(samSees.adjusted(0.5, 0.5, -0.5, -0.5)) && (std::abs(seen.width() - samSees.width()) < 1 || std::abs(seen.height() - samSees.height()) < 1),
          "…showing all the guest sees, as big as it fits");
    check(pill->property("status").toString() == QLatin1String("Following Sam") && edge->property("visible").toBool(), "…and says whom it follows");
    wait(80);
    d.shot("31-following");
    d.canvas->zoomOut();
    check(!share->following() && d.canvas->followArea().isEmpty() && pill->property("action").toString() == QLatin1String("Follow"),
          "zooming oneself stops following, with Follow to go back");
    wait(80);
    d.shot("32-broke-away");
    QMetaObject::invokeMethod(pill, "act");
    check(share->following() && d.canvas->followArea() == samSees, "Follow: back with the leader");
    sam.stopLeading();
    check(until([&] { return share->leader() == -1; }) && !share->following() && !edge->property("visible").toBool(), "the guest stops leading");
    sam.hidePointer();
    check(until([&] { return shownPointers() == 1; }), "a guest's pointer that leaves the board goes");

    // Who they are (identity.h): the names the host gave, renaming, another computer, a certificate
    share->rename(share->people().value(0).toMap().value("peer").toInt(), QStringLiteral("Sam Ortiz"));
    check(until([&] { return sam.myName() == QLatin1String("Sam Ortiz"); }), "the host renames a guest on the board");
    run("share");
    {
        QQuickItem *row = byName(root, QStringLiteral("person_0"));
        QQuickItem *name = row ? byName(row, QStringLiteral("personName")) : nullptr;
        check(name && name->property("text").toString() == QLatin1String("Sam Ortiz"), "the Share sheet lists them by the names the host gave");
    }
    d.shot("65-share-people");
    setLook("Mono", true);
    wait(700);
    d.shot("65-share-people-mono-dark");
    setLook("Frosted", false);
    wait(400);
    QMetaObject::invokeMethod(shareSheet, "close");
    wait(100);
    const QByteArray ownKey = qgetenv("WB_DEVICE_KEY_FILE");
    qputenv("WB_DEVICE_KEY_FILE", (g_dir + QStringLiteral("/ui-other-device.pem")).toLocal8Bit());
    QFile::remove(g_dir + QStringLiteral("/ui-other-device.pem"));
    {
        Board xb;
        Share other(&xb);
        other.join(share->link(), QStringLiteral("Sam Ortiz"));
        check(until([&] { return root->property("knocking").toList().size() == 1; }), "another computer knocks with a name the host gave");
        wait(100);
        QQuickItem *who = byName(root, QStringLiteral("knockWho"));
        check(who && who->property("text").toString().contains(QStringLiteral("Not the computer Sam Ortiz used before")),
              QStringLiteral("…the knock card warns it isn't the computer that name used (%1)").arg(who ? who->property("text").toString() : QString()));
        d.shot("66-knock-other-computer");
        share->turnAway(root->property("knocking").toList().value(0).toMap().value("peer").toInt());
        until([&] { return other.state() == QLatin1String("ended"); });
    }
    qputenv("WB_DEVICE_KEY_FILE", ownKey);
    {
        const QString idFile = g_dir + QStringLiteral("/ui-rita-identity.pem");
        QFile f(idFile);
        if (f.open(QIODevice::WriteOnly)) f.write(TestCerts::kRita);
        f.close();
        qputenv("WB_IDENTITY_FILE", idFile.toLocal8Bit());
        Policy::instance()->setForTest({{"TrustedCertificateAuthority", QString::fromLatin1(TestCerts::kCa)}});
        Board vb;
        Share ver(&vb);
        ver.join(share->link(), QStringLiteral("rita"));
        check(until([&] { return root->property("knocking").toList().size() == 1; }), "someone with the organization's certificate knocks");
        wait(100);
        QQuickItem *who = byName(root, QStringLiteral("knockWho"));
        QQuickItem *field = byName(root, QStringLiteral("knockName"));
        check(who && field && who->property("text").toString().contains(QStringLiteral("Certificate from Example Org Test CA"))
                  && field->property("text").toString() == QLatin1String("Rita Ortiz"),
              "…the knock card says so, with the certificate's name");
        d.shot("67-knock-verified");
        setLook("Frosted", true);
        wait(700);
        d.shot("67-knock-verified-dark");
        setLook("Frosted", false);
        wait(400);
        share->turnAway(root->property("knocking").toList().value(0).toMap().value("peer").toInt());
        until([&] { return ver.state() == QLatin1String("ended"); });
        qunsetenv("WB_IDENTITY_FILE");
        Policy::instance()->setForTest({});
    }
    share->stop();
    check(until([&] { return sam.state() == QLatin1String("ended") && lee.state() == QLatin1String("ended"); }) && sb.count() == 0,
          "Stop Sharing takes the board off the guests'");

    // The window as a guest, view only
    app->saveNow();
    const QString own = b->path();
    const int ownCount = b->count();
    Board hb;
    Share ada(&hb);
    Element r;
    r.type = Type::Rect;
    r.box = QRectF(0, 0, 220, 120);
    r.text = QStringLiteral("Ada's plan");
    hb.add(r);
    ada.setGuestsEdit(false);
    ada.setGuestsWatermark(true);
    ada.start(QStringLiteral("Ada"), {QStringLiteral("127.0.0.1")});
    QMetaObject::invokeMethod(joinSheet, "openWith", Q_ARG(QVariant, QVariant(ada.link())));
    if (QQuickItem *name = byName(root, QStringLiteral("joinName"))) name->setProperty("text", QStringLiteral("Sam"));
    QMetaObject::invokeMethod(joinSheet, "join");
    check(until([&] { return ada.waitingCount() == 1; }), "the window asks to join");
    check(until([&] { QQuickItem *c = byName(root, QStringLiteral("joinCode")); return c && c->isVisible(); }) && byName(root, QStringLiteral("joinCodeText"))->property("text").toString()
                                                         == ada.people().first().toMap().value("code").toString(),
          "…showing the code the host sees");
    wait(100);
    d.shot("68-join-code");
    ada.allow(ada.people().first().toMap().value("peer").toInt());
    check(until([&] { return share->state() == QLatin1String("guest"); }) && b->guest() && b->readOnly() && b->count() == 1,
          "let in, the window shows the shared board, to look at only");
    check(!app->exportBoard({}).value("ok").toBool() && app->printPdf({}).isEmpty(), "…and can't export or print it");
    const QRectF on = d.canvas->itemRectOf(hb.elements().first().id);
    d.drag(on.center(), on.center() + QPointF(80, 40));
    wait(200);
    check(hb.elements().first().box.topLeft() == QPointF(0, 0) && b->elements().first().box.topLeft() == QPointF(0, 0),
          "…a drag only pans");
    d.shot("25-guest-view-only");
    {
        QQuickItem *mark = byName(root, QStringLiteral("watermark"));
        check(mark && mark->isVisible() && share->myName() == QLatin1String("Sam Ortiz")
                  && mark->property("label").toString().startsWith(QStringLiteral("Sam Ortiz  ·  ")),
              QStringLiteral("the host's watermark: the guest's name (known by its computer, as the host named it) and the time across the board (%1)")
                  .arg(mark ? mark->property("label").toString() : QString()));
        d.shot("69-guest-watermark");
        ada.setGuestsWatermark(false);
        check(until([&] { return mark && !mark->isVisible(); }), "…gone when the host turns it off");
    }
    check(!share->mayLead(), "…and doesn't lead");
    const QRectF adaSees(-60, -40, 340, 200);
    ada.moveView(adaSees);
    ada.lead();
    ada.movePointer(180, 90);
    check(until([&] { return d.canvas->followArea() == adaSees && shownPointers() == 1; }), "the host leads: the window follows, and shows the host's pointer");
    wait(120);
    d.shot("33-guest-following");
    ada.stopLeading();
    ada.setGuestsEdit(true);
    check(until([&] { return !b->readOnly(); }), "the host lets guests edit");
    wait(100);
    d.shot("26-guest-editing");
    ada.stop();
    check(until([&] { return share->state() == QLatin1String("ended"); }) && joinSheet->property("visible").toBool(),
          "sharing ends: the window says so");
    check(!b->guest() && b->path() == own && b->count() == ownCount, "…and its own board is back");
    d.shot("27-sharing-ended");
    QMetaObject::invokeMethod(joinSheet, "close");
    check(share->state() == QLatin1String("off"), "…until dismissed");
    run("join");
    check(joinSheet->property("visible").toBool(), "Join a Board… opens the Join sheet");
    d.shot("28-join");
    QMetaObject::invokeMethod(joinSheet, "close");
    wait(100);
#ifndef Q_OS_MACOS
    // Zirah: a certificate locked with a password (the .p12 the engine checks made): the Join
    // sheet asks for it before knocking, says when it's wrong, and empties the field after
    if (const QString p12 = g_dir + QStringLiteral("/sam-identity.p12"); QFile::exists(p12)) {
        Policy::instance()->setForTest({{"TrustedCertificateAuthority", QString::fromLatin1(TestCerts::kCa)}});
        qputenv("WB_IDENTITY_FILE", p12.toLocal8Bit());
        Board lb;
        Share lena(&lb);
        lena.start(QStringLiteral("Lena"), {QStringLiteral("127.0.0.1")});
        QMetaObject::invokeMethod(joinSheet, "openWith", Q_ARG(QVariant, QVariant(lena.link())));
        if (QQuickItem *name = byName(root, QStringLiteral("joinName"))) name->setProperty("text", QStringLiteral("Sam"));
        QMetaObject::invokeMethod(joinSheet, "join");
        auto visible = [&](const char *name) {
            QQuickItem *i = byName(root, QLatin1String(name));
            return i && i->isVisible();
        };
        QQuickItem *secret = byName(root, QStringLiteral("joinSecret"));
        check(until([&] { return visible("joinSecret") && visible("joinCertificate"); }) && !visible("joinCode") && lena.waitingCount() == 0,
              "a locked certificate: the Join sheet asks for its password before knocking");
        wait(100);
        d.shot("70-join-password");
        secret->setProperty("text", QStringLiteral("wrong"));
        QMetaObject::invokeMethod(joinSheet, "unlock");
        check(until([&] { return visible("joinCertificateProblem"); }) && secret->property("text").toString().isEmpty() && lena.waitingCount() == 0,
              "…a wrong one: it says so, and the field is emptied");
        wait(100);
        d.shot("71-join-password-wrong");
        setLook("Frosted", true);
        wait(700);
        d.shot("71-join-password-wrong-dark");
        setLook("Frosted", false);
        wait(400);
        secret->setProperty("text", QStringLiteral("corr3ct horse"));
        QMetaObject::invokeMethod(joinSheet, "unlock");
        check(until([&] { return lena.waitingCount() == 1 && visible("joinCode"); }) && !visible("joinSecret")
                  && lena.people().value(0).toMap().value("verified").toBool(),
              "…the right one: it knocks, verified, and the sheet waits with the code");
        lena.stop();
        until([&] { return share->state() == QLatin1String("ended"); });
        QMetaObject::invokeMethod(joinSheet, "close");
        wait(100);
        qunsetenv("WB_IDENTITY_FILE");
        Policy::instance()->setForTest({});
    }
#endif

    // The organization's settings (policy.h)
    Policy *policy = Policy::instance();
    auto shown = [&](const char *name) {
        QObject *o = root->findChild<QObject *>(QLatin1String(name));
        return o && o->property("visible").toBool();
    };
    policy->setForTest({{"AllowSharing", false}, {"AllowJoining", false}});
    run("share");
    check(shareSheet->property("visible").toBool() && shown("shareBarred") && !shown("startSharing"),
          "sharing turned off by the organization: the Share sheet says so, with no Start");
    d.shot("34-share-barred");
    QMetaObject::invokeMethod(shareSheet, "close");
    run("join");
    check(joinSheet->property("visible").toBool() && shown("joinBarred"), "…and joining: the Join sheet says so");
    d.shot("35-join-barred");
    QMetaObject::invokeMethod(joinSheet, "close");
    wait(100);
    policy->setForTest({{"GuestsCanEdit", false}, {"GuestsCanKeepCopy", false}, {"MaxGuests", 8}, {"SharingTimeLimit", 45},
                        {"UseAccountName", true}, {"AllowedNetworks", "127.0.0.0/8"}, {"GuestWatermark", true}});
    run("share");
    QObject *nameField = root->findChild<QObject *>(QStringLiteral("shareName"));
    QObject *editSwitch = root->findChild<QObject *>(QStringLiteral("guestsEditSwitch"));
    check(nameField && nameField->property("text").toString() == Share::defaultName() && editSwitch && editSwitch->property("fixed").toBool()
              && !editSwitch->property("checked").toBool() && shown("shareLimits") && shown("startSharing"),
          "settings the organization fixes: the account's name, switches set and fixed, the limits in words");
    QObject *markSwitch = root->findChild<QObject *>(QStringLiteral("watermarkSwitch"));
    check(markSwitch && markSwitch->property("fixed").toBool() && markSwitch->property("checked").toBool(), "…the watermark forced on");
    d.shot("36-share-managed");
    check(share->start(Share::defaultName(), {QStringLiteral("127.0.0.1")}) && share->endsAt().isValid() && !share->guestsEdit(),
          "sharing with them: guests watch only, and it has an end");
    wait(150);
    d.shot("37-sharing-managed");
    share->stop();
    QMetaObject::invokeMethod(shareSheet, "close");
    policy->setForTest({});
    wait(100);
}

// ---- moving things: a press on an item and a drag move that item, whatever presses it (a mouse,
// a touchpad's strip of buttons, a finger), and a screenshot put on the board comes and goes by
// itself. Every event here goes in the way Wayland's do, lost ones included ----------------------
void movingUi(Driver &d, WhiteboardApp *app, Board *b)
{
    auto put = [&](Element e) {
        b->begin();
        const int id = b->add(e);
        b->commit();
        return id;
    };
    auto box = [&](QRectF r) {
        Element e;
        e.type = Type::Rect;
        e.box = r;
        return put(e);
    };
    auto fresh = [&] {
        app->newBoard(QString());
        d.win->requestActivate();
        wait(120);
        d.canvas->zoomTo(100);
        d.canvas->centreOn(d.canvas->width() / 2, d.canvas->height() / 2);   // the board's points are the canvas's
        d.canvas->setTool("select");
        d.canvas->forceActiveFocus();
        d.origin = d.canvas->mapToScene(QPointF(0, 0));
    };
    auto press = [&](QPointF p, Qt::MouseButton button) {
        d.mouse(p, Qt::NoButton, Qt::NoButton, QEvent::MouseMove);
        d.mouse(p, button, button, QEvent::MouseButtonPress);
    };
    auto glide = [&](QPointF from, QPointF to, Qt::MouseButtons held) {
        for (int i = 1; i <= 10; ++i) d.mouse(from + (to - from) * (i / 10.0), held, Qt::NoButton, QEvent::MouseMove);
    };
    auto dragWith = [&](Qt::MouseButton button, QPointF from, QPointF to) {
        press(from, button);
        glide(from, to, button);
        d.mouse(to, Qt::NoButton, button, QEvent::MouseButtonRelease);
        wait(30);
    };
    auto placeOf = [&](int id) { return b->find(id) ? b->find(id)->box.topLeft() : QPointF(-1, -1); };
    auto viewOf = [&] { return d.canvas->toBoard(0, 0); };
    auto near = [](QPointF p, QPointF q) { return gapOf(p, q) < 1.5; };
    auto said = [](QPointF p) { return QStringLiteral("%1, %2").arg(p.x(), 0, 'f', 0).arg(p.y(), 0, 'f', 0); };

    fresh();
    QPointF view = viewOf();
    int a = box(QRectF(300, 200, 160, 100));
    dragWith(Qt::LeftButton, QPointF(380, 250), QPointF(440, 330));
    check(near(placeOf(a), QPointF(360, 280)) && near(viewOf(), view), "a drag that starts on an item moves it, and the board stays");
    wait(500);

    // A touchpad's bottom strip: its middle quarter is the middle button (libinput's button areas)
    dragWith(Qt::MiddleButton, QPointF(440, 330), QPointF(380, 250));
    check(near(placeOf(a), QPointF(300, 200)) && near(viewOf(), view),
          QStringLiteral("…pressed with the middle button too, as the middle of a touchpad's lower edge does (item at %1, board moved by %2)")
              .arg(said(placeOf(a)), said(viewOf() - view)));
    fresh();
    view = viewOf();
    a = box(QRectF(300, 200, 160, 100));
    dragWith(Qt::MiddleButton, QPointF(600, 500), QPointF(540, 440));
    check(near(viewOf(), view + QPointF(60, 60)) && near(placeOf(a), QPointF(300, 200)), "the middle button on the empty board still moves the board");
    d.canvas->centreOn(d.canvas->width() / 2, d.canvas->height() / 2);
    view = viewOf();
    wait(500);

    // A release the compositor kept (an overview, a lock screen, desktops switched mid-drag)
    press(QPointF(380, 250), Qt::LeftButton);
    glide(QPointF(380, 250), QPointF(420, 290), Qt::LeftButton);
    QWindowSystemInterface::handleLeaveEvent<Sync>(d.win);
    QWindowSystemInterface::handleEnterEvent<Sync>(d.win, d.at(QPointF(500, 400)), d.win->mapToGlobal(d.at(QPointF(500, 400))));
    glide(QPointF(500, 400), QPointF(600, 500), Qt::NoButton);
    check(near(placeOf(a), QPointF(340, 240)), QStringLiteral("a drag whose release never came ends where it was: the item doesn't stick to the pointer (item at %1)").arg(said(placeOf(a))));
    const int c = box(QRectF(700, 400, 160, 100));
    dragWith(Qt::LeftButton, QPointF(780, 450), QPointF(820, 420));
    check(near(placeOf(c), QPointF(740, 370)) && near(placeOf(a), QPointF(340, 240)),
          QStringLiteral("…and the next drag moves what it starts on (%1; the first at %2)").arg(said(placeOf(c)), said(placeOf(a))));
    wait(500);
    const QPointF cAt = placeOf(c);
    press(cAt + QPointF(80, 50), Qt::LeftButton);
    glide(cAt + QPointF(80, 50), cAt + QPointF(100, 50), Qt::LeftButton);
    QWindowSystemInterface::handleLeaveEvent<Sync>(d.win);
    const QPointF aAt = placeOf(a);
    QWindowSystemInterface::handleEnterEvent<Sync>(d.win, d.at(aAt + QPointF(80, 50)), d.win->mapToGlobal(d.at(aAt + QPointF(80, 50))));
    d.mouse(aAt + QPointF(80, 50), Qt::LeftButton, Qt::LeftButton, QEvent::MouseButtonPress);
    glide(aAt + QPointF(80, 50), aAt + QPointF(80, 100), Qt::LeftButton);
    d.mouse(aAt + QPointF(80, 100), Qt::NoButton, Qt::LeftButton, QEvent::MouseButtonRelease);
    wait(30);
    check(near(placeOf(a), aAt + QPointF(0, 50)) && near(placeOf(c), cAt + QPointF(20, 0)),
          QStringLiteral("…pressed at once, with no movement before it, too (%1; the first at %2)").arg(said(placeOf(a)), said(placeOf(c))));
    wait(500);

    // Space held when another window takes the keyboard: its release never comes
    fresh();
    view = viewOf();
    a = box(QRectF(300, 200, 160, 100));
    QWindowSystemInterface::handleKeyEvent<Sync>(d.win, QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier, QStringLiteral(" "));
    dragWith(Qt::LeftButton, QPointF(380, 250), QPointF(440, 250));
    check(near(viewOf(), view - QPointF(60, 0)) && near(placeOf(a), QPointF(300, 200)), "Space held: a drag moves the board, wherever it starts");
    d.canvas->centreOn(d.canvas->width() / 2, d.canvas->height() / 2);
    QWindowSystemInterface::handleFocusWindowChanged<Sync>(nullptr);
    wait(50);
    QWindowSystemInterface::handleFocusWindowChanged<Sync>(d.win);
    wait(450);
    view = viewOf();
    dragWith(Qt::LeftButton, QPointF(380, 250), QPointF(440, 330));
    check(near(placeOf(a), QPointF(360, 280)) && near(viewOf(), view),
          QStringLiteral("Space let go while another window had the keyboard: drags move items again (item at %1, board moved by %2)").arg(said(placeOf(a)), said(viewOf() - view)));
    QWindowSystemInterface::handleKeyEvent<Sync>(d.win, QEvent::KeyRelease, Qt::Key_Space, Qt::NoModifier, QStringLiteral(" "));
    wait(500);

    // A click to choose it and a drag straight after (a tap, then a tap and drag): no double-click
    fresh();
    view = viewOf();
    a = box(QRectF(300, 200, 160, 100));
    dragWith(Qt::LeftButton, QPointF(380, 250), QPointF(380, 250));
    dragWith(Qt::LeftButton, QPointF(381, 250), QPointF(441, 330));
    d.key("Escape");
    wait(50);
    check(near(placeOf(a), QPointF(360, 280)) && d.canvas->editingId() == 0,
          QStringLiteral("a click, then a drag straight after: it moves and stays moved (item at %1, writing in %2)").arg(said(placeOf(a))).arg(d.canvas->editingId()));
    wait(500);

    // Fingers (a touchscreen)
    const QPointingDevice *screen = nullptr;
    for (const QInputDevice *dev : QInputDevice::devices())
        if (dev->type() == QInputDevice::DeviceType::TouchScreen) screen = static_cast<const QPointingDevice *>(dev);
    if (!screen) {
        auto *dev = new QPointingDevice("Test screen", 9002, QInputDevice::DeviceType::TouchScreen, QPointingDevice::PointerType::Finger,
                                        QInputDevice::Capability::Position, 10, 0);
        QWindowSystemInterface::registerInputDevice(dev);
        screen = dev;
    }
    auto touch = [&](const QList<std::pair<QPointF, QEventPoint::State>> &fingers) {
        QList<QWindowSystemInterface::TouchPoint> pts;
        int id = 1;
        for (const auto &[p, state] : fingers) {
            QWindowSystemInterface::TouchPoint tp;
            tp.id = id++;
            tp.state = state;
            const QPointF w = d.at(p);
            tp.area = QRectF(d.win->mapToGlobal(w) - QPointF(2, 2), QSizeF(4, 4));
            tp.normalPosition = QPointF(w.x() / d.win->width(), w.y() / d.win->height());
            tp.pressure = 1;
            pts << tp;
        }
        QWindowSystemInterface::handleTouchEvent<Sync>(d.win, screen, pts);
    };
    const auto Down = QEventPoint::State::Pressed, Moved = QEventPoint::State::Updated, Up = QEventPoint::State::Released, Still = QEventPoint::State::Stationary;
    fresh();
    view = viewOf();
    a = box(QRectF(300, 200, 160, 100));
    touch({{QPointF(380, 250), Down}});
    for (int i = 1; i <= 8; ++i) touch({{QPointF(380 + i * 10, 250 + i * 5), Moved}});
    touch({{QPointF(460, 290), Up}});
    wait(30);
    check(near(placeOf(a), QPointF(380, 240)) && near(viewOf(), view), QStringLiteral("one finger on an item moves it (item at %1, board moved by %2)").arg(said(placeOf(a)), said(viewOf() - view)));
    wait(500);
    // …and a palm or a second finger landing during the drag doesn't take it away
    touch({{QPointF(460, 290), Down}});
    for (int i = 1; i <= 4; ++i) touch({{QPointF(460 - i * 10, 290), Moved}});
    touch({{QPointF(420, 290), Still}, {QPointF(700, 500), Down}});
    for (int i = 5; i <= 8; ++i) touch({{QPointF(460 - i * 10, 290), Moved}, {QPointF(700, 500), Still}});
    touch({{QPointF(380, 290), Still}, {QPointF(700, 500), Up}});
    touch({{QPointF(370, 290), Moved}});
    touch({{QPointF(370, 290), Up}});
    wait(30);
    check(near(placeOf(a), QPointF(290, 240)) && near(viewOf(), view) && std::abs(d.canvas->zoom() - 1) < 0.001,
          QStringLiteral("…a palm touching down during the drag doesn't turn it into moving the board (item at %1, board moved by %2)").arg(said(placeOf(a)), said(viewOf() - view)));
    wait(500);
    // A pinch the compositor takes over (its own gestures): the board isn't left deaf
    d.canvas->zoomTo(100);
    d.canvas->centreOn(d.canvas->width() / 2, d.canvas->height() / 2);
    const QPointF was = placeOf(a);
    touch({{QPointF(500, 450), Down}, {QPointF(700, 450), Down}});
    touch({{QPointF(490, 450), Moved}, {QPointF(710, 450), Moved}});
    QWindowSystemInterface::handleTouchCancelEvent<Sync>(d.win, screen);
    wait(30);
    d.canvas->zoomTo(100);
    d.canvas->centreOn(d.canvas->width() / 2, d.canvas->height() / 2);
    dragWith(Qt::LeftButton, was + QPointF(80, 50), was + QPointF(120, 50));
    check(near(placeOf(a), was + QPointF(40, 0)), QStringLiteral("after a pinch the desktop took over, drags still move items (moved by %1)").arg(said(placeOf(a) - was)));
    wait(500);
    // Two fingers still move and zoom the board, the first one's press forgotten
    fresh();
    a = box(QRectF(300, 200, 160, 100));
    touch({{QPointF(380, 250), Down}});
    touch({{QPointF(380, 250), Still}, {QPointF(580, 250), Down}});
    for (int i = 1; i <= 5; ++i) touch({{QPointF(380 - i * 10, 250), Moved}, {QPointF(580 + i * 10, 250), Moved}});
    touch({{QPointF(330, 250), Still}, {QPointF(630, 250), Up}});
    const QPointF after = viewOf();
    for (int i = 1; i <= 5; ++i) touch({{QPointF(330, 250 + i * 10), Moved}});   // (the one left: nothing more)
    touch({{QPointF(330, 300), Up}});
    wait(30);
    check(d.canvas->zoom() > 1.4 && near(placeOf(a), QPointF(300, 200)) && near(viewOf(), after),
          QStringLiteral("two fingers zoom the board, and the item under one stays put (zoom %1, item at %2)").arg(d.canvas->zoom(), 0, 'f', 2).arg(said(placeOf(a))));
    wait(500);
    // A double tap opens its words, as a double-click does
    fresh();
    a = box(QRectF(300, 200, 160, 100));
    for (int i = 0; i < 2; ++i) {
        touch({{QPointF(380, 250), Down}});
        touch({{QPointF(380, 250), Up}});
        wait(40);
    }
    check(d.canvas->editingId() == a, "a double tap opens an item's words");
    d.type("Kept");
    touch({{QPointF(700, 450), Down}, {QPointF(900, 450), Down}});
    touch({{QPointF(690, 450), Moved}, {QPointF(910, 450), Moved}});
    QWindowSystemInterface::handleTouchCancelEvent<Sync>(d.win, screen);
    wait(30);
    d.key("Escape");
    wait(30);
    check(b->find(a) && b->find(a)->text == "Kept", "…and a pinch the desktop took over leaves the words being typed");
    wait(500);

    // A pen, then a finger, whose end never came (the desktop took them away): the mouse still works
    fresh();
    d.canvas->setTool("pen");
    auto strokes = [&] { return int(b->elements().size()); };   // (a straight one is tidied into a line)
    d.tablet({QPointF(300, 200), QPointF(320, 210), QPointF(350, 220), QPointF(380, 230)}, {0.4, 0.5, 0.5, 0.5}, true);
    wait(600);
    glide(QPointF(700, 500), QPointF(760, 520), Qt::NoButton);
    check(strokes() == 1 && bounds(b->elements().first()).right() < 400,
          QStringLiteral("a pen whose release never came: its stroke ends where it was, and the pointer draws nothing (%1 strokes)").arg(strokes()));
    d.drag(QPointF(500, 300), QPointF(600, 340));
    d.drag(QPointF(500, 400), QPointF(600, 440));
    check(strokes() == 3, QStringLiteral("…and the mouse draws again, each stroke by itself (%1 strokes)").arg(strokes()));
    d.tablet({QPointF(295, 495)}, {0});   // (it comes near before it touches)
    d.tablet({QPointF(300, 500), QPointF(340, 520), QPointF(380, 540)}, {0.4, 0.5, 0.5});
    check(strokes() == 4, "…and so does the pen");
    wait(500);
    fresh();
    a = box(QRectF(300, 200, 160, 100));
    touch({{QPointF(380, 250), Down}});
    touch({{QPointF(400, 250), Moved}});
    touch({{QPointF(420, 250), Moved}});
    wait(600);
    dragWith(Qt::LeftButton, QPointF(420, 250), QPointF(480, 300));
    check(near(placeOf(a), QPointF(400, 250)), QStringLiteral("a finger whose end never came: the mouse moves items again (item at %1)").arg(said(placeOf(a))));
    touch({{QPointF(480, 300), Up}});
    wait(500);
    // …but one that only rests for a while (the mouse lies still, the window draws) keeps hold
    fresh();
    a = box(QRectF(300, 200, 160, 100));
    d.move(QPointF(700, 500));
    touch({{QPointF(380, 250), Down}});
    touch({{QPointF(400, 250), Moved}});
    touch({{QPointF(420, 250), Moved}});
    for (int i = 0; i < 16; ++i) { d.canvas->update(); wait(50); }
    touch({{QPointF(440, 250), Moved}});
    touch({{QPointF(460, 250), Moved}});
    touch({{QPointF(460, 250), Up}});
    wait(30);
    check(near(placeOf(a), QPointF(380, 200)), QStringLiteral("a finger that rests in the middle of a drag keeps hold of the item (item at %1)").arg(said(placeOf(a))));
    wait(500);

    // ---- a screenshot on a board that has things on it ----
    QImage shot(900, 560, QImage::Format_RGB32);
    shot.fill(QColor(0x33, 0x66, 0x99));
    const QString file = g_dir + QStringLiteral("/a-screenshot.png");
    shot.save(file);
    const QPointF middle(d.canvas->width() / 2, d.canvas->height() / 2);
    auto othersNow = [&](int except) {
        QJsonArray l;
        for (const Element &e : b->elements())
            if (e.id != except) l.append(toJson(e));
        return l;
    };
    auto overOthers = [&](int id) {
        int n = 0;
        const QRectF r = b->find(id)->box;
        for (const Element &e : b->elements())
            if (e.id != id && e.type != Type::Frame && bounds(e).intersects(r)) ++n;
        return n;
    };
    auto inSight = [&](int id) { return d.canvas->visibleArea().contains(b->find(id)->box); };
    auto sent = [&] {
        app->addPicture(file);
        wait(60);
        const Element *e = lastOf(b, Type::Picture);
        return e ? e->id : 0;
    };
    fresh();
    int pic = sent();
    check(pic && near(b->find(pic)->box.center(), middle), "a screenshot sent to an empty board lands in the middle");
    // Shapes in the middle, room at the side
    fresh();
    for (int i = 0; i < 3; ++i) box(QRectF(middle.x() - 160 + i * 70, middle.y() - 60 + i * 50, 120, 80));
    QJsonArray before = othersNow(0);
    pic = sent();
    d.shot("moving-01-screenshot");
    check(pic && d.canvas->selectedIds() == QList<int>{pic} && !b->find(pic)->group && othersNow(pic) == before,
          "sent to a board with shapes on it, it comes alone: chosen by itself, in no group, nothing else changed");
    check(pic && overOthers(pic) == 0 && inSight(pic),
          QStringLiteral("…and lands clear of the shapes, in sight (over %1 of them, at %2)").arg(overOthers(pic)).arg(said(b->find(pic)->box.center())));
    QPointF picAt = placeOf(pic);
    QPointF at = d.canvas->toItem(b->find(pic)->box.center().x(), b->find(pic)->box.center().y());
    d.drag(at, at + QPointF(50, 90));
    check(near(placeOf(pic), picAt + QPointF(50, 90)) && othersNow(pic) == before, QStringLiteral("…dragged, it moves by itself (by %1)").arg(said(placeOf(pic) - picAt)));
    at += QPointF(50, 90);
    d.drag(at, d.canvas->toItem(middle.x(), middle.y()));
    d.drag(d.canvas->toItem(middle.x(), middle.y()), at);
    check(near(placeOf(pic), picAt + QPointF(50, 90)) && othersNow(pic) == before, "…over the shapes and off again too, and they stay where they were");
    wait(500);
    // A board full of shapes: beside them, and the view goes there
    fresh();
    for (int i = 0; i < 8; ++i)
        for (int j = 0; j < 4; ++j) box(QRectF(20 + i * 160, 20 + j * 160, 120, 80));
    pic = sent();
    check(pic && overOthers(pic) == 0 && inSight(pic), QStringLiteral("no room in sight: it lands beside the shapes, and shows (over %1 of them)").arg(overOthers(pic)));

    // Right-angle wires keep their course when a screenshot passes over them
    fresh();
    const int left = box(QRectF(middle.x() - 560, middle.y() - 40, 120, 80)), right = box(QRectF(middle.x() + 440, middle.y() + 60, 120, 80));
    Element wire;
    wire.type = Type::Arrow;
    wire.elbow = true;
    wire.points = {QPointF(middle.x() - 440, middle.y()), QPointF(middle.x() + 440, middle.y() + 100)};
    wire.start = Bind{left, QPointF(1, 0.5)};
    wire.end = Bind{right, QPointF(0, 0.5)};
    const int wireId = put(wire);
    const QList<QPointF> course = linearPath(*b->find(wireId));
    pic = sent();
    b->begin();
    b->edit(pic)->box.moveCenter(middle + QPointF(0, -250));
    b->commit();
    press(d.canvas->toItem(middle.x(), middle.y() - 250), Qt::LeftButton);
    glide(d.canvas->toItem(middle.x(), middle.y() - 250), d.canvas->toItem(middle.x(), middle.y()), Qt::LeftButton);
    const bool kept = linearPath(*b->find(wireId)) == course;
    d.shot("moving-02-over-a-wire");
    d.mouse(d.canvas->toItem(middle.x(), middle.y()), Qt::NoButton, Qt::LeftButton, QEvent::MouseButtonRelease);
    wait(30);
    check(kept && linearPath(*b->find(wireId)) == course && near(b->find(pic)->box.center(), middle), "a screenshot dragged over a right-angle wire doesn't bend it");
    wait(500);

    // Over a part: its pins, out of sight under the screenshot, don't start a wire
    fresh();
    const int gateId = d.canvas->addItem(QStringLiteral("and"), middle.x(), middle.y());
    const QPointF pin = anchorPoint(*b->find(gateId), Parts::pins(*b->find(gateId)).first().at);
    pic = sent();
    b->begin();
    b->edit(pic)->box.moveCenter(pin + QPointF(40, 30));
    b->commit();
    picAt = placeOf(pic);
    const int had = b->count();
    d.drag(d.canvas->toItem(pin.x(), pin.y()), d.canvas->toItem(pin.x() + 70, pin.y() + 50));
    check(b->count() == had && near(placeOf(pic), picAt + QPointF(70, 50)),
          QStringLiteral("a screenshot over a circuit part: dragging it there moves it, and draws no wire from the part underneath (moved by %1, %2 new)").arg(said(placeOf(pic) - picAt)).arg(b->count() - had));
    wait(500);
}

int runUiTest(const QString &folder)
{
    g_dir = folder;
    // This computer's key and the guests it knows, in the test's own files (never the keychain)
    qputenv("WB_DEVICE_KEY_FILE", (folder + QStringLiteral("/ui-device-key.pem")).toLocal8Bit());
    qputenv("WB_GUESTS_FILE", (folder + QStringLiteral("/ui-known-guests.json")).toLocal8Bit());
    QFile::remove(folder + QStringLiteral("/ui-device-key.pem"));
    QFile::remove(folder + QStringLiteral("/ui-known-guests.json"));
    setLook("Frosted", false);
    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    WhiteboardApp *app = WhiteboardApp::instance();
    app->start(QString(), {}, true);
    engine.loadFromModule("Zirah.Whiteboard", "Main");
    if (engine.rootObjects().isEmpty()) {
        check(false, "the window loads");
        return 1;
    }
    QObject *root = engine.rootObjects().first();
    auto *win = qobject_cast<QQuickWindow *>(root);
    Driver d;
    d.win = win;
    d.canvas = root->findChild<Canvas *>();
    win->requestActivate();
    wait(600);
    check(win && d.canvas, "the window and its board are there");
    if (!d.canvas) return 1;
    d.origin = d.canvas->mapToScene(QPointF(0, 0));
    Board *b = app->board();
    d.shot("01-empty");
    if (qEnvironmentVariable("WB_UI_ONLY") == QLatin1String("mermaid")) {
        mermaidUi(d, root, app, b);
        mermaidCompleteUi(d, root, app, b);
        std::printf("\nwindow: %d passed, %d failed\n", g_passed, g_failed);
        return g_failed ? 1 : 0;
    }
    if (qEnvironmentVariable("WB_UI_ONLY") == QLatin1String("sharing")) {
        zoomUi(d, root);
        sharingUi(d, root, app, b);
        pagesUi(d, root, b);
        std::printf("\nwindow: %d passed, %d failed\n", g_passed, g_failed);
        return g_failed ? 1 : 0;
    }
    if (qEnvironmentVariable("WB_UI_ONLY") == QLatin1String("ai")) {
        aiUi(d, root, app, b);
        std::printf("\nwindow: %d passed, %d failed\n", g_passed, g_failed);
        return g_failed ? 1 : 0;
    }
    if (qEnvironmentVariable("WB_UI_ONLY") == QLatin1String("wiring")) {
        wiringUi(d, root, b);
        std::printf("\nwindow: %d passed, %d failed\n", g_passed, g_failed);
        return g_failed ? 1 : 0;
    }
    if (qEnvironmentVariable("WB_UI_ONLY") == QLatin1String("waves")) {
        wavesUi(d, root, b);
        std::printf("\nwindow: %d passed, %d failed\n", g_passed, g_failed);
        return g_failed ? 1 : 0;
    }
    if (qEnvironmentVariable("WB_UI_ONLY") == QLatin1String("detect")) {
        detectUi(d, root, b);
        std::printf("\nwindow: %d passed, %d failed\n", g_passed, g_failed);
        return g_failed ? 1 : 0;
    }
    if (qEnvironmentVariable("WB_UI_ONLY") == QLatin1String("parts")) {
        partsUi(d, root, b);
        std::printf("\nwindow: %d passed, %d failed\n", g_passed, g_failed);
        return g_failed ? 1 : 0;
    }
    if (qEnvironmentVariable("WB_UI_ONLY") == QLatin1String("moving")) {
        movingUi(d, app, b);
        std::printf("\nwindow: %d passed, %d failed\n", g_passed, g_failed);
        return g_failed ? 1 : 0;
    }
    if (qEnvironmentVariable("WB_UI_ONLY") == QLatin1String("arrows")) {
        arrowsUi(d, app, b);
        std::printf("\nwindow: %d passed, %d failed\n", g_passed, g_failed);
        return g_failed ? 1 : 0;
    }

    // ---- a rectangle, drawn with the tool --------------------------------------------------
    d.click(QPointF(500, 40));   // focus the board
    d.key("R");
    check(d.canvas->tool() == "rect", "R picks the rectangle");
    d.drag(QPointF(120, 140), QPointF(290, 205));
    const Element *rect = lastOf(b, Type::Rect);
    check(rect && std::abs(rect->box.width() - 170 / d.canvas->zoom()) < 2, "a rectangle is drawn by dragging");
    check(d.canvas->tool() == "select" && d.canvas->selectionCount() == 1, "…then it's selected, back on Select");
    const int rectId = rect ? rect->id : 0;
    d.canvas->setStyle("fillKind", "solid");
    check(b->find(rectId) && b->find(rectId)->fillKind == Fill::Solid, "Fill: Solid on the selection");
    d.canvas->setStyle("fill", "#BFDBFE");
    d.shot("02-rect-style");

    // ---- shape detection: a wobbly loop becomes an ellipse; Ctrl+Z brings the drawing back ----
    d.key("P");
    d.path(wobblyLoop(QPointF(520, 180), 70, 45, false));
    const Element *ell = lastOf(b, Type::Ellipse);
    check(ell != nullptr, "a loop drawn with the pen becomes an ellipse");
    d.shot("03-detected");
    d.key("Ctrl+Z");
    check(!lastOf(b, Type::Ellipse) && lastOf(b, Type::Pen), "Ctrl+Z gives back the drawing as it was drawn");
    d.key("Ctrl+Shift+Z");
    check(lastOf(b, Type::Ellipse) && !lastOf(b, Type::Pen), "…and redo tidies it again");
    // A wobbly box becomes a rectangle; with Shift, a square
    d.path(wobblyLoop(QPointF(820, 380), 60, 60, true), Qt::ShiftModifier);
    const Element *sq = lastOf(b, Type::Rect);
    const Element *top = b->elements().isEmpty() ? nullptr : &b->elements().last();
    check(sq && sq->id != rectId && std::abs(sq->box.width() - sq->box.height()) < 1,
          "a box drawn with Shift becomes a perfect square (got " + (top ? typeName(top->type) : QString()) + ")");
    d.canvas->setDetectShapes(false);
    d.path(wobblyLoop(QPointF(880, 160), 40, 30, false));
    check(lastOf(b, Type::Pen) != nullptr, "with detection off, the drawing stays as drawn");
    d.canvas->setDetectShapes(true);

    // ---- tablet pressure ---------------------------------------------------------------------
    {
        QList<QPointF> pts;
        QList<qreal> pr;
        for (int i = 0; i <= 30; ++i) {
            pts << QPointF(100 + i * 10, 420 + std::sin(i / 5.0) * 12);
            pr << 0.15 + 0.85 * std::sin(M_PI * i / 30);
        }
        const int before = countOf(b, Type::Pen);
        d.canvas->setDetectShapes(false);
        d.tablet(pts, pr);
        d.canvas->setDetectShapes(true);
        const Element *stroke = lastOf(b, Type::Pen);
        check(countOf(b, Type::Pen) == before + 1 && stroke && stroke->pressure.size() == stroke->points.size(),
              "a tablet pen's stroke keeps its pressure");
        bool varies = false;
        if (stroke)
            for (qreal p : stroke->pressure) varies = varies || std::abs(p - stroke->pressure.first()) > 0.3;
        check(varies, "…and the pressure changes along it");
    }

    // ---- an arrow joining the rectangle to the ellipse --------------------------------------
    ell = lastOf(b, Type::Ellipse);
    const int ellId = ell ? ell->id : 0;
    d.key("Escape");
    d.key("A");
    const QPointF from = d.canvas->toItem(b->find(rectId)->box.right() - 3, b->find(rectId)->box.center().y());
    const QPointF to = d.canvas->toItem(ell->box.left() + 6, ell->box.center().y());
    d.drag(from, to);
    const Element *arrow = lastOf(b, Type::Arrow);
    check(arrow && arrow->start.id == rectId && arrow->end.id == ellId, "an arrow drawn between shapes joins both");
    d.shot("04-arrow");
    // Move the ellipse: the arrow follows
    const QPointF ellAt = d.canvas->toItem(ell->box.center().x(), ell->box.center().y());
    d.drag(ellAt, ellAt + QPointF(60, 120));
    const Element *ell2 = b->find(ellId);
    arrow = lastOf(b, Type::Arrow);
    check(ell2 && arrow && std::abs(arrow->points.last().x() - (ell2->box.left() - 5)) < 1.5, "the arrow follows the shape it joins");
    check(arrow && linearIsStraight(*arrow), "…in a straight line, as drawn");
    if (arrow) {
        const int arrowId = arrow->id;
        d.canvas->selectIds({arrowId});
        d.canvas->setStyle("path", "curved");
        check(!linearIsStraight(*b->find(arrowId)), "Path: Curved bends it to leave each shape square to its edge");
        d.shot("05-arrow-follows");
        d.canvas->setStyle("path", "straight");
        check(linearIsStraight(*b->find(arrowId)), "…Straight puts it back");
        d.canvas->clearSelection();
    }

    // ---- words, sticky notes -----------------------------------------------------------------------
    d.key("T");
    d.click(QPointF(130, 60));
    check(d.canvas->editingId() > 0, "the Text tool starts typing where it's clicked");
    d.type("Release plan");
    d.key("Escape");
    const Element *words = lastOf(b, Type::Text);
    check(words && words->text == "Release plan" && d.canvas->editingId() == 0, "typed words land on the board");
    d.key("N");
    d.click(QPointF(1000, 120));
    d.type("Ship it by Friday");
    d.key("Escape");
    const int noteId = lastOf(b, Type::Sticky) ? lastOf(b, Type::Sticky)->id : 0;
    check(noteId && b->find(noteId)->text == "Ship it by Friday", "a sticky note with words");
    // Double-click a shape: its label
    d.doubleClick(d.canvas->toItem(b->find(rectId)->box.center().x(), b->find(rectId)->box.center().y()));
    d.type("Build images");
    d.key("Escape");
    check(b->find(rectId) && b->find(rectId)->text == "Build images", "double-click a shape to write in it");
    d.shot("06-words");

    // ---- mind map: Tab adds a branch, Enter one beside it -------------------------------------
    d.click(d.canvas->toItem(b->find(ellId)->box.center().x(), b->find(ellId)->box.center().y()));
    d.key("Tab");
    check(d.canvas->editingId() > 0, "Tab adds a branch and starts typing in it");
    d.type("Apps");
    d.key("Escape");
    const QList<int> kids = b->children(ellId);
    check(kids.size() == 1 && b->find(kids.first())->text == "Apps", "the branch hangs off its idea");
    d.key("Return");
    d.type("Security");
    d.key("Escape");
    check(b->children(ellId).size() == 2, "Enter adds one beside it");
    d.key("Tab");
    d.type("Firewall");
    d.key("Escape");
    d.shot("07-mindmap");

    // ---- copy, paste, group, lock, eraser ---------------------------------------------------------
    const int before = b->count();
    d.canvas->selectIds({rectId});
    d.key("Ctrl+C");
    d.move(QPointF(400, 520));
    d.key("Ctrl+V");
    check(b->count() == before + 1, "copy and paste");
    d.key("Ctrl+D");
    check(b->count() == before + 2, "duplicate");
    d.key("Ctrl+A");
    d.key("Ctrl+G");
    check(d.canvas->selectionGrouped(), "Ctrl+G groups");
    d.key("Ctrl+Shift+G");
    check(!d.canvas->selectionGrouped(), "Ctrl+Shift+G ungroups");
    d.canvas->selectIds({noteId});
    d.key("Ctrl+Shift+L");
    check(b->find(noteId)->locked, "Lock");
    d.key("Delete");
    check(b->find(noteId) != nullptr, "a locked note can't be deleted");
    d.key("Ctrl+Shift+L");
    d.key("Escape");
    const QPointF noteAt = d.canvas->toItem(b->find(noteId)->box.center().x(), b->find(noteId)->box.center().y());
    d.key("E");
    d.drag(noteAt - QPointF(120, 0), noteAt + QPointF(120, 0));
    check(!b->find(noteId), "the eraser takes away what it touches");
    d.key("Ctrl+Z");
    check(b->find(noteId) != nullptr, "…and undo brings it back");

    // ---- a frame, and the frames list -------------------------------------------------------------
    d.key("F");
    check(d.canvas->tool() == "frame", "F picks the frame tool");
    d.drag(QPointF(300, 100), QPointF(1000, 500));
    check(b->slides().size() == 1, "the Frame tool draws a frame");
    d.shot("08-frame");
    QMetaObject::invokeMethod(root, "run", Q_ARG(QVariant, QVariant(QStringLiteral("frames"))));
    wait(100);
    d.shot("09-frames-panel");
    QMetaObject::invokeMethod(root, "run", Q_ARG(QVariant, QVariant(QStringLiteral("frames"))));

    // ---- pictures: added, cropped ------------------------------------------------------------------------
    QImage pic(320, 200, QImage::Format_RGB32);
    pic.fill(QColor("#93B4E8"));
    for (int y = 30; y < 170; ++y)
        for (int x = 30; x < 260; ++x) pic.setPixel(x, y, 0xFFFFFFFF);
    d.canvas->addPictureImage(pic, 900, 560);
    const int picId = lastOf(b, Type::Picture) ? lastOf(b, Type::Picture)->id : 0;
    check(picId && d.canvas->selectionType() == "picture", "a picture is added and selected");
    d.shot("10-picture");
    d.canvas->startCrop();
    const QRectF pr = d.canvas->itemRectOf(picId);
    d.drag(pr.bottomRight() + QPointF(6, 6), pr.bottomRight() - QPointF(60, 40));
    d.key("Return");
    const Element *p1 = lastOf(b, Type::Picture);
    check(p1 && !p1->crop.isEmpty() && p1->crop.width() < 320, "cropping keeps part of the picture");

    // ---- library shapes ---------------------------------------------------------------------------------
    d.canvas->setTool("library");
    wait(300);
    d.shot("11-library");
    QMetaObject::invokeMethod(root, "run", Q_ARG(QVariant, QVariant(QStringLiteral("shapes"))));
    wait(200);
    d.canvas->addSymbol("server", 1100, 400);
    check(lastOf(b, Type::Symbol) && lastOf(b, Type::Symbol)->symbol == "server", "a library shape lands on the board");

    // ---- zoom -----------------------------------------------------------------------------------------
    const qreal z0 = d.canvas->zoom();
    QWindowSystemInterface::handleWheelEvent(win, d.at(QPointF(400, 300)), win->mapToGlobal(d.at(QPointF(400, 300))),
                                             QPoint(), QPoint(0, 240), Qt::ControlModifier);
    QWindowSystemInterface::flushWindowSystemEvents();
    wait(30);
    check(d.canvas->zoom() > z0, "Ctrl+wheel zooms in");
    d.canvas->showEverything();
    d.shot("12-everything");

    // ---- the sheets ---------------------------------------------------------------------------------
    QMetaObject::invokeMethod(root, "run", Q_ARG(QVariant, QVariant(QStringLiteral("export"))));
    wait(500);
    d.shot("13-export");
    d.key("Escape");
    QMetaObject::invokeMethod(root, "run", Q_ARG(QVariant, QVariant(QStringLiteral("new"))));
    wait(300);
    d.shot("14-new-board");
    d.key("Escape");

    // ---- present ---------------------------------------------------------------------------------------
    QMetaObject::invokeMethod(root, "present");
    wait(400);
    QPointer<QQuickWindow> pres;   // ending the show deletes its window
    for (QWindow *w : QGuiApplication::topLevelWindows())
        if (w != win && w->isVisible()) pres = qobject_cast<QQuickWindow *>(w);
    check(pres != nullptr, "Present opens full screen");
    if (pres) {
        const QPointF mid(pres->width() / 2.0, pres->height() / 2.0);
        for (int i = 0; i < 8; ++i) {
            const QPointF p = mid + QPointF(i * 20, std::sin(i) * 20);
            QWindowSystemInterface::handleMouseEvent<Sync>(pres, p, pres->mapToGlobal(p), Qt::NoButton, Qt::NoButton, QEvent::MouseMove);
        }
        wait(60);
        pres->grabWindow().save(g_dir + "/ui-15-present.png");
        QWindowSystemInterface::handleKeyEvent<Sync>(pres, QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        wait(200);
        check(!pres || !pres->isVisible(), "Esc ends presenting");
    }

    // ---- the board saved itself -------------------------------------------------------------------
    wait(1500);
    check(!b->path().isEmpty() && QFile::exists(b->path()), "the board saved itself to Documents › Boards");
    check(b->path().startsWith(Board::boardsFolder()), "…in the Boards folder");

    // ---- more tools on a fresh board --------------------------------------------------------------
    app->newBoard(QString());
    win->requestActivate();
    wait(200);
    d.click(QPointF(700, 600));
    d.key("D");
    d.drag(QPointF(100, 100), QPointF(250, 200));
    check(lastOf(b, Type::Diamond) != nullptr, "the Diamond tool");
    d.canvas->setTool("triangle");
    d.drag(QPointF(300, 100), QPointF(420, 210));
    check(lastOf(b, Type::Triangle) != nullptr, "the Triangle tool");
    d.key("O");
    d.drag(QPointF(460, 100), QPointF(600, 200));
    check(lastOf(b, Type::Ellipse) != nullptr, "the Ellipse tool");
    d.key("L");
    d.drag(QPointF(100, 260), QPointF(400, 300), Qt::ShiftModifier);
    const Element *ln = lastOf(b, Type::Line);
    const qreal lineAngle = ln ? std::atan2(ln->points.last().y() - ln->points.first().y(), ln->points.last().x() - ln->points.first().x()) * 180 / M_PI : 1;
    check(ln && std::abs(lineAngle - std::round(lineAngle / 15) * 15) < 0.5,
          QStringLiteral("Shift keeps a line to 15° steps (%1°)").arg(lineAngle, 0, 'f', 1));
    d.canvas->setTool("highlighter");
    d.drag(QPointF(100, 340), QPointF(400, 345));
    check(lastOf(b, Type::Highlighter) != nullptr, "the highlighter");
    // Style: normal, very sketchy, dashed, round corners, see-through
    if (!lastOf(b, Type::Diamond) || !lastOf(b, Type::Triangle) || !lastOf(b, Type::Ellipse)) {
        std::printf("\nwindow: %d passed, %d failed (stopped)\n", g_passed, g_failed);
        return 1;
    }
    const int di = lastOf(b, Type::Diamond)->id;
    d.key("V");
    d.canvas->selectIds({di});
    check(!b->find(di)->sketchy && !b->find(di)->hand, "new shapes start in the normal style, their words in the normal type");
    d.canvas->setStyle("style", "sketchy");
    check(b->find(di)->sketchy, "Style: Sketchy");
    d.canvas->setStyle("style", "normal");
    check(!b->find(di)->sketchy, "Style: Normal");
    d.canvas->setStyle("style", "sketchy");
    d.canvas->setStyle("rough", "very");
    check(b->find(di)->sketchy && b->find(di)->rough > 1.5, "How sketchy: Very");
    d.canvas->setStyle("dash", "dotted");
    d.canvas->setStyle("corners", "round");
    d.canvas->setStyle("opacity", 60);
    d.canvas->setStyle("fillKind", "hatched");
    d.canvas->setStyle("stroke", "#DC2626");
    const Element *de = b->find(di);
    check(de->dash == Dash::Dotted && de->round && std::abs(de->opacity - 0.6) < 0.01 && de->fillKind == Fill::Hatched
              && de->stroke == QColor("#DC2626"), "dotted, round corners, 60% opacity, hatched, red");
    d.shot("16-styles");
    // Turn it with the turn handle
    const QRectF dr = d.canvas->itemRectOf(di);
    const QPointF turn(dr.center().x(), dr.top() - 6 - 22);
    d.drag(turn, QPointF(dr.right() + 60, dr.center().y()));
    check(std::abs(b->find(di)->angle) > 30, "the turn handle turns a shape");
    d.key("Ctrl+Z");
    check(b->find(di)->angle == 0, "…undone in one step");
    // Resize from the bottom-right handle
    const QRectF dr2 = d.canvas->itemRectOf(di);
    const qreal w0 = b->find(di)->box.width();
    d.drag(dr2.bottomRight() + QPointF(6, 6), dr2.bottomRight() + QPointF(66, 36));
    check(b->find(di)->box.width() > w0 + 40, "a corner handle resizes");
    // Line up and order
    const int tri = lastOf(b, Type::Triangle)->id, el = lastOf(b, Type::Ellipse)->id;
    d.canvas->selectIds({di, tri, el});
    d.canvas->align("top");
    check(std::abs(b->find(tri)->box.top() - b->find(el)->box.top()) < 0.5, "line up tops");
    d.canvas->align("hspread");
    d.canvas->selectIds({di});
    d.key("Ctrl+Shift+]");
    check(b->elements().last().id == di, "Bring to front");
    d.key("Ctrl+Shift+[");
    check(b->elements().first().id == di, "Send to back");
    // The hand pans
    const QPointF o0 = d.canvas->toBoard(0, 0);
    d.key("H");
    d.drag(QPointF(600, 400), QPointF(500, 300));
    check((d.canvas->toBoard(0, 0) - o0).manhattanLength() > 150, "the hand moves the board");
    d.key("V");

    // ---- frames carry what's in them; two slides -------------------------------------------------------
    d.canvas->showEverything();
    d.canvas->selectIds({di, tri});
    d.canvas->addFrame();
    const int f1 = d.canvas->selectedIds().value(0);
    d.canvas->selectIds({el});
    d.canvas->addFrame();
    check(b->slides().size() == 2, "two frames, two slides");
    const QList<int> inside = b->frameContents(f1);
    check(inside.contains(di) && inside.contains(tri), "a frame holds what's inside it");
    const QPointF triBefore = b->find(tri)->box.topLeft();
    const QRectF fr = d.canvas->itemRectOf(f1);
    d.canvas->clearSelection();
    d.drag(QPointF(fr.left() + 20, fr.top() + 2), QPointF(fr.left() + 120, fr.top() + 52));
    check((b->find(tri)->box.topLeft() - triBefore).manhattanLength() > 60, "moving a frame moves what's in it");
    QMetaObject::invokeMethod(root, "present");
    wait(400);
    QQuickWindow *pres2 = nullptr;
    for (QWindow *w : QGuiApplication::topLevelWindows())
        if (w != win && w->isVisible()) pres2 = qobject_cast<QQuickWindow *>(w);
    if (pres2) {
        QWindowSystemInterface::handleKeyEvent<Sync>(pres2, QEvent::KeyPress, Qt::Key_Right, Qt::NoModifier);
        wait(100);
        QObject *view = pres2->contentItem()->childItems().value(0);
        check(view && view->property("slide").toInt() == 1, "→ goes to the next frame");
        pres2->grabWindow().save(g_dir + "/ui-17-present-2.png");

        // Zooming in on a slide: keys, the wheel, the middle button, fingers, a touchpad's pinch
        auto zoomOf = [&] { return view ? view->property("zoom").toReal() : 0.0; };
        auto shown = [&] { return view ? view->property("area").toRectF() : QRectF(); };
        auto rectSaid = [](QRectF r) { return QStringLiteral("%1, %2 %3×%4").arg(r.x(), 0, 'f', 0).arg(r.y(), 0, 'f', 0).arg(r.width(), 0, 'f', 0).arg(r.height(), 0, 'f', 0); };
        auto presKey = [&](int key, const QString &text) {
            QWindowSystemInterface::handleKeyEvent<Sync>(pres2, QEvent::KeyPress, key, Qt::NoModifier, text);
            QWindowSystemInterface::handleKeyEvent<Sync>(pres2, QEvent::KeyRelease, key, Qt::NoModifier, text);
            wait(30);
        };
        auto presWheel = [&](QPointF at, QPoint angle, Qt::KeyboardModifiers mods) {
            QWindowSystemInterface::handleWheelEvent(pres2, at, pres2->mapToGlobal(at), QPoint(), angle, mods);
            QWindowSystemInterface::flushWindowSystemEvents();
            wait(30);
        };
        QObject *zoomPill = pres2->findChild<QObject *>(QStringLiteral("presentZoom"));   // (a Window's items are the window's children)
        const QRectF whole = shown();
        const QPointF pmid(pres2->width() / 2.0, pres2->height() / 2.0);
        check(zoomOf() == 1 && zoomPill && zoomPill->property("label").toString() == QStringLiteral("Fit"), "a slide starts with all of it showing (Fit)");
        presKey(Qt::Key_Plus, QStringLiteral("+"));
        const QRectF closer = shown();
        check(zoomOf() > 1.3 && zoomPill && zoomPill->property("label").toString().endsWith(QLatin1Char('%')), QStringLiteral("+ zooms in on the slide, and the bar says how close (zoom %1, the bar says %2)").arg(zoomOf()).arg(zoomPill ? zoomPill->property("label").toString() : QString()));
        check(closer.width() < whole.width() * 0.8 && whole.contains(closer), QStringLiteral("…and those following see the part zoomed in on (whole %1, shown %2)").arg(rectSaid(whole)).arg(rectSaid(closer)));
        pres2->grabWindow().save(g_dir + "/ui-17b-present-zoomed.png");
        presKey(Qt::Key_Minus, QStringLiteral("-"));
        check(zoomOf() < 1.3, "− zooms out again");
        presKey(Qt::Key_0, QStringLiteral("0"));
        check(zoomOf() == 1 && shown() == whole, "0 shows all of the slide again");

        const QPointF right = pmid + QPointF(pres2->width() * 0.25, 0);
        presWheel(right, QPoint(0, 480), Qt::ControlModifier);
        const QRectF w1 = shown();
        check(zoomOf() > 1.5 && w1.center().x() > whole.center().x() + whole.width() * 0.1, QStringLiteral("Ctrl and the wheel zoom in where the pointer is (zoom %1, shown %2 of %3)").arg(zoomOf()).arg(rectSaid(w1)).arg(rectSaid(whole)));
        presWheel(right, QPoint(0, -240), Qt::NoModifier);
        check(shown().y() > w1.y() + 1, QStringLiteral("the wheel alone moves round a zoomed slide (%1 → %2)").arg(rectSaid(w1)).arg(rectSaid(shown())));
        const QRectF w2 = shown();
        QWindowSystemInterface::handleMouseEvent<Sync>(pres2, pmid, pres2->mapToGlobal(pmid), Qt::MiddleButton, Qt::MiddleButton, QEvent::MouseButtonPress);
        for (int i = 1; i <= 5; ++i) {
            const QPointF p = pmid + QPointF(i * 30, 0);
            QWindowSystemInterface::handleMouseEvent<Sync>(pres2, p, pres2->mapToGlobal(p), Qt::MiddleButton, Qt::NoButton, QEvent::MouseMove);
        }
        QWindowSystemInterface::handleMouseEvent<Sync>(pres2, pmid + QPointF(150, 0), pres2->mapToGlobal(pmid + QPointF(150, 0)), Qt::NoButton,
                                                       Qt::MiddleButton, QEvent::MouseButtonRelease);
        wait(30);
        check(shown().x() < w2.x() - 1, QStringLiteral("dragging with the middle button moves it (%1 → %2)").arg(rectSaid(w2)).arg(rectSaid(shown())));
        for (int i = 0; i < 12; ++i) presWheel(pmid, QPoint(0, 1200), Qt::NoModifier);
        check(std::abs(shown().top() - whole.top()) < 0.5, QStringLiteral("…but never past the slide's edge (shown %1 of %2)").arg(rectSaid(shown())).arg(rectSaid(whole)));
        presKey(Qt::Key_Left, QString());
        check(view && view->property("slide").toInt() == 0 && zoomOf() == 1, "another frame shows all of itself");
        const QRectF first = shown();

        // Two fingers on a touch screen
        const QPointingDevice *fingers = nullptr;
        for (const QInputDevice *dev : QInputDevice::devices())
            if (dev->type() == QInputDevice::DeviceType::TouchScreen) fingers = static_cast<const QPointingDevice *>(dev);
        if (!fingers) {
            auto *dev = new QPointingDevice("Test screen", 9002, QInputDevice::DeviceType::TouchScreen, QPointingDevice::PointerType::Finger,
                                            QInputDevice::Capability::Position, 10, 0);
            QWindowSystemInterface::registerInputDevice(dev);
            fingers = dev;
        }
        auto presTouch = [&](qreal apart, QEventPoint::State state) {
            QList<QWindowSystemInterface::TouchPoint> pts;
            for (int id = 1; id <= 2; ++id) {
                QWindowSystemInterface::TouchPoint tp;
                tp.id = id;
                tp.state = state;
                const QPointF w = pmid + QPointF(id == 1 ? -apart : apart, 0);
                tp.area = QRectF(pres2->mapToGlobal(w) - QPointF(2, 2), QSizeF(4, 4));
                tp.normalPosition = QPointF(w.x() / pres2->width(), w.y() / pres2->height());
                tp.pressure = 1;
                pts << tp;
            }
            QWindowSystemInterface::handleTouchEvent<Sync>(pres2, fingers, pts);
        };
        presTouch(50, QEventPoint::State::Pressed);
        for (int i = 1; i <= 5; ++i) presTouch(50 + i * 20, QEventPoint::State::Updated);
        presTouch(150, QEventPoint::State::Released);
        wait(30);
        check(zoomOf() > 2.5 && zoomOf() < 3.5, QStringLiteral("two fingers moving apart zoom in on the slide (zoom %1)").arg(zoomOf()));
        check(std::abs(shown().center().x() - first.center().x()) < first.width() * 0.02,
              QStringLiteral("…on what's between them (shown %1 of %2)").arg(rectSaid(shown())).arg(rectSaid(first)));
        presKey(Qt::Key_0, QStringLiteral("0"));

        // A touchpad's pinch
        QWindowSystemInterface::handleGestureEvent(pres2, 0, QPointingDevice::primaryPointingDevice(), Qt::BeginNativeGesture, pmid, pres2->mapToGlobal(pmid), 2);
        for (int i = 0; i < 5; ++i)
            QWindowSystemInterface::handleGestureEventWithRealValue(pres2, 0, QPointingDevice::primaryPointingDevice(), Qt::ZoomNativeGesture, 0.2,
                                                                    pmid, pres2->mapToGlobal(pmid), 2);
        QWindowSystemInterface::handleGestureEvent(pres2, 0, QPointingDevice::primaryPointingDevice(), Qt::EndNativeGesture, pmid, pres2->mapToGlobal(pmid), 2);
        QWindowSystemInterface::flushWindowSystemEvents();
        wait(30);
        check(zoomOf() > 2, QStringLiteral("a touchpad's pinch zooms in on the slide (zoom %1)").arg(zoomOf()));

        // On the Mac the menu bar's ⌘0 reaches the main window: it shows all of the slide
        QMetaObject::invokeMethod(root, "run", Q_ARG(QVariant, QVariant(QStringLiteral("zoom100"))));
        wait(30);
        check(zoomOf() == 1, "the board's own Actual Size, while presenting, shows all of the slide");
        QWindowSystemInterface::handleKeyEvent<Sync>(pres2, QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        wait(200);
    } else {
        check(false, "Present opens again");
    }

    // ---- export from the app: PNG (with the board), SVG, PDF frames ------------------------------------
    QVariantMap ex{{"format", "png"}, {"what", "board"}, {"background", "paper"}, {"paper", "light"}, {"size", 2}, {"embed", true}};
    const QVariantMap r1 = app->exportBoard(ex);
    check(r1.value("ok").toBool() && QFile::exists(r1.value("path").toString()), "Export… PNG to Pictures");
    check(app->pictureHasBoard(r1.value("path").toString()), "…the PNG carries the board");
    ex["format"] = "svg"; ex["paper"] = "dark"; ex["background"] = "clear";
    check(app->exportBoard(ex).value("ok").toBool(), "Export… SVG, dark, see-through");
    ex["format"] = "pdf"; ex["what"] = "frames"; ex["paper"] = "light"; ex["background"] = "paper";
    const QVariantMap r3 = app->exportBoard(ex);
    check(r3.value("ok").toBool() && r3.value("path").toString().endsWith(".pdf"), "Export… frames as PDF pages to Documents");
    check(d.canvas->copyAsPicture(), "Copy as picture");
    // The PNG opens as a board again
    app->saveNow();
    const QString boardBefore = b->path();
    check(app->openBoard(r1.value("path").toString()) && b->fromPicture() && b->count() > 3, "opening the PNG opens its board");
    // Templates
    app->newBoard("flowchart");
    wait(100);
    check(countOf(b, Type::Arrow) >= 5 && countOf(b, Type::Diamond) == 1, "New board from the flowchart template");
    d.shot("18-flowchart");
    app->newBoard("mindmap");
    wait(100);
    d.shot("19-mindmap-template");
    app->newBoard("taskboard");
    wait(100);
    d.shot("20-taskboard");
    app->newBoard("meeting");
    wait(100);
    d.shot("21-meeting");
    check(app->openBoard(boardBefore), "back to the first board");

    // ---- pinch, library drag, frame order, an idea with its branches ------------------------------------
    {
        const qreal z1 = d.canvas->zoom();
        const QPointingDevice *screen = nullptr;
        for (const QInputDevice *dev : QInputDevice::devices())
            if (dev->type() == QInputDevice::DeviceType::TouchScreen) screen = static_cast<const QPointingDevice *>(dev);
        if (!screen) {
            auto *dev = new QPointingDevice("Test screen", 9002, QInputDevice::DeviceType::TouchScreen, QPointingDevice::PointerType::Finger,
                                            QInputDevice::Capability::Position, 10, 0);
            QWindowSystemInterface::registerInputDevice(dev);
            screen = dev;
        }
        auto touch = [&](qreal spread, QEventPoint::State st) {
            QList<QWindowSystemInterface::TouchPoint> pts;
            for (int i = 0; i < 2; ++i) {
                QWindowSystemInterface::TouchPoint tp;
                tp.id = i + 1;
                tp.state = st;
                const QPointF p = d.at(QPointF(600 + (i ? spread : -spread), 350));
                tp.area = QRectF(win->mapToGlobal(p) - QPointF(2, 2), QSizeF(4, 4));
                tp.normalPosition = QPointF(p.x() / win->width(), p.y() / win->height());
                tp.pressure = 1;
                pts << tp;
            }
            QWindowSystemInterface::handleTouchEvent<Sync>(win, screen, pts);
        };
        touch(60, QEventPoint::State::Pressed);
        for (int k = 1; k <= 6; ++k) touch(60 + k * 20, QEventPoint::State::Updated);
        touch(180, QEventPoint::State::Released);
        wait(30);
        check(d.canvas->zoom() > z1 * 1.5, QStringLiteral("two fingers pinch to zoom (%1 → %2)").arg(z1).arg(d.canvas->zoom()));
    }
    d.canvas->showEverything();
    // A shape dragged from the library onto the board (the old library tool opens the sidebar's Shapes)
    d.canvas->setTool("library");
    wait(200);
    d.origin = d.canvas->mapToScene(QPointF(0, 0));
    QQuickItem *tile = nullptr;
    if (QQuickItem *search = root->findChild<QQuickItem *>(QStringLiteral("shapeSearch"))) {
        d.click(search->mapToScene(QPointF(search->width() / 2, search->height() / 2)) - d.origin);
        d.type(QStringLiteral("router"));
        wait(300);
        std::function<void(QQuickItem *)> walk = [&](QQuickItem *it) {
            if (it->property("item").toString() == "router" && it->isVisible()) tile = it;
            for (QQuickItem *c : it->childItems()) walk(c);
        };
        walk(win->contentItem());
    }
    const int symbolsBefore = countOf(b, Type::Symbol);
    if (tile) {
        const QPointF from = tile->mapToScene(QPointF(tile->width() / 2, tile->height() / 2)) - d.origin;
        d.drag(from, QPointF(700, 400), {}, 20);
        check(countOf(b, Type::Symbol) == symbolsBefore + 1 && lastOf(b, Type::Symbol)->symbol == "router",
              "a library shape dragged onto the board lands there");
    } else {
        check(false, "the library panel shows its shapes");
    }
    QMetaObject::invokeMethod(root, "run", Q_ARG(QVariant, QVariant(QStringLiteral("shapes"))));
    wait(200);
    d.origin = d.canvas->mapToScene(QPointF(0, 0));
    // Frames: the second one moved to the front of the list
    d.canvas->setTool("select");
    const QList<int> order = b->slides();
    if (order.size() >= 2) {
        d.canvas->moveFrame(order[1], 0);
        check(b->slides().first() == order[1], "a frame moved first in the list plays first");
        d.key("Ctrl+Z");
        check(b->slides().first() == order[0], "…undone");
    }
    // Mind map from the template: dragging an idea takes its branches along
    app->newBoard("mindmap");
    wait(150);
    int rootId = 0, branch = 0;
    for (const Element &e : b->elements())
        if (!e.parent && e.type == Type::Ellipse) rootId = e.id;
    for (int k : b->children(rootId))
        if (!b->children(k).isEmpty()) branch = k;
    if (branch) {
        const int kid = b->children(branch).first();
        const QPointF kidBefore = b->find(kid)->box.center();
        const QRectF br = d.canvas->itemRectOf(branch);
        d.drag(br.center(), br.center() + QPointF(40, 80));
        check((b->find(kid)->box.center() - kidBefore).manhattanLength() > 60, "dragging an idea takes its branches along");
    } else {
        check(false, "the mind map template has a branch with its own branches");
    }

    arrowsUi(d, app, b);
    mermaidUi(d, root, app, b);
    mermaidCompleteUi(d, root, app, b);
    zoomUi(d, root);
    sharingUi(d, root, app, b);
    pagesUi(d, root, b);
    partsUi(d, root, b);
    detectUi(d, root, b);
    wavesUi(d, root, b);
    wiringUi(d, root, b);
    aiUi(d, root, app, b);

    // ---- every theme, light and dark ---------------------------------------------------------------
    d.canvas->clearSelection();
    d.canvas->selectIds({rectId});
    for (const QString theme : {"Frosted", "Glass", "Gel", "Unix Classic", "Gray Classic", "Mono"})
        for (bool dark : {false, true}) {
            setLook(theme, dark);
            wait(700);
            d.shot("theme-" + QString(theme).replace(' ', '-').toLower() + (dark ? "-dark" : ""));
        }
    setLook("Frosted", false);
    wait(400);

    movingUi(d, app, b);   // (last: it starts new boards)

    std::printf("\nwindow: %d passed, %d failed\n", g_passed, g_failed);
    return g_failed ? 1 : 0;
}
}
