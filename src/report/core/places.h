// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Whose place an app went to, and how much of it the weekly report may say
// (../CONTRACT.md). Everything here is worked out on this computer: companies
// from Network Monitor's own list, countries from its country lists.
#include <QString>
#include <QStringList>

#include <functional>

namespace weekly
{
/** What kind of app it is, as far as the report cares:
 *  app     the app picks where it goes: its places are named, and new ones noticed
 *  browser the person picks: only how much, never which sites
 *  mail    the person's mail servers: only how much, and the country
 *  chosen  the same as a browser, for downloads, players and programs people type
 *          into (a terminal's tools, boxes, virtual machines, anything opened once)
 *  web     a web app: one site, its own
 *  cloud   the cloud drives Zirah carries for Files
 *  zirah  Zirah itself and its own apps: named, never called odd */
QString classOf(const QString &key, const QString &kind, const QString &name, const QStringList &categories);
/** True if its places may be kept by name at all. */
bool namesKept(const QString &cls);
/** True for the kinds whose new places are worth a word. */
bool watched(const QString &cls);

/** The site a host belongs to: "files.quickshare.example" → "quickshare.example",
 *  "www.shop.co.uk" → "shop.co.uk"; an address stays itself. */
QString siteOf(const QString &host);
/** The host is the app's own maker's: its name is in the site's, or the app's id
 *  is (com.slack.Slack, slack.com). */
bool isMaker(const QString &host, const QString &key, const QString &name);

struct Whose
{
    QString who;       // "GitHub", "Google Fonts", or "" when Zirah doesn't know
    QString country;   // "SG", "LAN" for this network, or ""
};
using Lookup = std::function<Whose(const QString &host, const QString &ip)>;
/** Network Monitor's lists (src/netmonitor/lookup.h). */
Whose lookUp(const QString &host, const QString &ip);

/** A desktop file's Categories, for a key like "app:org.x.Y" or "flatpak:org.x.Y". */
QStringList categoriesOf(const QString &key);
}
