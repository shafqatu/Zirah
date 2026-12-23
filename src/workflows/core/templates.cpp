#include "templates.h"

#include "catalog.h"
#include "trust.h"

#include <algorithm>

#include <QCoreApplication>
#include <QHash>
#include <QPointF>

namespace wf
{
namespace
{
QString tr(const char *s) { return QCoreApplication::translate("workflows", s); }

Node box(const QString &id, const QString &action, int col, int row, const QVariantMap &set = {})
{
    return {id, action, QPointF(40 + col * 210, 160 + row * 140), set};
}

TemplateQuestion ask(const QString &id, const QString &text, const QString &type, const QVariant &answer, const QList<QPair<QString, QString>> &targets,
                     const QString &drop = {})
{
    return {id, text, type, answer, targets, drop};
}

// A flow of a template: its start, its starter, its boxes and wires
Flow flow(const QString &name, const QString &hue, const QString &accepts, const QList<Starter> &starters, const QList<Node> &boxes, const QList<Wire> &wires,
          const QVariantMap &options = {})
{
    Flow f = blankFlow(name, {});
    f.hue = hue;
    f.nodes[0].pos = QPointF(40, 160);
    f.nodes[0].set = {{"accepts", accepts}};
    f.starters = starters;
    f.nodes += boxes;
    f.wires = wires;
    f.options = options;
    return f;
}

QList<Template> build()
{
    const QString every = QStringLiteral("#0F766E"), photo = QStringLiteral("#DB2777"), phone = QStringLiteral("#7C3AED"), dev = QStringLiteral("#334155"),
                  care = QStringLiteral("#0369A1");
    QList<Template> t;

    // ---- Everyday ---------------------------------------------------------------------------------
    t.append({"tidy-downloads", "every", tr("Tidy Downloads"),
              tr("Each Sunday: pictures and PDFs into their folders, anything else older than 60 days to the Bin."), "downloads", every,
              {ask("folder", tr("Which folder do you want tidied?"), "folder", "~/Downloads", {{"n2", "folder"}}),
               ask("when", tr("When?"), "when", tr("every Sunday at 10:00"), {{"starter:times", "when"}})},
              [=] {
                  return flow(tr("Tidy Downloads"), every, "nothing", {{"times", {{"when", tr("every Sunday at 10:00")}}}},
                              {box("n2", "files.find", 1, 0, {{"folder", "~/Downloads"}, {"what", "files"}}), box("n3", "decide.if", 2, 0, {{"test", "picture"}}),
                               box("n4", "files.move", 3, -1, {{"folder", "~/Pictures/From Downloads"}}), box("n5", "decide.if", 3, 1, {{"test", "pdf"}}),
                               box("n6", "files.move", 4, 0, {{"folder", "~/Documents/From Downloads"}}), box("n7", "decide.if", 4, 2, {{"test", "older"}, {"days", 60}}),
                               box("n8", "files.bin", 5, 2)},
                              {{"n1", 0, "n2"}, {"n2", 0, "n3"}, {"n3", 0, "n4"}, {"n3", 1, "n5"}, {"n5", 0, "n6"}, {"n5", 1, "n7"}, {"n7", 0, "n8"}});
              }});
    t.append({"clean-link", "every", tr("Clean a copied link"),
              tr("A key takes the tracking bits (utm_, fbclid…) out of the link you copied, and puts it back."), "network", every,
              {ask("keys", tr("Which keys?"), "keys", "Super+Alt+L", {{"starter:shortcut", "keys"}})},
              [=] {
                  return flow(tr("Clean a copied link"), every, "nothing", {{"shortcut", {{"keys", "Super+Alt+L"}}}},
                              {box("n2", "clip.get", 1, 0), box("n3", "text.change", 2, 0, {{"tool", "link"}}), box("n4", "clip.put", 3, 0),
                               box("n5", "tell.notify", 4, 0, {{"text", tr("The link is clean")}})},
                              {{"n1", 0, "n2"}, {"n2", 0, "n3"}, {"n3", 0, "n4"}, {"n4", 0, "n5"}});
              }});
    t.append({"day-note", "every", tr("End-of-day note"), tr("Each weekday evening it asks what you got done, and writes it in a note with the date."),
              "notes", every,
              {ask("when", tr("When should it ask?"), "when", tr("every weekday at 17:30"), {{"starter:times", "when"}}),
               ask("note", tr("Which note?"), "text", tr("Done {date:yyyy}"), {{"n3", "note"}})},
              [=] {
                  return flow(tr("End-of-day note"), every, "nothing", {{"times", {{"when", tr("every weekday at 17:30")}}}},
                              {box("n2", "ask.text", 1, 0, {{"question", tr("What did you get done today?")}}),
                               box("n3", "notes.add", 2, 0, {{"note", tr("Done {date:yyyy}")}, {"folder", "~/Documents"}, {"line", "{date}: {text}"}, {"where", "end"}})},
                              {{"n1", 0, "n2"}, {"n2", 0, "n3"}});
              }});
    t.append({"quiet-at-work", "every", tr("Quiet at work"), tr("Joining your work’s Wi-Fi turns Do Not Disturb on."), "notifications", every,
              {ask("network", tr("Your work’s Wi-Fi network?"), "network", "", {{"starter:wifi", "network"}})},
              [=] {
                  return flow(tr("Quiet at work"), every, "nothing", {{"wifi", {{"network", ""}, {"when", "join"}}}},
                              {box("n2", "computer.dnd", 1, 0, {{"to", "on"}}), box("n3", "tell.notify", 2, 0, {{"text", tr("Do Not Disturb is on: you’re at work")}})},
                              {{"n1", 0, "n2"}, {"n2", 0, "n3"}});
              }});
    t.append({"clip-note", "every", tr("Clipboard into a note"), tr("A key adds what you copied to a note, with the date and time."), "notes", every,
              {ask("note", tr("Which note?"), "text", tr("Inbox"), {{"n3", "note"}}), ask("keys", tr("Which keys?"), "keys", "Super+Alt+N", {{"starter:shortcut", "keys"}})},
              [=] {
                  return flow(tr("Clipboard into a note"), every, "nothing", {{"shortcut", {{"keys", "Super+Alt+N"}}}},
                              {box("n2", "clip.get", 1, 0),
                               box("n3", "notes.add", 2, 0, {{"note", tr("Inbox")}, {"folder", "~/Documents"}, {"line", "{date} {time}: {text}"}, {"where", "end"}}),
                               box("n4", "tell.notify", 3, 0, {{"text", tr("Added to your note")}})},
                              {{"n1", 0, "n2"}, {"n2", 0, "n3"}, {"n3", 0, "n4"}});
              }});
    t.append({"downloads-in-place", "every", tr("Downloads into place"), tr("A finished download goes where it belongs: pictures to Pictures, PDFs to Documents."),
              "downloads", every,
              {ask("pictures", tr("Where do pictures go?"), "folder", "~/Pictures/Downloaded", {{"n3", "folder"}}),
               ask("pdfs", tr("Where do PDFs go?"), "folder", "~/Documents/Downloaded", {{"n5", "folder"}})},
              [=] {
                  return flow(tr("Downloads into place"), every, "files", {{"arrive", {{"from", "downloads"}}}},
                              {box("n2", "decide.if", 1, 0, {{"test", "picture"}}), box("n3", "files.move", 2, -1, {{"folder", "~/Pictures/Downloaded"}}),
                               box("n4", "decide.if", 2, 1, {{"test", "pdf"}}), box("n5", "files.move", 3, 1, {{"folder", "~/Documents/Downloaded"}})},
                              {{"n1", 0, "n2"}, {"n2", 0, "n3"}, {"n2", 1, "n4"}, {"n4", 0, "n5"}});
              }});
    t.append({"morning-links", "every", tr("Open my morning links"), tr("The first time you log in each day, your links open in the browser."), "network", every,
              {ask("links", tr("Which links? One on each line"), "lines", "https://zirah.org", {{"n2", "text"}})},
              [=] {
                  return flow(tr("Open my morning links"), every, "nothing", {{"login", {}}},
                              {box("n2", "text.make", 1, 0, {{"text", "https://zirah.org"}}), box("n3", "text.split", 2, 0, {{"by", "lines"}}),
                               box("n4", "open.thing", 3, 0, {{"what", "it"}})},
                              {{"n1", 0, "n2"}, {"n2", 0, "n3"}, {"n3", 0, "n4"}});
              }});

    // ---- Photos and scans ------------------------------------------------------------------------
    t.append({"shrink-photos", "photo", tr("Shrink photos for email"), tr("Right-click photos: smaller, and JPEGs when they’re still over 1 MB."), "imageviewer", photo,
              {ask("folder", tr("Where do they go?"), "folder", "~/Pictures/For email", {{"n5", "folder"}}),
               ask("width", tr("How wide, at most?"), "number", 1600, {{"n2", "width"}})},
              [=] {
                  return flow(tr("Shrink photos for email"), photo, "pictures", {{"files", {}}},
                              {box("n2", "pictures.resize", 1, 0, {{"width", 1600}}), box("n3", "decide.if", 2, 0, {{"test", "bigger"}, {"mb", 1}}),
                               box("n4", "pictures.jpeg", 3, -1, {{"quality", 80}}), box("n5", "files.save", 4, 0, {{"folder", "~/Pictures/For email"}})},
                              {{"n1", 0, "n2"}, {"n2", 0, "n3"}, {"n3", 0, "n4"}, {"n3", 1, "n5"}, {"n4", 0, "n5"}});
              }});
    t.append({"receipts", "photo", tr("Receipts into one PDF"), tr("New scans become one PDF in a folder for the year, and a line in a note."), "pdf", photo,
              {ask("scans", tr("Where do your scans land?"), "folder", "~/Pictures/Scans", {{"starter:folder", "folder"}}),
               ask("pdfs", tr("Where do the PDFs go?"), "folder", "~/Documents/Receipts/{date:yyyy}", {{"n3", "folder"}}),
               ask("note", tr("Add a line to a note?"), "toggle", true, {}, "n4")},
              [=] {
                  return flow(tr("Receipts into one PDF"), photo, "pictures",
                              {{"folder", {{"folder", "~/Pictures/Scans"}, {"events", "new"}, {"patterns", "*.jpg *.jpeg *.png"}, {"quiet", 30}}}},
                              {box("n2", "pdf.make", 1, 0, {{"page", "a4"}, {"pattern", tr("Receipt {now}")}}),
                               box("n3", "files.save", 2, 0, {{"folder", "~/Documents/Receipts/{date:yyyy}"}}),
                               box("n4", "notes.add", 3, 0, {{"note", tr("Receipts {date:yyyy}")}, {"folder", "~/Documents/Receipts"}, {"line", "{date}: {file}"}})},
                              {{"n1", 0, "n2"}, {"n2", 0, "n3"}, {"n3", 0, "n4"}});
              }});
    t.append({"pictures-pdf", "photo", tr("Pictures into one PDF"), tr("Right-click pictures in Files: one PDF of them, A4 pages."), "pdf", photo,
              {ask("folder", tr("Where do the PDFs go?"), "folder", "~/Documents", {{"n3", "folder"}})},
              [=] {
                  return flow(tr("Pictures into one PDF"), photo, "pictures", {{"files", {}}},
                              {box("n2", "pdf.make", 1, 0, {{"page", "a4"}, {"pattern", tr("Scans {date}")}}), box("n3", "files.save", 2, 0, {{"folder", "~/Documents"}})},
                              {{"n1", 0, "n2"}, {"n2", 0, "n3"}});
              }});
    t.append({"photos-by-month", "photo", tr("Photos into month folders"), tr("New photos in a folder move into a folder for the month they were taken."),
              "imageviewer", photo,
              {ask("from", tr("Which folder do new photos come into?"), "folder", "~/Pictures/Imports", {{"starter:folder", "folder"}}),
               ask("to", tr("Where do the month folders go?"), "folder", "~/Pictures/{taken:yyyy}/{taken:MM}", {{"n2", "folder"}})},
              [=] {
                  return flow(tr("Photos into month folders"), photo, "pictures",
                              {{"folder", {{"folder", "~/Pictures/Imports"}, {"events", "new"}, {"patterns", "*.jpg *.jpeg *.heic *.png *.dng"}, {"quiet", 10}}}},
                              {box("n2", "files.move", 1, 0, {{"folder", "~/Pictures/{taken:yyyy}/{taken:MM}"}})}, {{"n1", 0, "n2"}});
              }});
    t.append({"share-no-location", "photo", tr("Photos to share, without where"), tr("Right-click photos: copies without the place they were taken, a little smaller."),
              "imageviewer", photo,
              {ask("folder", tr("Where do the copies go?"), "folder", "~/Pictures/To share", {{"n4", "folder"}})},
              [=] {
                  return flow(tr("Photos to share, without where"), photo, "pictures", {{"files", {}}},
                              {box("n2", "pictures.nolocation", 1, 0), box("n3", "pictures.resize", 2, 0, {{"width", 2560}}),
                               box("n4", "files.save", 3, 0, {{"folder", "~/Pictures/To share"}})},
                              {{"n1", 0, "n2"}, {"n2", 0, "n3"}, {"n3", 0, "n4"}});
              }});

    // ---- Phone and drives ------------------------------------------------------------------------
    t.append({"phone-photos", "phone", tr("Photos from my iPhone"), tr("Plug your iPhone in: only the new photos and videos, photos upright, by month."), "files", phone,
              {ask("photos", tr("Where do the photos go?"), "folder", "~/Pictures/Phone/{taken:yyyy-MM}", {{"n4", "folder"}}),
               ask("videos", tr("And the videos?"), "folder", "~/Videos/Phone", {{"n5", "folder"}})},
              [=] {
                  return flow(tr("Photos from my iPhone"), phone, "files", {{"phone", {{"name", ""}}}},
                              {box("n2", "decide.if", 1, 0, {{"test", "picture"}}), box("n3", "pictures.rotate", 2, -1, {{"turn", "auto"}}),
                               box("n4", "files.save", 3, -1, {{"folder", "~/Pictures/Phone/{taken:yyyy-MM}"}}), box("n5", "files.copy", 2, 1, {{"folder", "~/Videos/Phone"}}),
                               box("n6", "tell.notify", 4, 0, {{"text", tr("{count} copied from your iPhone")}})},
                              {{"n1", 0, "n2"}, {"n2", 0, "n3"}, {"n3", 0, "n4"}, {"n2", 1, "n5"}, {"n4", 0, "n6"}, {"n5", 0, "n6"}});
              }});
    t.append({"camera-card", "phone", tr("Copy a camera card"), tr("Put the card in: its new photos are copied into a folder for the day."), "files", phone,
              {ask("folder", tr("Where do they go?"), "folder", "~/Pictures/Camera/{taken:yyyy-MM-dd}", {{"n2", "folder"}})},
              [=] {
                  return flow(tr("Copy a camera card"), phone, "pictures", {{"usb", {{"label", ""}, {"folder", "DCIM"}}}},
                              {box("n2", "files.copy", 1, 0, {{"folder", "~/Pictures/Camera/{taken:yyyy-MM-dd}"}}),
                               box("n3", "tell.notify", 2, 0, {{"text", tr("{count} copied: you can take the card out")}})},
                              {{"n1", 0, "n2"}, {"n2", 0, "n3"}});
              }});
    t.append({"stick-copy", "phone", tr("Copy what’s new on a stick"), tr("Plug a stick in: the files that are new on it are copied to a folder of its own."),
              "files", phone,
              {ask("drive", tr("Which drive? Empty for any"), "drive", "", {{"starter:usb", "label"}}),
               ask("folder", tr("Where do they go?"), "folder", "~/Documents/From {drive}", {{"n2", "folder"}})},
              [=] {
                  return flow(tr("Copy what’s new on a stick"), phone, "files", {{"usb", {{"label", ""}, {"folder", ""}}}},
                              {box("n2", "files.copy", 1, 0, {{"folder", "~/Documents/From {drive}"}}), box("n3", "tell.notify", 2, 0, {{"text", tr("{count} copied from {drive}")}})},
                              {{"n1", 0, "n2"}, {"n2", 0, "n3"}});
              }});

    // ---- Developer -------------------------------------------------------------------------------
    t.append({"run-tests", "dev", tr("Run tests when I save"), tr("A file changes, the tests run in your box, and you hear how it went."), "containers", dev,
              {ask("project", tr("Which project folder?"), "folder", "~/Linux files/dev/my-app", {{"starter:folder", "folder"}, {"n3", "folder"}}),
               ask("box", tr("In which box?"), "box", "dev", {{"n3", "box"}}),
               ask("command", tr("Which command runs the tests?"), "text", "make test", {{"n3", "command"}})},
              [=] {
                  return flow(tr("Run tests when I save"), dev, "files",
                              {{"folder", {{"folder", "~/Linux files/dev/my-app"}, {"events", "both"}, {"patterns", "*.py *.js *.ts *.go *.rs *.c *.cpp *.h *.java"},
                                           {"sub", true}, {"quiet", 2}}}},
                              {box("n3", "box.run", 1, 0, {{"box", "dev"}, {"command", "make test"}, {"folder", "~/Linux files/dev/my-app"}, {"each", "once"}, {"gives", "printed"}}),
                               box("n4", "tell.notify", 2, -1, {{"text", tr("Tests passed")}}), box("n5", "tell.notify", 2, 1, {{"text", tr("Tests failed: {why}")}})},
                              {{"n1", 0, "n3"}, {"n3", 0, "n4"}, {"n3", kErrPort, "n5"}}, {{"mode", "restart"}});
              }});
    t.append({"clipboard-tools", "dev", tr("Clipboard tools"), tr("A key: tidy JSON, one line, base64, a clean link or a new UUID, back on the clipboard."),
              "terminal", dev,
              {ask("keys", tr("Which keys?"), "keys", "Super+Alt+V", {{"starter:shortcut", "keys"}})},
              [=] {
                  return flow(tr("Clipboard tools"), dev, "nothing", {{"shortcut", {{"keys", "Super+Alt+V"}}}},
                              {box("n2", "clip.get", 1, 0), box("n3", "text.change", 2, 0, {{"tool", "ask"}}), box("n4", "clip.put", 3, 0),
                               box("n5", "tell.notify", 4, 0, {{"text", tr("Changed: it’s on the clipboard")}})},
                              {{"n1", 0, "n2"}, {"n2", 0, "n3"}, {"n3", 0, "n4"}, {"n4", 0, "n5"}});
              }});
    t.append({"pretty-json", "dev", tr("Pretty JSON"), tr("In the terminal: zirah-workflow run pretty-json < data.json"), "terminal", dev, {},
              [=] {
                  return flow(tr("Pretty JSON"), dev, "text", {{"terminal", {}}}, {box("n2", "text.change", 1, 0, {{"tool", "json"}})}, {{"n1", 0, "n2"}});
              }});
    t.append({"dev-box-at-login", "dev", tr("Start my box when I log in"), tr("Your development box is up and ready before you open a terminal."), "containers", dev,
              {ask("box", tr("Which box?"), "box", "dev", {{"n2", "box"}})},
              [=] {
                  return flow(tr("Start my box when I log in"), dev, "nothing", {{"login", {}}}, {box("n2", "box.start", 1, 0, {{"box", "dev"}})}, {{"n1", 0, "n2"}});
              }});
    t.append({"logs-weekly", "dev", tr("Zip the week’s logs"), tr("Each Monday the .log files changed last week go into one .zip."), "archive", dev,
              {ask("folder", tr("Which folder are the logs in?"), "folder", "~/Projects", {{"n2", "folder"}}),
               ask("to", tr("Where does the .zip go?"), "folder", "~/Documents/Old logs", {{"n4", "folder"}})},
              [=] {
                  return flow(tr("Zip the week’s logs"), dev, "nothing", {{"times", {{"when", tr("every Monday at 09:00")}}}},
                              {box("n2", "files.find", 1, 0, {{"folder", "~/Projects"}, {"names", "*.log"}, {"sub", true}, {"days", 7}}),
                               box("n3", "files.zip", 2, 0, {{"pattern", tr("Logs {date}")}}), box("n4", "files.save", 3, 0, {{"folder", "~/Documents/Old logs"}})},
                              {{"n1", 0, "n2"}, {"n2", 0, "n3"}, {"n3", 0, "n4"}});
              }});

    // ---- Computer care ---------------------------------------------------------------------------
    t.append({"backup-drive", "care", tr("Back up when the drive is in"), tr("Plug in your backup drive: Zirah Backup runs, then says when to unplug."), "backup", care,
              {ask("drive", tr("Your backup drive’s name?"), "drive", "Backup", {{"starter:usb", "label"}})},
              [=] {
                  return flow(tr("Back up when the drive is in"), care, "nothing", {{"usb", {{"label", "Backup"}, {"folder", ""}}}},
                              {box("n2", "backup.now", 1, 0, {{"wait", true}}), box("n3", "tell.notify", 2, 0, {{"text", tr("Backed up: you can unplug the drive")}})},
                              {{"n1", 0, "n2"}, {"n2", 0, "n3"}});
              }});
    t.append({"old-screenshots", "care", tr("Clear old screenshots"), tr("Each Sunday, screenshots older than 30 days go to the Bin."), "trash", care,
              {ask("folder", tr("Where are your screenshots?"), "folder", "~/Pictures/Screenshots", {{"n2", "folder"}}),
               ask("days", tr("Older than how many days?"), "number", 30, {{"n3", "days"}})},
              [=] {
                  return flow(tr("Clear old screenshots"), care, "nothing", {{"times", {{"when", tr("every Sunday at 11:00")}}}},
                              {box("n2", "files.find", 1, 0, {{"folder", "~/Pictures/Screenshots"}, {"names", "*.png"}}),
                               box("n3", "decide.if", 2, 0, {{"test", "older"}, {"days", 30}}), box("n4", "files.bin", 3, -1),
                               box("n5", "tell.notify", 4, -1, {{"text", tr("{count} old screenshots went to the Bin")}})},
                              {{"n1", 0, "n2"}, {"n2", 0, "n3"}, {"n3", 0, "n4"}, {"n4", 0, "n5"}});
              }});
    return t;
}

void setOn(Flow &f, const QString &node, const QString &key, const QVariant &v)
{
    if (node.startsWith(QLatin1String("starter:"))) {
        const QString kind = node.mid(8);
        for (Starter &s : f.starters)
            if (s.kind == kind) s.set.insert(key, v);
        return;
    }
    for (Node &n : f.nodes)
        if (n.id == node) n.set.insert(key, v);
}
} // namespace

const QList<TemplateGroup> &templateGroups()
{
    static const QList<TemplateGroup> g{{"every", tr("Everyday"), "#0F766E"},
                                        {"photo", tr("Photos and scans"), "#DB2777"},
                                        {"phone", tr("Phone and drives"), "#7C3AED"},
                                        {"dev", tr("Developer"), "#334155"},
                                        {"care", tr("Computer care"), "#0369A1"}};
    return g;
}

const QList<Template> &templates()
{
    static const QList<Template> t = build();
    return t;
}

const Template *findTemplate(const QString &id)
{
    for (const Template &t : templates())
        if (t.id == id) return &t;
    return nullptr;
}

Flow templateFlow(const Template &t, const QVariantMap &answers, const QStringList &takenIds)
{
    Flow f = t.make();
    for (const TemplateQuestion &q : t.questions) {
        const QVariant v = answers.contains(q.id) ? answers.value(q.id) : q.answer;
        if (q.type == QLatin1String("toggle")) {
            if (!v.toBool() && !q.drop.isEmpty()) {
                f.nodes.erase(std::remove_if(f.nodes.begin(), f.nodes.end(), [&](const Node &n) { return n.id == q.drop; }), f.nodes.end());
                f.wires.erase(std::remove_if(f.wires.begin(), f.wires.end(), [&](const Wire &w) { return w.from == q.drop || w.to == q.drop; }), f.wires.end());
            }
            continue;
        }
        QVariant value = v;
        if (q.type == QLatin1String("number")) value = v.toDouble();
        else value = v.toString().trimmed();
        for (const auto &target : q.targets) setOn(f, target.first, target.second, value);
    }
    f.id = makeId(f.name, takenIds);
    return f;
}

QVariantList templateGroupsForQml()
{
    QVariantList out;
    QHash<QString, int> counts;
    for (const Template &t : templates()) counts[t.group]++;
    out.append(QVariantMap{{"id", "all"}, {"title", tr("All")}, {"count", int(templates().size())}, {"hue", QString()}});
    for (const TemplateGroup &g : templateGroups()) out.append(QVariantMap{{"id", g.id}, {"title", g.title}, {"count", counts.value(g.id)}, {"hue", g.hue}});
    return out;
}

QVariantList templatesForQml()
{
    QVariantList out;
    for (const Template &t : templates()) {
        const Flow f = t.make();
        QVariantList questions, starters, uses;
        for (const TemplateQuestion &q : t.questions)
            questions.append(QVariantMap{{"id", q.id}, {"text", q.text}, {"type", q.type}, {"answer", q.answer}});
        for (const Starter &s : f.starters)
            starters.append(QVariantMap{{"kind", s.kind}, {"title", starterTitle(s.kind)}, {"line", starterLine(s)}});
        QStringList seen;
        for (const Node &n : f.nodes) {
            const Action *a = action(n.action);
            if (!a || n.action == QLatin1String("start")) continue;
            for (const Group &g : groups())
                if (g.id == a->group && !seen.contains(g.id)) {
                    seen.append(g.id);
                    uses.append(QVariantMap{{"fx", g.fx}, {"title", g.name}});
                }
        }
        QString groupTitle;
        for (const TemplateGroup &g : templateGroups())
            if (g.id == t.group) groupTitle = g.title;
        QVariantList steps;
        for (const Node &n : f.nodes) {
            if (n.action == QLatin1String("start")) continue;
            const Action *a = action(n.action);
            QString fx;
            for (const Group &g : groups())
                if (a && g.id == a->group) fx = g.fx;
            steps.append(QVariantMap{{"title", boxTitle(f, n)}, {"sub", summary(n)}, {"fx", fx}, {"hazard", a && a->advanced}, {"x", n.pos.x()}, {"y", n.pos.y()}});
        }
        std::stable_sort(steps.begin(), steps.end(), [](const QVariant &a, const QVariant &b) {
            const QVariantMap x = a.toMap(), y = b.toMap();
            return x.value("x").toDouble() != y.value("x").toDouble() ? x.value("x").toDouble() < y.value("x").toDouble() : x.value("y").toDouble() < y.value("y").toDouble();
        });
        out.append(QVariantMap{{"id", t.id}, {"group", t.group}, {"groupTitle", groupTitle}, {"title", t.title}, {"sub", t.sub}, {"fx", t.fx}, {"hue", t.hue},
                               {"questions", questions}, {"starters", starters}, {"uses", uses}, {"mini", miniOf(f)}, {"reach", reachOf(f)}, {"steps", steps}});
    }
    return out;
}

// A workflow's small picture for its card: boxes at their places, scaled into
// 206 × 52, with straight joins
QVariantMap miniOf(const Flow &f)
{
    if (f.nodes.isEmpty()) return {};
    double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
    for (const Node &n : f.nodes) {
        x0 = qMin(x0, n.pos.x()); y0 = qMin(y0, n.pos.y());
        x1 = qMax(x1, n.pos.x()); y1 = qMax(y1, n.pos.y());
    }
    const double bw = 30, bh = 14, W = 206, H = 52;
    const double sx = x1 > x0 ? (W - bw - 4) / (x1 - x0) : 0, sy = y1 > y0 ? (H - bh - 4) / (y1 - y0) : 0;
    const double s = qMin(sx > 0 ? sx : 1e9, sy > 0 ? sy : 1e9);
    const double scale = s > 1e8 ? 0 : s;
    const double offX = (W - ((x1 - x0) * scale + bw)) / 2, offY = (H - ((y1 - y0) * scale + bh)) / 2;
    QHash<QString, QPointF> at;
    QVariantList boxes, lines;
    for (const Node &n : f.nodes) {
        const QPointF p(offX + (n.pos.x() - x0) * scale, offY + (n.pos.y() - y0) * scale);
        at.insert(n.id, p);
        const Action *a = action(n.action);
        QString fx;
        if (a)
            for (const Group &g : groups())
                if (g.id == a->group) fx = g.fx;
        boxes.append(QVariantMap{{"x", p.x()}, {"y", p.y()}, {"w", bw}, {"h", bh}, {"start", n.action == QLatin1String("start")}, {"hazard", a && a->advanced},
                                 {"fx", fx}, {"isIf", n.action == QLatin1String("decide.if")}, {"tell", a && a->group == QLatin1String("tell")}});
    }
    for (const Wire &w : f.wires) {
        const QPointF a = at.value(w.from), b = at.value(w.to);
        lines.append(QVariantMap{{"x1", a.x() + bw}, {"y1", a.y() + bh / 2}, {"x2", b.x()}, {"y2", b.y() + bh / 2}, {"err", w.out == kErrPort}, {"no", w.out == 1}});
    }
    return {{"boxes", boxes}, {"lines", lines}, {"starter", f.starters.isEmpty() ? QString() : f.starters.first().kind}};
}
}
