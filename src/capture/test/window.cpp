// zirah-capture-window: a plain window (or layer surface) in known colours,
// for testing captures: the fill colour, a white square at the top left and a
// black square at the bottom right, so a capture shows whether rows and
// colour channels came out the right way round. Not installed.
//
//   zirah-capture-window [--app-id ID] [--color #rrggbb|#aarrggbb] [--size WxH]
//                         [--layer NAMESPACE --pos X,Y] [--seconds N]
#include <LayerShellQt/Shell>
#include <LayerShellQt/Window>
#include <QGuiApplication>
#include <QPainter>
#include <QRasterWindow>
#include <QTimer>
#include <QWheelEvent>
#include <cstdio>

namespace {
class Window : public QRasterWindow
{
public:
    QColor fill = QColor(0xff, 0x00, 0x00);

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.fillRect(QRect(QPoint(0, 0), size()), fill);
        p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        p.fillRect(0, 0, 40, 40, Qt::white);
        p.fillRect(width() - 40, height() - 40, 40, 40, Qt::black);
    }

    // Prints wheel events, for testing zirah-capture/scroll.
    void wheelEvent(QWheelEvent *e) override
    {
        printf("wheel %d at %.0f,%.0f\n", e->angleDelta().y(), e->position().x(), e->position().y());
        fflush(stdout);
    }
};
} // namespace

int main(int argc, char **argv)
{
    QString appId = QStringLiteral("org.zirah.CaptureTestWindow"), layer, color;
    QSize size(400, 300);
    QPoint pos;
    int seconds = 60;
    for (int i = 1; i < argc; ++i) {
        const QString a = QString::fromLocal8Bit(argv[i]);
        const QString v = i + 1 < argc ? QString::fromLocal8Bit(argv[i + 1]) : QString();
        if (a == "--app-id") appId = v, ++i;
        else if (a == "--color") color = v, ++i;
        else if (a == "--layer") layer = v, ++i;
        else if (a == "--seconds") seconds = v.toInt(), ++i;
        else if (a == "--size") size = QSize(v.section('x', 0, 0).toInt(), v.section('x', 1, 1).toInt()), ++i;
        else if (a == "--pos") pos = QPoint(v.section(',', 0, 0).toInt(), v.section(',', 1, 1).toInt()), ++i;
    }
    // Layer surfaces need the layer-shell integration before the app exists.
    if (!layer.isEmpty())
        LayerShellQt::Shell::useLayerShell();

    QGuiApplication app(argc, argv);
    app.setDesktopFileName(appId);   // the xdg app_id Wayfire reports
    Window w;
    if (!color.isEmpty())
        w.fill = QColor(color);   // #AARRGGBB for a see-through window
    if (w.fill.alpha() < 255) {
        QSurfaceFormat format = w.format();
        format.setAlphaBufferSize(8);
        w.setFormat(format);
    }
    w.resize(size);
    if (!layer.isEmpty()) {
        auto lw = LayerShellQt::Window::get(&w);
        lw->setScope(layer);   // Wayfire reports it as the app id
        lw->setLayer(LayerShellQt::Window::LayerTop);
        lw->setAnchors(LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop |
                                                     LayerShellQt::Window::AnchorLeft));
        lw->setMargins(QMargins(pos.x(), pos.y(), 0, 0));
        lw->setExclusiveZone(-1);
        lw->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
    }
    w.show();
    QTimer::singleShot(seconds * 1000, &app, &QGuiApplication::quit);
    return app.exec();
}
