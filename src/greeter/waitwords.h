#pragma once
// What the two halves of zirah-wait-screen share: the words in the person's
// language (waitscreen.cpp), and the strip of a desktop that keeps stopping
// (stopped.cpp)
#include <string>

std::string translated(const char *english);

/** Shows the strip until a button is pressed: 10 try again, 11 sign out, 12 restart; 1 when it couldn't be shown. */
int stoppedStrip();
