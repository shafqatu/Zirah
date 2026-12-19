#include "displays.h"
#include "powerstate.h"
#include "screens.h"
#include "sunclock.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDate>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRect>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>
#include <algorithm>
#include <cmath>

using namespace ferrix::screens;

DisplayConfig::DisplayConfig(QObject *parent) : QObject(parent)
{
    refresh();
    reloadNight();
    readLamp();
    m_lampSoon.setSingleShot(true);
    connect(&m_lampSoon, &QTimer::timeout, this, &DisplayConfig::readLamp);
    m_news.start(this, [this](const QString &what) {
        if (what != QLatin1String("backlight")) return;
        // The echo of the slider here would pull it back under the finger: looked at once it rests
        m_lampSoon.start(m_lampAt.isValid() && m_lampAt.elapsed() < 600 ? 700 : 0);
    });
}

// Closing Control Panel while a change waits for Keep puts it back, as the
// countdown would have
DisplayConfig::~DisplayConfig()
{
    if (!m_pending.isEmpty()) revert();
}

static Output outputFrom(const QVariantMap &m)
{
    Output o;
    o.name = m.value("name").toString();
    o.make = m.value("make").toString();
    o.model = m.value("model").toString();
    o.serial = m.value("serial").toString();
    return o;
}

// The built-in screen's own rate while the battery keeps it slower, else 0
static double slowerOnBattery(const Output &o, const QString &saved)
{
    if (!o.builtIn() || !ferrix::power::read().onBattery) return 0;
    const QString kept = saved.section(u'@', 1), size = saved.section(u'@', 0, 0);
    const bool mine = size == QStringLiteral("%1x%2").arg(o.current.width).arg(o.current.height);
    const double plugged = mine ? kept.toDouble() : o.preferred.refresh;
    return plugged > o.current.refresh + 1 ? plugged : 0;
}

static QVariantMap modeMap(const Mode &m)
{
    return {{"width", m.width}, {"height", m.height}, {"refresh", m.refresh}, {"id", m.id()},
            {"preferred", m.preferred}, {"current", m.current}};
}

void DisplayConfig::refresh()
{
    m_outputs.clear();
    const QString exe = QStandardPaths::findExecutable("wlr-randr");
    if (exe.isEmpty() || qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY")) {
        m_available = false;
        m_error = exe.isEmpty() ? tr("wlr-randr isn't installed.") : tr("Screens can only be changed inside a Ferrix session.");
        emit changed();
        return;
    }
    QProcess p;
    p.start(exe, {"--json"});
    p.waitForFinished(4000);
    QList<Output> list = parse(p.readAllStandardOutput());
    if (p.exitCode() != 0 || list.isEmpty()) {
        m_available = false;
        m_error = tr("The compositor didn't list any screens.");
        emit changed();
        return;
    }
    const QJsonObject all = load();
    m_main = mainName(all, list);
    m_mirror = all.value("mirror").toBool() && list.size() > 1;
    // Left to right, as they sit
    std::stable_sort(list.begin(), list.end(), [](const Output &a, const Output &b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
    int n = 0;
    for (const Output &o : list) {
        QVariantList modes, sizes, rates;
        QStringList seen;
        QList<Mode> bySize = o.modes;
        std::stable_sort(bySize.begin(), bySize.end(), [](const Mode &a, const Mode &b) {
            return a.width * a.height > b.width * b.height || (a.width * a.height == b.width * b.height && a.refresh > b.refresh); });
        for (const Mode &m : o.modes) modes << modeMap(m);
        for (const Mode &m : bySize) {
            const QString key = QString("%1x%2").arg(m.width).arg(m.height);
            if (seen.contains(key)) continue;
            seen << key;
            // The highest refresh rate at that size
            sizes << QVariantMap{{"width", m.width}, {"height", m.height}, {"id", m.id()}, {"key", key},
                                 {"preferred", o.preferred.width == m.width && o.preferred.height == m.height},
                                 {"current", o.current.width == m.width && o.current.height == m.height}};
        }
        for (const Mode &m : bySize)
            if (m.width == o.current.width && m.height == o.current.height) rates << modeMap(m);
        // For screenshots of the laptop's and the monitor's drawings inside a
        // virtual machine: FERRIX_SCREEN_KIND=laptop or monitor (first screen)
        static const QString pretend = qEnvironmentVariable("FERRIX_SCREEN_KIND");
        const bool fakeLaptop = n == 0 && pretend == "laptop", fakeMonitor = n == 0 && pretend == "monitor";
        const bool builtIn = fakeLaptop || (!fakeMonitor && o.builtIn());
        const bool isVirtual = !fakeLaptop && !fakeMonitor && o.isVirtual();
        QString title = (o.make + " " + o.model).trimmed();
        if (builtIn) title = tr("Built-in screen");
        else if (fakeMonitor) title = QStringLiteral("27″ monitor");
        else if (isVirtual) title = tr("Virtual screen");
        else if (title.isEmpty() || title == "Unknown Unknown") title = o.name;
        const double inches = fakeLaptop ? 14 : fakeMonitor ? 27 : o.inches();
        m_outputs << QVariantMap{
            {"name", o.name}, {"key", o.key()}, {"number", ++n}, {"title", title}, {"description", o.description},
            {"make", o.make}, {"model", o.model}, {"serial", o.serial},
            {"builtIn", builtIn}, {"virtual", isVirtual}, {"enabled", o.enabled},
            {"x", o.x}, {"y", o.y}, {"w", o.logicalWidth()}, {"h", o.logicalHeight()},
            {"scale", o.scale}, {"transform", o.transform}, {"sideways", o.sideways()},
            {"inches", inches > 3 && inches < 100 ? qRound(inches) : 0},
            {"defaultScale", defaultScale(o)},
            {"current", modeMap(o.current)}, {"preferred", modeMap(o.preferred)},
            {"modes", modes}, {"sizes", sizes}, {"rates", rates},
            // The rate this screen has plugged in, while the battery keeps it slower (onbattery.h); 0: it isn't
            {"fasterPlugged", slowerOnBattery(o, savedFor(all, o).value("mode").toString())},
            // A VM window's size made even (screens.h: fittedMode), set as a custom mode
            {"fitted", o.fit.width ? QString("%1x%2").arg(o.fit.width).arg(o.fit.height) : QString()},
            {"main", o.name == m_main}};
    }
    m_available = true;
    m_error.clear();
    emit changed();
}

QVariantMap DisplayConfig::find(const QString &name) const
{
    for (const QVariant &v : m_outputs) if (v.toMap().value("name") == name) return v.toMap();
    return {};
}

QString DisplayConfig::run(const QStringList &args)
{
    QProcess p;
    p.start("wlr-randr", args);
    p.waitForFinished(5000);
    if (p.exitCode() != 0 || p.exitStatus() != QProcess::NormalExit) {
        const QString err = QString::fromUtf8(p.readAllStandardError()).trimmed();
        return err.isEmpty() ? tr("The screen didn't accept the change.") : tr("The screen didn't accept the change: %1").arg(err);
    }
    return {};
}

// Screens that touched this one's right or bottom edge move with it when its
// size in points changes, so nothing overlaps and no gap opens
QStringList DisplayConfig::neighbours(const QString &name, int newW, int newH) const
{
    const QVariantMap a = find(name);
    const int ax = a.value("x").toInt(), ay = a.value("y").toInt(), aw = a.value("w").toInt(), ah = a.value("h").toInt();
    QStringList args;
    for (const QVariant &v : m_outputs) {
        const QVariantMap b = v.toMap();
        if (b.value("name") == name || !b.value("enabled").toBool()) continue;
        int bx = b.value("x").toInt(), by = b.value("y").toInt();
        const int ox = bx, oy = by;
        if (bx >= ax + aw) bx += newW - aw;
        if (by >= ay + ah) by += newH - ah;
        if (bx != ox || by != oy) args << "--output" << b.value("name").toString() << "--pos" << QString("%1,%2").arg(bx).arg(by);
    }
    return args;
}

// Every screen's place is kept once there is more than one
void DisplayConfig::savePlaces()
{
    int on = 0;
    for (const QVariant &v : m_outputs) if (v.toMap().value("enabled").toBool()) ++on;
    if (on < 2) return;
    QJsonObject all = load();
    for (const QVariant &v : m_outputs) {
        const QVariantMap o = v.toMap();
        if (!o.value("enabled").toBool()) continue;
        all = withSaved(all, outputFrom(o), {{"x", o.value("x").toInt()}, {"y", o.value("y").toInt()}});
    }
    save(all);
}

QString DisplayConfig::setScale(const QString &name, double scale)
{
    const QVariantMap o = find(name);
    if (o.isEmpty()) return tr("That screen isn't connected any more.");
    if (scale < 0.5 || scale > 4) return tr("Sizes go from 50% to 400%.");
    const QVariantMap cur = o.value("current").toMap();
    const bool side = o.value("sideways").toBool();
    const int pw = side ? cur.value("height").toInt() : cur.value("width").toInt();
    const int ph = side ? cur.value("width").toInt() : cur.value("height").toInt();
    QStringList args{"--output", name, "--scale", QString::number(scale, 'f', 3)};
    args << neighbours(name, int(std::round(pw / scale)), int(std::round(ph / scale)));
    if (const QString why = run(args); !why.isEmpty()) return why;
    save(withSaved(load(), outputFrom(o), {{"scale", scale}}));
    refresh();
    savePlaces();
    return {};
}

static QString modeLabel(const QString &id)
{
    static const QRegularExpression re("^(\\d+)x(\\d+)@([0-9.]+)$");
    const auto m = re.match(id);
    if (!m.hasMatch()) return id;
    return QString("%1 × %2, %3 Hz").arg(m.captured(1), m.captured(2)).arg(std::round(m.captured(3).toDouble() * 100) / 100);
}

QString DisplayConfig::tryMode(const QString &name, const QString &mode)
{
    if (!m_pending.isEmpty()) keep();
    const QVariantMap o = find(name);
    if (o.isEmpty()) return tr("That screen isn't connected any more.");
    static const QRegularExpression re("^(\\d+)x(\\d+)@([0-9.]+)$");
    const auto m = re.match(mode);
    if (!m.hasMatch()) return tr("That isn't a screen mode.");
    const QVariantMap cur = o.value("current").toMap();
    const QString from = cur.value("id").toString();
    if (from == mode) return {};
    const int w = m.captured(1).toInt(), h = m.captured(2).toInt();
    const double scale = o.value("scale").toDouble();
    const bool side = o.value("sideways").toBool();
    const bool fitted = o.value("fitted").toString() == QString("%1x%2").arg(w).arg(h);
    QStringList args{"--output", name, fitted ? "--custom-mode" : "--mode", mode + "Hz"};
    args << neighbours(name, int(std::round((side ? h : w) / scale)), int(std::round((side ? w : h) / scale)));
    if (const QString why = run(args); !why.isEmpty()) return why;
    const bool sameSize = cur.value("width").toInt() == w && cur.value("height").toInt() == h;
    m_pending = {{"name", name}, {"what", sameSize ? "refresh" : "resolution"}, {"from", from}, {"to", mode},
                 {"fromLabel", modeLabel(from)}, {"toLabel", modeLabel(mode)}};
    refresh();
    emit pendingChanged();
    return {};
}

static QString rotationLabel(const QString &t)
{
    if (t == "90") return QObject::tr("turned right");
    if (t == "180") return QObject::tr("upside down");
    if (t == "270") return QObject::tr("turned left");
    return QObject::tr("normal");
}

QString DisplayConfig::tryTransform(const QString &name, const QString &transform)
{
    if (!m_pending.isEmpty()) keep();
    const QVariantMap o = find(name);
    if (o.isEmpty()) return tr("That screen isn't connected any more.");
    if (!QStringList{"normal", "90", "180", "270"}.contains(transform)) return tr("That isn't a rotation.");
    const QString from = o.value("transform").toString();
    if (from == transform) return {};
    const bool sideNow = from.contains("90") || from.contains("270"), sideNext = transform == "90" || transform == "270";
    const int w = o.value("w").toInt(), h = o.value("h").toInt();
    QStringList args{"--output", name, "--transform", transform};
    args << neighbours(name, sideNow != sideNext ? h : w, sideNow != sideNext ? w : h);
    if (const QString why = run(args); !why.isEmpty()) return why;
    m_pending = {{"name", name}, {"what", "rotation"}, {"from", from}, {"to", transform},
                 {"fromLabel", rotationLabel(from)}, {"toLabel", rotationLabel(transform)}};
    refresh();
    emit pendingChanged();
    return {};
}

void DisplayConfig::keep()
{
    if (m_pending.isEmpty()) return;
    const QVariantMap o = find(m_pending.value("name").toString());
    if (!o.isEmpty()) {
        const QString what = m_pending.value("what").toString();
        // The size in use is kept too, so the shell doesn't pick another Default for the new resolution
        save(withSaved(load(), outputFrom(o), {{what == "rotation" ? "transform" : "mode", m_pending.value("to").toString()},
                                               {"scale", o.value("scale").toDouble()}}));
        savePlaces();
    }
    m_pending.clear();
    emit pendingChanged();
}

void DisplayConfig::revert()
{
    if (m_pending.isEmpty()) return;
    const QVariantMap p = m_pending;
    m_pending.clear();
    const QString name = p.value("name").toString();
    const QVariantMap o = find(name);
    if (!o.isEmpty()) {
        const bool rotation = p.value("what") == "rotation";
        QStringList args{"--output", name};
        if (rotation) {
            const QString back = p.value("from").toString();
            const bool sideNow = o.value("sideways").toBool(), sideBack = back.contains("90") || back.contains("270");
            const int w = o.value("w").toInt(), h = o.value("h").toInt();
            args << "--transform" << back << neighbours(name, sideNow != sideBack ? h : w, sideNow != sideBack ? w : h);
        } else {
            static const QRegularExpression re("^(\\d+)x(\\d+)@([0-9.]+)$");
            const auto m = re.match(p.value("from").toString());
            if (m.hasMatch()) {
                const int w = m.captured(1).toInt(), h = m.captured(2).toInt();
                const double scale = o.value("scale").toDouble();
                const bool side = o.value("sideways").toBool();
                const bool fitted = o.value("fitted").toString() == QString("%1x%2").arg(w).arg(h);
                args << (fitted ? "--custom-mode" : "--mode") << p.value("from").toString() + "Hz"
                     << neighbours(name, int(std::round((side ? h : w) / scale)), int(std::round((side ? w : h) / scale)));
            }
        }
        run(args);
    }
    refresh();
    emit pendingChanged();
}

// A dragged screen goes beside another (left, right, above or below), where
// it overlaps none, as near as can be to where it was let go; tops, bottoms
// and middles snap when close
QString DisplayConfig::place(const QString &name, int x, int y)
{
    struct R { QString name; int x, y, w, h; };
    QList<R> rects;
    R a{};
    bool found = false;
    for (const QVariant &v : m_outputs) {
        const QVariantMap o = v.toMap();
        if (!o.value("enabled").toBool()) continue;
        const R r{o.value("name").toString(), o.value("x").toInt(), o.value("y").toInt(), o.value("w").toInt(), o.value("h").toInt()};
        if (r.name == name) { a = r; found = true; } else rects << r;
    }
    if (!found) return tr("That screen isn't connected any more.");
    if (rects.isEmpty()) return {};
    const auto overlaps = [&rects](int cx, int cy, int w, int h) {
        for (const R &b : rects) if (QRect(cx, cy, w, h).intersects(QRect(b.x, b.y, b.w, b.h))) return true;
        return false;
    };
    const auto snap = [](int v, std::initializer_list<int> to) { for (int t : to) if (std::abs(v - t) < 48) return t; return v; };
    double best = 1e18;
    int bx = a.x, by = a.y;
    for (const R &b : rects) {
        for (int side = 0; side < 4; ++side) {
            int cx, cy;
            if (side < 2) {   // right of b, left of b
                cx = side == 0 ? b.x + b.w : b.x - a.w;
                cy = std::clamp(y, b.y - a.h + 32, b.y + b.h - 32);
                cy = snap(cy, {b.y, b.y + b.h - a.h, b.y + (b.h - a.h) / 2});
            } else {          // below b, above b
                cy = side == 2 ? b.y + b.h : b.y - a.h;
                cx = std::clamp(x, b.x - a.w + 32, b.x + b.w - 32);
                cx = snap(cx, {b.x, b.x + b.w - a.w, b.x + (b.w - a.w) / 2});
            }
            if (overlaps(cx, cy, a.w, a.h)) continue;
            const double d = std::hypot(cx - x, cy - y);
            if (d < best) { best = d; bx = cx; by = cy; }
        }
    }
    if (best > 1e17) return tr("There's no room for the screen there.");
    // The top-left corner of everything stays at 0,0
    int minX = bx, minY = by;
    for (const R &b : rects) { minX = std::min(minX, b.x); minY = std::min(minY, b.y); }
    QStringList args;
    if (bx - minX != a.x || by - minY != a.y) args << "--output" << name << "--pos" << QString("%1,%2").arg(bx - minX).arg(by - minY);
    for (const R &b : rects)
        if (minX != 0 || minY != 0) args << "--output" << b.name << "--pos" << QString("%1,%2").arg(b.x - minX).arg(b.y - minY);
    if (args.isEmpty()) return {};
    if (const QString why = run(args); !why.isEmpty()) return why;
    refresh();
    savePlaces();
    return {};
}

void DisplayConfig::shell(const QString &method, const QVariantList &args)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected() || !bus.interface()->isServiceRegistered("org.ferrix.Shell")) return;
    QDBusMessage m = QDBusMessage::createMethodCall("org.ferrix.Shell", "/org/ferrix/Shell", "org.ferrix.Shell", method);
    m.setArguments(args);
    bus.call(m, QDBus::Block, 3000);
}

void DisplayConfig::setMain(const QString &name)
{
    const QVariantMap o = find(name);
    if (o.isEmpty() || name == m_main) return;
    QJsonObject all = load();
    all["main"] = o.value("key").toString();
    save(all);
    shell("ApplyDisplays");
    m_main = name;
    for (QVariant &v : m_outputs) { QVariantMap m = v.toMap(); m["main"] = m.value("name") == name; v = m; }
    emit changed();
}

void DisplayConfig::setMirror(bool on)
{
    if (on == m_mirror) return;
    QJsonObject all = load();
    all["mirror"] = on;
    save(all);
    shell("ApplyDisplays");
    m_mirror = on;
    emit changed();
    // The screens settle, then the page shows them as they are
    QTimer::singleShot(1500, this, &DisplayConfig::refresh);
}

// FERRIX_POWER_TEST_ROOT: a made-up computer, for tests and pictures (as Battery & Power's)
void DisplayConfig::readLamp()
{
    const ferrix::backlight::Lamp lamp = ferrix::backlight::read(qEnvironmentVariable("FERRIX_POWER_TEST_ROOT"));
    const bool same = lamp.device == m_lamp.device && lamp.max == m_lamp.max && lamp.now == m_lamp.now;
    m_lamp = lamp;
    if (!same) emit brightnessChanged();
}

void DisplayConfig::setBrightness(int percent)
{
    if (!m_lamp.present()) return;
    const int value = m_lamp.valueFor(percent);
    if (value == m_lamp.now) return;
    ferrix::backlight::set(m_lamp, percent);
    m_lamp.now = value;
    m_lampAt.start();
    emit brightnessChanged();
}

static QString shellJsonPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + "/ferrix/shell.json";
}

void DisplayConfig::reloadNight()
{
    QFile f(shellJsonPath());
    QJsonObject o;
    if (f.open(QIODevice::ReadOnly)) o = QJsonDocument::fromJson(f.read(256 * 1024)).object();
    const QJsonObject n = o.value("night").toObject();
    const ferrix::sunclock::Place place = ferrix::sunclock::place();
    double rise = 7, set = 19.5;
    const bool sun = ferrix::sunclock::sunTimes(place, QDate::currentDate(), rise, set);
    const QVariantMap night{{"on", o.value("nightLight").toBool()}, {"mode", n.value("mode").toString("sun")},
                            {"from", n.value("from").toString("19:30")}, {"to", n.value("to").toString("07:00")},
                            {"temperature", n.value("temperature").toInt(4000)},
                            {"known", place.known && sun}, {"city", place.city}, {"zone", place.zone},
                            {"rise", rise}, {"set", set}};
    if (night != m_night) { m_night = night; emit nightChanged(); }
}

void DisplayConfig::setNight(const QString &mode, const QString &from, const QString &to, int temperature)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.isConnected() && bus.interface()->isServiceRegistered("org.ferrix.Shell")) {
        shell("SetNightLightOptions", {mode, from, to, temperature});
    } else {
        // No desktop running (Control Panel on its own): the shell reads it at the next login
        QFile in(shellJsonPath());
        QJsonObject o;
        if (in.open(QIODevice::ReadOnly)) o = QJsonDocument::fromJson(in.read(256 * 1024)).object();
        in.close();
        o["night"] = QJsonObject{{"mode", mode}, {"from", from}, {"to", to}, {"temperature", temperature}};
        QDir().mkpath(QFileInfo(shellJsonPath()).path());
        QSaveFile out(shellJsonPath());
        if (out.open(QIODevice::WriteOnly)) { out.write(QJsonDocument(o).toJson()); out.commit(); }
    }
    reloadNight();
}
