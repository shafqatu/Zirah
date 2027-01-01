#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// The graphics card the desktop draws on, and whether it draws with the card
// or in software. The login screen, the desktop's shell (its effects level and
// Quick Settings' "Graphics:" line), the lock screen and every Zirah app ask
// here, and /usr/bin/zirah-gpu-accelerated (the session scripts' answer) says
// the same: tests/tst_drawingcard.cpp in src/shell checks that it does.
//
// The card is the one wlroots draws on: the one the computer started on
// (boot_vga), else the first card with a driver. A laptop with Intel and
// NVIDIA lists both, and either can come first.
//
// Software: the card's driver only shows pictures, and the processor draws
// them (Mesa's llvmpipe). Virtual machines' adapters, the firmware's
// framebuffer, USB displays and servers' BMC chips (ast, mgag200, hibmc).
// Also on any card when the boot menu's "Zirah (safe graphics)" started the
// computer (zirah.graphics=software on the kernel's command line): then Qt
// draws in software (mkosi's safe-graphics.uki-profile says what else).
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QString>
#include <QStringList>

namespace zirah::drawingcard
{
// The drivers (as /sys/class/drm/cardN/device/driver names them) that draw
// nothing themselves. zirah-gpu-accelerated has the same list.
inline const QStringList &softwareDrivers()
{
    static const QStringList list{
        // virtual machines: QEMU, UTM, Apple's framework (virtio), VirtualBox, VMware, Hyper-V
        QStringLiteral("virtio_gpu"), QStringLiteral("virtio-pci"), QStringLiteral("bochs-drm"), QStringLiteral("bochs"),
        QStringLiteral("cirrus"), QStringLiteral("cirrus-qemu"), QStringLiteral("qxl"), QStringLiteral("vboxvideo"),
        QStringLiteral("vmwgfx"), QStringLiteral("hyperv_drm"),
        // the firmware's framebuffer, and a made-up screen
        QStringLiteral("simpledrm"), QStringLiteral("simple-framebuffer"), QStringLiteral("vkms"),
        // servers' BMC chips: ASPEED, Matrox, Huawei
        QStringLiteral("ast"), QStringLiteral("mgag200"), QStringLiteral("hibmc-drm"),
        // displays on USB
        QStringLiteral("udl"), QStringLiteral("gud")};
    return list;
}

struct Card {
    QString name;      // "card1", "" when there is none
    QString driver;    // "i915", "nvidia", "ast"…
    bool bootVga = false;
    bool found() const { return !name.isEmpty(); }
};

inline QString firstLine(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QString::fromLatin1(f.readLine(4096)).trimmed();
}

// root: a made-up / for tests
inline Card drawing(const QString &root = {})
{
    const QDir drm(root + QStringLiteral("/sys/class/drm"));
    Card first;
    for (const QString &name : drm.entryList({QStringLiteral("card*")}, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        if (name.contains(u'-')) continue;   // connectors, card0-HDMI-A-1
        const QString dev = drm.filePath(name + QStringLiteral("/device"));
        const QString driver = QFileInfo(QFile::symLinkTarget(dev + QStringLiteral("/driver"))).fileName();
        if (driver.isEmpty()) continue;
        const Card card{name, driver, firstLine(dev + QStringLiteral("/boot_vga")) == QLatin1String("1")};
        if (card.bootVga) return card;
        if (!first.found()) first = card;
    }
    return first;
}

// The boot menu's "Zirah (safe graphics)"
inline bool softwareAsked(const QString &root = {})
{
    const QStringList words = firstLine(root + QStringLiteral("/proc/cmdline")).split(u' ', Qt::SkipEmptyParts);
    return words.contains(QLatin1String("zirah.graphics=software"));
}

inline bool accelerated(const Card &card, const QString &root = {})
{
    return card.found() && !softwareDrivers().contains(card.driver) && !softwareAsked(root);
}

inline bool accelerated(const QString &root = {}) { return accelerated(drawing(root), root); }
}
