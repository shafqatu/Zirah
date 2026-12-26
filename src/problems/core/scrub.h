// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Cleaning a report on this computer, before anyone sees it (the board "What's
// sent"): what is personal becomes a tag the person can read.
//
//   ‹home›      the home folder              ‹you›       the user's name and real name
//   ‹computer›  this computer's name         ‹wifi›      names of Wi-Fi networks, saved or near
//   ‹drive›     names of drives              ‹file›      names of files and folders of yours
//   ‹address›   internet, mail and hardware addresses, and links
//   ‹taken out› what the person took out themselves
//
// A name goes where it is a name, or the account's folder under /home: system paths and
// units' names stay as they are, even for an account called "dev" ("/dev/dri",
// "/run/user/1000", "user@1000.service", "dev-hugepages.mount").
//
// Never in a report anyway: the contents of memory, core dumps, pictures of the screen.
#include <QMap>
#include <QString>
#include <QStringList>

namespace problems
{
/** "‹home›" for "home" */
QString tag(const QString &name);

struct Scrubber {
    QString home;               // "/home/amina"
    QStringList people;         // "amina", "Amina Khan", "Amina", "Khan"
    QStringList computers;      // "aminas-laptop"
    QStringList networks;       // "Khan family 5G"
    QStringList drives;         // "Backup drive"

    /** What this computer knows: the account, its names, the Wi-Fi networks iwd
     *  knows or sees, the drives' labels. */
    static Scrubber here();

    /** here()'s account: its login name, real name (and the real name's words) and home
     *  folder. A name too common to stand for anyone ("user", "home") is left out. */
    static Scrubber forAccount(const QString &login, const QString &realName, const QString &home);

    /** The text with every personal part replaced by its tag; counts[tag name] says how often. */
    QString clean(const QString &text, QMap<QString, int> *counts = nullptr) const;
};

/** The selected part taken out by hand: every place it stands becomes ‹taken out›. */
QString takeOut(const QString &text, const QString &part, int *times = nullptr);
}
