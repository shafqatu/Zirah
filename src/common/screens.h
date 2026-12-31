#pragma once
// Screens: what Control Panel › Displays keeps for each screen in
// ~/.config/zirah/displays.json, the size Zirah picks for a screen nobody
// has chosen one for (its Default), and the screens as wlr-randr lists them.
// Used by the shell (it applies the file at login and when a screen is
// plugged in), Control Panel and the login screen.
//
// displays.json (version 2):
//   { "version": 2, "main": "<key>", "mirror": false,
//     "screens": { "<key>": { "mode": "1920x1080@60.000", "scale": 1.5,
//                             "x": 0, "y": 0, "transform": "normal" } } }
// A screen's key is its maker, model and serial number, so a monitor keeps
// its settings on any port; without a serial number, the port's name is
// used instead. The first version kept settings by port name at the top
// level; those are still read.

#include <algorithm>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QSaveFile>
#include <QStandardPaths>
#include <QString>
#include <QStringList>
#include <cmath>

namespace zirah::screens {

struct Mode {
    int width = 0, height = 0;
    double refresh = 0;     // Hz
    bool preferred = false, current = false;
    QString id() const { return QString("%1x%2@%3").arg(width).arg(height).arg(QString::number(refresh, 'f', 3)); }
};

struct Output {
    QString name, description, make, model, serial, transform = "normal";
    bool enabled = false;
    int x = 0, y = 0, widthMm = 0, heightMm = 0;
    double scale = 1;
    QList<Mode> modes;
    Mode current, preferred;
    Mode fit;   // a VM window's size made even (see fittedMode); empty for every other screen

    // Built into the computer: a laptop's or tablet's own panel
    bool builtIn() const { return name.startsWith("eDP") || name.startsWith("LVDS") || name.startsWith("DSI"); }
    // A virtual machine's screen
    bool isVirtual() const { return name.startsWith("Virtual") || make.contains("QEMU") || model.contains("QEMU") || make == "Red Hat, Inc." || make.contains("VMware") || make.contains("VirtualBox"); }
    bool hasSerial() const { return !serial.isEmpty() && serial != "(null)" && serial != "0"; }
    QString key() const { return (make + "|" + model + "|" + (hasSerial() ? serial : name)).trimmed(); }
    // Rotated a quarter turn: width and height swap on screen
    bool sideways() const { return transform.contains("90") || transform.contains("270"); }
    int logicalWidth() const { return int(std::round((sideways() ? current.height : current.width) / (scale > 0 ? scale : 1))); }
    int logicalHeight() const { return int(std::round((sideways() ? current.width : current.height) / (scale > 0 ? scale : 1))); }
    double inches() const { return std::hypot(widthMm, heightMm) / 25.4; }
};

// Zirah for Mac (mac/, src/mac): Apple's virtual screen tells nothing of
// its size, and its window has two pixels to the point on a Retina screen,
// one on others. The Mac app says which (host.json, kept by zirah-mac);
// until it has, a window 2400 pixels or wider is taken for a Retina one.
// 0 when this isn't Apple's virtual machine.
inline double appleVmScale(int pxW)
{
    QFile host(QStringLiteral("/run/zirah-mac/host.json"));
    if (host.open(QIODevice::ReadOnly)) {
        const double s = QJsonDocument::fromJson(host.read(1 << 16)).object().value(QLatin1String("scale")).toDouble();
        if (s >= 1 && s <= 3) return s;
    }
    static const bool apple = [] {
        QFile f(QStringLiteral("/sys/class/dmi/id/product_name"));
        return f.open(QIODevice::ReadOnly) && f.readAll().startsWith("Apple Virtualization");
    }();
    return apple ? (pxW >= 2400 ? 2 : 1) : 0;
}

// The Default size for a screen: about 110 dots per inch for what you see
// on a monitor, 120 on a laptop (it's closer to the eyes), in quarter steps
// from 100% to 300%, leaving at least 1024 points across.
inline double defaultScale(int pxW, int pxH, int mmW, int mmH, bool builtIn)
{
    if (pxW <= 0 || pxH <= 0) return 1;
    const double inches = std::hypot(mmW, mmH) / 25.4;
    double s;
    if (mmW <= 0 || mmH <= 0 || inches < 7 || inches > 90) {
        // No believable size (projectors, TVs, some virtual screens)
        s = pxW >= 3400 ? 2 : 1;
        if (const double mac = appleVmScale(pxW); mac > 0) return mac;   // as the Mac says, whole
    } else {
        const double ppi = std::hypot(pxW, pxH) / inches;
        s = std::round(ppi / (builtIn ? 120.0 : 110.0) * 4) / 4;
    }
    s = std::max(1.0, std::min(3.0, s));
    while (s > 1 && std::max(pxW, pxH) / s < 1024) s -= 0.25;
    return s;
}
inline double defaultScale(const Output &o)
{
    const Mode &m = o.preferred.width ? o.preferred : o.current;
    return defaultScale(m.width, m.height, o.widthMm, o.heightMm, o.builtIn());
}

// A virtual machine's window on a Retina screen (two pixels to the point:
// 200 dots per inch or more, by the window's pixels and the millimetres the
// host gives for it) is always an even number of pixels each way. QEMU 11.1
// in full screen on a Mac with a notch asks for the area below the notch,
// which can end half a point down (1073.5 points: 2147 pixels), while macOS
// makes the window 1073 points (2146 pixels). QEMU then squeezes 2147 rows
// into 2146 for each patch it redraws, so rows near the edge jump by one:
// a line at the bottom of the screen that blinks as things redraw (12 Dec
// 2026). Such a screen runs at the even size one pixel smaller instead; it
// isn't one of the screen's modes, so it is set as a custom mode.
inline Mode fittedMode(const Output &o, const Mode &asked)
{
    if (!o.isVirtual() || asked.width <= 0 || asked.height <= 0 || o.widthMm <= 0) return {};
    if (asked.width % 2 == 0 && asked.height % 2 == 0) return {};
    if (asked.width / (o.widthMm / 25.4) < 200) return {};
    Mode m = asked;
    m.width -= m.width % 2;
    m.height -= m.height % 2;
    m.preferred = true;
    m.current = false;
    return m;
}

// The size the kernel offers a virtual screen first (its sysfs "modes" list).
// A VM window that changes size (Zirah for Mac's window going full screen or
// being resized: Apple's framework tells the guest at once) changes the
// kernel's list, but wlroots 0.18 reads a connected screen's modes only when
// it first lights it, so Wayfire keeps offering the old size (16 Dec 2026).
// The kernel's first mode is the window's size now; empty if unreadable.
inline Mode kernelPreferred(const QString &output)
{
    const QDir drm(QStringLiteral("/sys/class/drm"));
    for (const QString &card : drm.entryList({QStringLiteral("card*-") + output}, QDir::AllEntries | QDir::System)) {
        QFile f(drm.filePath(card + QStringLiteral("/modes")));
        if (!f.open(QIODevice::ReadOnly)) continue;
        const QByteArray first = f.readAll().split('\n').value(0).trimmed();   // "3416x2066"
        const QList<QByteArray> wh = first.split('x');
        if (wh.size() != 2) continue;
        bool okW = false, okH = false;
        const int w = wh[0].toInt(&okW), h = wh[1].toInt(&okH);
        if (okW && okH && w > 0 && h > 0) return Mode{w, h, 60.0, true, false};
    }
    return {};
}

// On battery a laptop's fast panel runs at 60 pictures a second: the same
// size at the rate nearest 60 (from 47; some panels offer 48 or 59.97). A
// panel that has none, or runs no faster than 75 anyway, stays as it is.
inline Mode batteryMode(const Output &o, const Mode &m)
{
    if (!o.builtIn() || m.refresh <= 75) return m;
    Mode best;
    for (const Mode &x : o.modes)
        if (x.width == m.width && x.height == m.height && x.refresh >= 47 && x.refresh <= 75
            && (!best.width || std::abs(x.refresh - 60) < std::abs(best.refresh - 60))) best = x;
    return best.width ? best : m;
}

// wlr-randr's words for putting a screen in a mode: the fitted size goes as
// a custom mode (wlroots lists it only while it's in use)
inline QStringList modeArgs(const Output &o, const Mode &m)
{
    const bool custom = o.fit.width && m.width == o.fit.width && m.height == o.fit.height;
    return {custom ? QStringLiteral("--custom-mode") : QStringLiteral("--mode"), m.id() + QStringLiteral("Hz")};
}

// Zirah Remote's covered screen (src/capture/cover.hpp) puts a headless twin
// beside each of this computer's screens while someone uses it from another
// computer: they aren't this computer's screens, so nothing here lists or
// sets them (a compositor with headless outputs only, as in tests, keeps them)
inline bool coverTwin(const QString &name) { return name.startsWith(QLatin1String("HEADLESS-")); }

inline QList<Output> parseAll(const QByteArray &json);

// wlr-randr --json, without the covered screen's twins
inline QList<Output> parse(const QByteArray &json)
{
    QList<Output> list = parseAll(json);
    if (std::any_of(list.cbegin(), list.cend(), [](const Output &o) { return !coverTwin(o.name); }))
        list.removeIf([](const Output &o) { return coverTwin(o.name); });
    return list;
}

// wlr-randr --json, every output
inline QList<Output> parseAll(const QByteArray &json)
{
    QList<Output> list;
    for (const QJsonValue &v : QJsonDocument::fromJson(json).array()) {
        const QJsonObject j = v.toObject();
        Output o;
        o.name = j.value("name").toString();
        o.description = j.value("description").toString();
        o.make = j.value("make").toString();
        o.model = j.value("model").toString();
        o.serial = j.value("serial").toString();
        o.enabled = j.value("enabled").toBool();
        o.x = j.value("position").toObject().value("x").toInt();
        o.y = j.value("position").toObject().value("y").toInt();
        o.widthMm = j.value("physical_size").toObject().value("width").toInt();
        o.heightMm = j.value("physical_size").toObject().value("height").toInt();
        o.scale = j.value("scale").toDouble(1);
        o.transform = j.value("transform").toString("normal");
        for (const QJsonValue &mv : j.value("modes").toArray()) {
            const QJsonObject m = mv.toObject();
            Mode mode{m.value("width").toInt(), m.value("height").toInt(), m.value("refresh").toDouble(),
                      m.value("preferred").toBool(), m.value("current").toBool()};
            o.modes << mode;
            if (mode.current) o.current = mode;
            if (mode.preferred && !o.preferred.width) o.preferred = mode;
        }
        // A VM window that changed size: the kernel's first mode is its size
        // now, while wlroots still lists the old one first (kernelPreferred);
        // it goes as a custom mode, like the fitted size below
        Mode asked = o.preferred;
        if (o.isVirtual() && o.preferred.width) {
            const Mode k = kernelPreferred(o.name);
            if (k.width && (k.width != asked.width || k.height != asked.height)) asked = k;
        }
        Mode fit = fittedMode(o, asked);
        if (!fit.width && (asked.width != o.preferred.width || asked.height != o.preferred.height)) fit = asked;
        // A VM window on a Retina screen: the fitted size takes the odd one's
        // place as the screen's own; the odd one stays listed only while in use
        if (fit.width) {
            const Mode odd = o.preferred;
            QList<Mode> modes;
            for (Mode m : std::as_const(o.modes)) {
                const bool isOdd = m.width == odd.width && m.height == odd.height;
                if (isOdd && !m.current) continue;
                m.preferred = !o.fit.width && m.width == fit.width && m.height == fit.height;
                if (m.preferred) o.fit = m;
                modes << m;
            }
            if (!o.fit.width) { o.fit = fit; modes.prepend(fit); }
            o.modes = modes;
            o.preferred = o.fit;
        }
        list << o;
    }
    return list;
}

inline QString settingsPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + "/zirah/displays.json";
}

// The whole file, in version 2's shape (the first version is folded in)
inline QJsonObject load(const QString &path = settingsPath())
{
    QFile f(path);
    QJsonObject all;
    if (f.open(QIODevice::ReadOnly)) all = QJsonDocument::fromJson(f.read(256 * 1024)).object();
    if (all.value("version").toInt() >= 2) return all;
    QJsonObject screens;
    for (auto it = all.begin(); it != all.end(); ++it)
        if (it.value().isObject()) screens[it.key()] = it.value();
    return QJsonObject{{"version", 2}, {"screens", screens}};
}

inline bool save(const QJsonObject &all, const QString &path = settingsPath())
{
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly)) return false;
    QJsonObject o = all;
    o["version"] = 2;
    out.write(QJsonDocument(o).toJson());
    return out.commit();
}

// What was kept for this screen: by its key, or by its port (first version)
inline QJsonObject savedFor(const QJsonObject &all, const Output &o)
{
    const QJsonObject screens = all.value("screens").toObject();
    if (screens.contains(o.key())) return screens.value(o.key()).toObject();
    return screens.value(o.name).toObject();
}

inline QJsonObject withSaved(QJsonObject all, const Output &o, const QJsonObject &changes)
{
    QJsonObject screens = all.value("screens").toObject();
    QJsonObject mine = savedFor(all, o);
    screens.remove(o.name);   // the first version's entry moves to the key
    for (auto it = changes.begin(); it != changes.end(); ++it) mine[it.key()] = it.value();
    screens[o.key()] = mine;
    all["screens"] = screens;
    return all;
}

// The screen the top bar and the dock are on: the one kept as "main" if it's
// connected, else the built-in screen, else the leftmost
inline QString mainName(const QJsonObject &all, const QList<Output> &outputs)
{
    const QString key = all.value("main").toString();
    for (const Output &o : outputs) if (o.enabled && !key.isEmpty() && (o.key() == key || o.name == key)) return o.name;
    for (const Output &o : outputs) if (o.enabled && o.builtIn()) return o.name;
    const Output *left = nullptr;
    for (const Output &o : outputs)
        if (o.enabled && (!left || o.x < left->x || (o.x == left->x && o.y < left->y))) left = &o;
    if (left) return left->name;
    return outputs.isEmpty() ? QString() : outputs.first().name;
}

} // namespace zirah::screens
