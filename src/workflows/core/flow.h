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

struct Wire
{
    QString from;          // the box the files leave
    int out = 0;           // which output (If: 0 yes, 1 no)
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

// What starts a workflow:
//   drop      files dropped on its icon (desktop; the dock later)
//   files     right-click in Files, on the files picked
//   folder    new files in a folder        {folder}
//   usb       a drive plugged in            {label: "" any, folder: "DCIM"}
//   shortcut  a keyboard shortcut           {keys}
//   times     at set times, kept by Zirah Jobs   {when: plain words}
//   login     when I log in (once a day at most)
//   wifi      joining a Wi-Fi network       {network}
// The last four bring no files: the start box's "Files to use" says which.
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

// The kinds of files a wire carries: pictures, pdf, text, files (any)
QString kindOfFile(const QString &path);    // "pictures", "pdf", "text" or "files"
bool kindFits(const QString &carried, const QString &input);   // may `carried` go into an input of `input`?
QString kindWord(const QString &kind, int count);              // "3 pictures", "1 PDF", "2 files"
// A folder in words: "Pictures › For email", "Photos SSD › For email" (a drive), "your Home"
QString placeWords(const QString &path);
// "~/Documents/Receipts" with the standard folder by its name in the person's
// language ("~/Dokument/Receipts" in Swedish); for what Zirah writes, never what they typed
QString localFolder(const QString &path);
// The same for every "~/…" setting of a flow's steps and starters (templates, the AI's answers)
void localFolders(Flow &flow);
}
