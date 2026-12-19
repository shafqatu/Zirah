// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// "Help between friends" is one app to the person and two programs for safety (../CONTRACT.md):
// the window whose "Let them in" counts never touches what comes from a friend. Going from one
// to the other, the first window stays until the second is there, so it looks like one.
#include "opener.h"

#include <QGuiApplication>
#include <QObject>
#include <QTimer>

#include <functional>

namespace friendwindow
{
/** Starts the other window, and calls gone() once it has come. False: it didn't start. */
inline bool openInstead(const QStringList &command, QObject *owner, const std::function<void()> &gone)
{
    if (!ferrix::launchDetached(command, QStringLiteral("ferrix-friend"))) return false;
    // It has come when it takes the keyboard; a moment more, so that it's drawn
    QObject::connect(qGuiApp, &QGuiApplication::focusWindowChanged, owner, [owner, gone](QWindow *w) {
        if (!w) QTimer::singleShot(150, owner, gone);
    });
    QTimer::singleShot(5000, owner, gone);
    return true;
}
}
