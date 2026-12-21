#pragma once
// Flathub's AppStream data as Flatpak keeps it for a remote
// (/var/lib/flatpak/appstream/REMOTE/ARCH/active/appstream.xml[.gz] and its
// icons/), read into plain structs: the store's catalogue.
#include <QList>
#include <QString>
#include <QStringList>

namespace store
{
struct Release
{
    QString version;
    qint64 when = 0;        // seconds since 1970
    QString text;           // what's new, in plain words (first lines)
};

struct App
{
    QString id;             // org.example.App (AppStream id without .desktop)
    QString name, summary, developer, license, homepage;
    QStringList paragraphs; // the description
    QStringList categories, keywords;
    QString section;        // Zirah's: create, work, play, learn, develop, talk, media, tools
    QString icon;           // a file path, "" when none
    QStringList shots;      // screenshot pictures (URLs), large
    QStringList thumbs;     // the same, small
    QString ref;            // app/ID/ARCH/BRANCH
    QString runtime;        // org.freedesktop.Platform/ARCH/24.08
    QString remote;         // flathub or flathub-community
    bool proprietary = false;
    bool verified = false;
    QList<Release> releases;   // newest first
    qint64 latest() const { return releases.isEmpty() ? 0 : releases.first().when; }
};

/** The AppStream file for a remote, or "" when Flatpak hasn't fetched it yet. */
QString appstreamFile(const QString &remote, const QString &arch, const QString &root = QStringLiteral("/var/lib/flatpak"));

/** Desktop and console apps in the file, with their icons under iconDir. */
QList<App> readAppstream(const QString &file, const QString &remote);

/** Zirah's section for AppStream categories. */
QString sectionFor(const QStringList &categories);
}
