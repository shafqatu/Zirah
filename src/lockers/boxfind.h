#pragma once
// What "Find" in a box shows: everything the box's own package manager knows
// for the words typed, with the likeliest first. The box's answer (boxpm.h's
// "find" script) is read here, so it can be tested without a box
// (tests/tst_boxfind.cpp).
#include <QList>
#include <QString>
#include <QStringList>

namespace lockers
{
struct FoundPackage
{
    QString name, summary;
    bool named = false;   // a word is in its name (else only in what is said about it)
};

/** The words to look for: what a package name can have, none starting with a dash (they go to a command). */
QStringList findWords(const QString &text);
/** Every package in the package manager's answer, once each: the one called just that, names that start with
 *  it, names that have it, names that have one of several words, then those whose description does. */
QList<FoundPackage> foundPackages(const QString &pm, const QString &answer, const QStringList &words);
/** All the words are in its name or its summary. */
bool hasWords(const FoundPackage &p, const QStringList &words);
/** Whether the script's exit code says that the box's software couldn't be asked (nothing found isn't that). */
bool findFailed(const QString &pm, int code);
}
