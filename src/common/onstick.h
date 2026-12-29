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

/** Zirah started from a DVD ("disc": a real one or a virtual machine's) or from Ventoy
    ("ventoy"), the .iso's two read-only starts (zirah-medium in the initrd): everything
    lives in memory and nothing can be kept on the medium. "" from a stick or a disk.
    ZIRAH_READ_ONLY_START=disc|ventoy pretends, for pictures (only the words change). */
inline QString readOnlyStart()
{
    const QString pretend = qEnvironmentVariable("ZIRAH_READ_ONLY_START");
    if (pretend == QLatin1String("disc") || pretend == QLatin1String("ventoy")) return pretend;
    QFile f(QStringLiteral("/run/zirah/read-only-start"));
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QString::fromUtf8(f.read(64)).trimmed() == QLatin1String("ventoy") ? QStringLiteral("ventoy") : QStringLiteral("disc");
}

/** An entry only for the install stick, seen anywhere else */
inline bool stickOnlyHere(const QString &stickOnlyValue)
{
    return stickOnlyValue == QLatin1String("true") && !tryingFromStick();
}

}   // namespace zirah
