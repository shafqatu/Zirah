// fuzz-whiteboard-board: a board file (.fxboard) someone sent, or a PNG that
// carries one, opened in Zirah Whiteboard. The bytes go to the real loading
// code (src/whiteboard/board.cpp): Board::boardInPng for a PNG (written to a
// file first, as it reads one), then Board::fromJson, which reads every
// element (element.cpp, Wb::fromJson) and joins the arrows (refresh, wire
// jumps). Then what the window does next with it, through Board's own API:
// a page thumbnail drawn by the Renderer (render.cpp, as BoardThumb::paint),
// pages, frames and Present's slides, saved again and read back, pasted
// into a board (copy and paste from another app), undone and redone, and a
// mind map's idea renamed and a new one added (both lay the mind map out
// again, as canvasedit.cpp does).
#include "board.h"
#include "render.h"

#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>

#include <cstdio>
#include <cstdlib>
#include <unistd.h>

namespace
{
QString g_png;   // the PNG's file (one per process)

void thumbnail(const Wb::Board &board, int page)
{
    // BoardThumb::paint, at a page thumbnail's size
    QImage image(160, 112, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF room = QRectF(0, 0, 160, 112).adjusted(6, 6, -6, -6);
    Wb::Look look;
    look.page = page;
    const QRectF area = board.contentBounds({}, page);
    if (area.isNull() || area.isEmpty()) return;
    const qreal z = std::min(room.width() / area.width(), room.height() / area.height());
    p.setClipRect(room);
    p.translate(room.center());
    p.scale(z, z);
    p.translate(-area.center());
    look.zoom = z;
    Wb::Renderer r;
    r.paint(&p, board, look);
}
}   // namespace

extern "C" int LLVMFuzzerInitialize(int *argc, char ***argv)
{
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
    static QGuiApplication app(*argc, *argv);
    g_png = QDir::tempPath() + QStringLiteral("/fuzz-whiteboard-%1.png").arg(::getpid());
    std::atexit([] { QFile::remove(g_png); });
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    QByteArray json(reinterpret_cast<const char *>(data), qsizetype(size));
    if (json.startsWith(QByteArrayLiteral("\x89PNG\r\n\x1a\n"))) {
        QFile f(g_png);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(json) != json.size()) return 0;
        f.close();
        json = Wb::Board::boardInPng(g_png);
        if (json.isEmpty()) return 0;
    }
    Wb::Board board;
    QString warning;
    if (!board.fromJson(json, &warning)) return 0;

    // The window: its pages, frames and slides, and each page's thumbnail
    (void)board.pages();
    (void)board.frames();
    (void)board.presentation();
    const QList<int> keys = board.pageKeys();
    for (int i = 0; i < keys.size() && i < 4; ++i) {
        board.setPage(keys[i]);
        (void)board.slidesOn();
        if (board.count() <= 400) thumbnail(board, keys[i]);
    }
    if (!keys.isEmpty()) board.setPage(keys.first());

    // Saved again, it reads back with the same elements
    const QByteArray saved = board.toJson();
    {
        Wb::Board again;
        QString w;
        if (!again.fromJson(saved, &w) || again.count() != board.count()) {
            std::fprintf(stderr, "==fuzz== a board saved again doesn't read back (%d elements, then %d)\n", board.count(), again.count());
            std::abort();
        }
    }

    // A mind map's ideas: renamed (canvasedit.cpp, the end of an edit) and one added
    int mind = 0;
    for (const Wb::Element &e : QList<Wb::Element>(board.elements())) {
        if (!e.parent || mind >= 6) continue;
        ++mind;
        (void)board.mindRoot(e.id);
        (void)board.mindLevel(e.id);
        (void)board.descendants(e.id);
        board.begin();
        if (Wb::Element *x = board.edit(e.id)) x->text = QStringLiteral("Idea");
        board.layoutMind(e.id);
        board.commit();
        // addMindIdea(): a new idea under this one
        Wb::Element n;
        n.type = Wb::Type::Rect;
        n.parent = e.id;
        n.box = QRectF(0, 0, 160, 34);
        board.begin();
        const int id = board.add(n);
        board.layoutMind(id);
        board.commit();
    }

    // Pasted into a board (the same bytes on the clipboard), then undone and redone
    board.paste(json, QPointF(24, 24));
    board.undo();
    board.redo();
    board.undo();
    return 0;
}
