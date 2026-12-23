#pragma once
// What each box does to the items that reach it (catalog.h lists them).
// Internal to zirah-workflow-run and the tests.
//
// A box that takes items one at a time is called once per item (run.cpp
// tries it again when its settings say so); one that gathers (Make a PDF,
// Combine, .zip, Join, Make an email, Nearby Share) is called once with all.
#include "flow.h"
#include "run.h"

#include <QJsonObject>
#include <QList>
#include <QProcessEnvironment>
#include <QRectF>
#include <QSize>
#include <QSizeF>
#include <QString>
#include <QVariantMap>
#include <functional>
#include <memory>

namespace pdfrender { class Client; }

namespace wf
{
// What a box asks of the rest of Zirah, by name: the agent's small windows
// (Ask me) and the clipboard, the shell's settings (Do Not Disturb, night
// light, lock), other apps (open, Notes is a file, Mail, Downloads, Nearby
// Share, Backup, Audio), Lockers' boxes, the professor and the web helper.
// The runner's own (session.cpp) talks to them over D-Bus and starts their
// programs; the tests give their own and look at what was asked.
//
// Each answers {"ok": true, …} or {"ok": false, "code": nobody | missing |
// refused | failed | stopped, "why": "plain words"}.
class Session
{
public:
    virtual ~Session() = default;
    virtual QJsonObject call(const QString &what, const QJsonObject &args) = 0;
};

struct ActionContext
{
    const Node *node = nullptr;
    QVariantMap set;               // the box's settings with defaults
    QString dir;                   // this box's own folder inside the run's folder
    bool tryOnly = false;
    NodeResult *result = nullptr;  // notes and samples go here
    std::function<bool()> cancelled;
    std::function<pdfrender::Client *()> pdf;   // the safe PDF reader, started when first needed
    QString flowName;
    // 0.9.7
    QString flowId, runId, by;
    int first = 0;                 // this call's first item, counted in all that reached the box
    int total = 0;                 // all that reached the box ({n} of {count})
    QString log;                   // what it said doing this item, for Look inside
    Session *session = nullptr;
    std::function<void(int ms)> sleep;          // Wait, and waits between tries
};

struct ActionOutcome
{
    QList<Item> yes;               // what goes on (out of yes, for an If)
    QList<Item> no;                // an If's no
    QString error;                 // plain words: the item (or the box) didn't work
    QString code;                  // unplugged | notfound | noroom | denied | failed | refused | stopped | nobody | missing
    QVariantMap details;           // what it found out before it didn't work (exit, output)
};

ActionOutcome runAction(ActionContext &ctx, const QList<Item> &items);

// Errors that are the box's, not one item's: the run stops at the box at
// once and what's left waits for "Run again" (a drive not there, no room,
// not allowed, stopped, nobody at the computer)
bool boxWide(const QString &code);

// The parts of runAction in other files (actions_text.cpp, actions_more.cpp)
namespace act
{
ActionOutcome fail(const QString &why, const QString &code = QStringLiteral("failed"));
QString tr(const char *text);
QString fileName(const QString &path);
QString shortPath(const QString &p);
// A new item made from one that came in: its name and details go on with it
Item madeFrom(const Item &from, const QString &path, bool original = false);
Item textFrom(const Item &from, const QString &text);
// A folder setting that can't be used, in plain words ("" when it can)
QString folderProblem(const QString &dir, QString *code);
QString placeIn(const QString &dir, const QString &name, const QString &taken);
// Calls the session; a failed answer as an outcome (ok: empty error)
ActionOutcome ask(ActionContext &ctx, const QString &what, const QJsonObject &args, QJsonObject *answer);
// Commands: the environment ($WF_NAME, $WF_EXIT…), running one for an item
// (30 minutes at most; "printed" makes its output the text that goes on), and
// what $1 is (a file's path, or a file holding the text)
QProcessEnvironment commandEnvironment(const ActionContext &ctx, const Item &it, int n, int total);
ActionOutcome runShell(ActionContext &ctx, const QString &program, const QStringList &args, const Item &it, const QString &workDir, const QString &shownName);
// A command run once for all of them: everything as one item, and what goes on after it
Item allInOne(const QList<Item> &items);
ActionOutcome onceFor(ActionContext &ctx, const QList<Item> &items, const ActionOutcome &one);
QString argumentFor(ActionContext &ctx, const Item &it);
// Where Lockers' zirah-box is (the tests use a stand-in)
void setBoxProgram(const QString &path);

ActionOutcome textAction(ActionContext &ctx, const QList<Item> &items);    // text.*, clip.*
ActionOutcome moreAction(ActionContext &ctx, const QList<Item> &items);    // the rest of 0.9.7's
// Text tools, one at a time (Change text), for "Ask me which" to show each
QString changeText(const QString &tool, const QString &text, QString *error = nullptr);
QStringList changeTools();
}

// A PDF of JPEG pictures, one a page: each {jpeg bytes, pixel size, page size in points}
struct JpegPage
{
    QByteArray jpeg;
    QSize pixels;
    QSizeF page;                   // points
    QRectF place;                  // where on the page, in points (y from the top)
    bool gray = false;
};
QByteArray pdfOfJpegs(const QList<JpegPage> &pages);
}
