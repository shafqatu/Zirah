#pragma once
// A web app's icon: the one the site itself offers for home-screens (its web
// app manifest, its touch icon, or a large favicon), fetched by this computer
// when the app is turned on and kept as it is (only scaled to at most 256
// pixels). Zirah ships no logos. With none of 64 pixels or more the app keeps
// a Zirah letter tile (the shell draws it when the .desktop file has no Icon).
//
// A page that sends the visitor to a sign-in (signInHosts: Gmail's goes to
// accounts.google.com) has only the sign-in's icons, so they're not taken.
// The catalog may say where the site keeps its icon besides (hint: its web
// app manifest or the picture itself, on the site's own servers), for sites
// whose page shows it only once you're signed in.
#include <QString>
#include <QStringList>
#include <QUrl>

namespace zirah::sites
{
bool fetchIcon(const QUrl &page, const QString &savePath, QString *error, const QStringList &signInHosts = {}, const QUrl &hint = {});
}
