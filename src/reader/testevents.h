#pragma once
// For tests only: with ZIRAH_READER_TEST_EVENTS=/path/script set, play mouse
// and key input from a script into the window, as a person would, so the
// tools can be checked without a display. One step per line:
//   wait MS | click X Y | dclick X Y | rclick X Y | drag X1 Y1 X2 Y2
//   key Ctrl+S | type TEXT | shot /path.png | quit
// (window coordinates in logical pixels)
class QWindow;

namespace testevents
{
void playIfAsked(QWindow *window);
}
