#pragma once
// The actions a workflow's boxes can be, as Zirah's own apps offer them
// (decided 4 December 2026: Files, Zirah Pictures and Zirah Reader first, with
// If, Notify me, and Run a command under Advanced). Each says what it takes
// and gives (pictures, pdf, text, files = any), its settings, and in words
// what one box with its settings does ("1600 px wide, keeps its shape").
//
// The actions themselves run in zirah-workflow-run (actions.cpp) with the
// apps' own engines: Zirah Pictures' (picturesengine) and Zirah Reader's safe
// reader (zirah-pdf-render).
#include "flow.h"

#include <QList>
#include <QString>
#include <QVariant>

namespace wf
{
struct Field
{
    QString key;
    QString type;          // number | choice | toggle | folder | text | command | words | lines (several lines)
                           // | box (a Lockers box) | app (an installed app) | time (HH:MM) | url
    QString label;
    QVariant def;
    QVariantList options;  // choice: [{value, label}]
    double min = 0, max = 0;
    QString unit;          // "px", "%", "MB"
    QString hint;          // a line under it
    QString showIf;        // "key=value": shown only then
};

struct Action
{
    QString id;            // "pictures.resize"
    QString group;         // start | files | pictures | pdf | text | decide | tell | apps | computer
                           // | lockers | ai | web | advanced
    QString title;         // "Resize"
    QString in;            // what it takes ("" for the start box)
    QString out;           // what it gives: a kind, "same" (what it took) or "" (nothing)
    int outs = 1;          // If has two: yes, no
    bool gather = false;   // takes every file at once and gives one (Make a PDF, Combine, .zip)
    bool advanced = false; // Run a command: marked with stripes
    bool touchesOriginals = false;   // Move, Rename: changes the files that went in
    QString help;          // one line about it
    QList<Field> fields;
    bool session = false;  // needs someone at the computer (Ask me, the clipboard, the professor)
    QString needs;         // a part of Zirah it asks: clipboard | ai | web | nearby (for its line when missing)
};

struct Group
{
    QString id;
    QString name;          // "Zirah Pictures"
    QString fx;            // its FxIcon
};

const QList<Group> &groups();
const QList<Action> &actions();
const Action *action(const QString &id);
QVariantMap defaults(const QString &actionId);
QVariantMap withDefaults(const Node &node);      // the node's settings, missing ones filled in

// One line about a box with its settings ("1600 px wide, keeps its shape")
QString summary(const Node &node);
// Whether a box takes everything at once: its action always does (a .zip, one
// notification), or a command set to run once for all of them
bool gathersAll(const Node &node);
// The box's title as it shows on the board ("If bigger than", "Dropped on its icon")
QString boxTitle(const Flow &flow, const Node &node);

// What a box gives, out of what reaches it ("same" worked out along the wires)
QString kindOut(const Flow &flow, const QString &nodeId);
// What a box takes ("" = anything)
QString kindIn(const Flow &flow, const QString &nodeId);
// What reaches a box along its wires (what its "didn't work" plug passes on)
QString kindReaching(const Flow &flow, const QString &nodeId);
// What leaves one of its plugs (kErrPort: what reached it)
QString kindOutOf(const Flow &flow, const QString &nodeId, int port);

// May this wire be drawn? "" yes, or why not in plain words; *suggest gets an
// action that would fit between (pictures into Combine: "pdf.make")
QString canConnect(const Flow &flow, const Wire &wire, QString *suggest = nullptr);
// The actions that take a kind, for the list a wire let go in empty space opens
QStringList actionsTaking(const QString &kind);

// What a starter is called and its line ("Dropped on its icon", "Only the files you drop")
QString starterTitle(const QString &kind);
QString starterLine(const Starter &s);
bool starterBringsFiles(const QString &kind);
bool starterBringsText(const QString &kind);   // terminal (what's piped in), hook (what's sent)
// The fifteen, in their four groups, for the "What starts it" sheet:
// [{group, title, kinds: [{kind, title, line, isNew, more}]}]
QVariantList startersForQml();

// The whole catalog for the app's palette and settings forms
QVariantList catalogForQml();
}
