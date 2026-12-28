#pragma once
// Trying Zirah from the install stick: the stick's guest (zirah-welcome-helper guest)
// on a computer started from the stick (zirah-install-stick marks /run/zirah/install-stick
// at every start). An installed Zirah is the same image, so Install Zirah's entry is on
// its disk too: entries with X-Zirah-StickOnly=true are shown only while this is true
// (Apps, search, Control Panel › Software, the professor's list), as the desktop's
// Install Zirah icon is.
#include <QFile>
#include <QString>

namespace zirah {

inline bool tryingFromStick()
{
    return qEnvironmentVariable("USER") == QLatin1String("zirah-guest") && QFile::exists(QStringLiteral("/run/zirah/guest"))
        && QFile::exists(QStringLiteral("/run/zirah/install-stick"));
}

/** An entry only for the install stick, seen anywhere else */
inline bool stickOnlyHere(const QString &stickOnlyValue)
{
    return stickOnlyValue == QLatin1String("true") && !tryingFromStick();
}

}   // namespace zirah
