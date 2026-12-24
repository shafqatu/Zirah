#pragma once
// While this computer is lent (src/lend/CONTRACT.md) to a child, or without
// installing apps: Lockers makes nothing new (containers, Linux boxes, virtual
// machines, images, packages in a box). What's there already still opens.
#include "lendinfo.h"

#include <QCoreApplication>
#include <QJsonObject>

namespace lockers
{
inline bool noInstalls()
{
    const LendInfo *l = LendInfo::create(nullptr, nullptr);
    return l->borrower() && (l->child() || !l->status().value(QStringLiteral("switches")).toMap().value(QStringLiteral("installs"), true).toBool());
}
// Any lent account: no new Linux boxes. A lent account gets no subordinate ids
// (/etc/subuid, a wall: src/lend), so Podman maps it alone, and a box (made
// --userns keep-id, entered as you) wouldn't open. The shop's box is
// Terminal's (src/terminal/shopbox.cpp, root inside). Containers and virtual
// machines still can be made, unless installing is off.
inline bool noBoxes()
{
    return LendInfo::create(nullptr, nullptr)->borrower();
}
inline QString noBoxesText()
{
    return QCoreApplication::translate("Lockers", "Not while this computer is lent");
}
// The shop's box (label org.zirah.box.shop=1): Terminal's, never listed here
inline bool isShopBox(const QJsonObject &labels)
{
    return labels.value(QStringLiteral("org.zirah.box.shop")).toString() == QLatin1String("1");
}
// "Sam lent this computer to Mia without new apps."
inline QString noInstallsText()
{
    const LendInfo *l = LendInfo::create(nullptr, nullptr);
    return QCoreApplication::translate("Lockers", "%1 lent this computer to %2 without new apps.").arg(l->ownerFirst(), l->name());
}
}
