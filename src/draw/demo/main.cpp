// zirah-draw-demo: tests for Zirah.Draw without a screen, and the
// screenshot editor on a picture while the Screenshot app is being written.
// Not installed.
//
//   zirah-draw-demo --render DIR          every kind of mark in both styles → DIR/*.png, plus checks
//   zirah-draw-demo --shapes              shape recognition on made-up strokes
//   zirah-draw-demo --make-text DIR       pictures of text, for --ocr
//   zirah-draw-demo --ocr PICTURE [LANG]  read the text in a picture
//   zirah-draw-demo --editor PICTURE [--text] [--marks]
//                                          the editor window (ZIRAH_SNAPSHOT=out.png saves it and quits)
//   zirah-draw-demo --interact PICTURE DIR  the editor driven by synthetic pointer and keys, with checks
#include "drawcanvas.h"
#include "drawdocument.h"
#include "editor/ocr.h"
#include "zirahapp.h"
#include "renderer.h"
#include "shapes.h"

#include <QClipboard>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QGuiApplication>
#include <QPainter>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QRandomGenerator>
#include <QtGui/qpa/qwindowsysteminterface.h>
#include <QTextStream>
#include <QTimer>
#include <QUrl>
#include <cmath>

using namespace ZirahDraw;

namespace
{
QTextStream out(stdout);
int failures = 0;

void check(bool ok, const QString &what)
{
    out << (ok ? "  ok    " : "  FAIL  ") << what << "\n";
    out.flush();
    if (!ok) ++failures;
}

// A made-up screenshot: a Files-like window with text, at 2× like a HiDPI shot
QImage sampleShot(int scale)
{
    const int w = 880, h = 520;
    QImage img(w * scale, h * scale, QImage::Format_RGB32);
    img.fill(QColor("#FFFFFF"));
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(scale, scale);
    p.fillRect(QRectF(0, 0, w, 32), QColor("#FFFFFF"));
    p.fillRect(QRectF(0, 31, w, 1), QColor("#E2E8F0"));
    for (int i = 0; i < 3; ++i) {
        p.setBrush(QColor("#CBD5E1"));
        p.setPen(Qt::NoPen);
        p.drawEllipse(QPointF(16 + i * 18, 16), 5.5, 5.5);
    }
    QFont f("DejaVu Sans");
    f.setPixelSize(12);
    f.setBold(true);
    p.setFont(f);
    p.setPen(QColor("#0F172A"));
    p.drawText(QRectF(0, 0, w, 32), Qt::AlignCenter, "Downloads");
    p.fillRect(QRectF(0, 32, 170, h - 32), QColor("#F1F5F9"));
    f.setBold(false);
    f.setPixelSize(13);
    p.setFont(f);
    const char *side[] = {"Applications", "Home", "Documents", "Downloads", "Pictures", "Trash"};
    for (int i = 0; i < 6; ++i) {
        if (i == 3) {
            p.setBrush(QColor(37, 99, 235, 30));
            p.setPen(Qt::NoPen);
            p.drawRoundedRect(QRectF(8, 42 + i * 32, 154, 30), 6, 6);
        }
        p.setPen(QColor("#0F172A"));
        p.drawText(QRectF(36, 42 + i * 32, 130, 30), Qt::AlignVCenter, side[i]);
    }
    p.setPen(QColor("#475569"));
    p.drawText(QRectF(190, 48, 400, 22), Qt::AlignVCenter, "sam  ›  Home  ›  Downloads");
    const char *files[] = {"Receipts", "Trip photos", "Tunes", "todo.txt"};
    const QColor colours[] = {QColor("#60A5FA"), QColor("#38BDF8"), QColor("#F59E0B"), QColor("#94A3B8")};
    for (int i = 0; i < 4; ++i) {
        const qreal x = 210 + i * 165;
        p.setBrush(colours[i]);
        p.setPen(Qt::NoPen);
        p.drawRoundedRect(QRectF(x + 30, 100, 64, 52), 8, 8);
        p.setPen(QColor("#0F172A"));
        p.drawText(QRectF(x, 158, 124, 22), Qt::AlignCenter, files[i]);
    }
    p.setPen(QColor("#334155"));
    f.setPixelSize(14);
    p.setFont(f);
    p.drawText(QRectF(190, 230, 640, 22), Qt::AlignVCenter, "Card number 4929 1234 5678 9012   expires 08/29");
    p.drawText(QRectF(190, 262, 640, 22), Qt::AlignVCenter, "Password: correct-horse-battery-staple");
    p.drawText(QRectF(190, 300, 640, 22), Qt::AlignVCenter, "The quick brown fox jumps over the lazy dog.");
    p.end();
    return img;
}

QList<Mark> sampleMarks(qreal u)
{
    QList<Mark> list;
    auto add = [&](Kind k, QList<QPointF> pts, QColor c = QColor("#DC2626")) -> Mark & {
        Mark m;
        m.kind = k;
        m.points.clear();
        for (const QPointF &p : pts) m.points << p * u;
        m.color = c;
        m.width = 4 * u;
        m.seed = quint32(list.size() * 7919 + 17);
        list << m;
        return list.last();
    };
    add(Kind::Pixelate, {{190, 228}, {560, 254}});
    add(Kind::Blur, {{190, 260}, {520, 286}});
    add(Kind::Rect, {{4, 136}, {166, 172}});
    add(Kind::Ellipse, {{600, 92}, {740, 190}}).fill = Fill::Semi;
    add(Kind::Arrow, {{578, 104}, {176, 52}, {360, 26}});
    add(Kind::Arrow, {{520, 420}, {700, 360}}, QColor("#2563EB"));
    add(Kind::Line, {{190, 330}, {500, 330}}, QColor("#16A34A"));
    add(Kind::Highlighter, {{300, 311}, {420, 311}}, QColor("#FACC15")).width = 4 * u;
    QList<QPointF> pen;
    for (int i = 0; i <= 40; ++i) pen << QPointF(190 + i * 6, 470 + 18 * std::sin(i / 3.0));
    add(Kind::Pen, pen, QColor("#7C3AED"));
    Mark &st1 = add(Kind::Step, {{648, 80}});
    st1.number = 1;
    st1.fontSize = 28 * u;
    Mark &st2 = add(Kind::Step, {{150, 26}});
    st2.number = 2;
    st2.fontSize = 28 * u;
    Mark &txt = add(Kind::Text, {{520, 380}, {820, 380}});
    txt.text = "Drag Tunes onto Applications to install it";
    txt.fontSize = 20 * u;
    add(Kind::Triangle, {{60, 300}, {120, 400}, {10, 400}}, QColor("#F59E0B")).fill = Fill::Solid;
    add(Kind::Diamond, {{90, 410}, {140, 455}, {90, 500}, {40, 455}}, QColor("#16A34A")).fill = Fill::Semi;
    Mark &rot = add(Kind::Rect, {{230, 390}, {380, 440}}, QColor("#0F172A"));
    rot.rotation = -12;
    Mark &mag = add(Kind::Magnify, {{720, 200}, {840, 320}, {262, 160}});
    mag.width = 3 * u;
    return list;
}

bool blocky(const QImage &img, const QRect &area, int block)
{
    // Inside a pixelated area every block is one colour
    for (int by = area.top(); by + block <= area.bottom(); by += block)
        for (int bx = area.left(); bx + block <= area.right(); bx += block) {
            const QRgb first = img.pixel(bx, by);
            for (int y = by; y < by + block; ++y)
                for (int x = bx; x < bx + block; ++x)
                    if (img.pixel(x, y) != first) return false;
        }
    return true;
}

int render(const QString &dirPath)
{
    QDir().mkpath(dirPath);
    const QDir dir(dirPath);
    out << "Rendering marks\n";
    QImage shot = sampleShot(2);
    // A 2× shot says so with 192 dpi (load() reads it back as unitScale 2)
    shot.setDotsPerMeterX(7559);
    shot.setDotsPerMeterY(7559);
    shot.save(dir.filePath("shot.png"));
    DrawDocument doc;
    check(doc.load(dir.filePath("shot.png")) && doc.unitScale() == 2, "a 192 dpi shot loads as a 2× picture");
    doc.setBackground(shot);
    const QList<Mark> marks = sampleMarks(2);
    for (const Mark &m : marks) doc.add(m);
    check(doc.count() == marks.size(), QString("%1 marks added").arg(doc.count()));
    check(doc.canUndo() && doc.modified(), "adding is undoable and marks the drawing changed");

    QElapsedTimer timer;
    timer.start();
    const QImage normal = doc.renderImage();
    out << "  rendered " << normal.width() << "x" << normal.height() << " in " << timer.elapsed() << " ms\n";
    check(normal.size() == shot.size(), "saved picture is the shot's size");
    check(doc.saveImage(dir.filePath("normal.png")).isEmpty(), "saved normal.png");

    // Blur and pixelate replace the pixels: none of the original stays
    const Mark *pix = nullptr;
    const Mark *blur = nullptr;
    for (const Mark &m : doc.marks()) {
        if (m.kind == Kind::Pixelate) pix = &m;
        if (m.kind == Kind::Blur) blur = &m;
    }
    const QRect pixRect = boxRect(*pix).toAlignedRect();
    const int block = int(std::lround(effectBlock(*pix)));
    QImage reread(dir.filePath("normal.png"));
    check(blocky(reread.convertToFormat(QImage::Format_RGB32), pixRect.adjusted(0, 0, -block, -block), block),
          QString("pixelated area is %1 px blocks in the file").arg(block));
    const QRect blurRect = boxRect(*blur).toAlignedRect();
    int same = 0, total = 0;
    for (int y = blurRect.top(); y < blurRect.bottom(); y += 2)
        for (int x = blurRect.left(); x < blurRect.right(); x += 2) {
            ++total;
            if (reread.pixel(x, y) == shot.pixel(x, y)) ++same;
        }
    // Plain white margins stay white; text pixels must not survive
    int darkKept = 0, dark = 0;
    for (int y = blurRect.top(); y < blurRect.bottom(); ++y)
        for (int x = blurRect.left(); x < blurRect.right(); ++x)
            if (qGray(shot.pixel(x, y)) < 100) {
                ++dark;
                if (qGray(reread.pixel(x, y)) < 100) ++darkKept;
            }
    check(dark > 0 && darkKept == 0, QString("blurred text is gone (%1 dark pixels before, %2 after)").arg(dark).arg(darkKept));

    // JSON round trip draws the same picture
    const QString json = doc.toJson();
    DrawDocument again;
    again.setBackground(shot);
    check(again.fromJson(json), "JSON loads back");
    check(again.marks() == doc.marks(), "JSON keeps every mark exactly");
    check(again.renderImage() == normal, "JSON copy renders the same pixels");
    QFile jf(dir.filePath("drawing.json"));
    if (jf.open(QIODevice::WriteOnly)) jf.write(json.toUtf8());

    // Sketchy: the same marks, hand-drawn; twice the same (seeded)
    doc.beginChange();
    for (Mark m : doc.marks()) {
        m.style = Style::Sketchy;
        if (m.kind == Kind::Rect && m.rotation == 0) m.fill = Fill::Semi;
        doc.replace(m);
    }
    doc.commitChange();
    const QImage sketchy = doc.renderImage();
    check(sketchy == doc.renderImage(), "sketchy style draws the same every time");
    check(sketchy != normal, "sketchy style differs from normal");
    check(doc.saveImage(dir.filePath("sketchy.png")).isEmpty(), "saved sketchy.png");

    // Undo and redo
    doc.undo();
    check(doc.renderImage() == normal, "undo brings the normal style back in one step");
    doc.redo();
    check(doc.renderImage() == sketchy, "redo brings sketchy back");
    const int before = doc.count();
    doc.remove(doc.marks().last().id);
    doc.undo();
    check(doc.count() == before, "undo restores a deleted mark");

    // Crop: the saved file is the crop
    Mark crop;
    crop.kind = Kind::Crop;
    crop.points = {QPointF(360, 0), QPointF(1500, 760)};
    doc.add(crop);
    const QImage cropped = doc.renderImage();
    check(cropped.size() == QSize(1140, 760), QString("crop saves %1x%2").arg(cropped.width()).arg(cropped.height()));
    doc.saveImage(dir.filePath("cropped.jpg"));
    check(QImage(dir.filePath("cropped.jpg")).size() == QSize(1140, 760), "saved cropped.jpg");

    // A whiteboard: no picture, a page
    DrawDocument board;
    board.setPageSize(QSizeF(900, 560));
    board.setHalos(false);
    for (Mark m : sampleMarks(1)) {
        if (isEffectKind(m.kind)) continue;
        m.style = Style::Sketchy;
        if (m.kind == Kind::Rect || m.kind == Kind::Ellipse) m.fill = Fill::Solid;
        board.add(m);
    }
    check(board.saveImage(dir.filePath("whiteboard.png")).isEmpty(), "whiteboard (no picture) saves");
    DrawDocument endless;
    Mark lone;
    lone.kind = Kind::Ellipse;
    lone.points = {QPointF(-300, -200), QPointF(-100, -50)};
    endless.add(lone);
    const QRectF area = endless.exportRect();
    check(area.contains(QRectF(-300, -200, 200, 150)), "an endless board saves around its marks");
    return failures ? 1 : 0;
}

// ---- shapes ----------------------------------------------------------------------------------------

QList<QPointF> jitter(const QList<QPointF> &pts, qreal amount, quint32 seed)
{
    QRandomGenerator rng(seed);
    QList<QPointF> o;
    for (const QPointF &p : pts) o << p + QPointF(rng.bounded(2 * amount) - amount, rng.bounded(2 * amount) - amount);
    return o;
}

QList<QPointF> polyline(const QList<QPointF> &corners, int perSide)
{
    QList<QPointF> o;
    for (int i = 0; i + 1 < corners.size(); ++i)
        for (int k = 0; k < perSide; ++k) o << corners[i] + (corners[i + 1] - corners[i]) * (qreal(k) / perSide);
    o << corners.last();
    return o;
}

QList<QPointF> ellipsePts(QPointF c, qreal rx, qreal ry, qreal turnDeg, qreal sweep = 1.0)
{
    QList<QPointF> o;
    const qreal t = turnDeg * M_PI / 180;
    for (int i = 0; i <= 60 * sweep; ++i) {
        const qreal a = 2 * M_PI * i / 60 - M_PI / 2;
        const QPointF p(rx * std::cos(a), ry * std::sin(a));
        o << c + QPointF(p.x() * std::cos(t) - p.y() * std::sin(t), p.x() * std::sin(t) + p.y() * std::cos(t));
    }
    return o;
}

int shapes()
{
    out << "Shape recognition\n";
    struct Case { QString expect; QList<QPointF> stroke; };
    QList<Case> cases;
    cases << Case{"line", jitter(polyline({{20, 20}, {300, 180}}, 30), 2, 1)};
    cases << Case{"line", jitter(polyline({{20, 100}, {400, 104}}, 40), 1.5, 2)};
    // Arrow: shaft, out to one wing, back to the tip, out to the other
    cases << Case{"arrow", jitter(polyline({{20, 200}, {300, 60}, {255, 60}, {300, 60}, {285, 104}}, 12), 1.5, 3)};
    // Arrow: shaft, then one wing and straight across to the other
    cases << Case{"arrow", jitter(polyline({{40, 40}, {340, 40}, {310, 15}, {310, 66}}, 10), 1.2, 4)};
    // Arrow pointing left and up, wings drawn tip → wing → tip → wing
    cases << Case{"arrow", jitter(polyline({{400, 300}, {120, 120}, {150, 160}, {121, 121}, {165, 125}}, 12), 1.5, 18)};
    {
        // Curved arrow: an arc that ends going down, then the head pointing down
        QList<QPointF> arc;
        for (int i = 0; i <= 40; ++i) {
            const qreal a = M_PI * (1 - i / 40.0);
            arc << QPointF(200 + 150 * std::cos(a), 200 - 90 * std::sin(a));
        }
        const QPointF tip = arc.last();
        arc << polyline({tip, tip + QPointF(-18, -24), tip, tip + QPointF(16, -26)}, 8);
        cases << Case{"arrow", jitter(arc, 1.2, 5)};
    }
    // Head first: the head drawn (wing, tip, wing, tip), then the shaft away from it
    cases << Case{"arrow", jitter(polyline({{270, 42}, {300, 60}, {276, 86}, {300, 60}, {20, 200}}, 12), 1.5, 19)};
    // Head first, one wing: the wing, then the shaft
    cases << Case{"arrow", jitter(polyline({{275, 38}, {300, 60}, {20, 200}}, 16), 1.2, 20)};
    // Lines with little hooks where the pen landed and lifted
    cases << Case{"line", jitter(polyline({{30, 288}, {40, 300}, {500, 322}, {507, 311}}, 30), 1.2, 21)};
    // A short line, a long one with a gentle wave
    cases << Case{"line", jitter(polyline({{10, 10}, {70, 15}}, 12), 1.2, 22)};
    {
        QList<QPointF> wave;
        for (int i = 0; i <= 120; ++i) wave << QPointF(20 + i * 7.5, 300 + 11 * std::sin(i / 120.0 * 3 * M_PI));
        cases << Case{"line", jitter(wave, 1.5, 23)};
    }
    cases << Case{"rectangle", jitter(polyline({{50, 50}, {350, 50}, {350, 200}, {50, 200}, {52, 55}}, 25), 2, 6)};
    {
        QList<QPointF> c{{0, 0}, {260, 0}, {260, 120}, {0, 120}, {2, 4}};
        QList<QPointF> turned;
        const qreal a = 20 * M_PI / 180;
        for (const QPointF &p : c) turned << QPointF(200 + p.x() * std::cos(a) - p.y() * std::sin(a), 100 + p.x() * std::sin(a) + p.y() * std::cos(a));
        cases << Case{"rectangle", jitter(polyline(turned, 25), 1.5, 7)};
    }
    cases << Case{"square", jitter(polyline({{50, 50}, {250, 50}, {250, 250}, {50, 250}, {50, 56}}, 25), 2, 8)};
    cases << Case{"circle", jitter(ellipsePts({200, 200}, 100, 98, 0, 1.03), 2.5, 9)};
    cases << Case{"ellipse", jitter(ellipsePts({200, 200}, 160, 80, 0, 1.0), 2.5, 10)};
    cases << Case{"ellipse", jitter(ellipsePts({200, 200}, 160, 70, 30, 1.02), 2, 11)};
    cases << Case{"triangle", jitter(polyline({{200, 40}, {340, 260}, {60, 260}, {198, 46}}, 30), 2, 12)};
    cases << Case{"diamond", jitter(polyline({{200, 40}, {320, 160}, {200, 280}, {80, 160}, {198, 46}}, 25), 2, 13)};
    {
        // Scribbles and other strokes stay freehand
        QRandomGenerator rng(14);
        QList<QPointF> walk{{200, 200}};
        for (int i = 0; i < 80; ++i) walk << walk.last() + QPointF(rng.bounded(40.0) - 20, rng.bounded(40.0) - 20);
        cases << Case{"", walk};
    }
    cases << Case{"", jitter(polyline({{20, 120}, {80, 180}, {220, 20}}, 25), 1, 15)};                // a tick
    cases << Case{"", jitter(polyline({{40, 20}, {40, 240}, {200, 240}}, 25), 1, 16)};               // an L
    cases << Case{"", jitter(polyline({{20, 100}, {80, 20}, {140, 100}, {200, 20}, {260, 100}}, 15), 1, 17)};   // zigzag
    {
        QList<QPointF> spiral;
        for (int i = 0; i < 120; ++i) spiral << QPointF(200 + (20 + i) * std::cos(i / 8.0), 200 + (20 + i) * std::sin(i / 8.0));
        cases << Case{"", spiral};
    }

    for (const Case &c : cases) {
        const Shapes::Result r = Shapes::recognize(c.stroke);
        const QString got = r.recognized ? r.name : QString();
        QString detail;
        if (r.recognized) {
            QStringList pts;
            for (const QPointF &p : r.points) pts << QString("(%1,%2)").arg(p.x(), 0, 'f', 0).arg(p.y(), 0, 'f', 0);
            detail = " " + pts.join(" ") + (r.rotation != 0 ? QString(" turned %1°").arg(r.rotation, 0, 'f', 1) : QString());
        }
        check(got == c.expect, QString("%1 → %2%3").arg(c.expect.isEmpty() ? "freehand" : c.expect,
                                                         got.isEmpty() ? "freehand" : got, detail));
    }
    return failures ? 1 : 0;
}

// ---- OCR ---------------------------------------------------------------------------------------------

int makeText(const QString &dirPath)
{
    QDir().mkpath(dirPath);
    const QDir dir(dirPath);
    // A terminal (light on dark) and a settings page (dark on light), at screen sizes
    QImage term(880, 240, QImage::Format_RGB32);
    term.fill(QColor("#0B1220"));
    QPainter p(&term);
    QFont mono("JetBrains Mono");
    mono.setPixelSize(15);
    p.setFont(mono);
    const QStringList lines{"sam@laptop:~$ ping -c 2 printer.local", "ping: printer.local: Name or service not known",
                            "sam@laptop:~$ ip -brief address", "lo               UNKNOWN        127.0.0.1/8",
                            "wlan0            UP             192.168.1.37/24", "sam@laptop:~$"};
    for (int i = 0; i < lines.size(); ++i) {
        p.setPen(QColor(i % 2 == 0 ? "#4ADE80" : "#E2E8F0"));
        p.drawText(24, 40 + i * 28, lines[i]);
    }
    p.end();
    term.save(dir.filePath("terminal.png"));

    QImage page(700, 300, QImage::Format_RGB32);
    page.fill(Qt::white);
    QPainter q(&page);
    QFont sans("DejaVu Sans");
    sans.setPixelSize(13);
    q.setFont(sans);
    q.setPen(QColor("#0F172A"));
    const QStringList rows{"Home · connected", "IP address        192.168.1.37", "Router            192.168.1.1",
                           "DNS               9.9.9.9", "Security          WPA3 Personal"};
    for (int i = 0; i < rows.size(); ++i) q.drawText(20, 34 + i * 34, rows[i]);
    q.end();
    page.save(dir.filePath("settings.png"));
    out << "Wrote " << dir.filePath("terminal.png") << " and " << dir.filePath("settings.png") << "\n";
    return 0;
}

int ocr(const QString &path, const QString &lang)
{
    out << "Reading " << path << " (" << lang << "); installed: " << Ocr::languages().join(", ") << "\n";
    QImage img(path);
    if (img.isNull()) {
        out << "  can't read the picture\n";
        return 1;
    }
    // Through the threaded API, as the editor uses it
    Ocr reader;
    QVariantList result;
    QString error;
    bool finished = false;
    QObject::connect(&reader, &Ocr::done, [&](const QVariantList &lines) { result = lines; finished = true; });
    QObject::connect(&reader, &Ocr::failed, [&](const QString &e) { error = e; finished = true; });
    QElapsedTimer timer;
    timer.start();
    reader.recognize(img, lang);
    while (!finished && timer.elapsed() < 60000) QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    if (!error.isEmpty() || !finished) {
        out << "  failed: " << (finished ? error : QStringLiteral("timed out")) << "\n";
        return 1;
    }
    out << "  " << result.size() << " lines in " << timer.elapsed() << " ms\n";
    for (const QVariant &v : result) {
        const QVariantMap l = v.toMap();
        out << QString("  [%1,%2 %3x%4] conf %5  %6\n")
                   .arg(l["x"].toDouble(), 0, 'f', 0).arg(l["y"].toDouble(), 0, 'f', 0)
                   .arg(l["w"].toDouble(), 0, 'f', 0).arg(l["h"].toDouble(), 0, 'f', 0)
                   .arg(l["conf"].toDouble(), 0, 'f', 0).arg(l["text"].toString());
    }
    return result.isEmpty() ? 1 : 0;
}

// ---- the editor, driven with synthetic pointer and keys --------------------------------------------

using Sync = QWindowSystemInterface::SynchronousDelivery;

void wait(int ms)
{
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
}

int interact(QQuickWindow *win, const QString &dirPath)
{
    out << "Editor, by pointer and keys\n";
    wait(800);
    auto *canvas = win->findChild<DrawCanvas *>();
    if (!canvas) {
        out << "  no canvas\n";
        return 1;
    }
    DrawDocument *doc = canvas->document();
    auto at = [&](qreal x, qreal y) { return canvas->mapToScene(canvas->mapFromDocument(x, y)); };
    auto mouse = [&](QPointF p, Qt::MouseButtons state, Qt::MouseButton button, QEvent::Type type, Qt::KeyboardModifiers mods = Qt::NoModifier) {
        QWindowSystemInterface::handleMouseEvent<Sync>(win, p, win->mapToGlobal(p), state, button, type, mods);
    };
    auto drag = [&](QPointF a, QPointF b, int steps = 12, Qt::KeyboardModifiers mods = Qt::NoModifier) {
        mouse(a, Qt::NoButton, Qt::NoButton, QEvent::MouseMove, mods);
        mouse(a, Qt::LeftButton, Qt::LeftButton, QEvent::MouseButtonPress, mods);
        for (int i = 1; i <= steps; ++i) mouse(a + (b - a) * (qreal(i) / steps), Qt::LeftButton, Qt::NoButton, QEvent::MouseMove, mods);
        mouse(b, Qt::NoButton, Qt::LeftButton, QEvent::MouseButtonRelease, mods);
    };
    auto stroke = [&](const QList<QPointF> &pts) {
        mouse(pts[0], Qt::LeftButton, Qt::LeftButton, QEvent::MouseButtonPress);
        for (const QPointF &p : pts) mouse(p, Qt::LeftButton, Qt::NoButton, QEvent::MouseMove);
        mouse(pts.last(), Qt::NoButton, Qt::LeftButton, QEvent::MouseButtonRelease);
    };
    auto click = [&](QPointF p) { drag(p, p, 1); };
    auto key = [&](const QString &seq) {
        const QKeyCombination combo = QKeySequence(seq)[0];
        QString text;
        if (combo.keyboardModifiers() == Qt::NoModifier || combo.keyboardModifiers() == Qt::ShiftModifier) {
            const int k = int(combo.key());
            if (k >= Qt::Key_A && k <= Qt::Key_Z) text = QChar(k).toLower();
        }
        QWindowSystemInterface::handleKeyEvent<Sync>(win, QEvent::KeyPress, int(combo.key()), combo.keyboardModifiers(), text);
        QWindowSystemInterface::handleKeyEvent<Sync>(win, QEvent::KeyRelease, int(combo.key()), combo.keyboardModifiers(), text);
    };
    auto type = [&](const QString &s) {
        for (const QChar ch : s) {
            QWindowSystemInterface::handleKeyEvent<Sync>(win, QEvent::KeyPress, 0, Qt::NoModifier, QString(ch));
            QWindowSystemInterface::handleKeyEvent<Sync>(win, QEvent::KeyRelease, 0, Qt::NoModifier, QString(ch));
        }
    };
    auto last = [&]() -> const Mark & { return doc->marks().last(); };
    auto near = [](QPointF a, QPointF b) { return std::hypot(a.x() - b.x(), a.y() - b.y()) < 6; };

    canvas->setTool("rect");
    drag(at(200, 300), at(700, 600));
    check(doc->count() == 1 && last().kind == Kind::Rect && near(boxRect(last()).topLeft(), {200, 300}) && near(boxRect(last()).bottomRight(), {700, 600}),
          "drag with Box draws a box where the pointer went");
    const int rectId = last().id;
    check(canvas->selectedId() == rectId, "the new box is selected");

    canvas->setTool("arrow");
    drag(at(900, 800), at(1400, 500));
    check(doc->count() == 2 && last().kind == Kind::Arrow, "drag with Arrow draws an arrow");
    const int arrowId = last().id;

    canvas->setTool("pen");
    QList<QPointF> circle;
    for (int i = 0; i <= 44; ++i) circle << at(1300 + 140 * std::cos(i * 2 * M_PI / 40), 300 + 140 * std::sin(i * 2 * M_PI / 40));
    stroke(circle);
    check(last().kind == Kind::Ellipse, QString("a pen circle becomes a %1").arg(kindName(last().kind)));
    key("Ctrl+Z");
    check(last().kind == Kind::Pen, "undo gives the freehand stroke back");
    key("Ctrl+Shift+Z");
    check(last().kind == Kind::Ellipse, "redo makes it the shape again");

    canvas->setTool("text");
    click(at(300, 850));
    check(canvas->editingText(), "a click with Text starts typing");
    type("Hello");
    key("Escape");
    check(!canvas->editingText() && last().kind == Kind::Text && last().text == "Hello", QString("typed text is kept (“%1”)").arg(last().text));
    const int count = doc->count();
    key("Ctrl+Z");
    check(doc->count() == count - 1, "one undo takes the whole text away");
    key("Ctrl+Shift+Z");

    canvas->setTool("select");
    const QRectF textBox = rawBounds(last());
    wait(600);
    click(at(textBox.right() - 4, textBox.center().y()));
    click(at(textBox.right() - 4, textBox.center().y()));
    check(canvas->editingText(), "a double click on text edits it");
    type("!");
    key("Escape");
    check(last().text == "Hello!", QString("typing goes on at the end (“%1”)").arg(last().text));
    wait(600);

    click(at(200, 360));
    check(canvas->selectedId() == rectId, "clicking the box's edge selects it");
    wait(600);   // (not a double click)
    drag(at(200, 360), at(260, 400));
    const Mark *box = doc->find(rectId);
    check(near(boxRect(*box).topLeft(), {260, 340}), "dragging moves it");
    drag(at(760, 640), at(860, 700));
    box = doc->find(rectId);
    check(near(boxRect(*box).bottomRight(), {860, 700}) && near(boxRect(*box).topLeft(), {260, 340}), "its corner handle resizes it");
    const QPointF rotateHandle = at(560, 340 - 26 / canvas->zoom());
    drag(rotateHandle, at(900, 340), 16);
    box = doc->find(rectId);
    check(box->rotation > 20, QString("its turn handle turns it (%1°)").arg(box->rotation, 0, 'f', 0));
    key("Ctrl+Z");
    check(doc->find(rectId)->rotation == 0, "undo turns it back");
    key("Delete");
    check(!doc->find(rectId), "Delete removes it");
    key("Ctrl+Z");
    check(doc->find(rectId), "undo brings it back");

    canvas->setTool("step");
    click(at(1500, 800));
    click(at(1620, 860));
    check(last().kind == Kind::Step && last().number == 2, "numbered steps count up");

    canvas->setTool("pixelate");
    drag(at(380, 440), at(1100, 520));
    check(doc->marks().first().kind == Kind::Pixelate, "pixelate goes under the other marks");
    check(canvas->selectedKind() == "pixelate", "and is selected (the editor shows what saving does)");
    const int before = doc->count();
    key("Ctrl+D");
    check(doc->count() == before + 1, "Ctrl+D duplicates");

    canvas->setTool("select");
    click(at(1150, 650));
    check(canvas->selectedId() == arrowId, "clicking the arrow selects it");
    canvas->setColor(QColor("#2563EB"));
    check(doc->find(arrowId)->color == QColor("#2563EB"), "a colour picked applies to the selected mark");
    key("Ctrl+Z");
    check(doc->find(arrowId)->color == QColor("#DC2626"), "and undoes in one step");
    drag(at(1150, 650), at(1150, 650) + QPointF(0, 0), 1);
    // The arrow's middle handle bends it
    canvas->selectMark(arrowId);
    drag(at(1150, 650), at(1250, 760));
    check(arrowCurved(*doc->find(arrowId)), "the middle handle curves the arrow");

    key("Escape");
    key("A");
    check(canvas->tool() == "arrow", QString("the A key picks Arrow (%1)").arg(canvas->tool()));
    key("V");

    canvas->setTool("crop");
    drag(at(100, 100), at(1600, 950));
    check(doc->hasCrop() && doc->renderImage().size() == QSize(1500, 850), "crop sets what's saved");
    canvas->setTool("select");

    wait(300);
    const QDir dir(dirPath);
    win->grabWindow().save(dir.filePath("interact.png"));
    doc->saveImage(dir.filePath("interact-saved.png"));
    out << "  marks: " << doc->count() << ", saved " << dir.filePath("interact.png") << "\n";
    return failures ? 1 : 0;
}

// Copy text: click a line, drag across lines, select all and copy
int interactText(QQuickWindow *win, const QString &dirPath)
{
    out << "Copy text, by pointer and keys\n";
    QElapsedTimer t;
    t.start();
    while (!win->property("ocrDone").toBool() && t.elapsed() < 90000) wait(100);
    const QVariantList lines = win->property("ocrLines").toList();
    check(lines.size() >= 5, QString("the text was read (%1 lines in %2 ms)").arg(lines.size()).arg(t.elapsed()));
    if (lines.size() < 5) return 1;
    auto *canvas = win->findChild<DrawCanvas *>();
    auto middle = [&](int i) {
        const QVariantMap l = lines[i].toMap();
        return canvas->mapToScene(canvas->mapFromDocument(l["x"].toDouble() + l["w"].toDouble() / 2, l["y"].toDouble() + l["h"].toDouble() / 2));
    };
    auto mouse = [&](QPointF p, Qt::MouseButtons state, Qt::MouseButton button, QEvent::Type type) {
        QWindowSystemInterface::handleMouseEvent<Sync>(win, p, win->mapToGlobal(p), state, button, type);
    };
    auto drag = [&](QPointF a, QPointF b) {
        mouse(a, Qt::NoButton, Qt::NoButton, QEvent::MouseMove);
        mouse(a, Qt::LeftButton, Qt::LeftButton, QEvent::MouseButtonPress);
        for (int i = 1; i <= 8; ++i) mouse(a + (b - a) * (i / 8.0), Qt::LeftButton, Qt::NoButton, QEvent::MouseMove);
        mouse(b, Qt::NoButton, Qt::LeftButton, QEvent::MouseButtonRelease);
    };
    auto key = [&](const QString &seq) {
        const QKeyCombination combo = QKeySequence(seq)[0];
        QWindowSystemInterface::handleKeyEvent<Sync>(win, QEvent::KeyPress, int(combo.key()), combo.keyboardModifiers(), QString());
        QWindowSystemInterface::handleKeyEvent<Sync>(win, QEvent::KeyRelease, int(combo.key()), combo.keyboardModifiers(), QString());
    };
    auto clip = [] { return QGuiApplication::clipboard()->text(); };
    auto text = [&](int i) { return lines[i].toMap()["text"].toString(); };

    drag(middle(3), middle(3));
    check(clip() == text(3) && win->property("copiedNote").toString() == "Copied 1 line",
          QString("a click on a line copies it (“%1”)").arg(clip()));
    wait(600);
    drag(middle(0), middle(2));
    check(clip() == QStringList{text(0), text(1), text(2)}.join('\n') && win->property("copiedNote").toString() == "Copied 3 lines",
          "a drag across three lines copies them");
    key("Ctrl+A");
    key("Ctrl+C");
    check(clip().count('\n') == lines.size() - 1, "Ctrl+A, Ctrl+C copies every line");
    wait(300);
    win->grabWindow().save(QDir(dirPath).filePath("interact-text.png"));
    return failures ? 1 : 0;
}

// The app's object, as the editor expects it: prints what it's asked
class StubApp : public QObject
{
    Q_OBJECT
  public:
    Q_INVOKABLE void pin(const QString &path) { out << "pin " << path << "\n"; out.flush(); }
    Q_INVOKABLE void showInFiles(const QString &path) { out << "showInFiles " << path << "\n"; out.flush(); }
    Q_INVOKABLE void sendByMail(const QString &path) { out << "sendByMail " << path << "\n"; out.flush(); }
};
}

int main(int argc, char *argv[])
{
    QStringList args;
    for (int i = 1; i < argc; ++i) args << QString::fromLocal8Bit(argv[i]);
    const QString mode = args.value(0);
    const bool windowed = mode == "--editor" || mode == "--interact";
    if (!windowed && qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
    if (windowed) zirah::prepareRendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName("zirah-draw-demo");
    app.setOrganizationName("Zirah");

    if (mode == "--render") return render(args.value(1, "draw-demo-out"));
    if (mode == "--shapes") return shapes();
    if (mode == "--make-text") return makeText(args.value(1, "draw-demo-out"));
    if (mode == "--ocr") return ocr(args.value(1), args.value(2, "eng"));
    if (windowed) {
        app.setDesktopFileName("org.zirah.Screenshot");
        QQmlApplicationEngine engine;
        zirah::registerAppTypes(engine);
        StubApp stub;
        engine.rootContext()->setContextProperty("ScreenshotApp", &stub);
        engine.setInitialProperties({{"source", QFileInfo(args.value(1)).absoluteFilePath()},
                                     {"startMode", args.contains("--text") ? "text" : "markup"},
                                     {"sampleMarks", args.contains("--marks")}});
        engine.loadFromModule("Zirah.DrawDemo", "Editor");
        if (engine.rootObjects().isEmpty()) return 1;
        auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        if (mode == "--interact") return args.contains("--text") ? interactText(win, args.value(2, "draw-demo-out"))
                                                                 : interact(win, args.value(2, "draw-demo-out"));
        // --select KIND: select the first mark of a kind (to see its handles and chips)
        const int sel = args.indexOf("--select");
        if (sel > 0 && win) {
            const QString kind = args.value(sel + 1);
            QTimer::singleShot(400, win, [win, kind] {
                if (auto *canvas = win->findChild<DrawCanvas *>())
                    for (const Mark &m : canvas->document()->marks())
                        if (kindName(m.kind) == kind) { canvas->selectMark(m.id); break; }
            });
        }
        zirah::snapshotIfAsked();
        return app.exec();
    }
    out << "zirah-draw-demo --render DIR | --shapes | --make-text DIR | --ocr PICTURE [LANG] | --editor PICTURE [--text] [--marks]\n";
    return 2;
}

#include "main.moc"
