// The carets rest in the programs that don't build zirahapp.cpp (the shell,
// the lock screen, the sign-in screen): see caretrest.h
#include "caretrest.h"

// (Qt makes names from the function's, so it is named inside the namespace)
namespace zirah {
Q_COREAPP_STARTUP_FUNCTION(restCaretsSoon)
}
