// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QJsonObject>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>

// What Zirah Reader may ask the helper to run: SANE's scanimage, and only with
// arguments that write nowhere but the folder given (Zirah Reader's own folder
// under $XDG_RUNTIME_DIR). The helper can reach the network and Zirah Reader
// can't, so a Zirah Reader taken over by a booby-trapped document must not be
// able to use the helper to run other programs or write other files.
namespace scanargs {

// "" if argv may run, or why not. argv[0] is "scanimage" or
// "/usr/bin/scanimage"; relative paths count from dir (the working folder
// scanimage runs in).
QString check(const QStringList &argv, const QString &dir);

// The few variables Zirah Reader may set for scanimage (SANE_CONFIG_DIR, its
// language); "" and env updated, or why not
QString checkEnv(const QJsonObject &vars, const QString &dir, QProcessEnvironment *env);

// Is path (relative to dir when not absolute) a file inside dir, through no
// "..", and in a folder that really is inside dir (not a link out of it)?
bool inside(const QString &path, const QString &dir);

}   // namespace scanargs
