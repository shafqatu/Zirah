#pragma once
// Qt's sheet of small pictures (the scene graph's texture atlas), kept small.
//
// Each window that draws with the graphics card gets one sheet, made at its
// full size with the first small picture, and Qt sizes it by the window: a
// full-screen 2560x1600 window got 4096x2048, 32 MB on the card, which on
// Intel is ordinary memory (the desktop's own window, a maximized app). At
// 1024x512 (2 MB) the same pictures look the same; once it's full, and for
// any bigger than half its height, a picture has a texture of its own, of its
// own size. The two numbers are the same for every window of a program, so a
// small one's 512x512 (1 MB) becomes 1024x512 (2 MB). Measured 28 Dec 2026
// (docs/design.md, "Less power and less memory"); QSG_ATLAS_WIDTH and
// QSG_ATLAS_HEIGHT set by hand are kept.
#include <QtGlobal>

namespace zirah
{
/** Before the QGuiApplication (Qt reads both for each window's first frame). */
inline void smallTextureSheets()
{
    if (!qEnvironmentVariableIsSet("QSG_ATLAS_WIDTH")) qputenv("QSG_ATLAS_WIDTH", "1024");
    if (!qEnvironmentVariableIsSet("QSG_ATLAS_HEIGHT")) qputenv("QSG_ATLAS_HEIGHT", "512");
}
}
