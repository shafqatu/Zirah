// zirah-capture-test: saves a capture made through zirah-capture as PNG, for
// testing the plugin and the client library. Not installed; the plugin only
// lets it in when built with -DZIRAH_CAPTURE_DEV=ON.
//
//   zirah-capture-test [--output NAME | --region X,Y,W,H | --view ID]
//                       [--cursor] [--shadow] [--stream] [--clicks] [--label TEXT]
//                       [--count N] [--thread] [-o FILE.png]
//   zirah-capture-test --check      exit 0 if the capture global is offered
//   zirah-capture-test --stress N   N Clients made, used and destroyed on a worker thread,
//                                    then a stream stopped midway, while a window is shown
//   zirah-capture-test --hidden-card [--remap]
//                                    a zirah-capture-hidden-* layer surface set up like the
//                                    portal's card, shown while a worker thread captures the
//                                    screen; counts frames in which it shows (must be 0)
#include "capture.h"

#include <LayerShellQt/Shell>
#include <LayerShellQt/Window>
#include <QPainter>
#include <QThread>

#include <QElapsedTimer>
#include <QGuiApplication>
#include <QMetaObject>
#include <QRasterWindow>
#include <QScreen>
#include <QStringList>
#include <atomic>
#include <QTimer>
#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>

// What the screenshot app, the recorder and the portal do over a session:
// Clients come and go on worker threads while Qt's own windows live on,
// getting enter/leave events as they move between screens (the test script
// moves this window over IPC). Destroying a Client must leave nothing those
// events can still name.
static int stress(QGuiApplication &app, int cycles)
{
    QRasterWindow window;
    window.setTitle(QStringLiteral("zirah-capture-stress"));
    window.resize(240, 160);
    window.show();
    QStringList names;
    for (QScreen *screen : app.screens())
        names << screen->name();

    std::atomic<int> good{0}, bad{0};
    QString lastError;
    std::thread worker([&] {
        auto count = [&](const ZirahCapture::Shot &shot) {
            if (shot.ok()) {
                ++good;
            } else {
                ++bad;
                lastError = shot.error;
            }
        };
        for (int i = 0; i < cycles; ++i) {
            ZirahCapture::Client client;
            count(client.captureOutput(names.value(i % qMax(1, int(names.size())))));
            count(client.captureRegion(QRect(0, 0, 160, 120)));
            if (i % 25 == 0)
                printf("cycle %d\n", i), fflush(stdout);
        }

        // A recording stopped midway: frames held in a queue outlive the Client.
        std::vector<QImage> queue;
        {
            ZirahCapture::Client recorder;
            recorder.setLabel(QStringLiteral("Recording"));
            QElapsedTimer timer;
            timer.start();
            int frames = 0;
            while (timer.elapsed() < 1500) {
                auto shot = recorder.captureOutput(names.value(frames % qMax(1, int(names.size()))),
                                                   ZirahCapture::Stream | ZirahCapture::Cursor);
                count(shot);
                queue.push_back(shot.image);
                if (queue.size() > 3)
                    queue.erase(queue.begin());
                ++frames;
            }
            printf("stream: %d frames, stopped\n", frames);
        }
        queue.clear();
        QMetaObject::invokeMethod(&app, &QGuiApplication::quit, Qt::QueuedConnection);
    });
    app.exec();
    worker.join();
    printf("captures ok %d, failed %d%s%s\n", good.load(), bad.load(), bad ? ", last error " : "",
           bad ? qPrintable(lastError) : "");
    return bad ? 1 : 0;
}

namespace {
// Magenta, which nothing else on the test screen is (the background is dark blue).
const QColor CardColour(0xff, 0x00, 0xff);

class CardWindow : public QRasterWindow
{
protected:
    void paintEvent(QPaintEvent *) override { QPainter(this).fillRect(QRect(QPoint(), size()), CardColour); }
};

bool showsCard(const QImage &image)
{
    // Sample a grid: the card covers the whole output, so any hit means it showed.
    for (int y = image.height() / 8; y < image.height(); y += image.height() / 4) {
        for (int x = image.width() / 8; x < image.width(); x += image.width() / 4) {
            // Also while it fades in: any noticeable share of magenta.
            const QColor c = image.pixelColor(x, y);
            if (c.red() > 40 && c.green() < c.red() / 3)
                return true;
        }
    }
    return false;
}
} // namespace

// The portal's share card: a layer surface on the overlay layer over the whole
// output, exclusive keyboard, on the screen the compositor picks, made on
// demand and shown while the portal's worker thread captures that screen for
// the card's thumbnails (sharecard.cpp). With --remap it is shown, hidden and
// shown again, like the screenshot app's overlay between shots.
static int hiddenCard(QGuiApplication &app, bool remap)
{
    const QString screen = app.primaryScreen()->name();
    std::atomic<bool> stop{false};
    std::atomic<int> frames{0}, seen{0}, failed{0};
    std::thread worker([&] {
        ZirahCapture::Client client;
        while (!stop) {
            const auto shot = client.captureOutput(screen);
            if (!shot.ok()) {
                ++failed;
                continue;
            }
            ++frames;
            if (showsCard(shot.image) && seen++ == 0)
                shot.image.save(QStringLiteral("/tmp/hidden-card-seen.png"));
        }
    });

    CardWindow *card = nullptr;
    auto showCard = [&] {
        delete card;
        card = new CardWindow;
        using LW = LayerShellQt::Window;
        LW *lw = LW::get(card);
        lw->setScope(QStringLiteral("zirah-capture-hidden-portal"));
        lw->setLayer(LW::LayerOverlay);
        lw->setAnchors(LW::Anchors(LW::AnchorTop | LW::AnchorBottom | LW::AnchorLeft | LW::AnchorRight));
        lw->setExclusiveZone(0);
        lw->setKeyboardInteractivity(LW::KeyboardInteractivityExclusive);
        lw->setScreenConfiguration(LW::ScreenFromCompositor);
        card->show();
    };
    showCard();
    if (remap) {
        QTimer::singleShot(1200, &app, [&] { card->hide(); });
        QTimer::singleShot(1500, &app, [&] { card->show(); });
        QTimer::singleShot(1800, &app, [&] { showCard(); });
    }
    QTimer::singleShot(remap ? 3000 : 1500, &app, &QGuiApplication::quit);
    app.exec();
    stop = true;
    worker.join();
    delete card;
    printf("hidden card: %d frames captured, %d failed, %d showed the card\n", frames.load(), failed.load(),
           seen.load());
    return seen || !frames ? 1 : 0;
}

int main(int argc, char **argv)
{
    // Layer shell has to be chosen before the application exists.
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--hidden-card"))
            LayerShellQt::Shell::useLayerShell();
    }
    QGuiApplication app(argc, argv);
    const QStringList args = app.arguments();

    QString output, file = QStringLiteral("capture.png"), label;
    QRect region;
    long long view = -1;
    int flags = 0, count = 1, stressCycles = 0;
    bool check = false, inThread = false, card = false, remap = false;
    for (int i = 1; i < args.size(); ++i) {
        const QString &a = args[i];
        auto next = [&] { return i + 1 < args.size() ? args[++i] : QString(); };
        if (a == "--output") {
            output = next();
        } else if (a == "--region") {
            const QStringList v = next().split(',');
            if (v.size() == 4)
                region = QRect(v[0].toInt(), v[1].toInt(), v[2].toInt(), v[3].toInt());
        } else if (a == "--view") {
            view = next().toLongLong();
        } else if (a == "--cursor") {
            flags |= ZirahCapture::Cursor;
        } else if (a == "--shadow") {
            flags |= ZirahCapture::Shadow;
        } else if (a == "--stream") {
            flags |= ZirahCapture::Stream;
        } else if (a == "--clicks") {
            flags |= ZirahCapture::Clicks;
        } else if (a == "--label") {
            label = next();
        } else if (a == "--count") {
            count = qMax(1, next().toInt());
        } else if (a == "--thread") {
            inThread = true;
        } else if (a == "--check") {
            check = true;
        } else if (a == "--stress") {
            stressCycles = next().toInt();
        } else if (a == "--hidden-card") {
            card = true;
        } else if (a == "--remap") {
            remap = true;
        } else if (a == "-o") {
            file = next();
        } else {
            fprintf(stderr, "unknown argument %s\n", qPrintable(a));
            return 2;
        }
    }
    if (stressCycles > 0)
        return stress(app, stressCycles);
    if (card)
        return hiddenCard(app, remap);
    if (output.isEmpty() && region.isEmpty() && view < 0 && app.primaryScreen())
        output = app.primaryScreen()->name();

    int status = 0;
    // The recorder and the portal capture from a worker thread; --thread does too.
    auto run = [&] {
        ZirahCapture::Client client;
        if (check) {
            printf("available: %s\n", client.available() ? "yes" : "no");
            status = client.available() ? 0 : 1;
            return;
        }
        if (!label.isEmpty())
            client.setLabel(label);
        ZirahCapture::Shot shot;
        QElapsedTimer timer;
        timer.start();
        for (int i = 0; i < count; ++i) {
            if (view >= 0)
                shot = client.captureView(quint32(view), flags);
            else if (!region.isEmpty())
                shot = client.captureRegion(region, flags);
            else
                shot = client.captureOutput(output, flags);
            if (!shot.ok())
                break;
        }
        const double ms = double(timer.nsecsElapsed()) / 1e6 / count;
        if (!shot.ok()) {
            fprintf(stderr, "capture failed: %s\n", qPrintable(shot.error));
            status = 1;
            return;
        }
        printf("%dx%d scale %.2f logical %d,%d %dx%d, %.1f ms per capture\n", shot.image.width(),
               shot.image.height(), shot.scale, shot.logical.x(), shot.logical.y(), shot.logical.width(),
               shot.logical.height(), ms);
        if (!shot.image.save(file)) {
            fprintf(stderr, "could not save %s\n", qPrintable(file));
            status = 1;
        }
    };
    if (inThread) {
        // Qt's event loop keeps running meanwhile, as in the recorder and
        // the portal, so both use the connection at the same time.
        std::thread worker([&] {
            run();
            QMetaObject::invokeMethod(&app, &QGuiApplication::quit, Qt::QueuedConnection);
        });
        app.exec();
        worker.join();
    } else {
        run();
    }
    return status;
}
