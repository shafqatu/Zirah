#pragma once
// For development builds only (cmake -DZIRAH_SCREENSHOT_SELFTEST=ON; never in
// images, since the overlay shows the frozen screen): drive a capture session from a script and save
// pictures of the app's windows, so the overlays can be checked against the
// design without a desktop (offscreen, with ZIRAH_SCREENSHOT_FAKE as the
// screen). Off unless ZIRAH_SCREENSHOT_SCRIPT is set; it only ever writes
// pictures of this app's own windows, into ZIRAH_SCREENSHOT_SNAPSHOTS.
//
//   ZIRAH_SCREENSHOT_SCRIPT="bar:area; sel:300,130,620,340; snap:area; quit"
//
// Steps (one every 400 ms): bar:<mode>, mode:<mode>, record:<area|window|screen>,
// sel:x,y,w,h, views:<json>, hover:<n>, hoverscreen, aim:x,y, pick, msg:<text>,
// scroll, thumb:<picture>, pin:<picture>, timer:<s>, set:<key>=<json value>, whiteboard,
// edit:<picture>[,text], clip (prints the clipboard),
// snap:<name>, wait:<ms>, cancel, quit.
class ScreenshotApp;

namespace selftest
{
/** Starts the script when ZIRAH_SCREENSHOT_SCRIPT is set; returns whether it did. */
bool start(ScreenshotApp *app);
}
