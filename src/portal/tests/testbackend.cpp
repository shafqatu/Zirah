// zirah-portal-testbackend: the portal's own D-Bus and PipeWire code, with a
// drawn test picture instead of the screen and answers given on the command
// line instead of the card. Not installed; tests/run-tests.sh starts it on a
// private session bus.
//
//   zirah-portal-testbackend [--answer share|deny] [--pick preselect|window|screen|KEY]
//                             [--rule ask|allow] [--frontend PATH] [--gone-after N]
//                             [--resize-after N] [--fake-screenshot-app]
//
//   --frontend PATH        only that program (owning org.freedesktop.portal.Desktop) may call,
//                          as in the real backend; without it anyone may (direct tests)
//   --gone-after N         the test window closes after N frames
//   --resize-after N       the test window grows from 640×480 to 800×600 after N frames
//   --fake-screenshot-app  also answer as org.zirah.Screenshot (PickArea, PickColour)
//
// Each question is printed on stdout as one line "ask {json}", and each
// cancelled one as "cancelled <id>".
#include "asker.h"
#include "dbustypes.h"
#include "grabber.h"
#include "portal.h"
#include "sources.h"

#include <QDBusConnection>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QThread>
#include <QTimer>

#include <atomic>
#include <cstdio>

using namespace portal;

namespace
{
std::atomic<int> g_viewFrames{0};
int g_goneAfter = -1;
int g_resizeAfter = -1;

QImage pattern(QSize size, int frame, QColor base)
{
    QImage img(size, QImage::Format_ARGB32_Premultiplied);
    img.fill(QColor::fromHsv((frame * 7) % 360, 160, 220));
    QPainter p(&img);
    p.fillRect(QRect(QPoint(0, 0), QSize(size.width(), 40)), base);
    const int x = (frame * 9) % qMax(1, size.width() - 60);
    p.fillRect(QRect(x, size.height() / 2 - 30, 60, 60), Qt::white);
    return img;
}

class PatternGrabber : public Grabber
{
  public:
    bool available() const override { return true; }
    void setLabel(const QString &label) override { m_label = label; }
    Grab grab(const Target &target, int flags) override
    {
        QThread::msleep(16);   // about a frame, like the real capture
        Grab g;
        const int n = m_frames++;
        if (target.kind == Target::Output && target.output == QLatin1String("TEST-1")) {
            g.image = pattern({1280, 720}, n, Qt::darkBlue);
            g.logical = {0, 0, 1280, 720};
        } else if (target.kind == Target::Region) {
            g.image = pattern(target.region.size(), n, Qt::darkGreen);
            g.logical = target.region;
        } else if (target.kind == Target::View && target.viewId == 7) {
            const int seen = (flags & GrabStream) ? g_viewFrames++ : g_viewFrames.load();
            if (g_goneAfter >= 0 && seen >= g_goneAfter) {
                g.fail = Grab::Gone;
                g.error = QStringLiteral("gone");
                return g;
            }
            const QSize size = g_resizeAfter >= 0 && seen >= g_resizeAfter ? QSize(800, 600) : QSize(640, 480);
            g.image = pattern(size, n, Qt::darkRed);
            g.logical = QRect(QPoint(100, 80), size);
        } else {
            g.fail = Grab::Gone;
            g.error = QStringLiteral("gone");
        }
        return g;
    }

  private:
    QString m_label;
    int m_frames = 0;
};

class FakeSources : public Sources
{
  public:
    QList<Source> windows() override
    {
        auto window = [](quint32 id, const QString &appId, const QString &title, QRect where) {
            Source s;
            s.key = QStringLiteral("window:%1").arg(id);
            s.target.kind = Target::View;
            s.target.viewId = id;
            s.appId = appId;
            s.title = title;
            s.appName = appId.section('.', -1);
            s.logical = where;
            return s;
        };
        return {window(7, QStringLiteral("org.zirah.Notes"), QStringLiteral("release-checklist.txt"), {100, 80, 640, 480}),
                window(9, QStringLiteral("org.zirah.Passwords"), QStringLiteral("Passwords"), {200, 100, 600, 400}),
                window(10, QStringLiteral("zirah-keyring-prompt"), QStringLiteral("Keyring"), {300, 200, 400, 300})};
    }
    QList<Source> screens() override
    {
        Source s;
        s.key = QStringLiteral("screen:TEST-1");
        s.target.kind = Target::Output;
        s.target.output = QStringLiteral("TEST-1");
        s.title = QStringLiteral("Screen");
        s.logical = {0, 0, 1280, 720};
        s.pixels = {1280, 720};
        return {s};
    }
};

class AutoAsker : public Asker
{
  public:
    QString answer = QStringLiteral("share"), pick = QStringLiteral("preselect"), rule = QStringLiteral("ask");

    int ask(const Question &q, std::function<void(const Answer &)> done) override
    {
        const int id = ++m_next;
        QJsonArray windows, screens;
        for (const Source &s : q.windows) windows << s.key;
        for (const Source &s : q.screens) screens << s.key;
        const QJsonObject line{
            {"id", id}, {"kind", q.kind == Question::Screenshot ? "screenshot" : q.kind == Question::Access ? "access" : "screencast"},
            {"app", QJsonObject{{"key", q.app.key}, {"id", q.app.id}, {"name", q.app.name}, {"exe", q.app.exe}, {"pid", q.app.pid}}},
            {"offerWindows", q.offerWindows}, {"offerScreens", q.offerScreens},
            {"windows", windows}, {"screens", screens}, {"preselect", q.preselect}, {"rule", q.rule},
            {"title", q.title}, {"choices", int(q.choices.size())}};
        std::printf("ask %s\n", QJsonDocument(line).toJson(QJsonDocument::Compact).constData());
        std::fflush(stdout);
        auto *timer = new QTimer;
        timer->setSingleShot(true);
        m_pending.insert(id, timer);
        QObject::connect(timer, &QTimer::timeout, [this, id, q, done, timer] {
            m_pending.remove(id);
            timer->deleteLater();
            Answer a;
            a.share = answer == QLatin1String("share");
            a.rule = rule;
            if (pick == QLatin1String("preselect")) a.key = q.preselect;
            else if (pick == QLatin1String("window")) a.key = q.windows.isEmpty() ? QString() : q.windows.first().key;
            else if (pick == QLatin1String("screen")) a.key = q.screens.isEmpty() ? QString() : q.screens.first().key;
            else a.key = pick;
            done(a);
        });
        timer->start(50);
        return id;
    }
    void cancel(int id) override
    {
        if (QTimer *t = m_pending.take(id)) {
            t->deleteLater();
            std::printf("cancelled %d\n", id);
            std::fflush(stdout);
        }
    }

  private:
    int m_next = 0;
    QHash<int, QTimer *> m_pending;
};

// Stands in for zirah-screenshot's two portal calls
class FakeScreenshotApp : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Screenshot")

  public slots:
    bool PickArea(QString &path)
    {
        path = qEnvironmentVariable("XDG_RUNTIME_DIR") + QStringLiteral("/fake-area.png");
        return pattern({320, 200}, 3, Qt::darkMagenta).save(path, "PNG");
    }
    bool PickColour(double &r, double &g, double &b)
    {
        r = 0.25;
        g = 0.5;
        b = 0.75;
        return true;
    }
};
}

int main(int argc, char *argv[])
{
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    const QStringList args = app.arguments();
    auto value = [&](const QString &name, const QString &fallback) {
        const int i = args.indexOf(name);
        return i >= 0 && i + 1 < args.size() ? args.at(i + 1) : fallback;
    };
    g_goneAfter = value(QStringLiteral("--gone-after"), QStringLiteral("-1")).toInt();
    g_resizeAfter = value(QStringLiteral("--resize-after"), QStringLiteral("-1")).toInt();

    FakeSources sources;
    AutoAsker asker;
    asker.answer = value(QStringLiteral("--answer"), asker.answer);
    asker.pick = value(QStringLiteral("--pick"), asker.pick);
    asker.rule = value(QStringLiteral("--rule"), asker.rule);

    PortalContext ctx;
    ctx.grabbers = [] { return std::make_unique<PatternGrabber>(); };
    ctx.sources = &sources;
    ctx.asker = &asker;
    ctx.frontendExe = value(QStringLiteral("--frontend"), QString());
    PortalService service(ctx);
    QString error;
    if (!service.registerOnBus(&error)) {
        std::fprintf(stderr, "zirah-portal-testbackend: %s\n", qPrintable(error));
        return 1;
    }

    FakeScreenshotApp fake;
    if (args.contains(QStringLiteral("--fake-screenshot-app"))) {
        QDBusConnection other = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("fake-screenshot"));
        other.registerObject(QStringLiteral("/org/zirah/Screenshot"), &fake, QDBusConnection::ExportAllSlots);
        other.registerService(QStringLiteral("org.zirah.Screenshot"));
    }
    std::printf("ready\n");
    std::fflush(stdout);
    return app.exec();
}

#include "testbackend.moc"
