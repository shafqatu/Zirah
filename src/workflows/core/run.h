#pragma once
// Running a workflow: files go in at the start box and through the boxes
// along the wires. Each box takes everything that reaches it, one file at a
// time (Make a PDF, Combine and .zip take them all at once and give one), and
// an If sends each file out of yes or no. What boxes make goes into the run's
// own folder (~/.cache/zirah/workflows/RUN) until a Save, Copy or Move puts
// it somewhere.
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
    QString path;          // where the file is now
    QString stem;          // the name it came in with, without its suffix ({name})
    bool original = false; // a file of yours (not one a box made in the run's folder)
    QJsonObject toJson() const { return {{"path", path}, {"stem", stem}, {"original", original}}; }
    static Item fromJson(const QJsonObject &o) { return {o.value("path").toString(), o.value("stem").toString(), o.value("original").toBool()}; }
};

struct NodeResult
{
    QString id;
    int in = 0, out = 0, no = 0;   // files in; out (If: out of yes) and out of no
    qint64 ms = 0;
    QString error;                 // plain words; empty when it worked
    QString code;                  // unplugged | notfound | noroom | denied | failed | refused
    QStringList notes;             // "beach.heic would be saved as Pictures › For email › Trip-001.jpg"
    QVariantList samples;          // trying: what the first file became [{path, size, w, h, text}]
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
    QString keep;                  // the kept folder (a stopped run), for Run again
    QJsonObject toJson() const;
    static RunResult fromJson(const QJsonObject &o);
};

struct RunOptions
{
    bool tryOnly = false;
    QString by = QStringLiteral("you");
    QString workDir;                         // "" = a new folder under workRoot()
    QString again;                           // a stopped run's id: carry on from where it stopped
    std::function<void(const QString &nodeId, int done, int total)> progress;
    std::function<bool()> cancelled;
};

// Runs it. The workflow must be allowed (trust.h) unless tryOnly.
RunResult runFlow(const Flow &flow, const QStringList &inputs, const RunOptions &options);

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
// The name a pattern gives ("Trip-{n}" with n = 7 → "Trip-007")
QString patternName(const QString &pattern, const QString &stem, int n, int total);
}
