#include "export.h"

#include "board.h"

#include <QBuffer>
#include <QFile>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QSaveFile>
#include <QSvgGenerator>
#include <QtEndian>
#include <cmath>

namespace Wb::Export
{
namespace
{
constexpr qreal kMargin = 24;

QSet<int> onlyFor(const Board &board, const Options &o)
{
    if (o.what == "selection") return QSet<int>(o.selection.begin(), o.selection.end());
    Q_UNUSED(board);
    return {};
}

quint32 crc32(const QByteArray &data)
{
    static quint32 table[256];
    static bool ready = false;
    if (!ready) {
        for (quint32 n = 0; n < 256; ++n) {
            quint32 c = n;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[n] = c;
        }
        ready = true;
    }
    quint32 c = 0xFFFFFFFFu;
    for (char ch : data) c = table[(c ^ quint8(ch)) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

// One picture or PDF page: a part of one page of the board, or just some of it
struct Piece {
    QRectF area;
    QSet<int> only;             // empty: all on the page
    int page = Board::kHere;
    int frame = 0;              // a frame's slide: its outline not drawn
};

Piece frameOn(const Board &board, int frame)
{
    const Element *f = board.find(frame);
    return {f ? f->box : QRectF(), {}, f ? board.pageOf(*f) : Board::kHere, frame};
}

Piece wholePage(const Board &board, int page)
{
    QRectF r = board.contentBounds({}, page);
    if (r.isNull()) r = QRectF(0, 0, 320, 200);
    return {r.adjusted(-kMargin, -kMargin, kMargin, kMargin), {}, page, 0};
}

// Draws `area` of the board at `scale` onto any paint device
void draw(QPainter &p, const Board &board, const Options &o, const QRectF &area, qreal scale, const QSet<int> &only, bool chrome,
          int page = Board::kHere, int hide = 0)
{
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    if (!o.transparent) p.fillRect(QRectF(0, 0, area.width() * scale, area.height() * scale), Renderer::paperColour(o.dark));
    p.scale(scale, scale);
    p.translate(-area.topLeft());
    p.setClipRect(area);
    Look look = o.look;
    look.darkPaper = o.dark;
    look.exporting = true;
    look.frameChrome = chrome;
    look.only = only;
    look.page = page;
    look.visible = QRectF();
    look.faded.clear();
    look.hidden.clear();
    if (hide) look.hidden.insert(hide);
    look.hideTextOf = 0;
    look.zoom = 1;
    Renderer r;
    r.paint(&p, board, look);
}

void draw(QPainter &p, const Board &board, const Options &o, const Piece &piece, qreal scale, bool chrome)
{
    draw(p, board, o, piece.area, scale, piece.only, chrome, piece.page, piece.frame);
}

// What a PDF's pages are: frames, every page of the board, or one picture's worth
QList<Piece> pieces(const Board &board, const Options &o)
{
    QList<Piece> out;
    if (o.what == "frames")
        for (int f : board.slides()) out << frameOn(board, f);
    if (o.what == "pages")
        for (int key : board.pageKeys()) out << wholePage(board, key);
    if (out.isEmpty()) out << Piece{area(board, o), onlyFor(board, o), Board::kHere, 0};
    return out;
}
}

QRectF area(const Board &board, const Options &o)
{
    if (o.what == "frames") {
        const QList<int> slides = board.slides();
        if (!slides.isEmpty()) return board.find(slides.first())->box;
    }
    if (o.what == "pages") return wholePage(board, board.pageKeys().first()).area;
    QRectF r = board.contentBounds(onlyFor(board, o));
    if (r.isNull()) r = QRectF(0, 0, 320, 200);
    return r.adjusted(-kMargin, -kMargin, kMargin, kMargin);
}

QSize pixelSize(const Board &board, const Options &o)
{
    const QRectF a = area(board, o);
    const qreal s = o.format == "png" ? o.scale : 1;
    return QSize(int(std::ceil(a.width() * s)), int(std::ceil(a.height() * s)));
}

QImage render(const Board &board, const Options &o, qreal scale)
{
    const QRectF a = area(board, o);
    const QSize size(int(std::ceil(a.width() * scale)), int(std::ceil(a.height() * scale)));
    if (size.isEmpty() || qint64(size.width()) * size.height() > 250LL * 1000 * 1000) return {};
    QImage img(size, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    // A preview of a PDF's pages shows its first
    const Piece first = pieces(board, o).first();
    draw(p, board, o, a, scale, first.only, o.what != "frames", first.page, first.frame);
    p.end();
    return img;
}

QByteArray withBoard(const QByteArray &png, const QByteArray &boardJson)
{
    // A tEXt chunk ("zirah-board", then the board compressed and in base64), before IEND
    const qsizetype iend = png.lastIndexOf("IEND");
    if (iend < 8) return png;
    QByteArray body = Board::pngKey().toLatin1() + '\0' + qCompress(boardJson, 9).toBase64();
    QByteArray chunk;
    quint8 len[4];
    qToBigEndian<quint32>(quint32(body.size()), len);
    chunk.append(reinterpret_cast<const char *>(len), 4);
    const QByteArray typed = QByteArray("tEXt") + body;
    chunk.append(typed);
    quint8 crc[4];
    qToBigEndian<quint32>(crc32(typed), crc);
    chunk.append(reinterpret_cast<const char *>(crc), 4);
    QByteArray out = png;
    out.insert(iend - 4, chunk);
    return out;
}

QString write(const Board &board, const Options &o, const QString &path)
{
    if (o.format == "png") {
        const QImage img = render(board, o, o.scale);
        if (img.isNull()) return QObject::tr("The picture would be too big. Try a smaller size.");
        QByteArray data;
        QBuffer buffer(&data);
        buffer.open(QIODevice::WriteOnly);
        QImage out = img;
        out.setDotsPerMeterX(int(std::lround(3780 * o.scale)));
        out.setDotsPerMeterY(int(std::lround(3780 * o.scale)));
        if (!out.save(&buffer, "PNG")) return QObject::tr("The picture couldn't be made.");
        buffer.close();
        if (o.embed) {
            QSet<int> only;
            if (o.what == "selection") only = QSet<int>(o.selection.begin(), o.selection.end());
            data = withBoard(data, board.toJson(only));
        }
        QSaveFile f(path);
        if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.commit()) return f.errorString();
        return {};
    }
    if (o.format == "svg") {
        const QRectF a = area(board, o);
        QBuffer buffer;
        buffer.open(QIODevice::WriteOnly);
        QSvgGenerator gen;
        gen.setOutputDevice(&buffer);
        gen.setSize(QSize(int(std::ceil(a.width())), int(std::ceil(a.height()))));
        gen.setViewBox(QRectF(0, 0, a.width(), a.height()));
        gen.setTitle(board.name());
        gen.setDescription(QStringLiteral("Zirah Whiteboard"));
        gen.setResolution(96);
        QPainter p(&gen);
        draw(p, board, o, a, 1, onlyFor(board, o), true);
        p.end();
        QSaveFile f(path);
        if (!f.open(QIODevice::WriteOnly) || f.write(buffer.data()) < 0 || !f.commit()) return f.errorString();
        return {};
    }
    if (o.format == "pdf") {
        // One page per frame (in slide order) or per page of the board, or one for this page or the selection
        const QList<Piece> pages = pieces(board, o);
        QPdfWriter pdf(path);
        pdf.setResolution(96);
        pdf.setTitle(board.name());
        pdf.setCreator(QStringLiteral("Zirah Whiteboard"));
        auto pageFor = [](const QRectF &r) { return QPageSize(QSizeF(r.width() * 0.75, r.height() * 0.75), QPageSize::Point, QString(), QPageSize::ExactMatch); };
        pdf.setPageMargins(QMarginsF(0, 0, 0, 0));
        pdf.setPageSize(pageFor(pages.first().area));
        QPainter p;
        if (!p.begin(&pdf)) return QObject::tr("The PDF couldn't be written.");
        for (int i = 0; i < pages.size(); ++i) {
            if (i > 0) {
                pdf.setPageSize(pageFor(pages[i].area));
                pdf.newPage();
            }
            p.save();
            draw(p, board, o, pages[i], 1, o.what != "frames");
            p.restore();
        }
        p.end();
        if (!QFile::exists(path)) return QObject::tr("The PDF couldn't be written.");
        return {};
    }
    return QObject::tr("Unknown format");
}

QString writePrint(const Board &board, const Options &o, const QString &path, const QPageLayout &paper)
{
    // As Present shows it: each page's frames, or the page itself
    QList<Piece> pages;
    for (const Board::Slide &s : board.presentation()) pages << (s.frame ? frameOn(board, s.frame) : wholePage(board, s.page));
    QPdfWriter pdf(path);
    pdf.setResolution(300);
    pdf.setTitle(board.name());
    pdf.setCreator(QStringLiteral("Zirah Whiteboard"));
    pdf.setPageLayout(paper);
    QPainter p;
    if (!p.begin(&pdf)) return QObject::tr("The pages couldn't be made.");
    // Paper is white: the board printed as on light paper, whatever the screen shows
    Options light = o;
    light.dark = false;
    light.transparent = true;
    const QRectF room(0, 0, pdf.width(), pdf.height());   // inside the margins
    for (int i = 0; i < pages.size(); ++i) {
        if (i > 0) pdf.newPage();
        const QRectF a = pages[i].area;
        if (!(a.width() > 0 && a.height() > 0)) continue;
        const qreal scale = qMin(room.width() / a.width(), room.height() / a.height());
        p.save();
        p.translate((room.width() - a.width() * scale) / 2, (room.height() - a.height() * scale) / 2);
        draw(p, board, light, pages[i], scale, false);
        p.restore();
    }
    p.end();
    return QFile::exists(path) ? QString() : QObject::tr("The pages couldn't be made.");
}
}
