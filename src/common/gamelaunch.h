#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// How a game starts (the Gaming board, 28 Dec 2026): through its own X screen
// when it needs one (xscreen.h, G2), and on the NVIDIA card when the computer
// has one beside its built-in chip and the NVIDIA add-on drives it (G8 A:
// plugged in or on battery; Control Panel › Games › Game mode can turn that
// off). A game is a games launcher (Steam, Heroic, Lutris: their games are
// their children) or an app whose desktop entry says Game; Zirah's own small
// games (Ludo) need neither. Qt Core only.
#include "xscreen.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QString>
#include <QStringList>

namespace zirah::gamelaunch
{
inline QString settingsPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/games.json");
}

inline QJsonObject settings()
{
    QFile f(settingsPath());
    if (!f.open(QIODevice::ReadOnly) || f.size() > 1024 * 1024) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}

inline bool isGame(const QString &appId, const QStringList &categories)
{
    if (appId.startsWith(QLatin1String("org.zirah."))) return false;
    if (xscreen::launcher(appId)) return true;
    const QStringList no = settings().value(QStringLiteral("notGames")).toVariant().toStringList();
    if (no.contains(appId)) return false;
    const QStringList extra = settings().value(QStringLiteral("extraGames")).toVariant().toStringList();
    return extra.contains(appId) || categories.contains(QLatin1String("Game"));
}

// Two graphics chips, one of them NVIDIA's with its add-on's driver loaded
// (root: a made-up / for the tests)
inline bool nvidiaOffload(const QString &root = {})
{
    if (!QFile::exists(root + QStringLiteral("/sys/module/nvidia_drm"))) return false;
    bool nvidia = false, other = false;
    const QDir drm(root + QStringLiteral("/sys/class/drm"));
    for (const QString &card : drm.entryList({QStringLiteral("card?"), QStringLiteral("card??")}, QDir::Dirs | QDir::System | QDir::NoDotAndDotDot)) {
        QFile v(drm.filePath(card) + QStringLiteral("/device/vendor"));
        if (!v.open(QIODevice::ReadOnly)) continue;
        const QByteArray vendor = v.read(16).trimmed();
        if (vendor == "0x10de") nvidia = true;
        else if (!vendor.isEmpty()) other = true;
    }
    return nvidia && other;
}

// What a game's command gets added: NAME=VALUE pairs
inline QStringList environment(const QString &appId, const QStringList &categories)
{
    if (!isGame(appId, categories)) return {};
    if (settings().value(QStringLiteral("nvidia")).toBool(true) && nvidiaOffload())
        return {QStringLiteral("__NV_PRIME_RENDER_OFFLOAD=1"), QStringLiteral("__GLX_VENDOR_LIBRARY_NAME=nvidia"),
                QStringLiteral("__VK_LAYER_NV_optimus=NVIDIA_only")};
    return {};
}
} // namespace zirah::gamelaunch
