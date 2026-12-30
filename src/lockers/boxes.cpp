#include "boxes.h"
#include "lent.h"
#include "boxpm.h"
#include "boxshm.h"
#include "commands.h"
#include "doorsrules.h"
#include "engine.h"
#include "registry.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDir>
#include <QFile>
#include <QDateTime>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTimer>

#include <algorithm>
#include <memory>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace lockers
{
// role names of the apps model
static const QStringList appRoles{"key", "name", "comment", "icon", "iconPath", "exec", "wmClass", "dock", "search", "exported",
                                  "terminal", "categories", "mimeTypes", "letter", "hue"};

// "Apps in your Linux boxes" written again (zirah-box-doors router), not waited for
static void routerChanged()
{
    QProcess::startDetached(QStringLiteral("/usr/libexec/zirah/zirah-box-doors"), {QStringLiteral("router")});
}

struct System { QString key, name, version, image, note, pm; };

// The Electronics box: Debian 13 with the tools for FPGA, microcontroller and
// circuit work, downloaded inside the box when it's made (never into Zirah).
// Sizes: Debian 13's arm64 packages above a toolbox image, measured 8 Dec 2026
// (x86-64's are about the same).
static const QString kElectronicsImage = QStringLiteral("quay.io/toolbx-images/debian-toolbox:13");
static const QStringList kElectronicsTools{
    // circuits and boards; FPGA flow (Lattice iCE40/ECP5, Gowin) and simulation
    "kicad", "kicad-symbols", "kicad-footprints", "kicad-templates", "ngspice", "klayout",
    "yosys", "nextpnr-ice40", "nextpnr-ecp5", "nextpnr-gowin", "python3-apycula", "fpga-icestorm", "fpga-trellis", "openfpgaloader",
    "verilator", "iverilog", "ghdl", "gtkwave",
    // probes, programmers, logic analysers, serial ports, debugging
    "openocd", "python3-pyocd", "sigrok-cli", "pulseview", "sigrok-firmware-fx2lafw", "picocom", "minicom", "python3-serial",
    "avrdude", "dfu-util", "esptool", "stlink-tools", "flashrom", "usbutils", "gdb-multiarch",
    // Verilator's --build and most projects' Makefiles
    "make",
    // the box's own X server, for apps that only draw with X11 (KiCad; see "Apps that need X11"),
    // and the X libraries Zirah's xwayland-satellite uses there
    "xwayland", "libxcb1", "libxcb-cursor0", "libegl1", "libgl1-mesa-dri"};
struct Extra { const char *key, *name, *size; QStringList packages; };
static const QList<Extra> &electronicsExtras()
{
    static const QList<Extra> list{
        {"mcu", QT_TRANSLATE_NOOP("Boxes", "Compilers for ARM and AVR chips"), "157 MB",
         {"gcc-arm-none-eabi", "libnewlib-arm-none-eabi", "gcc-avr", "avr-libc"}},
        {"kicad3d", QT_TRANSLATE_NOOP("Boxes", "KiCad’s 3D models"), "348 MB", {"kicad-packages3d"}}};
    return list;
}
// The apps of the Electronics box put in search when it's ready (KLayout's
// entry is called "Klayout, viewer and editor of mask layouts")
static const QStringList kElectronicsSearch{"KiCad", "PulseView", "GTKWave", "KLayout"};
static const QList<System> &catalog()
{
    // Toolbox images: made for running as a person's own account, with sudo
    static const QList<System> list{
        {"ubuntu", "Ubuntu", "26.04 LTS", "quay.io/toolbx/ubuntu-toolbox:26.04", QT_TRANSLATE_NOOP("Boxes", "Apps made for Ubuntu"), "apt"},
        {"fedora", "Fedora", "45", "registry.fedoraproject.org/fedora-toolbox:45", QT_TRANSLATE_NOOP("Boxes", "Apps made for Fedora"), "dnf"},
        {"debian", "Debian", "13", "quay.io/toolbx-images/debian-toolbox:13", QT_TRANSLATE_NOOP("Boxes", "Same base as Zirah"), "apt"},
        {"arch", "Arch Linux", "", "quay.io/toolbx/arch-toolbox:latest", QT_TRANSLATE_NOOP("Boxes", "Newest versions"), "pacman"},
        {"opensuse", "openSUSE", "Tumbleweed", "registry.opensuse.org/opensuse/toolbox:latest", QT_TRANSLATE_NOOP("Boxes", "Rolling, tested in batches"), "zypper"},
        {"rocky", "Rocky Linux", "9", "quay.io/toolbx-images/rockylinux-toolbox:9", QT_TRANSLATE_NOOP("Boxes", "Tools made for Red Hat"), "dnf"},
        {"alpine", "Alpine", "", "quay.io/toolbx-images/alpine-toolbox:edge", QT_TRANSLATE_NOOP("Boxes", "Small, for command-line tools"), "apk"},
        {"electronics", QT_TRANSLATE_NOOP("Boxes", "Electronics"), "", kElectronicsImage, QT_TRANSLATE_NOOP("Boxes", "FPGA, boards, circuits"), "apt"},
        {"other", QT_TRANSLATE_NOOP("Boxes", "Other image…"), "", "", QT_TRANSLATE_NOOP("Boxes", "Any toolbox image"), ""}};
    return list;
}

Boxes *Boxes::instance()
{
    static Boxes *b = new Boxes(nullptr);
    return b;
}

static QString runtimePath()
{
    QString r = qEnvironmentVariable("XDG_RUNTIME_DIR");
    return r.isEmpty() ? "/run/user/" + QString::number(getuid()) : r;
}
static QString switchesFile() { return QDir::homePath() + "/.config/zirah/lockers/box-devices.json"; }
static QString x11File() { return QDir::homePath() + "/.config/zirah/lockers/x11-boxes"; }
static QString seenFile() { return QDir::homePath() + "/.config/zirah/lockers/box-devices-seen.json"; }
static QString idleFile() { return QDir::homePath() + "/.config/zirah/lockers/box-idle.json"; }
static QString idleStateFile() { return runtimePath() + "/zirah-lockers/box-idle.json"; }
static QString hardwareStateFile() { return runtimePath() + "/zirah-lockers/box-devices.json"; }
static const QString kHardwareFlag = QStringLiteral("/etc/zirah/devboards");

Boxes::Boxes(QObject *parent) : QObject(parent), m_apps(new zirah::RowsModel(appRoles, this))
{
    connect(Engine::instance(), &Engine::itemsUpdated, this, [this] {
        // A box that went away
        if (!m_current.isEmpty() && Engine::instance()->item(m_current).isEmpty()) { m_current.clear(); watchApps({}); emit currentChanged(); }
        // Started (again) while its page is open: its apps, and its folders to watch, are new
        if (const QVariantMap it = Engine::instance()->item(m_current); !m_current.isEmpty() && it.value("running").toBool() && it.value("startedAt").toDouble() != m_startedAt) {
            m_startedAt = it.value("startedAt").toDouble();
            scan();
        }
        // Boxes made with USB devices before the switch could change after
        // making: their switch is on, once (the person may turn it off)
        QFile sf(seenFile());
        QStringList on = switches(), seen = sf.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(sf.read(65536)).toVariant().toStringList() : QStringList();
        sf.close();
        bool changed = false;
        const zirah::RowsModel *items = Engine::instance()->items();
        for (int i = 0; i < items->count(); ++i) {
            const QVariantMap it = items->get(i);
            const QString name = it.value("name").toString();
            if (it.value("kind").toString() != "box" || !it.value("uses").toStringList().contains("usb") || seen.contains(name)) continue;
            seen << name;
            if (!on.contains(name)) on << name;
            changed = true;
        }
        if (changed) {
            QSaveFile f(seenFile());
            if (f.open(QIODevice::WriteOnly)) { f.write(QJsonDocument::fromVariant(seen).toJson(QJsonDocument::Compact)); f.commit(); }
            writeSwitches(on);
        }
    });
    // Apps added or removed by someone else (apt in the box's terminal): looked
    // for again once its folders have been quiet for a moment
    m_appsTimer.setSingleShot(true);
    m_appsTimer.setInterval(1500);
    connect(&m_appsTimer, &QTimer::timeout, this, &Boxes::scan);
    connect(&m_appsWatch, &QFileSystemWatcher::directoryChanged, this, [this] { m_appsTimer.start(); });
    // USB and serial devices: the agent's report, the switches and the computer's flag
    for (const QString &dir : {QFileInfo(hardwareStateFile()).path(), QFileInfo(switchesFile()).path(), QStringLiteral("/etc/zirah")}) {
        QDir().mkpath(dir);
        m_hwWatch.addPath(dir);
    }
    connect(&m_hwWatch, &QFileSystemWatcher::directoryChanged, this, [this] { readHardware(); readIdle(); emit x11Changed(); });
    connect(&m_hwWatch, &QFileSystemWatcher::fileChanged, this, [this] { readHardware(); });
    readHardware();
    readIdle();
    readLevel();
    QDBusConnection::systemBus().connect("org.zirah.Security", "/org/zirah/Security", "org.zirah.Security1", "Changed", this, SLOT(securityChanged()));
}

// Standard or Strict, from the security service (its own file is root's)
void Boxes::readLevel()
{
    QDBusMessage m = QDBusMessage::createMethodCall("org.zirah.Security", "/org/zirah/Security", "org.zirah.Security1", "Status");
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w](QDBusPendingCallWatcher *) {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty()) return;
        const bool strict = QJsonDocument::fromJson(r.arguments().first().toString().toUtf8()).object().value("level").toString() == "strict";
        if (strict == m_strict) return;
        m_strict = strict;
        readHardware();
    });
}

// ---------------------------------------------------------------- stopping by themselves

void Boxes::readIdle()
{
    auto object = [](const QString &path) {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.read(1 << 20)).object() : QJsonObject();
    };
    QVariantMap idle;
    if (const QString sample = qEnvironmentVariable("ZIRAH_LOCKERS_SAMPLE"); !sample.isEmpty()) {
        idle = object(sample).value("idle").toObject().toVariantMap();
        QVariantMap stopped;   // in the sample: minutes ago
        for (const auto &[box, ago] : idle.value("stopped").toMap().asKeyValueRange()) stopped.insert(box, QDateTime::currentMSecsSinceEpoch() - ago.toDouble() * 60000);
        idle.insert("stopped", stopped);
    } else {
        // The agent's report (boxidle.cpp); none while it isn't running
        idle = object(idleStateFile()).toVariantMap();
        idle.insert("minutes", object(idleFile()).value("boxes").toObject().toVariantMap());
    }
    if (idle == m_idle) return;
    m_idle = idle;
    emit idleChanged();
}

void Boxes::lookIdle()
{
    // A file beside the agent's report, touched: the agent watches the folder.
    // Both its times, as touch does: with one alone (QFile::setFileTime) the
    // kernel calls it a write, which Qt's folder watching doesn't listen for
    const QString path = runtimePath() + "/zirah-lockers/box-idle.look";
    if (utimensat(AT_FDCWD, QFile::encodeName(path).constData(), nullptr, 0) != 0) QFile(path).open(QIODevice::WriteOnly);
}

void Boxes::setStopIdle(const QString &name, int minutes)
{
    QVariantMap boxes = m_idle.value("minutes").toMap();
    if (minutes > 0) boxes.insert(name, minutes); else boxes.remove(name);
    // No box with the switch on: no file (the agent ends; its path unit starts
    // it again when there is one)
    if (boxes.isEmpty()) {
        QFile::remove(idleFile());
    } else {
        QDir().mkpath(QFileInfo(idleFile()).path());
        QSaveFile f(idleFile());
        if (f.open(QIODevice::WriteOnly)) {
            f.write(QJsonDocument(QJsonObject{{"boxes", QJsonObject::fromVariantMap(boxes)}}).toJson());
            f.commit();
        }
    }
    readIdle();
}

// ---------------------------------------------------------------- USB and serial devices

QStringList Boxes::switches() const
{
    QFile f(switchesFile());
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.read(65536)).object().value("boxes").toVariant().toStringList();
}

void Boxes::writeSwitches(const QStringList &boxes)
{
    // No box with the switch: no file (the agent takes the devices out of the
    // boxes and stops; its path unit starts it again when there is one)
    if (boxes.isEmpty()) {
        QFile::remove(switchesFile());
    } else {
        QDir().mkpath(QFileInfo(switchesFile()).path());
        QSaveFile f(switchesFile());
        if (f.open(QIODevice::WriteOnly)) {
            f.write(QJsonDocument(QJsonObject{{"boxes", QJsonArray::fromStringList(boxes)}}).toJson());
            f.commit();
        }
    }
    readHardware();
}

void Boxes::readHardware()
{
    QVariantMap hw;
    if (const QString sample = qEnvironmentVariable("ZIRAH_LOCKERS_SAMPLE"); !sample.isEmpty()) {
        QFile f(sample);
        if (f.open(QIODevice::ReadOnly)) hw = QJsonDocument::fromJson(f.readAll()).object().value("hardware").toObject().toVariantMap();
    } else {
        QFile st(hardwareStateFile());
        QJsonObject state;
        if (st.open(QIODevice::ReadOnly)) state = QJsonDocument::fromJson(st.read(1 << 20)).object();
        if (QFile::exists(hardwareStateFile()) && !m_hwWatch.files().contains(hardwareStateFile())) m_hwWatch.addPath(hardwareStateFile());
        hw.insert("devices", state.value("devices").toVariant());
        hw.insert("boxes", state.value("boxes").toVariant());
        hw.insert("running", !state.isEmpty() && QDateTime::currentMSecsSinceEpoch() - qint64(state.value("updated").toDouble()) < 90000);
        hw.insert("computer", QFile::exists(kHardwareFlag));
        hw.insert("switches", switches());
        hw.insert("strict", m_strict);
    }
    hw.insert("asking", m_hardware.value("asking", false));
    if (hw != m_hardware) {
        m_hardware = hw;
        emit hardwareChanged();
    }
}

void Boxes::askComputer(bool on, std::function<void(bool)> done)
{
    m_hardware.insert("asking", true);
    emit hardwareChanged();
    QDBusMessage m = QDBusMessage::createMethodCall("org.zirah.VmUsb", "/org/zirah/VmUsb", "org.zirah.VmUsb1", "SetBoxDevices");
    m << on;
    // The password card may be up for a while
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 3 * 60 * 1000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, on, done](QDBusPendingCallWatcher *) {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        m_hardware.insert("asking", false);
        const bool ok = r.type() == QDBusMessage::ReplyMessage;
        if (!ok) emit message(r.errorMessage().isEmpty() ? tr("Hardware access wasn’t changed.") : r.errorMessage());
        else emit message(on ? tr("Debug probes, JTAG cables and serial ports work in Linux boxes now, on this computer.")
                             : tr("Linux boxes on this computer can’t use debug probes, JTAG cables or serial ports now."));
        readHardware();
        emit hardwareChanged();
        if (done) done(ok);
    });
}

void Boxes::setDevices(const QString &name, bool on)
{
    readLevel();
    if (!on) {
        QStringList boxes = switches();
        boxes.removeAll(name);
        writeSwitches(boxes);
        return;
    }
    auto add = [this, name] {
        QStringList b = switches();
        if (!b.contains(name)) b << name;
        writeSwitches(b);
    };
    if (QFile::exists(kHardwareFlag)) add();
    else askComputer(true, [add](bool ok) { if (ok) add(); });
}

bool Boxes::x11Available() const
{
    return !qEnvironmentVariable("ZIRAH_LOCKERS_SAMPLE").isEmpty() || QFileInfo(QStringLiteral("/usr/libexec/zirah/xwayland-satellite")).isExecutable();
}

QStringList Boxes::x11Boxes() const
{
    if (const QString sample = qEnvironmentVariable("ZIRAH_LOCKERS_SAMPLE"); !sample.isEmpty()) {
        QFile f(sample);
        return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object().value("x11Boxes").toVariant().toStringList() : QStringList();
    }
    QFile f(x11File());
    if (!f.open(QIODevice::ReadOnly)) return {};
    QStringList out;
    for (const QByteArray &l : f.read(65536).split('\n'))
        if (!l.trimmed().isEmpty()) out << QString::fromUtf8(l.trimmed());
    return out;
}

void Boxes::setX11(const QString &name, bool on)
{
    auto write = [this, name](bool add) {
        QStringList boxes = x11Boxes();
        boxes.removeAll(name);
        if (add) boxes << name;
        QDir().mkpath(QFileInfo(x11File()).path());
        if (boxes.isEmpty()) QFile::remove(x11File());
        else {
            QSaveFile f(x11File());
            if (f.open(QIODevice::WriteOnly)) { f.write((boxes.join('\n') + '\n').toUtf8()); f.commit(); }
        }
        emit x11Changed();
    };
    if (!on) {
        write(false);
        // Its X server stops (X apps in it close with it)
        Engine::instance()->run("podman", {"exec", name, "sh", "-c", "pkill -x xwayland-satell; pkill -x Xwayland; true"}, {});
        return;
    }
    if (!x11Available()) {
        emit message(tr("This copy of Zirah has no X server for Linux boxes."));
        emit x11Changed();
        return;
    }
    if (m_addingX11.value("running").toBool()) return;
    m_addingX11 = {{"box", name}, {"running", true}};
    emit x11Changed();
    // Xwayland (with Mesa's EGL and drivers: without them its drawing code
    // aborts at start) and the two X libraries xwayland-satellite uses, from the box's
    // own Linux. Zirah's xwayland-satellite is built on Debian 13 and needs
    // glibc 2.39 or newer: Debian 13, Ubuntu 24.04 and later, Fedora, Arch,
    // openSUSE Tumbleweed, Rocky 10. Its copy built on Rocky Linux 9
    // (xwayland-satellite-el9, zirah-box-devices picks it) needs 2.34: Rocky,
    // Alma and RHEL 9. Not Alpine (musl). And xwayland-satellite needs
    // Xwayland 23.1 or newer: Debian 12 and Ubuntu 22.04 have 22.1, so they're
    // told so after the install (13 Dec 2026)
    const bool el9 = QFileInfo(QStringLiteral("/usr/libexec/zirah/xwayland-satellite-el9")).isExecutable();
    const QString script = takeTurns() + QStringLiteral("el9=%1\n").arg(el9 ? 1 : 0) + QStringLiteral(
        "v=$(getconf GNU_LIBC_VERSION 2>/dev/null | cut -d' ' -f2)\n"
        "maj=${v%%.*}; min=${v#*.}; min=${min%%.*}\n"
        "case \"$maj$min\" in ''|*[!0-9]*) maj=0; min=0 ;; esac\n"
        "need=2.39; [ \"$el9\" = 1 ] && need=2.34\n"
        "if [ \"$maj\" -lt 2 ] || { [ \"$maj\" -eq 2 ] && [ \"$min\" -lt \"${need#2.}\" ]; }; then\n"
        "  echo \"Its Linux is too old for Zirah's X server (glibc ${v:-none}; $need or newer is needed).\" >&2; exit 4; fi\n"
        "begin >/dev/null\n"
        "if command -v apt-get >/dev/null; then export DEBIAN_FRONTEND=noninteractive; pm apt-get update -q >/dev/null 2>&1; pm apt-get install -y -q --no-install-recommends xwayland libxcb1 libxcb-cursor0 libegl1 libegl-mesa0 libgl1-mesa-dri\n"
        "elif command -v dnf >/dev/null; then pm dnf install -y -q xorg-x11-server-Xwayland libxcb xcb-util-cursor mesa-libEGL mesa-dri-drivers\n"
        "elif command -v pacman >/dev/null; then pm pacman -Sy --noconfirm --needed xorg-xwayland libxcb xcb-util-cursor mesa\n"
        "elif command -v zypper >/dev/null; then pm zypper -n -q install xwayland libxcb1 libxcb-cursor0 Mesa-libEGL1 Mesa-dri\n"
        "else echo 'No package manager for Xwayland' >&2; exit 1; fi\n"
        // a failed install ends here with the package manager's own last words
        "st=$?; [ \"$st\" = 0 ] || exit \"$st\"\n"
        "command -v Xwayland >/dev/null || { echo \"Xwayland isn't in the box after the install.\" >&2; exit 5; }\n"
        // xwayland-satellite needs Xwayland 23.1 or newer
        "line=$(Xwayland -version 2>&1 | grep -m 1 -i 'version')\n"
        "xv=$(printf '%s\\n' \"$line\" | sed -n 's/.*[Vv]ersion \\([0-9][0-9]*\\.[0-9][0-9]*\\).*/\\1/p')\n"
        "xmaj=${xv%%.*}; xmin=${xv#*.}\n"
        "case \"$xmaj$xmin\" in ''|*[!0-9]*) xmaj=0; xmin=0 ;; esac\n"
        "if [ \"$xmaj\" -lt 23 ] || { [ \"$xmaj\" -eq 23 ] && [ \"$xmin\" -lt 1 ]; }; then\n"
        "  echo \"Its Xwayland is too old for Zirah's X server (${xv:-${line:-none}}; 23.1 or newer is needed).\" >&2; exit 5; fi\n");
    Engine::instance()->run("podman", {"exec", "--user", "root", name, "sh", "-c", script}, [this, name, write](int code, QByteArray, QByteArray err) {
        m_addingX11 = {};
        if (code != 0) {
            // Said on the switch too: the message goes away after a moment
            const QString why = tr("Xwayland couldn’t be added to %1.").arg(name) + ' ' + QString::fromUtf8(err).trimmed().section('\n', -1);
            m_addingX11 = {{"box", name}, {"error", why}};
            emit x11Changed();
            emit message(why);
            return;
        }
        write(true);
        // Its X server now, if the box runs (else the next app from it starts it)
        if (Engine::instance()->item(name).value("running").toBool())
            Engine::instance()->run("/usr/libexec/zirah/zirah-box-x11", {name}, {});
        emit message(tr("Apps in %1 that need X11 work now. Their X server runs inside this box only.").arg(name));
    });
}

void Boxes::turnOffHardware()
{
    askComputer(false, {});
}

QVariantMap Boxes::licenceId() const
{
    // The computer's own network card: a wired one first, else Wi-Fi (never
    // virtual ones: they have no device behind them)
    QString iface, mac;
    int best = -1;
    for (const QFileInfo &fi : QDir("/sys/class/net").entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::System, QDir::Name)) {
        if (!QFileInfo::exists(fi.filePath() + "/device")) continue;
        const int rank = QFileInfo::exists(fi.filePath() + "/wireless") || QFileInfo::exists(fi.filePath() + "/phy80211") ? 1 : 2;
        QFile a(fi.filePath() + "/address");
        if (rank <= best || !a.open(QIODevice::ReadOnly)) continue;
        const QString addr = QString::fromLatin1(a.read(64)).trimmed();
        if (addr.isEmpty() || addr == "00:00:00:00:00:00") continue;
        best = rank;
        iface = fi.fileName();
        mac = addr;
    }
    return {{"iface", iface}, {"mac", mac}, {"hostname", QSysInfo::machineHostName()}};
}

QVariantMap Boxes::electronics() const
{
    QVariantList extras;
    for (const Extra &e : electronicsExtras()) extras << QVariantMap{{"key", e.key}, {"name", tr(e.name)}, {"size", e.size}};
    return {{"size", QStringLiteral("413 MB")}, {"installed", QStringLiteral("2.4 GB")}, {"extras", extras},
            {"tools", QStringList{"KiCad", "Yosys", "nextpnr", "IceStorm", "Trellis", "openFPGALoader", "Verilator", "Icarus Verilog", "GHDL",
                                  "GTKWave", "ngspice", "KLayout", "OpenOCD", "pyOCD", "PulseView", "sigrok", "picocom", "minicom",
                                  "avrdude", "dfu-util", "esptool", "stlink", "flashrom", "gdb-multiarch"}}};
}

QVariantList Boxes::systems() const
{
    QVariantList out;
    for (const System &s : catalog()) {
        const QVariantMap tile = Engine::instance()->tileFor(s.key);
        const bool starter = s.key == "electronics";
        out << QVariantMap{{"key", s.key}, {"name", tr(s.name.toUtf8().constData())}, {"version", s.version}, {"image", s.image},
                           {"note", tr(s.note.toUtf8().constData())}, {"pm", s.pm}, {"starter", starter},
                           {"letter", s.key == "other" ? QStringLiteral("+") : tile.value("letter").toString()},
                           {"hue", s.key == "other" ? QStringLiteral("#64748B") : starter ? QStringLiteral("#0E7490") : tile.value("hue").toString()}};
    }
    return out;
}

QString Boxes::defaultName(const QString &key) const
{
    QString base = key;
    for (const System &s : catalog())
        if (s.key == key && !s.version.isEmpty()) base = key + '-' + s.version.section('.', 0, 0).section(' ', 0, 0).toLower();
    if (key == "other") base = "box";
    if (key == "electronics") base = "electronics";
    QString name = base;
    for (int n = 2; !Engine::instance()->item(name).isEmpty(); ++n) name = base + '-' + QString::number(n);
    return name;
}

QString Boxes::homeOf(const QString &name) const
{
    return QDir::homePath() + "/Linux files/" + name;
}

void Boxes::openDiary(const QString &name) const
{
    QProcess::startDetached(QStringLiteral("zirah-control-panel"), {QStringLiteral("--page"), QStringLiteral("security/diary/box:") + name});
}

QStringList Boxes::terminalCommand(const QString &name) const
{
    // "box NAME": the shell with the box's name in its prompt, as typed in Terminal.
    // An Installer's box isn't one of those, and a box may be called like one of box's own words
    static const QStringList own{"use", "see", "help"};
    const bool plain = own.contains(name) || !Engine::instance()->item(name).value("appsBox").toString().isEmpty();
    return plain ? QStringList{"zirah-box", "enter", name} : QStringList{"box", name};
}

void Boxes::setMaking(int step, const QString &text, const QString &error)
{
    m_making.insert("step", step);
    m_making.insert("text", text);
    m_making.insert("error", error);
    m_making.insert("active", error.isEmpty() && step <= m_making.value("labels").toStringList().size());
    emit makingChanged();
}

QString Boxes::problemWith(const QVariantMap &spec) const
{
    const QString name = spec.value("name").toString();
    if (!QRegularExpression("^[a-zA-Z0-9][a-zA-Z0-9_.-]*$").match(name).hasMatch())
        return tr("A name can have letters, digits, dots, dashes and underscores.");
    if (!Engine::instance()->item(name).isEmpty()) return tr("Something here is already called %1.").arg(name);
    if (spec.value("system").toString() == "other" && spec.value("image").toString().trimmed().isEmpty())
        return tr("Type the image's name, like quay.io/toolbx/ubuntu-toolbox:24.04.");
    if (m_making.value("active").toBool()) return tr("Another box is being made. Wait until it's ready.");
    for (const QVariant &v : spec.value("shares").toList())
        if (!QFileInfo(v.toMap().value("path").toString()).isDir()) return tr("The folder %1 isn't there.").arg(v.toMap().value("path").toString());
    return {};
}

void Boxes::make(const QVariantMap &specIn)
{
    if (lockers::noInstalls()) { emit message(lockers::noInstallsText()); return; }   // (src/lend)
    if (lockers::noBoxes()) { emit message(lockers::noBoxesText()); return; }
    const QString problem = problemWith(specIn);
    if (!problem.isEmpty()) { emit message(problem); return; }
    QVariantMap spec = specIn;
    QString image = spec.value("image").toString().trimmed();
    QString systemName;
    for (const System &s : catalog())
        if (s.key == spec.value("system").toString() && s.key != "other") {
            image = s.image;
            // The Electronics box is a Debian 13 box (that's what the firewall and lists call it)
            systemName = s.key == "electronics" ? QStringLiteral("Debian 13") : s.name + (s.version.isEmpty() ? QString() : ' ' + s.version);
        }
    if (systemName.isEmpty()) systemName = ImageRef::parse(image).repo.section('/', -1);
    spec.insert("systemName", systemName);
    const QString ref = ImageRef::parse(image).full();
    m_making = {{"name", spec.value("name")}, {"system", systemName}};
    QStringList labels{tr("Getting the image"), tr("Adding your account")};
    if (spec.value("system").toString() == "electronics") labels << tr("Installing the tools");
    labels << tr("Finding its apps");
    m_making.insert("labels", labels);
    setMaking(1, tr("Getting %1…").arg(systemName));
    Engine *e = Engine::instance();
    e->run("podman", {"image", "exists", ref}, [this, e, spec, ref](int code, QByteArray, QByteArray) {
        if (code == 0) { createContainer(spec, ref); return; }
        auto conn = std::make_shared<QMetaObject::Connection>();
        *conn = connect(e, &Engine::pullsChanged, this, [this, e, spec, ref, conn] {
            for (const QVariant &v : e->pulls()) {
                const QVariantMap p = v.toMap();
                if (p.value("ref").toString() != ref) continue;
                if (!p.value("finished").toBool()) {
                    m_making.insert("progress", p.value("total").toDouble() > 0 ? p.value("current").toDouble() / p.value("total").toDouble() : 0.0);
                    m_making.insert("detail", p.value("text"));
                    emit makingChanged();
                    return;
                }
                disconnect(*conn);
                if (!p.value("error").toString().isEmpty()) { setMaking(1, tr("Couldn't get the image."), p.value("error").toString()); return; }
                e->dismissPull(ref);
                createContainer(spec, ref);
                return;
            }
        });
        e->pull(ref);
    });
}

void Boxes::createContainer(const QVariantMap &spec, const QString &image)
{
    setMaking(2, tr("Adding your account inside…"));
    const QString name = spec.value("name").toString();
    const QString home = QDir::homePath();
    const QString boxHome = homeOf(name);
    QDir().mkpath(boxHome);
    const QString uid = QString::number(getuid());
    QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (runtime.isEmpty()) runtime = "/run/user/" + uid;
    const QString inRun = "/run/user/" + uid;
    QStringList uses;
    QStringList args{"create", "--name", name, "--hostname", name,
                     "--label", "org.zirah.box=1", "--label", "org.zirah.box.system=" + spec.value("systemName").toString(),
                     "--label", "org.zirah.box.home=" + boxHome, "--label", "org.zirah.lockers=1",
                     // The same in its OCI file, where the security service reads
                     // it to call its traffic "a Linux box" (labels aren't there)
                     "--annotation", "org.zirah.box=1", "--annotation", "org.zirah.box.system=" + spec.value("systemName").toString(),
                     "--userns", "keep-id", "--init",
                     // A desktop's /dev/shm, not Podman's 64 MB (boxshm.h)
                     shmSizeArg(),
                     // Its own home, where its apps keep their settings and files
                     "--volume", boxHome + ':' + home,
                     "--env", "XDG_RUNTIME_DIR=" + inRun, "--env", "HOME=" + home,
                     "--env", "LANG=" + qEnvironmentVariable("LANG", "C.UTF-8"), "--workdir", home};
    for (const QVariant &v : spec.value("shares").toList()) {
        const QVariantMap s = v.toMap();
        const QString path = QFileInfo(s.value("path").toString()).absoluteFilePath();
        args << "--volume" << path + ':' + path + (s.value("write").toBool() ? "" : ":ro");
    }
    if (spec.value("windows", true).toBool()) {
        const QString wl = qEnvironmentVariable("WAYLAND_DISPLAY", "wayland-1");
        const QString sock = wl.startsWith('/') ? wl : runtime + '/' + wl;
        args << "--volume" << sock + ':' + inRun + "/wayland-0" << "--env" << "WAYLAND_DISPLAY=wayland-0"
             << "--env" << "XDG_SESSION_TYPE=wayland" << "--env" << "QT_QPA_PLATFORM=wayland;xcb" << "--env" << "GDK_BACKEND=wayland,x11"
             << "--env" << "SDL_VIDEODRIVER=wayland,x11" << "--env" << "MOZ_ENABLE_WAYLAND=1" << "--env" << "ELECTRON_OZONE_PLATFORM_HINT=wayland"
             // Zirah's fonts, so apps inside look like the rest
             << "--volume" << "/usr/share/fonts:/usr/local/share/fonts/zirah:ro";
        uses << "windows";
    }
    if (spec.value("sound", true).toBool()) {
        if (QFileInfo::exists(runtime + "/pipewire-0")) args << "--volume" << runtime + "/pipewire-0:" + inRun + "/pipewire-0";
        if (QFileInfo::exists(runtime + "/pulse/native"))
            args << "--volume" << runtime + "/pulse/native:" + inRun + "/pulse/native" << "--env" << "PULSE_SERVER=unix:" + inRun + "/pulse/native";
        uses << "sound";
    }
    if (spec.value("gpu", true).toBool() && QFileInfo::exists("/dev/dri")) { args << "--device" << "/dev/dri"; uses << "gpu"; }
    if (!spec.value("network", true).toBool()) args << "--network" << "none"; else uses << "network";
    // USB and serial devices aren't given here (a device given at making stays
    // the one plugged in then): zirah-box-devices puts them in while the box
    // runs and its switch is on (set once it's made)
    if (spec.value("usb", false).toBool()) uses << "usb";
    // Licences tied to this computer (FlexNet and the like read the network
    // card's address and the computer's name): the box's own network card is
    // called eth0 and carries this computer's address, and the box carries
    // its name. pasta translates at the connection level, so the address
    // never shows on the network twice.
    if (spec.value("licence", false).toBool() && spec.value("network", true).toBool()) {
        const QVariantMap id = licenceId();
        if (!id.value("mac").toString().isEmpty()) {
            args << "--network" << "pasta:--ns-ifname,eth0,--ns-mac-addr," + id.value("mac").toString();
            args << "--label" << "org.zirah.box.licence=" + id.value("mac").toString();
            const int at = args.indexOf("--hostname");
            if (at >= 0 && !id.value("hostname").toString().isEmpty()) args[at + 1] = id.value("hostname").toString();
            uses << "licence";
        }
    }
    if (spec.value("system").toString() == "electronics") args << "--label" << "org.zirah.box.starter=electronics";
    if (spec.value("admin", true).toBool()) uses << "admin";
    args << "--label" << "org.zirah.box.uses=" + uses.join(',');
    args << image << "sleep" << "infinity";
    Engine::instance()->run("podman", args, [this, spec, name](int code, QByteArray, QByteArray err) {
        if (code != 0) { setMaking(2, tr("Couldn't make the box."), QString::fromUtf8(err).trimmed().section('\n', -1)); return; }
        setUp(spec);
    });
}

void Boxes::setUp(const QVariantMap &spec)
{
    const QString name = spec.value("name").toString();
    Engine *e = Engine::instance();
    // (in a unit of its own, as every start: zirah-locker-start)
    e->run("/usr/libexec/zirah/zirah-locker-start", {name, "start", name}, [this, e, spec, name](int code, QByteArray, QByteArray err) {
        if (code != 0) { setMaking(2, tr("The box didn't start."), QString::fromUtf8(err).trimmed().section('\n', -1)); return; }
        // As root inside the box (which is you outside): sudo for you, if asked
        const QString script = QStringLiteral(
            "set -e\n"
            "u=$(getent passwd %1 | cut -d: -f1)\n"
            "[ -n \"$u\" ] || { echo 'Your account is missing in the box' >&2; exit 1; }\n"
            // Its runtime folder (where the window and sound sockets are) is yours, as on Zirah
            "mkdir -p /run/user/%1 && chown %1:$(id -g \"$u\") /run/user/%1 && chmod 0700 /run/user/%1\n"
            "echo %2 > /etc/hostname 2>/dev/null || true\n"
            "if [ %3 = 1 ]; then\n"
            "  if ! command -v sudo >/dev/null 2>&1; then\n"
            "    { command -v apt-get >/dev/null && apt-get update -q && DEBIAN_FRONTEND=noninteractive apt-get install -yq sudo; } ||\n"
            "    { command -v dnf >/dev/null && dnf install -yq sudo; } || { command -v pacman >/dev/null && pacman -Sy --noconfirm sudo; } ||\n"
            "    { command -v zypper >/dev/null && zypper -nq install sudo; } || { command -v apk >/dev/null && apk add -q sudo; } || true\n"
            "  fi\n"
            "  mkdir -p /etc/sudoers.d\n"
            "  printf '%s ALL=(ALL) NOPASSWD: ALL\\n' \"$u\" > /etc/sudoers.d/zirah-box\n"
            "  chmod 0440 /etc/sudoers.d/zirah-box\n"
            "fi\n")
            .arg(getuid()).arg(name).arg(spec.value("admin", true).toBool() ? 1 : 0);
        e->run("podman", {"exec", "--user", "root", name, "sh", "-c", script}, [this, e, name, spec](int code2, QByteArray, QByteArray err2) {
            if (code2 != 0) {
                const QString why = QString::fromUtf8(err2).trimmed().section('\n', -1);
                if (!why.contains(QLatin1String("state improper"))) { setMaking(2, tr("Couldn't set up your account in the box."), why); return; }
                // The box stopped as soon as it started (podman's own words were
                // "container state improper"): its messages say why
                e->run("podman", {"logs", "--tail", "5", name}, [this, why](int, QByteArray out, QByteArray err) {
                    const QString log = QString::fromUtf8(out + err).trimmed();
                    if (log.contains(QLatin1String("exec format error"), Qt::CaseInsensitive))
                        setMaking(2, tr("The box stopped as soon as it started: its programs aren’t made for this computer’s chip."), log.section('\n', -1));
                    else
                        setMaking(2, tr("The box stopped as soon as it started."), log.isEmpty() ? why : log.section('\n', -1));
                });
                return;
            }
            if (spec.value("usb", false).toBool()) setDevices(name, true);
            // Apps that need X11: the Electronics box has Xwayland among its tools
            if (spec.value("x11", false).toBool() && spec.value("system").toString() != "electronics") setX11(name, true);
            if (spec.value("system").toString() == "electronics") installTools(spec);
            else finishMaking(name);
        });
    });
}

void Boxes::finishMaking(const QString &name)
{
    const int total = m_making.value("labels").toStringList().size();
    setMaking(total, tr("Finding its apps…"));
    setCurrent(name);
    scan();
    setMaking(total + 1, tr("%1 is ready.").arg(name));
    Engine::instance()->refresh();
    BoxCommands::instance()->refresh(name);
    emit made(name);
}

// The Electronics box's tools, from Debian inside the box (apt's own
// progress), then its main apps put in search
void Boxes::installTools(const QVariantMap &spec)
{
    const QString name = spec.value("name").toString();
    QStringList packages = kElectronicsTools;
    const QStringList extras = spec.value("extras").toStringList();
    for (const Extra &e : electronicsExtras())
        if (extras.contains(e.key)) packages << e.packages;
    setMaking(3, tr("Installing the tools…"));
    m_making.insert("progress", 0.0);
    auto *p = new QProcess(this);
    p->setProcessChannelMode(QProcess::SeparateChannels);
    auto buf = std::make_shared<QByteArray>();
    connect(p, &QProcess::readyReadStandardOutput, this, [this, p, buf] {
        buf->append(p->readAllStandardOutput());
        int nl;
        while ((nl = buf->indexOf('\n')) >= 0) {
            const QByteArray line = buf->left(nl);
            buf->remove(0, nl + 1);
            const QList<QByteArray> f = line.split(':');
            if (f.size() < 4 || (f.at(0) != "dlstatus" && f.at(0) != "pmstatus")) continue;
            const double pct = f.at(2).toDouble() / 100.0;
            // downloading is the first half, unpacking and setting up the second
            m_making.insert("progress", f.at(0) == "dlstatus" ? 0.5 * pct : 0.5 + 0.5 * pct);
            m_making.insert("detail", QString::fromUtf8(line).section(':', 3));
            emit makingChanged();
        }
    });
    connect(p, &QProcess::finished, this, [this, p, name, spec](int code, QProcess::ExitStatus) {
        const QString err = QString::fromUtf8(p->readAllStandardError()).trimmed();
        p->deleteLater();
        if (code != 0) {
            setMaking(3, tr("The tools weren’t installed. The box is there: add them from its page, or remove it."), err.section('\n', -1));
            return;
        }
        m_making.remove("detail");
        m_autoSearch.insert(name, kElectronicsSearch);
        if (spec.value("x11", true).toBool() && x11Available()) setX11(name, true);   // Xwayland is installed already: quick
        finishMaking(name);
    });
    p->start("podman", {"exec", "--user", "root", name, "sh", "-c",
                        "export DEBIAN_FRONTEND=noninteractive; apt-get update -q >/dev/null && "
                        "apt-get install -y -q --no-install-recommends -o APT::Status-Fd=3 " + packages.join(' ') +
                        " 3>&1 >/var/tmp/zirah-tools.log 2>&1 || { r=$?; tail -n 4 /var/tmp/zirah-tools.log >&2; exit $r; }; apt-get clean"});
}

// ---------------------------------------------------------------- apps

void Boxes::setCurrent(const QString &name)
{
    if (m_current == name) return;
    m_current = name;
    m_apps->clear();
    m_commands.clear();
    m_pm.clear();
    clearFound();
    m_appsTimer.stop();
    watchApps({});
    m_startedAt = Engine::instance()->item(name).value("startedAt").toDouble();
    m_doors.clear();
    emit doorsChanged();
    emit currentChanged();
    emit appsChanged();
    emit foundChanged();
    if (!name.isEmpty()) scan();
}

QString Boxes::appsDir() const
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/applications";
}

QString Boxes::desktopIdFor(const QString &box, const QString &appKey) const
{
    QString key = appKey;
    key.replace(QRegularExpression("[^A-Za-z0-9_.-]"), "_");
    return "zirah-box-" + box + '-' + key;
}

static QHash<QString, QString> parseEntry(const QString &text)
{
    QHash<QString, QString> kv;
    bool in = false;
    for (const QString &raw : text.split('\n')) {
        const QString line = raw.trimmed();
        if (line.startsWith('[')) { in = line == "[Desktop Entry]"; continue; }
        if (!in || line.isEmpty() || line.startsWith('#')) continue;
        const int eq = line.indexOf('=');
        if (eq > 0 && !kv.contains(line.left(eq).trimmed())) kv.insert(line.left(eq).trimmed(), line.mid(eq + 1).trimmed());
    }
    return kv;
}

// The folders where the box's apps and programs are, seen through its first
// process. Nothing runs in the box for it, and a stopped box has none.
void Boxes::watchApps(const QString &box)
{
    if (const QStringList old = m_appsWatch.directories(); !old.isEmpty()) m_appsWatch.removePaths(old);
    if (box.isEmpty()) return;
    Engine::instance()->run("podman", {"container", "inspect", "--format", "{{.State.Pid}}", box}, [this, box](int code, QByteArray out, QByteArray) {
        const int pid = out.trimmed().toInt();
        if (code != 0 || pid <= 0 || box != m_current) return;
        const QString root = QStringLiteral("/proc/%1/root").arg(pid);
        QStringList dirs;
        for (const char *d : {"/usr/share/applications", "/usr/local/share/applications", "/var/lib/flatpak/exports/share/applications", "/usr/bin", "/usr/local/bin"})
            if (QFileInfo(root + QLatin1String(d)).isDir()) dirs << root + QLatin1String(d);
        // No app with a window in it yet: the folder comes with the first one
        if (!dirs.contains(root + "/usr/share/applications")) dirs << root + "/usr/share";
        m_appsWatch.addPaths(dirs);
    });
}

void Boxes::scan()
{
    if (m_current.isEmpty()) return;
    // Made-up apps for pictures (ZIRAH_LOCKERS_SAMPLE, see engine.cpp): its "boxApps" and "commands"
    if (const QString sample = qEnvironmentVariable("ZIRAH_LOCKERS_SAMPLE"); !sample.isEmpty()) {
        QFile f(sample);
        if (f.open(QIODevice::ReadOnly)) {
            const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
            QVariantList rows;
            for (const auto &v : o.value("boxApps").toArray()) {
                QVariantMap r = v.toObject().toVariantMap();
                const QVariantMap tile = Engine::instance()->tileFor(r.value("name").toString().toLower());
                r.insert("letter", tile.value("letter"));
                r.insert("hue", tile.value("hue"));
                r.insert("iconPath", QString());
                rows << r;
            }
            m_apps->setRows(rows);
            m_commands = o.value("commands").toVariant().toStringList();
            m_pm = QStringLiteral("apt-get");
        }
        emit appsChanged();
        return;
    }
    const QString box = m_current;
    const int serial = ++m_scanSerial;
    m_scanning = true;
    emit appsChanged();
    watchApps(box);
    // The box's own apps (its .desktop files) and which package manager it has
    const QString script = QStringLiteral(
        "for d in /usr/share/applications /usr/local/share/applications /var/lib/flatpak/exports/share/applications; do\n"
        "  for f in \"$d\"/*.desktop; do [ -f \"$f\" ] || continue\n"
        // (only apps whose program is in the box: some images carry .desktop files without it)
        "    exe=$(sed -n -e 's/^Exec=\"\\([^\"]*\\)\".*/\\1/p' -e 's/^Exec=\\([^ \"][^ ]*\\).*/\\1/p' \"$f\" | head -n 1)\n"
        "    [ -z \"$exe\" ] || command -v \"$exe\" >/dev/null 2>&1 || continue\n"
        "    echo \"@@ENTRY $f\"; cat \"$f\"; echo\n"
        "  done\n"
        "done\n"
        "for pm in apt-get dnf pacman zypper apk; do command -v $pm >/dev/null 2>&1 && { echo \"@@PM $pm\"; break; }; done\n");
    Engine::instance()->run("podman", {"exec", box, "sh", "-c", script}, [this, box, serial](int code, QByteArray out, QByteArray) {
        if (serial != m_scanSerial || box != m_current) return;
        m_scanning = false;
        if (code != 0 && out.isEmpty()) { emit appsChanged(); return; }
        // What is exported already
        QHash<QString, QHash<QString, QString>> exported;
        const QStringList pinned = [] {
            QFile f(QDir::homePath() + "/.config/zirah/shell.json");
            QStringList p;
            if (f.open(QIODevice::ReadOnly)) {
                const QString s = QString::fromUtf8(f.readAll());
                static const QRegularExpression re("\"pinned\"\\s*:\\s*\\[([^\\]]*)\\]");
                const auto m = re.match(s);
                if (m.hasMatch())
                    for (QString x : m.captured(1).split(',', Qt::SkipEmptyParts)) p << x.trimmed().remove('"');
            }
            return p;
        }();
        for (const QFileInfo &fi : QDir(appsDir()).entryInfoList({"zirah-box-" + box + "-*.desktop"}, QDir::Files)) {
            QFile f(fi.filePath());
            if (!f.open(QIODevice::ReadOnly)) continue;
            QHash<QString, QString> kv = parseEntry(QString::fromUtf8(f.readAll()));
            kv.insert("@id", fi.completeBaseName());
            exported.insert(kv.value("X-Zirah-Box-App"), kv);
        }
        QVariantList rows;
        QSet<QString> seen;
        const QStringList parts = QString::fromUtf8(out).split("@@ENTRY ", Qt::SkipEmptyParts);
        for (const QString &part : parts) {
            if (part.startsWith("@@PM ")) continue;
            const QString path = part.section('\n', 0, 0).trimmed();
            const QString key = QFileInfo(path).completeBaseName();
            if (key.isEmpty() || seen.contains(key)) continue;
            const QHash<QString, QString> kv = parseEntry(part.section('\n', 1));
            if (kv.value("Type", "Application") != "Application" || kv.value("NoDisplay") == "true" || kv.value("Hidden") == "true") continue;
            if (kv.value("Name").isEmpty() || kv.value("Exec").isEmpty()) continue;
            // Settings panels and helpers of other desktops aren't apps here
            const QString only = kv.value("OnlyShowIn");
            if (!only.isEmpty()) continue;
            seen << key;
            const bool isExported = exported.contains(key);
            const QHash<QString, QString> ex = exported.value(key);
            const QVariantMap tile = Engine::instance()->tileFor(kv.value("Name").toLower());
            rows << QVariantMap{{"key", key}, {"name", kv.value("Name")}, {"comment", kv.value("Comment", kv.value("GenericName"))},
                                {"icon", kv.value("Icon")}, {"iconPath", ex.value("Icon").startsWith('/') ? ex.value("Icon") : QString()},
                                {"exec", kv.value("Exec")}, {"wmClass", kv.value("StartupWMClass", key)},
                                {"dock", isExported && pinned.contains(ex.value("@id"))}, {"search", isExported && ex.value("NoDisplay") != "true"},
                                {"exported", isExported}, {"terminal", kv.value("Terminal") == "true"},
                                {"categories", kv.value("Categories")}, {"mimeTypes", kv.value("MimeType")},
                                {"letter", tile.value("letter")}, {"hue", tile.value("hue")}};
        }
        std::sort(rows.begin(), rows.end(), [](const QVariant &a, const QVariant &b) {
            return a.toMap().value("name").toString().localeAwareCompare(b.toMap().value("name").toString()) < 0;
        });
        // An app put in search or on the dock whose program is no longer in the box: its entry goes
        if (code == 0)
            for (auto it = exported.begin(); it != exported.end(); ++it) {
                if (seen.contains(it.key())) continue;
                // A single-file app the Installer kept in the box: its entry
                // isn't among the box's own (zirah-apps-box removes it)
                if (it.value().value("X-Zirah-Installed") == "appimage") continue;
                QFile::remove(appsDir() + '/' + it.value().value("@id") + ".desktop");
                setPinned(it.value().value("@id"), false);
                if (!it.value().value("X-Zirah-Box-Schemes").isEmpty()) routerChanged();
            }
        m_apps->setRows(rows);
        if (code == 0) BoxCommands::instance()->refresh(box);
        // A box just made with apps to put in search (the Electronics box)
        if (const QStringList want = m_autoSearch.take(box); !want.isEmpty())
            for (const QVariant &r : std::as_const(rows))
                if (std::any_of(want.begin(), want.end(), [&r](const QString &w) {
                        const QString n = r.toMap().value("name").toString();
                        return n.compare(w, Qt::CaseInsensitive) == 0 || n.startsWith(w + ',', Qt::CaseInsensitive);
                    })
                    && !r.toMap().value("exported").toBool())
                    QTimer::singleShot(0, this, [this, r, box] { if (m_current == box) exportApp(r.toMap(), false, true); });
        const int pmAt = QString::fromUtf8(out).indexOf("@@PM ");
        m_pm = pmAt >= 0 ? QString::fromUtf8(out).mid(pmAt + 5).section('\n', 0, 0).trimmed() : QString();
        // An Installer's box: the commands it wrote to ~/.local/bin (appsbox.cpp)
        m_commands.clear();
        for (const QFileInfo &fi : QDir(QDir::homePath() + "/.local/bin").entryInfoList(QDir::Files)) {
            QFile f(fi.filePath());
            if (fi.size() > 4096 || !f.open(QIODevice::ReadOnly)) continue;
            if (QString::fromUtf8(f.readAll()).contains("# zirah-box " + box + "\n")) m_commands << fi.fileName();
        }
        emit appsChanged();
    });
}

void Boxes::setPinned(const QString &desktopId, bool on)
{
    QDBusMessage m = QDBusMessage::createMethodCall("org.zirah.Shell", "/org/zirah/Shell", "org.zirah.Shell", "SetPinned");
    m.setArguments({desktopId, on});
    QDBusConnection::sessionBus().asyncCall(m);
}

void Boxes::exportApp(const QVariantMap &app, bool dock, bool search)
{
    const QString box = m_current;
    const QString id = desktopIdFor(box, app.value("key").toString());
    const QString file = appsDir() + '/' + id + ".desktop";
    if (!dock && !search) {
        QFile::remove(file);
        setPinned(id, false);
        routerChanged();
        scan();
        return;
    }
    QDir().mkpath(appsDir());
    // The icon, copied out of the box (the desktop can't see inside it)
    const QString iconName = app.value("icon").toString();
    const QString iconDir = QDir::homePath() + "/.local/share/zirah/boxes/" + box + "/icons";
    QDir().mkpath(iconDir);
    const QString systemName = Engine::instance()->item(box).value("system").toString();
    const QVariantMap boxTile = Engine::instance()->tileFor(systemName.isEmpty() ? box : systemName.toLower());
    auto write = [this, app, dock, search, box, id, file, systemName, boxTile](const QString &icon) {
        QString exec = app.value("exec").toString();
        // zirah-box runs it inside: field codes stay for the shell to fill in
        QStringList lines{"[Desktop Entry]", "Type=Application", "Name=" + app.value("name").toString()};
        if (!app.value("comment").toString().isEmpty()) lines << "Comment=" + app.value("comment").toString();
        lines << "Icon=" + (icon.isEmpty() ? QStringLiteral("application-x-executable") : icon)
              << "Exec=zirah-box run " + box + ' ' + exec
              << "TryExec=zirah-box"
              << "Terminal=" + QString(app.value("terminal").toBool() ? "true" : "false");
        if (!app.value("categories").toString().isEmpty()) lines << "Categories=" + app.value("categories").toString();
        // Its documents open with it; its kinds of link come through "Apps in
        // your Linux boxes", to the box that asked (doorsrules.h)
        QStringList schemes;
        if (const QString docs = lockers::doors::documentTypes(app.value("mimeTypes").toString(), &schemes); !docs.isEmpty())
            lines << "MimeType=" + docs;
        lines << "StartupWMClass=" + app.value("wmClass").toString()
              << "X-Zirah-Box=" + box << "X-Zirah-Box-App=" + app.value("key").toString()
              << "X-Zirah-Box-System=" + systemName << "X-Zirah-Box-Letter=" + boxTile.value("letter").toString()
              << "X-Zirah-Box-Hue=" + boxTile.value("hue").toString();
        if (!schemes.isEmpty()) lines << "X-Zirah-Box-Schemes=" + schemes.join(';') + ';';
        if (!search) lines << "NoDisplay=true";
        QSaveFile f(file);
        if (!f.open(QIODevice::WriteOnly)) { emit message(tr("Couldn't write %1.").arg(file)); return; }
        f.write((lines.join('\n') + '\n').toUtf8());
        f.commit();
        setPinned(id, dock);
        routerChanged();
        scan();
    };
    if (iconName.isEmpty()) { write({}); return; }
    if (iconName.startsWith('/')) {
        const QString dest = iconDir + '/' + QFileInfo(iconName).fileName();
        Engine::instance()->run("podman", {"cp", box + ':' + iconName, dest}, [write, dest](int code, QByteArray, QByteArray) {
            write(code == 0 ? dest : QString());
        });
        return;
    }
    // A theme icon name: the biggest picture of it inside the box
    const QString find = QStringLiteral(
        "for s in scalable 512x512 256x256 128x128 96x96 64x64 48x48; do\n"
        "  for e in svg png; do f=/usr/share/icons/hicolor/$s/apps/%1.$e; [ -f \"$f\" ] && { echo \"$f\"; exit 0; }; done\n"
        "done\n"
        "for e in svg png xpm; do f=/usr/share/pixmaps/%1.$e; [ -f \"$f\" ] && { echo \"$f\"; exit 0; }; done\n"
        "exit 1\n").arg(iconName);
    Engine::instance()->run("podman", {"exec", box, "sh", "-c", find}, [box, iconDir, write](int code, QByteArray out, QByteArray) {
        const QString path = QString::fromUtf8(out).trimmed();
        if (code != 0 || path.isEmpty()) { write({}); return; }
        const QString dest = iconDir + '/' + QFileInfo(path).fileName();
        Engine::instance()->run("podman", {"cp", box + ':' + path, dest}, [write, dest](int c, QByteArray, QByteArray) {
            write(c == 0 ? dest : QString());
        });
    });
}

void Boxes::setApp(const QString &appKey, bool dock, bool search)
{
    const int i = m_apps->indexOf(appKey);
    if (i < 0) return;
    exportApp(m_apps->get(i), dock, search);
}

// ---------------------------------------------------------------- software

void Boxes::clearFound()
{
    m_found.clear();
    m_foundShown.clear();
    m_foundNamed = 0;
    m_foundFor.clear();
    m_foundFilter.clear();
    m_finding = m_findFailed = false;
    ++m_findSerial;   // (an answer still on its way isn't wanted any more)
}

// The places in m_found that the filter leaves (its order stays)
void Boxes::narrowFound()
{
    const QStringList words = findWords(m_foundFilter);
    m_foundShown.clear();
    m_foundNamed = 0;
    // (letters no package name has: nothing matches)
    if (words.isEmpty() && !m_foundFilter.trimmed().isEmpty()) return;
    for (int i = 0; i < m_found.size(); ++i) {
        if (!words.isEmpty() && !hasWords(m_found.at(i), words)) continue;
        m_foundShown << i;
        if (m_found.at(i).named) ++m_foundNamed;
    }
}

void Boxes::setFoundFilter(const QString &text)
{
    if (m_foundFilter == text) return;
    m_foundFilter = text;
    narrowFound();
    emit foundChanged();
}

QVariantMap Boxes::foundAt(int at) const
{
    if (at < 0 || at >= m_foundShown.size()) return {};
    const FoundPackage &p = m_found.at(m_foundShown.at(at));
    return {{"name", p.name}, {"summary", p.summary}};
}

void Boxes::findPackages(const QString &textIn)
{
    const QString text = textIn.simplified();
    clearFound();
    if (text.isEmpty() || m_pm.isEmpty()) { emit foundChanged(); return; }
    m_foundFor = text;
    const QStringList words = findWords(text);
    if (words.isEmpty()) { emit foundChanged(); return; }
    m_finding = true;
    emit foundChanged();
    const QString pm = m_pm, box = m_current;
    const int serial = m_findSerial;
    auto answered = [this, pm, box, words, serial](int code, const QByteArray &out) {
        if (box != m_current || serial != m_findSerial) return;
        m_finding = false;
        m_findFailed = lockers::findFailed(pm, code);
        m_found = foundPackages(pm, QString::fromUtf8(out), words);
        narrowFound();
        emit foundChanged();
    };
    // Made-up software for pictures: its "found", as apt says it
    if (const QString sample = qEnvironmentVariable("ZIRAH_LOCKERS_SAMPLE"); !sample.isEmpty()) {
        QFile f(sample);
        QStringList lines;
        if (f.open(QIODevice::ReadOnly)) lines = QJsonDocument::fromJson(f.readAll()).object().value("found").toVariant().toStringList();
        answered(0, lines.filter(words.first(), Qt::CaseInsensitive).join('\n').toUtf8());
        return;
    }
    Engine::instance()->run("podman", {"exec", "--user", "root", box, "sh", "-c", pmScript(pm, "find", words.join(' '))},
                            [answered](int code, QByteArray out, QByteArray) { answered(code, out); });
}

void Boxes::install(const QString &package)
{
    if (lockers::noInstalls()) { emit message(lockers::noInstallsText()); return; }   // (src/lend)
    if (m_current.isEmpty() || m_pm.isEmpty() || m_installing.value("running").toBool()) return;
    if (!QRegularExpression("^[A-Za-z0-9_.+-]+$").match(package).hasMatch()) return;
    const QString box = m_current;
    m_installing = {{"box", box}, {"name", package}, {"running", true}, {"ok", false}, {"log", QString()}};
    BoxCommands::instance()->installing(box, package);
    emit installingChanged();
    auto *p = new QProcess(this);
    p->setProcessChannelMode(QProcess::MergedChannels);
    connect(p, &QProcess::readyRead, this, [this, p] {
        QString log = m_installing.value("log").toString() + QString::fromUtf8(p->readAll());
        if (log.size() > 20000) log = log.right(20000);
        m_installing.insert("log", log);
        emit installingChanged();
    });
    connect(p, &QProcess::finished, this, [this, p, package, box](int code, QProcess::ExitStatus) {
        p->deleteLater();
        m_installing.insert("running", false);
        m_installing.insert("ok", code == 0);
        emit installingChanged();
        emit message(code == 0 ? tr("%1 is installed in %2.").arg(package, box) : tr("%1 wasn't installed. The log says why.").arg(package));
        // Its commands work in Zirah Terminal at once; one that somebody else answers is asked about
        if (code == 0) BoxCommands::instance()->installed(box);
        if (box == m_current) scan();
    });
    p->start("podman", {"exec", "--user", "root", box, "sh", "-c", pmScript(m_pm, "install", package)});
}

void Boxes::setMicAndCamera(const QString &name, bool on)
{
    const QString system = Engine::instance()->item(name).value("appsBox").toString();
    if (system.isEmpty() || m_changingWalls.value("running").toBool()) return;
    m_changingWalls = {{"box", name}, {"on", on}, {"running", true}};
    emit changingWallsChanged();
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p, name, on](int code, QProcess::ExitStatus) {
        QString why;
        for (const QByteArray &l : p->readAllStandardOutput().split('\n')) {
            const QJsonObject o = QJsonDocument::fromJson(l).object();
            if (o.contains("error")) why = o.value("error").toString();
        }
        p->deleteLater();
        m_changingWalls.insert("running", false);
        emit changingWallsChanged();
        if (code == 0) emit message(on ? tr("%1’s apps can use the microphone and cameras again.").arg(name)
                                       : tr("%1’s apps can’t use the microphone or cameras now. Sound still plays.").arg(name));
        else emit message(why.isEmpty() ? tr("Couldn’t change %1.").arg(name) : why);
        Engine::instance()->refresh();
    });
    p->start("/usr/libexec/zirah/zirah-apps-box", {"walls", system, "--mic", on ? "on" : "off"});
}

void Boxes::removeBox(const QString &name, bool withHome)
{
    Engine *e = Engine::instance();
    if (e->item(name).value("kind").toString() != "box") return;
    e->run("podman", {"rm", "--force", "--time", "5", name}, [this, name, withHome](int code, QByteArray, QByteArray err) {
        if (code != 0) { emit message(QString::fromUtf8(err).trimmed()); return; }
        // Its apps, icons and commands go with it
        for (const QFileInfo &fi : QDir(appsDir()).entryInfoList({"zirah-box-" + name + "-*.desktop"}, QDir::Files)) {
            setPinned(fi.completeBaseName(), false);
            QFile::remove(fi.filePath());
        }
        QDir(QDir::homePath() + "/.local/share/zirah/boxes/" + name).removeRecursively();
        for (const QFileInfo &fi : QDir(QDir::homePath() + "/.local/bin").entryInfoList(QDir::Files)) {
            QFile f(fi.filePath());
            if (fi.size() < 4096 && f.open(QIODevice::ReadOnly) && QString::fromUtf8(f.readAll()).contains("# zirah-box " + name + "\n")) {
                f.close();
                QFile::remove(fi.filePath());
            }
        }
        BoxCommands::instance()->refresh();   // what it was chosen for, and its folders, are forgotten
        if (withHome) QDir(homeOf(name)).removeRecursively();
        if (switches().contains(name)) setDevices(name, false);
        if (m_idle.value("minutes").toMap().contains(name)) setStopIdle(name, 0);
        if (x11Boxes().contains(name)) {
            QStringList x = x11Boxes();
            x.removeAll(name);
            QSaveFile f(x11File());
            if (x.isEmpty()) QFile::remove(x11File());
            else if (f.open(QIODevice::WriteOnly)) { f.write((x.join('\n') + '\n').toUtf8()); f.commit(); }
            emit x11Changed();
        }
        forgetDoors(name);
        emit message(withHome ? tr("%1 and its home folder are gone.").arg(name) : tr("%1 is gone. Its home folder stays in Linux files.").arg(name));
        if (m_current == name) setCurrent({});
        Engine::instance()->refresh();
    });
}
}
