#pragma once
// Does Zirah Store have this app? The package is looked up in the checked
// Flathub data Zirah Store keeps for everyone
// (/var/lib/flatpak/appstream/flathub/ARCH/active/appstream.xml, or .xml.gz; empty
// until the store's first refresh, which counts as "no"). Only a clear match
// counts, so when unsure nothing is offered:
//   - an AppStream id the package ships (its metainfo) is the store app's id, or
//   - one of its app entries' ids is the store app's id or its launchable, or
//   - the app's name is the same and so is its home page's site.
// A Windows program (no ids, no home page) matches when the store's app has its
// name (without "Setup", "x64", a version…) and the same maker, or is the known
// Flathub id for a well-known program (Firefox, VLC, GIMP…).
// ZIRAH_STORE_APPSTREAM=FILE (.xml or .xml.gz) reads another file, for tests.
#include "packageinfo.h"

#include <QVariantMap>

namespace storematch
{
/** { id, name, developer, summary, icon (a file), how } of the store's copy, or {} */
QVariantMap find(const zirah::PackageInfo &info);
}
