// Welcome reads languages, regions and time zones with Control Panel's own
// Language & Region (controlpanel/region.cpp, compiled in as it is). Region
// writes a person's choices through ControlPanelApp; Welcome never asks it
// to (it keeps the choices until Done, when zirah-welcome-helper writes them
// into the new person's settings), so these two are all of Control Panel
// that Region's reading needs here. Welcome must not call Region's setters
// (setLanguages, setFormats, setTimeZone, setNtp).
#include "cpapp.h"

ControlPanelApp *ControlPanelApp::instance() { return nullptr; }

QString ControlPanelApp::setPref(const QString &, const QVariant &)
{
    return QStringLiteral("Welcome keeps the choices until Done.");
}
