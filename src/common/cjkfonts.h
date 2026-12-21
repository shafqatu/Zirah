#pragma once
// The CJK fonts add-on (fonts-cjk: Noto Sans and Serif CJK) joins the
// running system (Live=yes) after a program has started. Qt reads the
// system's fonts once, at start, so a running Zirah program draws Chinese,
// Japanese and Korean as boxes until it starts again. registerInProcess()
// hands the new files to this program's Qt as application fonts, which Qt
// also uses for glyphs other fonts lack (they go into fontconfig's
// application set, which its fallback lists include), so text drawn from
// then on has them. Fcitx's candidate window (Pango) is another process: the
// shell starts Fcitx again (typing.cpp).
#include <QStringList>

namespace zirah::cjk {

/** Where the add-on puts its fonts. */
QString fontDir();

/** Noto CJK is on this computer. */
bool present();

/** The font files, if present. */
QStringList files();

/** Gives this program's Qt the CJK fonts (once; nothing when they aren't
    here, or when Qt had them from the start). Returns true if it added any. */
bool registerInProcess();

}   // namespace zirah::cjk
