#pragma once
// Commands from your boxes (design: BoxCommands, BoxCommandsLockers; built
// 18 December 2026): who answers when a command is typed in Zirah Terminal,
// and which of the person's folders a box may open while it does.
//
// Who answers, in this order (decide()):
//   1. the box named with the command (box fedora gcc …);
//   2. Zirah's own command, unless it was changed in Lockers. A few can't be
//      changed at all (sudo, ssh, passwords: zirahOnly());
//   3. the box this folder uses (Terminal's button, or: box use fedora);
//   4. the box chosen for that command, or for one that belongs with it (gcc's
//      box also answers make and g++, so a project doesn't mix two boxes);
//   5. the only box that has it. When two have it, the person is asked, once.
//
// What a box sees of the person's: the project folder the command is typed in
// (the nearest one up with a .git, else the folder itself), at the same path,
// while the command runs. Never the whole home folder, hidden folders (keys,
// settings, saved sign-ins), the boxes' own homes, or anything outside the
// home folder but drives (rules: allowed(), projectFolder()).
//
// This file is the part without Podman, shared by the program that answers
// (boxcmd.cpp), Lockers (commands.cpp) and Zirah Terminal (boxfolders.cpp):
//   ~/.config/zirah/lockers/box-commands.json   the choices and the folders
//   ~/.config/zirah/lockers/box-folders         the folders' boxes again, for the prompt (zirah.zsh)
//   ~/.cache/zirah/lockers/commands/BOX.json    the commands each box has
//   ~/.local/share/zirah/box-commands/          a link for each that Zirah doesn't have, last in
//                                                the search path, so scripts and Tab find them too
//   ~/.local/bin/NAME                            only for a command of Zirah's own that was changed
#include <QHash>
#include <QList>
#include <QMap>
#include <QSet>
#include <QString>
#include <QStringList>
#include <functional>

namespace lockers::answers
{
// ---- where things are kept
QString settingsFile();
QString promptFile();
QString indexDir();
QString linksDir();
QString runtimeDir();    // $XDG_RUNTIME_DIR/zirah-lockers, made if it isn't there
/** The program every link points at (it reads its own name to know what was typed). */
inline const QString kProgram = QStringLiteral("/usr/libexec/zirah/zirah-box-commands");

/** A box's letter and colour, from its system's name (Lockers' tiles). */
struct Tile { QString letter, hue; };
Tile tileFor(const QString &name);

// ---- what each box has
struct Command { QString package, version, about; };
struct Box
{
    QString name, id, system, letter, hue, pm, home, libc;
    QString stamp;                 // the folders' times when it was read: changed ones mean new commands
    bool details = false;          // packages and versions were read too
    qint64 used = 0;               // when it last ran something (seconds)
    QHash<QString, Command> commands;
    bool has(const QString &command) const { return commands.contains(command); }
};
QList<Box> readBoxes();
bool writeBox(const Box &box);
/** Zirah's own commands, the same way (their versions, for Lockers' table). */
Box readZirah();
bool writeZirah(const Box &zirah);
/** Forgets the boxes that aren't in `names` any more: what they have, their
 *  choices and their folders. True when there was one. */
bool keepOnly(const QStringList &names);
/** Makes the links fit what the boxes have. Returns the commands that work. */
int writeLinks(const QList<Box> &boxes);
/** 4:15.2.0-5ubuntu1 → 15.2 */
QString shortVersion(const QString &packageVersion);

// ---- the person's choices and folders
struct Choice { QString box; qint64 since = 0; };
struct Folder
{
    QString box;                   // "": as usual
    QStringList sees;              // other folders its commands may open too
    QStringList told;              // the boxes it was said about once
    QStringList commands;          // what was run here from a box, the last first
    QString lastBox;
    qint64 lastUsed = 0;
    bool empty() const { return box.isEmpty() && sees.isEmpty() && told.isEmpty() && lastUsed == 0; }
};
class Settings
{
  public:
    static Settings read();
    /** Read, change and write as one step, also while others do the same. */
    static bool change(const std::function<void(Settings &)> &with);

    QMap<QString, Choice> commands;
    QMap<QString, Folder> folders;
    bool adopted = false;          // commands added by hand before 18 Dec 2026 were taken over

    /** The nearest folder at or above `path` with a box of its own, or "". */
    QString folderWithBox(const QString &path) const;
    QString boxOf(const QString &path) const;
    /** This box answers `command` from now on; "" goes back to Zirah's own,
     *  or to asking. `command` may be one of Zirah's own (not zirahOnly). */
    void choose(const QString &command, const QString &box);
    void forgetBox(const QString &box);

  private:
    bool write() const;
};
/** The small scripts in ~/.local/bin for changed commands of Zirah's own. */
void writeChanged(const Settings &settings);
/** Commands added by hand before this (a script in ~/.local/bin that runs one
 *  box's) become choices, so they follow the same rules and see the folder. */
void adoptOldScripts(const QList<Box> &boxes);

// ---- who answers
/** Commands that stay Zirah's, whatever a box has: they hold or hand out the
 *  person's passwords and keys, run Zirah itself, or would break it. */
bool zirahOnly(const QString &command);
/** Zirah's own program for a command, or "" (never one of the links or scripts here). */
QString zirahProgram(const QString &command, const QString &searchPath = {});
/** Commands that belong together ("c": gcc, g++, make, gdb…), or "" */
QString familyOf(const QString &command);
struct Answer
{
    enum Who { Zirah, Box, Ask, Nobody } who = Nobody;
    enum Why { Own, FolderBox, Chosen, With, Only } why = Own;
    QString box;
    QStringList boxes;             // Ask: those that have it, the last used first
};
Answer decide(const QString &command, const QString &folderBox, const Settings &settings, const QList<Box> &boxes, bool zirahHas);

/** The package that brings a command, for "No box has cargo yet. Get it?".
 *  Only for commands known here: a mistyped word is never looked up. */
QString packageFor(const QString &command, const QString &packageManager);

// ---- which folders a box may open
enum class Place {
    Open,        // a folder of the person's: fine
    Home,        // the home folder itself, or one above it
    Hidden,      // in a hidden folder: settings, keys
    BoxHomes,    // ~/Linux files: the boxes' own homes
    Drive,       // a whole drive, not a folder on it
    Backup,      // Zirah Backup's copies
    System,      // Zirah's own files, /tmp, anything else
    Others,      // somebody else's
    Missing
};
/** `path` as the kernel knows it (no links in it). */
Place allowed(const QString &path, const QString &home = {});
/** The folder a box sees for a command typed in `cwd`: the nearest one up with
 *  a .git or a box of its own, below the home folder; else `cwd`. "" when a box
 *  may not see it at all (`why` says why). */
QString projectFolder(const QString &cwd, const Settings &settings, Place *why = nullptr, const QString &home = {});
/** Folders a command's arguments point at outside `folder` and `sees`: those a
 *  box may be let see, and those it never can. Only things that exist. */
struct Outside { QStringList folders, never; };
Outside outsideOf(const QStringList &arguments, const QString &cwd, const QString &folder, const QStringList &sees, const QString &home = {});
/** An argument that is a file right here (gcc test.c in the home folder), or "". */
QString fileHere(const QStringList &arguments, const QString &cwd);
/** ~/projects/robot */
QString shown(const QString &path, const QString &home = {});

/** A box by its name or a part of it ("fedora"); more than one fits: `several`. */
QString boxNamed(const QString &part, const QStringList &names, QStringList *several = nullptr);
}
