#pragma once
/*
 * The Chrome-type browsers Zirah's helpers (Zirah Passwords and Zirah
 * Downloads) work in: Flathub's packages, told apart by their app ids (the
 * name= in [Application] of the /.flatpak-info Flatpak gives each sandbox).
 * Shared by zirah-browser-host (which lets only these through the socket),
 * Zirah Downloads (which takes hand-overs only from these) and, as a copy,
 * zirah-browser-helpers.in. Firefox ESR is Zirah's own and has its own
 * add-ons (src/passwords-firefox, src/downloads-firefox).
 */
#include <string.h>

struct zirah_browser
{
    const char *id;       /* Flatpak app id */
    const char *config;   /* its folder under $XDG_CONFIG_HOME (~/.var/app/<id>/config in the sandbox) */
};

static const struct zirah_browser zirah_browsers[] = {
    {"org.chromium.Chromium", "chromium"},
    {"com.google.Chrome", "google-chrome"},
    {"com.microsoft.Edge", "microsoft-edge"},
    {"com.brave.Browser", "BraveSoftware/Brave-Browser"},
};

static inline const struct zirah_browser *zirah_browser_find(const char *id)
{
    for (size_t i = 0; i < sizeof zirah_browsers / sizeof zirah_browsers[0]; ++i)
        if (strcmp(zirah_browsers[i].id, id) == 0) return &zirah_browsers[i];
    return NULL;
}
