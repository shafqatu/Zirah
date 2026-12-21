// Zirah: Firefox in the desktop's look and with private defaults.
// zirah.cfg (next to the firefox-esr program, root-owned like it) loads
// /usr/share/zirah/firefox/zirah.css for Firefox's own window and follows
// the Zirah theme. It is read whole (no obscuring) and needs no sandbox,
// since it is part of the system, not of anyone's profile.
pref("general.config.filename", "zirah.cfg");
pref("general.config.obscure_value", 0);
pref("general.config.sandbox_enabled", false);

// The Zirah title bar on top (drawn by the window frame plugin), tabs below
pref("browser.tabs.inTitlebar", 0);
// Firefox follows the theme's colours itself, not GTK's
pref("widget.gtk.native-context-menus", false);
