// The carets rest, the tips are watched and long lines stay typable in the programs that don't
// build zirahapp.cpp (the shell, the lock screen, the sign-in screen): see caretrest.h
#include "caretrest.h"
#include "surroundingcap.h"
#include "tipwatch.h"

// (Qt makes names from the function's, so it is named inside the namespace)
namespace zirah {
Q_COREAPP_STARTUP_FUNCTION(restCaretsSoon)
// and their tips, as the apps' (tipwatch.h)
Q_COREAPP_STARTUP_FUNCTION(watchTipsSoon)
// and their long lines (surroundingcap.h)
Q_COREAPP_STARTUP_FUNCTION(keepSurroundingTextShort)
}
