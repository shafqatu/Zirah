#pragma once
// Running a workflow: items go in at the start box and through the boxes
// along the wires. An item is a file (or folder), a piece of text, or a bare
// "go" (0.9.7), and carries details later boxes can use ({taken:yyyy},
// $WF_EXIT). Each box takes what reaches it one item at a time (Make a PDF,
// Combine, .zip and Join take them all at once and give one), and an If
// sends each out of yes or no. What boxes make goes into the run's own folder
// (~/.cache/zirah/workflows/RUN) until a Save, Copy or Move puts it somewhere.
//
// What a box can't do for an item goes out of its "didn't work" plug, when it
// has a wire there; it's tried again first when the box says so. Without
// that wire the run doesn't finish: the box does every item it can, those go
// on, and the ones it couldn't wait in the kept folder for "Run again from
// here". A box that gathers waits when something before it stopped.
//
// Trying a workflow with a file changes nothing outside the run's folder:
// Save, Copy, Move and Rename only say where the file would go.
//
// A run that stops keeps its folder for 7 days with the files still waiting,
// so "Run again from here" doesn't do the finished boxes twice. Each run is
// one JSON line in ~/.local/state/zirah/workflows/runs/ID.jsonl.
#include "flow.h"

#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <functional>

namespace wf
{
struct Item
{
    QString path;          // where the file is now ("" for text or a go)
    QString stem;          // the name it came in with, without its suffix ({name})
    bool original = false; // a file of yours (not one a box made in the run's folder)
    QString text;          // text itself (hasText)
    bool hasText = false;
    QVariantMap details;   // what boxes found out about it: exit, output, taken, choice…

    bool isFile() const { return !path.isEmpty(); }
    bool isGo() const { return path.isEmpty() && !hasText; }
    QJsonObject toJson() const;
    static Item fromJson(const QJsonObject &o);
    static Item ofText(const QString &text, const QString &stem = QString());
    static Item go();
};

// pictures | pdf | text | files | folders | go
QString kindOfItem(const Item &item);
// An item in a few words for the run's record ("beach.jpg", "“git pull…”", "once")
QString itemLabel(const Item &item);
// The item's text: text itself, or a text file's (at most `max` bytes); "" for others
QString textOf(const Item &item, qint64 max = 8 << 20);

// Details in words: "{name}", "{n}", "{date}", "{taken:yyyy}", "{exit}",
// "{text}" … filled in for one item. Dates take a format after a colon
// (yyyy, MM, MMMM, dd, HH:mm). `forPath`: what's filled in can't add a
// folder (slashes become dashes). Unknown ones are left as they are.
QString fillDetails(const QString &text, const Item &item, int n = 1, int total = 1, bool forPath = false);
// The details an item has, as a box's settings offer them ("Details you can use")
QStringList detailKeys(const Item &item);

struct NodeResult
{
    QString id;
    int in = 0, out = 0, no = 0;   // items in; out (If: out of yes) and out of no
    int failed = 0;                // items it couldn't do (out of "didn't work", or waiting)
    int tries = 0;                 // tries again it took
    qint64 ms = 0;
    QString error;                 // plain words; empty when it worked
    QString code;                  // unplugged | notfound | noroom | denied | failed | refused | stopped
    QStringList notes;             // "beach.heic would be saved as Pictures › For email › Trip-001.jpg"
    QVariantList samples;          // trying: what the first file became [{path, size, w, h, text}]
    // Look inside (0.9.7): each item, at most 40: {in, out, ok, why, ms, log, details}
    QVariantList items;
    QJsonObject toJson() const;
    static NodeResult fromJson(const QJsonObject &o);
};

struct RunResult
{
    QString runId;                 // "20261204-112002-ab12"
    QString flowId;
    qint64 at = 0, ended = 0;
    QString by;                    // drop | files | folder | usb | shortcut | times | login | wifi | you | again
    int files = 0;                 // files that went in
    int skipped = 0;               // files the start left alone (not what it takes)
    bool ok = false;
    bool tried = false;            // a try with a file: nothing outside the run's folder changed
    QString stoppedAt;             // the box it stopped at
    QString why;                   // in plain words
    QList<NodeResult> nodes;
    QStringList outputs;           // where the results are now
    QStringList texts;             // text that reached the end (at most 20), for the terminal
    QString keep;                  // the kept folder (a stopped run), for Run again
    QString name;                  // the workflow's name when it ran
    bool copied = false;           // it took what you copied: its texts and what boxes said aren't kept
    QJsonObject toJson() const;
    static RunResult fromJson(const QJsonObject &o);
};

class Session;   // what boxes ask of the rest of Zirah (engine/actions.h)

struct RunOptions
{
    bool tryOnly = false;
    QString by = QStringLiteral("you");
    QString workDir;                         // "" = a new folder under workRoot()
    QString again;                           // a stopped run's id: carry on from where it stopped
    QList<Item> texts;                       // text brought by the starter (piped in, a web hook)
    QVariantMap details;                     // details every item starts with (which network, which drive)
    std::function<void(const QString &nodeId, int done, int total)> progress;
    std::function<bool()> cancelled;
    // How long a "try again" waits: tests make it short
    std::function<void(int ms)> sleep;
    // Each item done in a box (the top bar's light: "Resize, 3 of 12")
    std::function<void(const QString &nodeId, int item, int items)> itemProgress;
    // Each item that reaches an end (the terminal prints its text)
    std::function<void(const Item &item)> ended;
    Session *session = nullptr;
};

// Runs it. The workflow must be allowed (trust.h) unless tryOnly.
RunResult runFlow(const Flow &flow, const QStringList &inputs, const RunOptions &options);
// The same, with the items already made (the runner's own start)
RunResult runFlowItems(const Flow &flow, const QList<Item> &items, const RunOptions &options, int skipped = 0);

// The runs kept for a workflow, newest first
QList<RunResult> runsOf(const QString &flowId, int last = 50);
bool appendRunRecord(const RunResult &run);
// Delete kept folders of stopped runs older than 7 days, and leftovers of tries
void cleanWorkRoot();

// The files a starter that brings none should use: the start box's "Files to
// use" folder, all or only those new since the workflow's last run
QStringList filesToUse(const Flow &flow);

// Expand "~" and make a folder setting a path
QString folderPath(const QString &setting);
// The same with an item's details filled in ("~/Pictures/Taken {taken:yyyy}")
QString folderPathFor(const QString &setting, const Item &item, int n = 1, int total = 1);
// The name a pattern gives ("Trip-{n}" with n = 7 → "Trip-007")
QString patternName(const QString &pattern, const QString &stem, int n, int total);
QString patternNameFor(const QString &pattern, const Item &item, int n, int total);
// Details only the engine can find (a photo's date taken, its size): set by the engine
void setDetailLookup(std::function<QVariant(const Item &, const QString &)> lookup);
}
