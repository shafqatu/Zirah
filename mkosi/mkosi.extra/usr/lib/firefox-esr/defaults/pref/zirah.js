// Zirah: loads zirah.cfg (next to the firefox-esr program, root-owned like
// it), which only shapes the window of a web app (Control Panel › Web Apps);
// an ordinary Firefox window is left as Mozilla makes it. Read whole (no
// obscuring); no sandbox, since it is part of the system, not of a profile.
// Zirah's settings for Firefox are its enterprise policies (policies.json).
pref("general.config.filename", "zirah.cfg");
pref("general.config.obscure_value", 0);
pref("general.config.sandbox_enabled", false);
