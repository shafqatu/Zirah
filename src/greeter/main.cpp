#include <QImage>
#include <QQuickWindow>
#include <QTimer>
// zirah-greeter: the Zirah login screen. Started by greetd inside cage.
#include "fullframes.h"
#include "texturesheets.h"
#include "greeter.h"
#include "screens.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>

// True when a real GPU driver is bound to the first DRM card. Without one,
// Qt Quick draws with its software renderer (plain shared-memory buffers),
// which is faster and more reliable than OpenGL on a CPU rasterizer.
static bool gpuAccelerated()
{
    const QDir drm("/sys/class/drm");
    for (const QString &card : drm.entryList({"card*"}, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        if (card.contains('-')) continue;
        const QString driver = QFileInfo(QFile::symLinkTarget(drm.filePath(card + "/device/driver"))).fileName();
        if (driver.isEmpty()) continue;
        static const QStringList software{"virtio_gpu", "virtio-pci", "bochs-drm", "bochs", "simpledrm",
                                          "simple-framebuffer", "vkms", "cirrus", "vboxvideo", "vmwgfx"};
        return !software.contains(driver);
    }
    return false;
}

// The login screen at each screen's Default size (screens.h), like the
// desktop before anyone has chosen one: cage, which shows it, has no scale of
// its own, so the greeter draws itself bigger. Sizes come from the screens'
// own description (EDID): the preferred resolution and the physical size.
static double loginScale()
{
    const QDir drm("/sys/class/drm");
    double builtIn = 0, largest = 1;
    for (const QString &c : drm.entryList({"card*-*"}, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        QFile status(drm.filePath(c + "/status")), modes(drm.filePath(c + "/modes")), edid(drm.filePath(c + "/edid"));
        if (!status.open(QIODevice::ReadOnly) || !status.readAll().startsWith("connected")) continue;
        if (!modes.open(QIODevice::ReadOnly)) continue;
        const QList<QByteArray> wh = modes.readLine().trimmed().split('x');
        if (wh.size() != 2) continue;
        const int w = wh[0].toInt(), h = wh[1].toInt();
        int mmW = 0, mmH = 0;
        if (edid.open(QIODevice::ReadOnly)) {
            const QByteArray e = edid.read(128);
            if (e.size() == 128) {
                // The first detailed timing's size in millimetres, else the base block's in centimetres
                const auto b = [&e](int i) { return int(uchar(e.at(i))); };
                mmW = b(66) | ((b(68) & 0xF0) << 4);
                mmH = b(67) | ((b(68) & 0x0F) << 8);
                if (mmW <= 0 || mmH <= 0) { mmW = b(21) * 10; mmH = b(22) * 10; }
            }
        }
        const QString port = c.section('-', 1);
        const bool inside = port.startsWith("eDP") || port.startsWith("LVDS") || port.startsWith("DSI");
        const double s = zirah::screens::defaultScale(w, h, mmW, mmH, inside);
        if (inside) builtIn = s;
        largest = std::max(largest, s);
    }
    return builtIn > 0 ? builtIn : largest;
}

int main(int argc, char *argv[])
{
    // Lend it safely's status is zirah-lendd's own file; a sample of one's own
    // only for pictures (ZIRAH_SNAPSHOT)
    if (!qEnvironmentVariableIsSet("ZIRAH_SNAPSHOT")) qunsetenv("ZIRAH_LEND_SAMPLE");
    if (!gpuAccelerated() && !qEnvironmentVariableIsSet("QT_QUICK_BACKEND"))
        qputenv("QT_QUICK_BACKEND", "software");
    zirah::smallTextureSheets();
    if (!qEnvironmentVariableIsSet("QT_SCALE_FACTOR"))
        if (const double s = loginScale(); s > 1.01) qputenv("QT_SCALE_FACTOR", QByteArray::number(s, 'f', 2));

    QGuiApplication app(argc, argv);
    app.setApplicationName("zirah-greeter");
    app.setDesktopFileName("org.zirah.Greeter");
    QIcon::setFallbackThemeName("Adwaita");
    QIcon::setThemeName("Papirus");

    QQmlApplicationEngine engine;
    engine.loadFromModule("Zirah.Greeter", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    zirah::paintWholeFramesForAllWindows();
    // For tests: ZIRAH_SNAPSHOT=/path.png saves the screen after a moment and quits
    if (const QString shot = qEnvironmentVariable("ZIRAH_SNAPSHOT"); !shot.isEmpty())
        QTimer::singleShot(3000, [shot] {
            for (QWindow *w : QGuiApplication::topLevelWindows())
                if (auto *qw = qobject_cast<QQuickWindow *>(w)) { qw->grabWindow().save(shot); break; }
            QCoreApplication::quit();
        });
    return app.exec();
}
