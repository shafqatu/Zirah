// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// For an app with sound whose profile refuses ~/.config/pulse and that
// loads PulseAudio's client library (Audio through mpv, Ludo through Qt's
// sounds; Recorder speaks to PipeWire itself). The library wants a cookie
// there and said at every start "Failed to load cookie file".
// PipeWire doesn't look at it, so the library gets one in the app's own
// folder, ~/.local/share/zirah/FOLDER, made the first time. Call before the
// QGuiApplication.
#include <QDir>
#include <QFile>
#include <QString>

namespace zirah
{
inline void pulseCookieIn(const QString &folder)
{
    if (qEnvironmentVariableIsSet("PULSE_COOKIE") || folder.isEmpty()) return;
    const QString dir = QDir::homePath() + QStringLiteral("/.local/share/zirah/") + folder;
    if (!QDir().mkpath(dir)) return;
    QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    qputenv("PULSE_COOKIE", QFile::encodeName(dir + QStringLiteral("/pulse-cookie")));
}
} // namespace zirah
