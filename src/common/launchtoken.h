#pragma once
// Where Zirah's ways of starting apps (opener.h, askopener.h) get the
// activation token that lets the app, or its running copy, come forward
// (activation.h). zirah::useActivationTokens() (activation.cpp) sets the
// source in programs with windows; without it starts carry no token. Header
// only and Qt Core only, so command-line programs can share opener.cpp.
#include <QString>

#include <functional>

namespace zirah
{
inline std::function<QString()> &launchTokenSource()
{
    static std::function<QString()> source;
    return source;
}

/** A token as the compositor makes them (wlroots: 32 hex digits); anything else is ignored. */
inline bool plausibleActivationToken(const QString &token)
{
    if (token.isEmpty() || token.size() > 256) return false;
    for (const QChar c : token)
        if (!(c.isLetterOrNumber() && c.unicode() < 128) && c != u'-' && c != u'_' && c != u'.' && c != u':') return false;
    return true;
}

/** A token for a start the person asked for just now; "" when none. Each token works once. */
inline QString launchToken()
{
    const QString token = launchTokenSource() ? launchTokenSource()() : QString();
    return plausibleActivationToken(token) ? token : QString();
}
}
