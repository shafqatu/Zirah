#pragma once
// Bringing a window forward because the person asked for it, the Wayland way
// (xdg-activation-v1). Wayfire raises and focuses a window only with a token
// that the compositor made for a click, tap or key press the person just did;
// a program can't come forward by itself. So whoever starts an app (the shell's
// launcher, dock and desktop, Files' Open and Open with, zirah-open) asks for
// a token at the click and hands it over:
//
//   a new process      XDG_ACTIVATION_TOKEN in its environment; Qt uses it
//                      when the first window is shown (and drops it)
//   a running copy     the freedesktop platform data's "activation-token",
//                      in org.freedesktop.Application.Activate or Open
//                      (appactivation.h), or in the hand-over of
//                      instancesocket.h; activateWith() below passes it to Qt
//
// The receiving half here is header only and uses Qt's public API, so any app
// can include it. The asking half (activationToken(), useActivationTokens())
// is in activation.cpp, which needs Qt's private Wayland window interface.
#include "launchtoken.h"

#include <QGuiApplication>
#include <QString>
#include <QVariantMap>
#include <QWindow>

namespace zirah
{
/** A second copy: the token this process was started with, taken out of its
 *  environment (it's used once, by the copy that has the window). "" when none. */
inline QString takeActivationToken()
{
    const QString token = qEnvironmentVariable("XDG_ACTIVATION_TOKEN");
    qunsetenv("XDG_ACTIVATION_TOKEN");
    return plausibleActivationToken(token) ? token : QString();
}

/** The freedesktop platform data that carries a token. */
inline QVariantMap activationPlatformData(const QString &token)
{
    QVariantMap data;
    if (!token.isEmpty()) data.insert(QStringLiteral("activation-token"), token);
    return data;
}

/** The token in freedesktop platform data ("activation-token"; older callers: "desktop-startup-id"). */
inline QString activationTokenIn(const QVariantMap &platformData)
{
    QString token = platformData.value(QStringLiteral("activation-token")).toString();
    if (token.isEmpty()) token = platformData.value(QStringLiteral("desktop-startup-id")).toString();
    return plausibleActivationToken(token) ? token : QString();
}

/** The running copy, step 1: keep the token where Qt looks for it, so the
 *  app's own raise code (window.requestActivate()) or the next window shown
 *  passes it to the compositor. */
inline void offerActivationToken(const QString &token)
{
    if (plausibleActivationToken(token)) qputenv("XDG_ACTIVATION_TOKEN", token.toUtf8());
}

/** The window an activation is for: `window`, else this app's first shown
 *  top-level window (not a popup, nor a window that belongs to another). */
inline QWindow *windowToActivate(QWindow *window = nullptr)
{
    if (window) return window;
    for (QWindow *w : QGuiApplication::topLevelWindows())
        if (w->isVisible() && !w->transientParent() && (w->type() == Qt::Window || w->type() == Qt::Dialog)) return w;
    return nullptr;
}

/** The running copy, step 2: if the app's own code didn't use the token,
 *  bring its window forward with it now. With no shown window it stays for
 *  the next window shown; with no token nothing happens (Wayfire would refuse). */
inline void finishActivation(const QString &token, QWindow *window = nullptr)
{
    if (!plausibleActivationToken(token) || qEnvironmentVariable("XDG_ACTIVATION_TOKEN") != token) return;
    if (QWindow *w = windowToActivate(window)) w->requestActivate();   // Qt hands the token to the compositor and drops it
}

/** Bring this app's window (or `window`) forward with a token from the person's action. */
inline void activateWith(const QString &token, QWindow *window = nullptr)
{
    offerActivationToken(token);
    finishActivation(token, window);
}

/** A token for the person's last click, tap or key press in one of this
 *  program's windows, from the compositor; "" when there was none in the last
 *  10 s or the compositor has no xdg-activation. Waits at most half a second
 *  (one round trip). In activation.cpp. */
QString activationToken();

/** Call once, right after the QGuiApplication: remembers which window gets
 *  the person's input, and makes every start through opener.h (launchApp,
 *  openDocument, launchDetached) and askopener.h carry a token
 *  (launchtoken.h). In activation.cpp. */
void useActivationTokens();
}
