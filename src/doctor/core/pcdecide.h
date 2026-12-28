// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// "Will Zirah work on this computer?" (board PcCheck): each part's verdict,
// from what /sys says (core/pcread.h) and what the services and the person
// said (Live). Qt Core only, tested (tests/tst_pc.cpp).
//
// A part: { key, group, icon, verdict, value, text, step: {id, title, text, button, when}, detail, ids, needsTry }
//   verdict  works | step | notyet | nothere | untried (a try the person hasn't done yet)
//   value    the short line under its name ("9 networks, joined one")
//   text     a sentence, for a step or a "Not yet"
//   step.id  addon:NAME, radio-wifi, radio-bluetooth, bt-on, bitlocker, windows-off, raid-ahci,
//            printbox, again (look again); step.when: now | install (after installing)
//   detail   the report's line of facts, in plain English ("Intel AX200 (8086:2723) · iwlwifi")
//   needsTry the person looks or listens (speakers mic camera touchpad keys sleep)
#include "pcread.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QVariantList>
#include <QVariantMap>

namespace pc {

// The 14 parts, in the order the page lists them (and the report's)
const QStringList &partKeys();
/** connections sound hands power safety around */
QString groupOf(const QString &key);

struct Live
{
    bool stick = false;               // trying Zirah from the install stick
    bool online = false;              // the internet answers (for "Try it from the stick")

    // Wi-Fi (iwd, through common/netcontrol)
    bool iwd = false;
    int networks = -1;                // -1: not asked yet
    bool joined = false;
    bool wired = false;
    int drops = 0;                    // "Leave it running": the times it fell over…
    int longestDrop = 0;              // …the longest, in seconds…
    int watchedMinutes = 0;           // …in how long
    // Bluetooth (BlueZ)
    bool btPresent = false, btPowered = false;
    int btNearby = -1;
    // Sound (PipeWire): real outputs and inputs (not the "Dummy Output")
    int outputs = -1, inputs = -1;
    // Cameras PipeWire offers (libcamera and V4L2), -1 not asked
    int pwCameras = -1;
    // The graphics add-on zirah-updated would pick for this card, and where it is
    QString gpuAddon;                 // nvidia | nvidia-open | ""
    QString gpuAddonState;            // "" | installed | in-use | held | failed
    qint64 gpuAddonBytes = 0;
    QString gpuAddonError;            // what the driver said when it didn't load
    // Disks: Install Zirah's own list (zirah-install-helper list-disks), on the stick
    QJsonArray disks;
    bool disksRead = false;
    // Fingerprint (Zirah's fingerprint broker): a reader fprintd drives, or one known without a driver
    bool fpPresent = false;
    QString fpName;
    QStringList fpUnsupportedIds;     // USB ids from libfprint's "known unsupported" list
    int mokEnrolled = -1;             // Zirah's key in this computer's list (mokutil), -1 unknown
    // Printers and scanners nearby (Avahi): -1 not looked yet
    int netPrinters = -1, netScanners = -1;
    QStringList freeDriverModels;     // printer-drivers' list (lowercase "maker model")
    // Battery health from Doctor's Hardware reader: percent of new, -1 unknown
    int batteryHealth = -1, batteryPercent = -1;

    // The tries: "" not yet; speakers: both left right none; mic, camera, touchpad: yes no;
    // keys: "N/M" keys that did what they show; sleep: woke late nosleep nowake
    QHash<QString, QString> tried;
};

/** Every part, decided */
QVariantList decide(const Facts &f, const Live &live);
QVariantMap decidePart(const QString &key, const Facts &f, const Live &live);

/** works / step / notyet / nothere / untried, counted */
QVariantMap counts(const QVariantList &parts);

/** The headline: { title, text, tone (ok warn bad) } — "Yes, Zirah works on this computer, after three steps" */
QVariantMap headline(const QVariantList &parts);

/** The computer, as the report and the public list's row hold it: maker, model, cpu, memory, gpu[], wifi, chassis */
QJsonObject computerOf(const Facts &f);

/** The report kept on the stick and sent with a problem report (src/problems: zirah-problems --check) */
QJsonObject report(const QString &id, const Facts &f, const QVariantList &parts, const QString &zirah, const QString &arch,
                   bool fromStick, qint64 madeSecs, int tookSecs, const QString &text);

/** The report in plain words: what the person reads before sending (already cleaned: no network names) */
QString reportText(const Facts &f, const QVariantList &parts, const QString &zirah, const QString &arch, qint64 madeSecs, int tookSecs, bool fromStick);

/** "8086:2723" from a part's ids: what the report and the list say a card is */
QString shortName(const QString &pciName);

}   // namespace pc
