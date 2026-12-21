#pragma once
// Draws a drawing with QPainter. The on-screen canvas and the saved file use
// this same code, so what is saved is what was on screen. Blur and pixelate
// are worked out from the picture's own pixels and drawn over them; in a
// saved file those pixels are replaced, so what was under them is gone.
#include "mark.h"

#include <QHash>
#include <QImage>

class QPainter;

namespace ZirahDraw
{
// What there is to draw
struct Scene {
    QImage background;              // the picture being marked up (null for a whiteboard), device pixel ratio 1
    QSizeF pageSize;                // without a picture: the page; empty = no edges (an endless board)
    QColor pageColor = Qt::white;
    QList<Mark> marks;              // bottom to top
    bool halos = true;              // a light edge around lines and text, so they read on any picture
};

class Renderer
{
  public:
    struct Options {
        bool exporting = false;     // the saved file: no crop shading
        bool drawPage = true;       // the canvas draws its own scaled copy of the picture
        QRectF visible;             // the part on screen, in document pixels (spotlight's shade on an endless board)
        int hiddenId = -1;          // a mark left out (none by default)
    };

    void paint(QPainter *p, const Scene &scene, const Options &options);
    void paintMark(QPainter *p, const Scene &scene, const Mark &mark, const Options &options);
    void clearCache() { m_patches.clear(); }
    void forget(int id) { m_patches.remove(id); }

    // The picture's area (or page's, or the marks' on an endless board)
    static QRectF sceneBounds(const Scene &scene);
    // What a saved file covers: the crop if there is one
    static QRectF exportArea(const Scene &scene);
    // The saved file's pixels
    static QImage exportImage(const Scene &scene, QString *error = nullptr);

    static QColor haloColor(const QColor &ink);
    static bool isLight(const QColor &c);

  private:
    struct Patch { QRect rect; int block = 0; Kind kind = Kind::Blur; qint64 key = 0; QImage image; };
    const QImage &patch(const Scene &scene, const Mark &mark, QRect *where);
    void paintSpotlights(QPainter *p, const Scene &scene, const Options &o);
    void paintMagnify(QPainter *p, const Scene &scene, const Mark &m);
    QHash<int, Patch> m_patches;
};

// The pixel effects themselves (also used by tests)
QImage pixelated(const QImage &source, int block);
QImage blurred(const QImage &source, int strength);
}
