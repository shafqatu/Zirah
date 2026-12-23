#pragma once
// A Zirah workflow: a diagram of actions (boxes) joined by wires, and what
// starts it. Designed 4 December 2026 (canvas boards "Workflows" and
// "WorkflowsDesktop").
//
// The workflow's own file is the truth: ~/.config/zirah/workflows/ID.fxflow,
// JSON. One box is the start ("start"): what starts the workflow is a list of
// starters beside the boxes; the start box hands their files on. Wires join an
// output of one box (0, or 1 for an If's "no") to the one input of another.
//
// Whether a workflow may run is kept apart from its file (trust.h), so a file
// that came from someone else can't say "I'm allowed".
#include <QJsonObject>
#include <QList>
#include <QPointF>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace wf
{
struct Node
{
    QString id;            // "n1", unique in the workflow
    QString action;        // catalog id: "start", "pictures.resize" …
    QPointF pos;           // top left on the board, in board units (pixels at 100%)
    QVariantMap set;       // the action's settings (catalog.h says which)
};

// The plug a box's "didn't work" wire leaves from (0.9.7): what a box couldn't
// do goes out of it, with the details "why" and "code", instead of stopping the run
constexpr int kErrPort = 9;

struct Wire
{
    QString from;          // the box the files leave
    int out = 0;           // which output (If: 0 yes, 1 no; kErrPort: didn't work)
    QString to;            // the box they go into
    bool operator==(const Wire &o) const { return from == o.from && out == o.out && to == o.to; }
};

struct Note
{
    QString id;
    QPointF pos;
    double width = 280;
    QString text;
};

// What starts a workflow (fifteen in four groups since 0.9.7):
//  You start it
//   shortcut  a keyboard shortcut           {keys}
//   search    found in Search by its name ("start my…")
//   files     right-click in Files, on the files picked
//   drop      files dropped on its icon (desktop; the dock later)
//   terminal  `zirah-workflow run NAME`: what's piped in comes as text
//  Something happens
//   folder    files change in a folder      {folder, events: new|changed|both|gone,
//                                            patterns: "*.py *.toml", sub, quiet (seconds)}
//   usb       a drive plugged in            {label: "" any, folder: "DCIM"}
//   phone     a phone plugged in by cable   {name: "" any, which: new|all}
//   wifi      joining or leaving a Wi-Fi network   {network, when: join|leave}
//   vpn       a VPN going on or off         {when: on|off}
//   online    back online after being offline
//   wake      waking up or unlocking        {when: wake|unlock|both}
//   login     when I log in (once a day at most)
//   arrive    files arriving (Nearby Share, a download finishing)   {from: nearby|downloads|both}
//  At a time
//   times     at set times, kept by Zirah Jobs   {when: plain words}
//  Your own programs
//   hook      a web hook on this computer (127.0.0.1); its address and secret are
//             kept outside the file (hooks.json), never shared
// Those that bring no files use the start box's "Files to use", or nothing.
struct Starter
{
    QString kind;
    QVariantMap set;
};

struct Origin
{
    QString from;          // who it says it's from ("Sam Lee"): the file's word, not checked
    QString via;           // "Nearby Share", "a file" …
    qint64 at = 0;         // when it arrived here (ms since the epoch)
    bool isEmpty() const { return from.isEmpty() && via.isEmpty() && at == 0; }
};

// A question a shared workflow asks the person it reaches (0.9.7): their own
// folder, box or network in place of the sender's, before it's allowed
struct Question
{
    QString node;          // a box's id, or "starter:KIND"
    QString key;           // the setting
    QString text;          // "Which folder are your scans in?"
    QString type;          // folder | box | text | network
    QVariant was;          // what the sender had (shown, not used)
};

struct Flow
{
    QString id;            // [a-z0-9-], at most 39 (its job in Zirah Jobs is "workflow-ID"), also its file's name
    QString name;
    QString hue = QStringLiteral("#0F766E");
    qint64 made = 0, changed = 0;
    QList<Starter> starters;
    QList<Node> nodes;
    QList<Wire> wires;
    QList<Note> notes;
    Origin origin;
    QByteArray loadedHash;  // sha256 (hex) of the bytes it was read from (loadFlowFile), so the bytes checked are the bytes run
    // How it runs (0.9.7): mode = one (a start while it runs is left out) |
    // queue (waits its turn) | restart (the running one stops, this starts)
    QVariantMap options;
    QList<Question> questions;   // a shared one's questions, until they're answered

    QString mode() const;

    QJsonObject toJson() const;
    static Flow fromJson(const QJsonObject &o, QString *error = nullptr);

    const Node *node(const QString &id) const;
    Node *node(const QString &id);
    const Node *start() const;              // the start box (there is one)
    QString newNodeId() const;
    QList<Wire> wiresInto(const QString &id) const;
    QList<Wire> wiresOutOf(const QString &id, int out = -1) const;
    bool hasStarter(const QString &kind) const;
    Starter starter(const QString &kind) const;
};

// ---- where things live
QString flowsDir();                         // ~/.config/zirah/workflows
QString flowFile(const QString &id);
QString stateDir();                         // ~/.local/state/zirah/workflows (runs, trust, seen files)
QString workRoot();                         // ~/.cache/zirah/workflows (each run's own folder)

bool validId(const QString &id);
QString makeId(const QString &name, const QStringList &taken);
QStringList flowIds();

bool loadFlow(const QString &id, Flow *flow, QString *error = nullptr);
bool loadFlowFile(const QString &path, Flow *flow, QString *error = nullptr);
QByteArray flowBytes(const Flow &flow);     // exactly what saveFlow writes (trust hashes these)
bool saveFlow(Flow flow, QString *error = nullptr);   // stamps `changed`
bool removeFlow(const QString &id);

// A new, empty workflow: just its start box
Flow blankFlow(const QString &name, const QStringList &takenIds);

// What a wire carries: pictures, pdf, text (text itself or a text file),
// files (any file), folders, or go (nothing but "carry on": a starter that
// brings no files, or a box like Notify me that gives nothing else).
// An input of "" takes anything.
QString kindOfFile(const QString &path);    // "pictures", "pdf", "text", "folders" or "files"
bool kindFits(const QString &carried, const QString &input);   // may `carried` go into an input of `input`?
QString kindWord(const QString &kind, int count);              // "3 pictures", "1 PDF", "2 files", "1 text"
// A folder in words: "Pictures › For email", "Photos SSD › For email" (a drive), "your Home"
QString placeWords(const QString &path);
// "~/Documents/Receipts" with the standard folder by its name in the person's
// language ("~/Dokument/Receipts" in Swedish); for what Zirah writes, never what they typed
QString localFolder(const QString &path);
// The same for every "~/…" setting of a flow's steps and starters (templates, the AI's answers)
void localFolders(Flow &flow);
}
