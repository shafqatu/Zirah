#include "app.h"

#include "clipper.h"
#include "colours.h"
#include "fullframes.h"
#include "grabber.h"
#include "images.h"
#include "opener.h"
#include "saving.h"
#include "scrollworker.h"
#include "wayfire.h"

#include <QClipboard>
#include <QCursor>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonObject>
#include <QJSEngine>
#include <QPixmap>
#include <QProcess>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRandomGenerator>
#include <QScreen>
#include <QStandardPaths>
#include <QThread>
#include <QUrl>
#include <QtConcurrent>
#include <QtMath>

#include <algorithm>

namespace
{
ScreenshotApp *s_app = nullptr;

QScreen *screenNamed(const QString &name)
{
    for (QScreen *s : QGuiApplication::screens())
        if (s->name() == name) return s;
    return nullptr;
}

QString primaryName()
{
    QScreen *s = QGuiApplication::primaryScreen();
    return s ? s->name() : QString();
}

QVariantMap rectMap(const QRect &r)
{
    return {{QStringLiteral("x"), r.x()}, {QStringLiteral("y"), r.y()}, {QStringLiteral("w"), r.width()}, {QStringLiteral("h"), r.height()}};
}

bool areaLike(const QString &what)
{
    return what == QLatin1String("area") || what == QLatin1String("text") || what == QLatin1String("scrolling");
}

const QString kShutter = QStringLiteral("/usr/share/sounds/freedesktop/stereo/camera-shutter.oga");
const QString kWhiteboard = QStringLiteral("/usr/bin/ferrix-whiteboard");
}

ScreenshotApp::ScreenshotApp(ShotSettings *settings, QObject *parent)
    : QObject(parent), m_settings(settings), m_grabber(std::make_unique<Grabber>()), m_clipper(new Clipper(this)), m_ipc(new WayfireIpc(this))
{
    s_app = this;
    m_whiteboard = QFileInfo(kWhiteboard).isExecutable();
    m_thumb = {{QStringLiteral("shown"), false}};
    m_scroll = {{QStringLiteral("screens"), 0}};

    m_messageTimer.setSingleShot(true);
    m_messageTimer.setInterval(2600);
    connect(&m_messageTimer, &QTimer::timeout, this, [this] { m_message.clear(); emit messageChanged(); });

    m_countdownTimer.setInterval(1000);
    connect(&m_countdownTimer, &QTimer::timeout, this, [this] {
        if (--m_countdown > 0) { emit countdownChanged(); return; }
        m_countdownTimer.stop();
        emit countdownChanged();
        auto shot = std::move(m_afterCountdown);
        m_afterCountdown = nullptr;
        if (shot) shot();
    });

    m_thumbTimer.setSingleShot(true);
    connect(&m_thumbTimer, &QTimer::timeout, this, &ScreenshotApp::hideThumb);

    m_autoScroll.setInterval(400);
    connect(&m_autoScroll, &QTimer::timeout, this, &ScreenshotApp::scrollStep);

    QDBusConnection bus = QDBusConnection::sessionBus();
    const QString n = QStringLiteral("org.freedesktop.Notifications"), p = QStringLiteral("/org/freedesktop/Notifications");
    bus.connect(n, p, n, QStringLiteral("ActionInvoked"), this, SLOT(onNotificationAction(uint, QString)));
    bus.connect(n, p, n, QStringLiteral("NotificationClosed"), this, SLOT(onNotificationClosed(uint, uint)));
}

ScreenshotApp::~ScreenshotApp()
{
    if (m_scrollThread) {
        m_scrollThread->quit();
        m_scrollThread->wait(2000);
    }
}

ScreenshotApp *ScreenshotApp::instance() { return s_app; }

ScreenshotApp *ScreenshotApp::create(QQmlEngine *, QJSEngine *)
{
    QJSEngine::setObjectOwnership(s_app, QJSEngine::CppOwnership);
    return s_app;
}

QObject *ScreenshotApp::settings() const { return m_settings; }

QStringList ScreenshotApp::modes() const
{
    if (m_purpose == QLatin1String("pickArea")) return {"area", "window", "screen"};
    if (m_purpose == QLatin1String("pickColour")) return {"colour"};
    return {"area", "window", "screen", "scrolling", "|", "text", "colour", "|", "record"};
}

// ---- Starting and ending a session -----------------------------------------

void ScreenshotApp::bar(const QString &requested, bool copyOnly)
{
    // The bar opens on the kind of picture taken last (area, window, screen or scrolling)
    const QString mode = requested.isEmpty() ? m_barMode : requested;
    if (active()) {
        if (m_phase != QLatin1String("pick") || !m_purpose.isEmpty()) return;
        // The same shortcut again closes the bar; another one switches to its mode
        if (mode == m_mode) { cancel(); return; }
        setMode(mode);
        m_copyOnly = m_copyOnly || copyOnly;
        emit sessionChanged();
        return;
    }
    begin(mode, QString(), copyOnly, true);
}

bool ScreenshotApp::begin(const QString &mode, const QString &purpose, bool copyOnly, bool showBar)
{
    if (active()) return false;
    m_purpose = purpose;
    if (!freeze()) { m_purpose.clear(); return false; }
    m_mode = mode;
    if (purpose.isEmpty() && QStringList{"area", "window", "screen", "scrolling"}.contains(mode)) m_barMode = mode;
    m_copyOnly = copyOnly;
    m_showBar = showBar;
    m_hoverView = -1;
    m_hoverOutput.clear();
    m_picked.clear();
    m_message.clear();
    // The bar remembers the last area, like a camera remembers its framing
    if (purpose.isEmpty() && m_frozen.contains(m_lastSelectionOutput)) {
        m_selection = m_lastSelection;
        m_selectionOutput = m_lastSelectionOutput;
    } else {
        m_selection = QRect();
        m_selectionOutput.clear();
    }
    emit selectionChanged();
    emit pickedChanged();
    emit messageChanged();
    emit hoverChanged();
    refreshViews();
    // Busy from here (a second shortcut mustn't start another), shown once the
    // bar and the keyboard know their screen: the one Wayfire says is in use
    setPhase(QStringLiteral("starting"));
    focusedOutput([this](const QString &name) {
        if (m_phase != QLatin1String("starting")) return;
        m_barOutput = name;
        setPhase(QStringLiteral("pick"));
    });
    return true;
}

bool ScreenshotApp::freeze()
{
    m_frozen.clear();
    if (ShotImages::instance()) ShotImages::instance()->removePrefix(QStringLiteral("frozen/"));
    for (QScreen *s : QGuiApplication::screens()) {
        const Grab g = m_grabber->output(s->name(), 0);
        if (!g.ok()) {
            m_frozen.clear();
            fail(Grabber::explain(g.error));
            if (m_areaReply) { auto r = std::move(m_areaReply); m_areaReply = nullptr; r(false, QString()); }
            if (m_colourReply) { auto r = std::move(m_colourReply); m_colourReply = nullptr; r(false, 0, 0, 0); }
            return false;
        }
        Frozen f;
        f.image = g.image;
        f.scale = g.scale;
        f.geometry = s->geometry();
        // The overlay shows the screen without the pointer (the real one moves
        // over it); with "Show pointer" on, pictures come from a second read with it.
        if (m_settings->pointer() && m_purpose.isEmpty()) {
            const Grab c = m_grabber->output(s->name(), Grabber::Cursor);
            if (c.ok()) f.withCursor = c.image;
        }
        m_frozen.insert(s->name(), f);
        if (ShotImages::instance()) ShotImages::instance()->set(QStringLiteral("frozen/") + s->name(), g.image);
    }
    ++m_generation;
    return !m_frozen.isEmpty();
}

void ScreenshotApp::end()
{
    m_countdownTimer.stop();
    m_afterCountdown = nullptr;
    m_countdown = 0;
    m_autoScroll.stop();
    if (m_scrollWorker && m_phase == QLatin1String("scrolling"))
        QMetaObject::invokeMethod(m_scrollWorker, "cancel", Qt::QueuedConnection);
    if (areaLike(m_mode) || (m_mode == QLatin1String("record") && m_recordWhat == QLatin1String("area"))) {
        if (!m_selection.isEmpty()) { m_lastSelection = m_selection; m_lastSelectionOutput = m_selectionOutput; }
    }
    m_frozen.clear();
    if (ShotImages::instance()) {
        ShotImages::instance()->removePrefix(QStringLiteral("frozen/"));
        ShotImages::instance()->remove(QStringLiteral("scroll"));
    }
    m_purpose.clear();
    m_hoverView = -1;
    m_hoverOutput.clear();
    setPhase(QString());
    emit countdownChanged();
    emit hoverChanged();
}

void ScreenshotApp::setPhase(const QString &phase)
{
    if (phase == m_phase) { emit sessionChanged(); return; }
    m_phase = phase;
    emit sessionChanged();
}

void ScreenshotApp::cancel()
{
    if (m_areaReply) {
        auto r = std::move(m_areaReply);
        m_areaReply = nullptr;
        end();
        r(false, QString());
        return;
    }
    if (m_colourReply) {
        auto r = std::move(m_colourReply);
        m_colourReply = nullptr;
        end();
        r(false, 0, 0, 0);
        return;
    }
    end();
}

void ScreenshotApp::focusedOutput(std::function<void(const QString &)> then)
{
    auto done = std::make_shared<bool>(false);
    auto finish = [this, done, then](QString name) {
        if (*done) return;
        *done = true;
        if (name.isEmpty() || !screenNamed(name)) name = primaryName();
        then(name);
    };
    if (!m_ipc->waitConnected(200)) { finish(QString()); return; }
    m_ipc->call(QStringLiteral("window-rules/get-focused-output"), {}, [finish](const QJsonObject &r) {
        finish(r.value("result").toObject().value("info").toObject().value("name").toString());
    });
    // Wayfire answers at once; don't keep the person waiting if it doesn't
    QTimer::singleShot(300, this, [finish] { finish(QString()); });
}

QString ScreenshotApp::nameFor(const QString &appId, const QString &title) const
{
    for (const QString &id : {appId, appId.toLower()}) {
        if (id.isEmpty()) continue;
        const QString name = ferrix::appName(id);
        if (!name.isEmpty() && name != id) return name;
    }
    if (!title.isEmpty()) return title.section(QStringLiteral(" — "), -1).section(QStringLiteral(" - "), -1).trimmed();
    return appId;
}

void ScreenshotApp::refreshViews()
{
    if (!m_ipc->waitConnected(200)) {
        m_views.clear();
        emit viewsChanged();
        return;
    }
    m_ipc->call(QStringLiteral("window-rules/list-views"), {}, [this](const QJsonObject &r) {
        struct V { QVariantMap m; double ts; };
        QList<V> list;
        for (const QJsonValue &v : r.value("result").toArray()) {
            const QJsonObject o = v.toObject();
            if (o.value("role").toString() != QLatin1String("toplevel") || !o.value("mapped").toBool() || o.value("minimized").toBool())
                continue;
            QScreen *s = screenNamed(o.value("output-name").toString());
            if (!s) continue;
            // Wayfire gives a window's frame (title bar included) in its screen's
            // coordinates, relative to the desktop shown there
            const QJsonObject g = o.value("geometry").toObject();
            const QRect rect(g.value("x").toInt() + s->geometry().x(), g.value("y").toInt() + s->geometry().y(),
                             g.value("width").toInt(), g.value("height").toInt());
            if (!rect.intersects(s->geometry()) || rect.isEmpty()) continue;   // on another desktop
            const QString appId = o.value("app-id").toString(), title = o.value("title").toString();
            list << V{{{"id", o.value("id").toInt()}, {"name", nameFor(appId, title)}, {"title", title}, {"appId", appId},
                       {"x", rect.x()}, {"y", rect.y()}, {"w", rect.width()}, {"h", rect.height()}, {"output", s->name()}},
                      o.value("last-focus-timestamp").toDouble()};
        }
        // Wayfire lists windows in no particular order; the one used last is on top
        std::stable_sort(list.begin(), list.end(), [](const V &a, const V &b) { return a.ts > b.ts; });
        m_views.clear();
        for (const V &v : list) m_views << v.m;
        emit viewsChanged();
    });
}

// ---- The session's choices ---------------------------------------------------

void ScreenshotApp::setMode(const QString &mode)
{
    if (!modes().contains(mode) || mode == QLatin1String("|")) return;
    if (m_phase != QLatin1String("pick")) return;
    m_mode = mode;
    if (m_purpose.isEmpty() && QStringList{"area", "window", "screen", "scrolling"}.contains(mode)) m_barMode = mode;
    m_hoverView = -1;
    m_hoverOutput.clear();
    m_message.clear();
    if (mode == QLatin1String("window") || mode == QLatin1String("record")) refreshViews();
    emit sessionChanged();
    emit hoverChanged();
    emit messageChanged();
}

void ScreenshotApp::setRecordWhat(const QString &what)
{
    if (!QStringList{"area", "window", "screen"}.contains(what)) return;
    m_recordWhat = what;
    m_hoverView = -1;
    m_hoverOutput.clear();
    emit sessionChanged();
    emit hoverChanged();
}

void ScreenshotApp::setSelection(const QRectF &rf, const QString &output)
{
    QScreen *s = screenNamed(output);
    const QRect r = QRect(QPoint(qRound(rf.left()), qRound(rf.top())), QPoint(qRound(rf.right()) - 1, qRound(rf.bottom()) - 1));
    const QRect sel = s ? r.normalized().intersected(s->geometry()) : QRect();
    if (sel == m_selection && output == m_selectionOutput) return;
    m_selection = sel;
    m_selectionOutput = sel.isEmpty() ? QString() : output;
    emit selectionChanged();
}

void ScreenshotApp::nudgeSelection(int dx, int dy, bool resize)
{
    QScreen *s = screenNamed(m_selectionOutput);
    if (!s || m_selection.isEmpty()) return;
    const QRect bounds = s->geometry();
    QRect r = m_selection;
    if (resize) {
        r.setWidth(qMax(1, r.width() + dx));
        r.setHeight(qMax(1, r.height() + dy));
        r = r.intersected(bounds);
    } else {
        // Moves stop at the screen's edge rather than shrink the area
        r.translate(qBound(bounds.left() - r.left(), dx, bounds.right() - r.right()),
                    qBound(bounds.top() - r.top(), dy, bounds.bottom() - r.bottom()));
    }
    if (r == m_selection || r.isEmpty()) return;
    m_selection = r;
    emit selectionChanged();
}

void ScreenshotApp::nextView(int step)
{
    if (m_views.isEmpty()) return;
    int at = -1;
    for (int i = 0; i < m_views.size(); ++i)
        if (m_views.at(i).toMap().value("id").toInt() == m_hoverView) at = i;
    const int n = int(m_views.size());
    const int next = at < 0 ? (step > 0 ? 0 : n - 1) : ((at + step) % n + n) % n;
    setHoverView(m_views.at(next).toMap().value("id").toInt());
}

void ScreenshotApp::setAim(const QString &output, const QPointF &pixel)
{
    const QPoint p(qFloor(pixel.x()), qFloor(pixel.y()));
    if (output == m_aimOutput && p == m_aim) return;
    m_aimOutput = output;
    m_aim = p;
    emit aimChanged();
}

void ScreenshotApp::moveAim(int dx, int dy)
{
    const Frozen f = m_frozen.value(m_aimOutput);
    if (f.image.isNull()) return;
    const QPoint p(qBound(0, m_aim.x() + dx, f.image.width() - 1), qBound(0, m_aim.y() + dy, f.image.height() - 1));
    if (p == m_aim) return;
    m_aim = p;
    emit aimChanged();
}

void ScreenshotApp::pickAtAim()
{
    if (!m_aimOutput.isEmpty()) pickColourAt(m_aimOutput, m_aim);
}

void ScreenshotApp::clearSelection()
{
    if (m_selection.isNull()) return;
    m_selection = QRect();
    m_selectionOutput.clear();
    emit selectionChanged();
}

void ScreenshotApp::setHoverView(int id)
{
    if (id == m_hoverView) return;
    m_hoverView = id;
    emit hoverChanged();
}

void ScreenshotApp::setHoverOutput(const QString &o)
{
    if (o == m_hoverOutput) return;
    m_hoverOutput = o;
    emit hoverChanged();
}

QVariantMap ScreenshotApp::outputInfo(const QString &output) const
{
    QScreen *s = screenNamed(output);
    const Frozen f = m_frozen.value(output);
    const QRect g = s ? s->geometry() : f.geometry;
    return {{"x", g.x()}, {"y", g.y()}, {"width", g.width()}, {"height", g.height()},
            {"scale", f.image.isNull() ? (s ? s->devicePixelRatio() : 1.0) : f.scale}};
}

void ScreenshotApp::flashMessage(const QString &text)
{
    m_message = text;
    emit messageChanged();
    m_messageTimer.start();
}

int ScreenshotApp::grabFlags(bool window) const
{
    int flags = 0;
    if (m_settings->pointer()) flags |= Grabber::Cursor;
    if (window && m_settings->windowShadow()) flags |= Grabber::Shadow;
    return flags;
}

QImage ScreenshotApp::crop(const QString &output, const QRect &r) const
{
    const Frozen f = m_frozen.value(output);
    if (f.image.isNull()) return {};
    const QRect local = r.translated(-f.geometry.topLeft());
    const qreal s = f.scale;
    // Whole device pixels, edges rounded the same way on both sides
    const int x0 = qRound(local.left() * s), y0 = qRound(local.top() * s);
    const int x1 = qRound((local.left() + local.width()) * s), y1 = qRound((local.top() + local.height()) * s);
    const QRect dev = QRect(QPoint(x0, y0), QPoint(x1 - 1, y1 - 1)).intersected(f.image.rect());
    const QImage &from = (m_settings->pointer() && !f.withCursor.isNull()) ? f.withCursor : f.image;
    QImage out = from.copy(dev);
    out.setDevicePixelRatio(s);
    return out;
}

// ---- Taking it ---------------------------------------------------------------

void ScreenshotApp::take(bool ctrl)
{
    if (m_phase == QLatin1String("scrolling")) { finishScrolling(); return; }
    if (m_phase != QLatin1String("pick")) return;
    const bool copy = m_copyOnly || ctrl;
    const QString what = m_mode == QLatin1String("record") ? m_recordWhat : m_mode;
    if (m_mode == QLatin1String("colour")) {
        if (m_purpose.isEmpty()) end();   // Done (the portal's pick takes the pixel under the aim instead, from QML)
        return;
    }
    if (what == QLatin1String("window")) {
        if (m_hoverView >= 0) takeWindow(m_hoverView, ctrl);
        else flashMessage(tr("Point at a window first"));
        return;
    }
    if (what == QLatin1String("screen")) {
        takeScreen(m_hoverOutput.isEmpty() ? m_barOutput : m_hoverOutput, ctrl);
        return;
    }
    if (m_selection.width() < 2 || m_selection.height() < 2) {
        flashMessage(m_mode == QLatin1String("text") ? tr("Drag over the words first") : tr("Drag over what you want first"));
        return;
    }
    const QRect sel = m_selection;
    const QString out = m_selectionOutput;
    m_lastSelection = sel;
    m_lastSelectionOutput = out;
    if (m_mode == QLatin1String("scrolling")) { startScrolling(); return; }
    if (m_mode == QLatin1String("record")) {
        startRecording({{"kind", "area"}, {"rect", rectMap(sel)}, {"output", out}});
        return;
    }
    if (m_mode == QLatin1String("text")) {
        const QImage img = crop(out, sel);
        end();
        readText(img);
        return;
    }
    if (m_settings->timer() > 0 && m_purpose.isEmpty()) {
        countdownThen([this, sel, out, copy] { liveShot(Live::Region, sel, out, 0, copy); });
        return;
    }
    deliver(crop(out, sel), copy, out);
}

void ScreenshotApp::takeWindow(int viewId, bool ctrl)
{
    if (m_phase != QLatin1String("pick") || viewId < 0) return;
    const bool copy = m_copyOnly || ctrl;
    QString output = m_barOutput;
    QRect where;
    for (const QVariant &v : m_views) {
        const QVariantMap m = v.toMap();
        if (m.value("id").toInt() != viewId) continue;
        output = m.value("output").toString();
        where = QRect(m.value("x").toInt(), m.value("y").toInt(), m.value("w").toInt(), m.value("h").toInt());
    }
    if (m_mode == QLatin1String("record")) {
        startRecording({{"kind", "view"}, {"viewId", viewId}, {"output", output}, {"rect", rectMap(where)}});
        return;
    }
    if (m_settings->timer() > 0 && m_purpose.isEmpty()) {
        countdownThen([this, viewId, output, copy] { liveShot(Live::View, QRect(), output, quint32(viewId), copy); });
        return;
    }
    // A window is drawn on its own, so the overlay over it is no matter
    liveShot(Live::View, QRect(), output, quint32(viewId), copy);
}

void ScreenshotApp::takeScreen(const QString &output, bool ctrl)
{
    if (m_phase != QLatin1String("pick") || !m_frozen.contains(output)) return;
    const bool copy = m_copyOnly || ctrl;
    if (m_mode == QLatin1String("record")) {
        startRecording({{"kind", "output"}, {"output", output}, {"rect", rectMap(m_frozen.value(output).geometry)}});
        return;
    }
    if (m_settings->timer() > 0 && m_purpose.isEmpty()) {
        countdownThen([this, output, copy] { liveShot(Live::Output, QRect(), output, 0, copy); });
        return;
    }
    deliver(crop(output, m_frozen.value(output).geometry), copy, output);
}

void ScreenshotApp::countdownThen(std::function<void()> shot)
{
    m_afterCountdown = std::move(shot);
    m_countdown = m_settings->timer();
    emit countdownChanged();
    setPhase(QStringLiteral("countdown"));
    m_countdownTimer.start();
}

void ScreenshotApp::flashThen(const QString &output, std::function<void()> then)
{
    // A short flash on the screen: it says the picture was taken, and the
    // keyboard focus it brings lets this app put the picture on the clipboard
    // (Wayland only takes the clipboard from a program the person used).
    m_barOutput = output;
    m_showBar = false;
    m_purpose.clear();
    setPhase(QStringLiteral("flash"));
    // Shown for a moment, and until the keyboard is here (a second at most:
    // the picture is saved all the same)
    QElapsedTimer since;
    since.start();
    auto *wait = new QTimer(this);
    connect(wait, &QTimer::timeout, this, [this, wait, since, then] {
        if (since.elapsed() < 180 || (!m_clipper->hasKeyboard() && since.elapsed() < 1000)) return;
        wait->deleteLater();
        wait->stop();
        then();
    });
    wait->start(20);
}

void ScreenshotApp::liveShot(Live kind, const QRect &rect, const QString &output, quint32 view, bool copy)
{
    Grab g;
    if (kind == Live::Region) g = m_grabber->region(rect, grabFlags(false));
    else if (kind == Live::Output) g = m_grabber->output(output, grabFlags(false));
    else g = m_grabber->view(view, grabFlags(true));
    if (!g.ok()) {
        fail(Grabber::explain(g.error));
        cancel();
        return;
    }
    deliver(g.image, copy, output);
}

void ScreenshotApp::windowNow(bool copyOnly)
{
    if (active()) return;
    if (!m_ipc->waitConnected(300)) { screenNow(copyOnly); return; }
    m_ipc->call(QStringLiteral("window-rules/get-focused-view"), {}, [this, copyOnly](const QJsonObject &r) {
        const QJsonObject info = r.value("result").toObject().value("info").toObject();
        // No window in use (the desktop has focus): the whole screen instead
        if (info.isEmpty() || info.value("role").toString() != QLatin1String("toplevel")) { screenNow(copyOnly); return; }
        const Grab g = m_grabber->view(quint32(info.value("id").toInt()), grabFlags(true));
        if (!g.ok()) { fail(Grabber::explain(g.error)); return; }
        QString output = info.value("output-name").toString();
        if (!screenNamed(output)) output = primaryName();
        const QImage image = g.image;
        flashThen(output, [this, image, copyOnly, output] { deliver(image, copyOnly, output); });
    });
}

void ScreenshotApp::screenNow(bool copyOnly)
{
    if (active()) return;
    focusedOutput([this, copyOnly](const QString &name) {
        const Grab g = m_grabber->output(name, grabFlags(false));
        if (!g.ok()) { fail(Grabber::explain(g.error)); return; }
        const QImage image = g.image;
        flashThen(name, [this, image, copyOnly, name] { deliver(image, copyOnly, name); });
    });
}

// ---- Asked by another program -----------------------------------------------------

void ScreenshotApp::askFirst(const QString &what, bool copyOnly, const QVariantMap &who)
{
    const QString program = who.value(QStringLiteral("program")).toString();
    const int pid = who.value(QStringLiteral("pid")).toInt();
    // One question at a time, and none in the middle of taking a picture
    if (active() || !m_asking.isEmpty()) {
        qWarning("ferrix-screenshot: refused a picture of the %s for %s (pid %d): already busy",
                 qPrintable(what), qPrintable(program), pid);
        return;
    }
    qInfo("ferrix-screenshot: %s (pid %d) wants a picture of the %s; asking", qPrintable(program), pid, qPrintable(what));
    m_asking = who;
    m_asking.insert(QStringLiteral("what"), what);
    m_asking.insert(QStringLiteral("copyOnly"), copyOnly);
    // On the screen in use: the card shows in that screen's overlay
    focusedOutput([this](const QString &name) {
        if (m_asking.isEmpty()) return;
        m_asking.insert(QStringLiteral("output"), name);
        emit askingChanged();
    });
}

void ScreenshotApp::answerAsking(bool allow)
{
    if (m_asking.isEmpty()) return;
    const QVariantMap a = m_asking;
    m_asking.clear();
    emit askingChanged();
    const QString what = a.value(QStringLiteral("what")).toString();
    qInfo("ferrix-screenshot: the person %s %s (pid %d) a picture of the %s", allow ? "allowed" : "didn't allow",
          qPrintable(a.value(QStringLiteral("program")).toString()), a.value(QStringLiteral("pid")).toInt(), qPrintable(what));
    if (!allow) return;
    // Once the card is gone and the keyboard is back with the window in use
    const bool copyOnly = a.value(QStringLiteral("copyOnly")).toBool();
    QTimer::singleShot(250, this, [this, what, copyOnly] {
        if (what == QLatin1String("window")) windowNow(copyOnly);
        else screenNow(copyOnly);
    });
}

// ---- After the shot ------------------------------------------------------------

void ScreenshotApp::shutter()
{
    if (!m_settings->shutterSound() || !QFileInfo::exists(kShutter)) return;
    const QString player = QStandardPaths::findExecutable(QStringLiteral("pw-play"));
    if (!player.isEmpty()) QProcess::startDetached(player, {kShutter});
}

void ScreenshotApp::deliver(const QImage &image, bool copyOnly, const QString &output)
{
    if (image.isNull()) {
        fail(tr("The picture came out empty."));
        cancel();
        return;
    }
    m_lastOutput = output;
    shutter();

    // The portal asked: a private file for the app that asked, nothing else
    if (m_areaReply) {
        const QString path = shots::privateFolder() + QStringLiteral("/portal-%1.png").arg(QRandomGenerator::system()->generate64(), 0, 36);
        const QString error = shots::writeImage(image, path, QStringLiteral("png"));
        auto reply = std::move(m_areaReply);
        m_areaReply = nullptr;
        end();
        reply(error.isEmpty(), error.isEmpty() ? path : QString());
        return;
    }

    // The clipboard first, while this app still has the keyboard
    const bool copied = (copyOnly || m_settings->copyToo()) && m_clipper->copy(image);
    end();

    const QString base = shots::baseName(QDateTime::currentDateTime());
    QString path, format;
    if (!copyOnly) {
        format = shots::canWrite(m_settings->format()) ? m_settings->format() : QStringLiteral("png");
        path = shots::uniquePath(m_settings->saveFolderPath(), base, shots::extensionFor(format));
    } else {
        // Copy only: a private copy, so the thumbnail can still be dragged, pinned or edited
        format = QStringLiteral("png");
        path = shots::uniquePath(shots::privateFolder(), base, QStringLiteral("png"));
    }
    const bool thumbnail = m_settings->thumbnail();
    if (thumbnail) showThumb(image, path, !copyOnly, copied);

    // PNG of a large screen takes a moment: write it on a worker
    ++m_saving;
    auto *watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher, path, copyOnly, thumbnail, copied] {
        --m_saving;
        const QString error = watcher->result();
        watcher->deleteLater();
        const bool ours = m_thumb.value("path").toString() == path;
        if (!error.isEmpty()) {
            fail(error);
            if (ours) { m_thumb["error"] = error; emit thumbChanged(); }
            return;
        }
        if (ours) { m_thumb["ready"] = true; emit thumbChanged(); }
        if (!thumbnail) {
            const QString folder = ShotSettings::folderLabel(QFileInfo(path).path());
            const uint id = copyOnly ? sendNotification(tr("Screenshot copied"), tr("It’s on the clipboard."), {"edit", tr("Edit")})
                                     : sendNotification(tr("Screenshot saved"),
                                                        tr("%1 in %2").arg(QFileInfo(path).fileName(), folder) + (copied ? tr(" · copied") : QString()),
                                                        {"edit", tr("Edit"), "show", tr("Show in Files")});
            if (id) m_notes.insert(id, {{"path", path}});
        }
    });
    watcher->setFuture(QtConcurrent::run([image, path, format] { return shots::writeImage(image, path, format); }));
}

void ScreenshotApp::showThumb(const QImage &image, const QString &path, bool saved, bool copied)
{
    m_thumbImage = image;
    if (ShotImages::instance()) ShotImages::instance()->set(QStringLiteral("thumb"), image);
    const qreal dpr = image.devicePixelRatio() > 0 ? image.devicePixelRatio() : 1.0;
    m_thumb = {{"shown", true}, {"path", path}, {"url", QUrl::fromLocalFile(path).toString(QUrl::FullyEncoded)},
               {"name", QFileInfo(path).fileName()},
               {"folder", saved ? ShotSettings::folderLabel(QFileInfo(path).path()) : QString()},
               {"saved", saved}, {"copied", copied}, {"ready", false}, {"error", QString()}, {"gen", ++m_thumbGen},
               {"width", qRound(image.width() / dpr)}, {"height", qRound(image.height() / dpr)},
               {"output", screenNamed(m_lastOutput) ? m_lastOutput : primaryName()}};
    emit thumbChanged();
    m_thumbTimer.start(5000);
}

void ScreenshotApp::showThumbForTest(const QString &path)
{
    const QImage image(path);
    if (image.isNull()) return;
    showThumb(image, path, true, true);
    m_thumb["ready"] = true;
    emit thumbChanged();
}

void ScreenshotApp::hideThumb()
{
    m_thumbTimer.stop();
    if (!m_thumb.value("shown").toBool()) return;
    m_thumb["shown"] = false;
    emit thumbChanged();
}

void ScreenshotApp::thumbAction(const QString &action)
{
    const QString path = m_thumb.value("path").toString();
    if (action == QLatin1String("hold")) { m_thumbTimer.stop(); return; }
    if (action == QLatin1String("release")) { if (m_thumb.value("shown").toBool()) m_thumbTimer.start(4000); return; }
    if (action == QLatin1String("save")) {
        // Copied only, then kept after all
        const QString format = shots::canWrite(m_settings->format()) ? m_settings->format() : QStringLiteral("png");
        const QString target = shots::uniquePath(m_settings->saveFolderPath(), QFileInfo(path).completeBaseName(), shots::extensionFor(format));
        const QString error = shots::writeImage(m_thumbImage, target, format);
        if (!error.isEmpty()) { fail(error); return; }
        m_thumb["path"] = target;
        m_thumb["url"] = QUrl::fromLocalFile(target).toString(QUrl::FullyEncoded);
        m_thumb["name"] = QFileInfo(target).fileName();
        m_thumb["folder"] = ShotSettings::folderLabel(QFileInfo(target).path());
        m_thumb["saved"] = true;
        emit thumbChanged();
        m_thumbTimer.start(5000);
        return;
    }
    const QImage image = m_thumbImage;
    hideThumb();
    if (action == QLatin1String("edit")) edit(path, QStringLiteral("markup"));
    else if (action == QLatin1String("text")) edit(path, QStringLiteral("text"));
    else if (action == QLatin1String("pin")) pinImage(image, path);
    else if (action == QLatin1String("show")) showInFiles(path);
    else if (action == QLatin1String("whiteboard")) sendToWhiteboard(path);
    // close, dropped: just goes
}

void ScreenshotApp::readText(const QImage &image)
{
    if (image.isNull()) return;
    if (!m_ocr) {
        m_ocr = makeFromModule(QStringLiteral("Ocr"), {});
        if (m_ocr) {
            m_ocr->setParent(this);
            if (!connect(m_ocr, SIGNAL(done(QVariantList)), this, SLOT(onOcrDone(QVariantList)))) {
                delete m_ocr;
                m_ocr = nullptr;
            }
        }
    }
    if (!m_ocr) {
        fail(tr("Reading text needs the screenshot editor’s text reader, which isn’t in this build."));
        return;
    }
    ++m_ocrJobs;
    if (!QMetaObject::invokeMethod(m_ocr, "recognize", Q_ARG(QImage, image), Q_ARG(QString, QStringLiteral("eng")))) {
        --m_ocrJobs;
        fail(tr("The text reader didn’t start."));
    }
}

void ScreenshotApp::onOcrDone(const QVariantList &lines)
{
    m_ocrJobs = qMax(0, m_ocrJobs - 1);
    QStringList text;
    for (const QVariant &l : lines) {
        const QString t = l.toMap().value("text").toString().trimmed();
        if (!t.isEmpty()) text << t;
    }
    if (text.isEmpty()) {
        sendNotification(tr("No text found"), tr("Ferrix couldn’t find any words there. Bigger, sharper text reads better."));
        return;
    }
    QGuiApplication::clipboard()->setText(text.join(QLatin1Char('\n')));
    sendNotification(tr("Text copied"), text.size() == 1 ? tr("1 line of text is on the clipboard.")
                                                         : tr("%1 lines of text are on the clipboard.").arg(text.size()));
}

// ---- Colour ------------------------------------------------------------------

void ScreenshotApp::pickColourAt(const QString &output, const QPointF &at)
{
    const QPoint pixel(qFloor(at.x()), qFloor(at.y()));
    const Frozen f = m_frozen.value(output);
    if (!f.image.rect().contains(pixel)) return;
    const QColor c = QColor::fromRgba(qUnpremultiply(f.image.pixel(pixel)));
    if (m_colourReply) {
        auto reply = std::move(m_colourReply);
        m_colourReply = nullptr;
        end();
        reply(true, c.redF(), c.greenF(), c.blueF());
        return;
    }
    showColour(colours::hex(c));
}

void ScreenshotApp::showColour(const QString &hex)
{
    const QColor c(hex);
    if (!c.isValid()) return;
    m_picked = colours::describe(c);
    QGuiApplication::clipboard()->setText(colours::hex(c));
    m_settings->addRecentColour(colours::hex(c));
    emit pickedChanged();
}

// ---- Scrolling -----------------------------------------------------------------

void ScreenshotApp::startScrolling()
{
    if (m_selection.width() < 8 || m_selection.height() < 8) { flashMessage(tr("Drag over the part that scrolls first")); return; }
    if (!m_scrollThread) {
        m_scrollThread = new QThread(this);
        m_scrollThread->setObjectName(QStringLiteral("scrolling capture"));
        m_scrollWorker = new ScrollWorker;
        m_scrollWorker->moveToThread(m_scrollThread);
        connect(m_scrollThread, &QThread::finished, m_scrollWorker, &QObject::deleteLater);
        connect(m_scrollWorker, &ScrollWorker::progress, this,
                [this](const QImage &preview, int screens, const QSize &size, int step, int frames) {
                    if (m_phase != QLatin1String("scrolling")) return;
                    if (!preview.isNull() && ShotImages::instance()) {
                        ShotImages::instance()->set(QStringLiteral("scroll"), preview);
                        ++m_scrollGen;
                    }
                    static const char *names[] = {"joining", "joining", "still", "up", "lost", "full"};
                    QString state = QString::fromLatin1(names[qBound(0, step, 5)]);
                    if (m_autoScroll.isActive() && m_autoWaiting) {
                        if (step == Stitcher::Joined) {
                            const int moved = size.height() - m_autoPushedHeight;
                            if (moved > 0) {
                                const qreal scale = m_frozen.contains(m_selectionOutput) ? m_frozen.value(m_selectionOutput).scale : 1.0;
                                const qreal perStep = qreal(moved) / m_autoSteps;
                                m_autoSteps = qBound(1, int(0.45 * m_selection.height() * scale / perStep), 10);
                            }
                            m_autoWaiting = false;
                        } else if (step == Stitcher::Same && m_autoPushTime.elapsed() > 300) {
                            m_autoWaiting = false;
                        } else if (step == Stitcher::Lost) {
                            // Too far for once: smaller pushes from here
                            m_autoSteps = qMax(1, m_autoSteps / 2);
                            m_autoWaiting = false;
                        }
                    }
                    if (step == Stitcher::Joined || step == Stitcher::First) m_sameInARow = 0;
                    else if (step == Stitcher::Same) ++m_sameInARow;
                    // Scrolling for the person and nothing moves any more: that's the end
                    if (m_autoScroll.isActive() && m_sameInARow >= 6) {
                        m_autoScroll.stop();
                        state = QStringLiteral("end");
                    }
                    if (step == Stitcher::Full) m_autoScroll.stop();
                    m_scroll = {{"screens", screens}, {"width", size.width()}, {"height", size.height()}, {"frames", frames},
                                {"state", state}, {"auto", m_autoScroll.isActive()}, {"gen", m_scrollGen}};
                    emit scrollChanged();
                }, Qt::QueuedConnection);
        connect(m_scrollWorker, &ScrollWorker::failed, this, [this](const QString &error) {
            if (m_phase != QLatin1String("scrolling")) return;
            fail(Grabber::explain(error));
            cancel();
        }, Qt::QueuedConnection);
        connect(m_scrollWorker, &ScrollWorker::finished, this, [this](const QImage &result) {
            if (m_phase != QLatin1String("finishing")) return;
            if (result.isNull()) { fail(tr("Nothing was captured.")); cancel(); return; }
            deliver(result, m_copyOnly, m_selectionOutput);
        }, Qt::QueuedConnection);
        m_scrollThread->start();
    }
    m_sameInARow = 0;
    m_scroll = {{"screens", 0}, {"width", m_selection.width()}, {"height", m_selection.height()}, {"frames", 0},
                {"state", "start"}, {"auto", false}, {"gen", m_scrollGen}};
    emit scrollChanged();
    setPhase(QStringLiteral("scrolling"));
    // Let the overlay step aside from the area before the first look
    const QRect rect = m_selection;
    QTimer::singleShot(120, this, [this, rect] {
        if (m_phase == QLatin1String("scrolling"))
            QMetaObject::invokeMethod(m_scrollWorker, "begin", Qt::QueuedConnection, Q_ARG(QRect, rect));
    });
}

void ScreenshotApp::scrollStep()
{
    if (m_phase != QLatin1String("scrolling") || !m_ipc->connected()) {
        m_autoScroll.stop();
        return;
    }
    // One push at a time: the next waits until this one has been looked at
    // (the progress handler above clears m_autoWaiting), or 2 s at most
    if (m_autoWaiting && m_autoPushTime.elapsed() < 2000) return;
    const int steps = m_autoSteps;
    m_autoWaiting = true;
    m_autoPushedHeight = m_scroll.value(QStringLiteral("height")).toInt();
    m_autoPushTime.start();
    const QPoint c = m_selection.center();
    m_ipc->call(QStringLiteral("ferrix-capture/scroll"), {{"x", c.x()}, {"y", c.y()}, {"delta", steps}}, [this](const QJsonObject &r) {
        if (r.contains("error") && m_autoScroll.isActive()) {
            m_autoScroll.stop();
            flashMessage(tr("Ferrix can’t scroll this for you; use the wheel."));
            m_scroll["auto"] = false;
            emit scrollChanged();
        }
    });
}

void ScreenshotApp::setAutoScroll(bool on)
{
    if (m_phase != QLatin1String("scrolling")) return;
    m_sameInARow = 0;
    if (on) {
        // Start small; the first push measures how far a wheel step moves this content
        m_autoSteps = 2;
        m_autoWaiting = false;
        m_autoScroll.start();
        scrollStep();
    } else {
        m_autoScroll.stop();
    }
    m_scroll["auto"] = on;
    emit scrollChanged();
}

void ScreenshotApp::finishScrolling()
{
    if (m_phase != QLatin1String("scrolling")) return;
    m_autoScroll.stop();
    setPhase(QStringLiteral("finishing"));
    QMetaObject::invokeMethod(m_scrollWorker, "finish", Qt::QueuedConnection);
}

// ---- Recording -----------------------------------------------------------------

QObject *ScreenshotApp::recorder()
{
    if (!m_recorderLooked && m_engine) {
        m_recorderLooked = true;
        // Only ask for the singleton when the module has one (the recorder's part
        // may not be in this build, and asking for a missing one warns)
        const int type = qmlTypeId("Ferrix.Screenshot", 1, 0, "Recorder");
        if (type >= 0) m_recorder = m_engine->singletonInstance<QObject *>(type);
        if (m_recorder && !connect(m_recorder, SIGNAL(finished(QString)), this, SLOT(onRecordingFinished(QString))))
            qWarning("ferrix-screenshot: the Recorder has no finished(QString) signal");
    }
    return m_recorder;
}

void ScreenshotApp::startRecording(const QVariantMap &what)
{
    QObject *rec = recorder();
    if (!rec) {
        fail(tr("Screen recording isn’t in this build yet."));
        cancel();
        return;
    }
    auto go = [this, what] {
        end();
        // The overlays are left out of captures anyway; this only lets them fade first
        QTimer::singleShot(60, this, [this, what] {
            if (QObject *r = recorder()) QMetaObject::invokeMethod(r, "start", Q_ARG(QVariantMap, what));
        });
    };
    if (m_settings->timer() > 0) countdownThen(go);
    else go();
}

void ScreenshotApp::stopRecording()
{
    if (QObject *r = recorder()) QMetaObject::invokeMethod(r, "stop");
}

void ScreenshotApp::onRecordingFinished(const QString &path)
{
    if (path.isEmpty()) return;
    if (QObject *o = makeFromModule(QStringLiteral("TrimWindow"), {{"source", path}})) {
        if (auto *w = qobject_cast<QWindow *>(o)) {
            paintWhole(w);
            if (!w->isVisible()) w->show();
            connect(w, &QWindow::visibleChanged, w, [w](bool shown) { if (!shown) w->deleteLater(); });
        }
        return;
    }
    const uint id = sendNotification(tr("Recording saved"), tr("%1 in %2").arg(QFileInfo(path).fileName(), ShotSettings::folderLabel(QFileInfo(path).path())),
                                     {"show", tr("Show in Files")});
    if (id) m_notes.insert(id, {{"path", path}});
}

// ---- The portal --------------------------------------------------------------------

void ScreenshotApp::pickArea(AreaReply reply)
{
    if (active()) { reply(false, QString()); return; }
    m_areaReply = std::move(reply);
    if (!begin(QStringLiteral("area"), QStringLiteral("pickArea"), false, true) && m_areaReply) {
        auto r = std::move(m_areaReply);
        m_areaReply = nullptr;
        r(false, QString());
    }
}

void ScreenshotApp::pickColour(ColourReply reply)
{
    if (active()) { reply(false, 0, 0, 0); return; }
    m_colourReply = std::move(reply);
    if (!begin(QStringLiteral("colour"), QStringLiteral("pickColour"), false, false) && m_colourReply) {
        auto r = std::move(m_colourReply);
        m_colourReply = nullptr;
        r(false, 0, 0, 0);
    }
}

// ---- Pins ------------------------------------------------------------------------

void ScreenshotApp::pin(const QString &path)
{
    QImageReader reader(path);
    reader.setAutoTransform(true);
    QImage image = reader.read();
    if (image.isNull()) {
        fail(tr("Couldn’t open %1 to pin it: %2").arg(QFileInfo(path).fileName(), reader.errorString()));
        return;
    }
    // Ferrix's own pictures carry their scale as resolution (144 dpi at 2×)
    qreal dpr = image.dotsPerMeterX() > 0 ? image.dotsPerMeterX() / 3779.5 : 1.0;
    dpr = qBound(1.0, qRound(dpr * 4) / 4.0, 4.0);
    image.setDevicePixelRatio(dpr);
    pinImage(image, path);
}

void ScreenshotApp::pinImage(const QImage &image, const QString &path)
{
    if (image.isNull()) return;
    const int id = ++m_pinSeq;
    if (ShotImages::instance()) ShotImages::instance()->set(QStringLiteral("pin/%1").arg(id), image);
    const qreal dpr = image.devicePixelRatio() > 0 ? image.devicePixelRatio() : 1.0;
    QString output = m_lastOutput;
    if (!screenNamed(output)) output = primaryName();
    m_pins << QVariantMap{{"id", id}, {"path", path}, {"width", qMax(1, qRound(image.width() / dpr))},
                          {"height", qMax(1, qRound(image.height() / dpr))}, {"output", output}, {"index", m_pins.size()}};
    emit pinsChanged();
}

void ScreenshotApp::closePin(int id)
{
    for (int i = 0; i < m_pins.size(); ++i) {
        if (m_pins.at(i).toMap().value("id").toInt() != id) continue;
        m_pins.removeAt(i);
        if (ShotImages::instance()) ShotImages::instance()->remove(QStringLiteral("pin/%1").arg(id));
        emit pinsChanged();
        return;
    }
}

// ---- For the editor and the thumbnail ----------------------------------------------

void ScreenshotApp::showInFiles(const QString &path)
{
    const QFileInfo fi(path);
    const QString folder = fi.isDir() ? fi.absoluteFilePath() : fi.absolutePath();
    if (!ferrix::launchApp(QStringLiteral("org.ferrix.Files"), {folder})) {
        const QString files = QStandardPaths::findExecutable(QStringLiteral("ferrix-files"));
        if (files.isEmpty() || !QProcess::startDetached(files, {folder})) notify(tr("Files didn’t start."));
    }
}

void ScreenshotApp::sendByMail(const QString &path)
{
    // A new message with the picture attached (attach= is how mail programs take files)
    const QString link = QStringLiteral("mailto:?attach=") + QString::fromUtf8(QUrl::toPercentEncoding(QUrl::fromLocalFile(path).toString()));
    if (!ferrix::launchApp(QStringLiteral("org.ferrix.Mail"), {link})) notify(tr("Mail didn’t start."));
}

void ScreenshotApp::sendToWhiteboard(const QString &path)
{
    if (!QFileInfo(path).isFile()) { notify(tr("There’s no picture at %1.").arg(path)); return; }
    // Whiteboard copies the picture into its board, so a private copy may go afterwards.
    // The path is its own argument: no shell in between.
    if (!m_whiteboard || !QProcess::startDetached(kWhiteboard, {QStringLiteral("--add-picture"), path}))
        notify(tr("Whiteboard didn’t start."));
}

QObject *ScreenshotApp::makeFromModule(const QString &type, const QVariantMap &props)
{
    if (!m_engine) return nullptr;
    QQmlComponent c(m_engine);
    c.loadFromModule("Ferrix.Screenshot", type);
    if (c.isError()) return nullptr;    // that part isn't in this build
    QObject *o = c.createWithInitialProperties(props);
    if (!o) qWarning("ferrix-screenshot: couldn't make %s: %s", qPrintable(type), qPrintable(c.errorString()));
    return o;
}

bool ScreenshotApp::editorAvailable() const
{
    if (m_editorKnown < 0) {
        m_editorKnown = 0;
        if (m_engine) {
            QQmlComponent c(m_engine);
            c.loadFromModule("Ferrix.Screenshot", "Editor");
            m_editorKnown = c.isError() ? 0 : 1;
        }
    }
    return m_editorKnown == 1;
}

bool ScreenshotApp::recorderAvailable() const
{
    return qmlTypeId("Ferrix.Screenshot", 1, 0, "Recorder") >= 0;
}

void ScreenshotApp::edit(const QString &path, const QString &mode)
{
    if (!QFileInfo(path).isFile()) { notify(tr("There’s no picture at %1.").arg(path)); return; }
    if (editorAvailable()) {
        QObject *o = makeFromModule(QStringLiteral("Editor"), {{"source", path}, {"startMode", mode}});
        if (auto *w = qobject_cast<QWindow *>(o)) {
            paintWhole(w);
            if (!w->isVisible()) w->show();
            w->raise();
            w->requestActivate();
            connect(w, &QWindow::visibleChanged, w, [w](bool shown) { if (!shown) w->deleteLater(); });
            return;
        }
        delete o;
    }
    // Without the editor: read the text straight away, or open the picture in its usual app
    if (mode == QLatin1String("text")) {
        readText(QImage(path));
        return;
    }
    const QString problem = ferrix::openDocument(path);
    if (!problem.isEmpty()) notify(problem);
}

bool ScreenshotApp::copyImage(const QString &path)
{
    const QImage image(path);
    if (image.isNull()) return false;
    QGuiApplication::clipboard()->setImage(image);
    return true;
}

void ScreenshotApp::copyText(const QString &text)
{
    QGuiApplication::clipboard()->setText(text);
}

void ScreenshotApp::notify(const QString &summary, const QString &body)
{
    sendNotification(summary, body);
}

void ScreenshotApp::paintWhole(QObject *window)
{
    auto *w = qobject_cast<QQuickWindow *>(window);
    if (!w || w->property("_ferrixWhole").toBool()) return;
    w->setProperty("_ferrixWhole", true);
    ferrix::paintWholeFrames(w);
}

void ScreenshotApp::setPointerHidden(QObject *item, bool hidden)
{
    if (!item) return;
    static const QCursor none = [] {
        QPixmap empty(16, 16);
        empty.fill(Qt::transparent);
        return QCursor(empty, 0, 0);
    }();
    const bool before = !m_pointerHiders.isEmpty();
    if (hidden && !m_pointerHiders.contains(item)) {
        m_pointerHiders.insert(item);
        connect(item, &QObject::destroyed, this, [this, item] { setPointerHidden(item, false); });
    } else if (!hidden) {
        m_pointerHiders.remove(item);
    }
    const bool after = !m_pointerHiders.isEmpty();
    if (before == after) return;
    if (!after) {
        QGuiApplication::restoreOverrideCursor();
        return;
    }
    QGuiApplication::setOverrideCursor(none);
    // A surface that has only just taken the pointer can miss the change: set
    // it again a few times while it's still wanted
    for (int ms : {120, 400, 900})
        QTimer::singleShot(ms, this, [this] { if (!m_pointerHiders.isEmpty()) QGuiApplication::changeOverrideCursor(none); });
}

uint ScreenshotApp::sendNotification(const QString &summary, const QString &body, const QStringList &actions, int urgency)
{
    QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"),
                                                       QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("Notify"));
    const QVariantMap hints{{QStringLiteral("urgency"), QVariant::fromValue(uchar(urgency))},
                            {QStringLiteral("desktop-entry"), QStringLiteral("org.ferrix.Screenshot")}};
    call << tr("Screenshot") << uint(0) << QStringLiteral("org.ferrix.Screenshot") << summary << body << actions << hints << int(-1);
    const QDBusMessage reply = QDBusConnection::sessionBus().call(call, QDBus::Block, 3000);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) return 0;
    return reply.arguments().first().toUInt();
}

void ScreenshotApp::fail(const QString &why)
{
    qWarning("ferrix-screenshot: %s", qPrintable(why));
    sendNotification(tr("Screenshot didn’t work"), why);
}

void ScreenshotApp::onNotificationAction(uint id, const QString &key)
{
    const QVariantMap note = m_notes.value(id);
    if (note.isEmpty()) return;
    const QString path = note.value("path").toString();
    if (key == QLatin1String("edit")) edit(path);
    else if (key == QLatin1String("show")) showInFiles(path);
}

void ScreenshotApp::onNotificationClosed(uint id, uint)
{
    m_notes.remove(id);
}

bool ScreenshotApp::busy() const
{
    if (active() || m_countdownTimer.isActive() || m_thumb.value("shown").toBool() || !m_pins.isEmpty() || m_saving > 0 || m_ocrJobs > 0
        || m_areaReply || m_colourReply || !m_asking.isEmpty())
        return true;
    if (m_recorder && m_recorder->property("recording").toBool()) return true;
    // Wayland's clipboard lives in the program that copied: leaving would empty it
    if (m_clipper->owns() || QGuiApplication::clipboard()->ownsClipboard()) return true;
    // The editor, the trim window, the recording bar… (the overlays and the
    // thumbnail's surface stay mapped and say so)
    for (QWindow *w : QGuiApplication::topLevelWindows())
        if (w->isVisible() && !w->property("permanentLayer").toBool()) return true;
    return false;
}
