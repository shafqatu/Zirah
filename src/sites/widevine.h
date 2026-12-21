#pragma once
// Protected video for web apps: one copy of Google's Widevine module per
// person, in ~/.local/share/zirah/widevine/gmp-widevinecdm/<version>, with
// "system-installed" pointing at the current one. Web apps that need it are
// started with MOZ_GMP_PATH set to that folder and
// media.gmp-widevinecdm.version = "system-installed" (how distributions give
// Firefox a module it didn't fetch itself).
//
// Where it comes from: the same place Firefox would fetch it. Mozilla's update
// service (aus5.mozilla.org) is asked for this Firefox's version and build on
// this computer's chip; its answer names Google's download and its SHA-512,
// which is checked before anything is unpacked. On arm64 the service offers
// none (Firefox for Linux arm64 doesn't use Widevine yet), so the apps that
// need it can't be turned on there.
#include <QString>

#include <functional>

namespace zirah::sites::widevine
{
struct Offer
{
    bool offered = false;   // this chip gets a module
    QString url, sha512, version;
    qint64 size = 0;
    QString error;          // the service couldn't be asked
};

QString folder();               // ~/.local/share/zirah/widevine/gmp-widevinecdm
QString installedVersion();     // empty when there is none
QString gmpPath();              // folder()/system-installed, when installed

/** Ask Mozilla's update service (a few KB). Remembers the answer for a day. */
Offer ask();
/** The remembered answer: available (true/false) when known. */
bool knownAvailable(bool *known);

/** Download, check and unpack; progress(done, total) while downloading. */
bool install(const Offer &offer, const std::function<void(qint64, qint64)> &progress, QString *error);
void remove();
}
