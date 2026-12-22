// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
/*  Safety (board DoctorAround › Safety): each setting that keeps this computer
    safe, read from the real thing and not guessed from Security Center's
    level. Doctor only reads them; Security Center (Control Panel › Security
    Center) changes them.

      Firewall         Security1.Status() "firewall", "engine" (src/securityd)   app side
      USB guard        org.usbguard1 on the system bus                          app side
      Secure Boot      zirah::secureBootState()                                 app side
      Disk encryption  /run/zirah/disk.json, or zirah::rootIsEncrypted()         here + app side
      Screen lock      /etc/xdg/swayidle/config: its timeout, and before-sleep  here
      App walls        /sys/module/apparmor/parameters/enabled, /etc/apparmor.d/zirah.*   here
      Encrypted DNS    resolved.conf and its .d files: DNSOverTLS (resolve1 live, app side)   here
      Sealed system    /usr on dm-verity, usrhash= on the command line           here

    The reading of files takes a root (tests give a folder with a made-up /etc,
    /run, /sys and /proc); what needs D-Bus or src/common is filled in by
    app/safety.cpp. Then rows() says each in words, and findings() and fine()
    turn them into the check-up's shape (findings.h).
*/
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

namespace doctor::safety
{
struct Facts
{
    // From Zirah's security service (app side); service false: it didn't answer
    bool service = false;
    bool firewall = false;
    bool appFirewall = false;       // OpenSnitch's engine is connected: apps ask before they go online
    QString level;                  // standard | strict
    bool usbGuard = false;
    int secureBoot = -1;            // 1 on, 0 off, -1 the firmware has none
    bool onMac = false;             // Zirah for Mac (/run/zirah-mac)
    int macFileVault = -1;          // Zirah for Mac: the Mac's FileVault, 1 on, 0 off, -1 not known
    // Disk encryption: disk.json when it's there, else whether / is on dm-crypt (-1 not known)
    QJsonObject disk;
    int encrypted = -1;
    // The screen lock (swayidle's config); lockRead false: there's no config
    bool lockRead = false;
    int lockSeconds = -1;           // -1: it never locks by itself
    bool lockOnSleep = false;
    // App walls
    bool apparmor = false;
    int profiles = 0;
    // Encrypted DNS: yes | opportunistic | no (resolved's own default is no)
    QString dnsOverTls = QStringLiteral("no");
    // /usr checked block by block against its signature
    bool sealed = false;
    // A development build (its "dev" account's password is public)
    bool dev = false;
};

/** /usr is checked block by block against its signature (dm-verity, usrhash= at start), under `root`. */
bool isSealed(const QString &root = {});
/** The files' part of Facts, under `root` ("" for the real system). */
Facts readFiles(const QString &root = {});

/** swayidle's config: the timeout of the line that locks (seconds, -1 none); before-sleep locking. */
int lockSeconds(const QString &config, bool *onSleep = nullptr);
/** DNSOverTLS from resolved.conf and its drop-ins, in the order resolved reads them (the last wins). */
QString dnsOverTls(const QStringList &configs);
/** The device ("254:1") of the lowest /usr mount in /proc/self/mountinfo: with add-ons merged,
 *  /usr itself is systemd-sysext's overlay on top of the verified one. "" when none. */
QString lowestUsr(const QString &mountinfo);

/** One setting in words, as the page's rows and the home page's tile show it. */
struct Row
{
    QString key;          // firewall secureboot encryption lock usb walls dns sealed dev service
    QString name;         // "Firewall"
    QString tone;         // ok | warn | bad | none (none: doesn't apply here, not counted)
    QString state;        // "On", "After 5 minutes"
    QString detail;       // a line under it
    QString action;       // where it's changed ("cp:security"), "" when nowhere
    QString button;       // the row's button words, "" for none
    int weight = 0;       // as a finding (findings.h)
};
QList<Row> rows(const Facts &facts);

/** How many of the rows that apply here are on, and of how many ("6 of 7 on"). */
void count(const QList<Row> &rows, int *on, int *of);
/** Rows worth doing as the check-up's findings; the rest as fine lines. */
QVariantList findings(const QList<Row> &rows);
QVariantList fine(const QList<Row> &rows);
/** The home page's tile: { tone, toneText, foot, items: [{ name, tone }] } */
QVariantMap glance(const QList<Row> &rows);
/** Rows as QML reads them: [{ key, name, tone, state, detail, action, button }] */
QVariantList toList(const QList<Row> &rows);
}
