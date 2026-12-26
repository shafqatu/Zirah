#include "catalog.h"

#include <QCoreApplication>
#include <QDir>
#include <QSet>

namespace wf
{
namespace
{
QString tr(const char *text) { return QCoreApplication::translate("workflows", text); }
QString tr(const char *text, const char *meaning) { return QCoreApplication::translate("workflows", text, meaning); }

QVariantMap opt(const QString &value, const QString &label) { return {{"value", value}, {"label", label}}; }

Field number(const QString &key, const QString &label, double def, double min, double max, const QString &unit, const QString &hint = {}, const QString &showIf = {})
{
    Field f{key, QStringLiteral("number"), label, def, {}, min, max, unit, hint, showIf};
    return f;
}
Field choice(const QString &key, const QString &label, const QString &def, const QVariantList &options, const QString &hint = {}, const QString &showIf = {})
{
    Field f{key, QStringLiteral("choice"), label, def, options, 0, 0, {}, hint, showIf};
    return f;
}
Field toggle(const QString &key, const QString &label, bool def, const QString &hint = {}, const QString &showIf = {})
{
    Field f{key, QStringLiteral("toggle"), label, def, {}, 0, 0, {}, hint, showIf};
    return f;
}
Field text(const QString &key, const QString &label, const QString &def, const QString &hint = {}, const QString &type = QStringLiteral("text"), const QString &showIf = {})
{
    Field f{key, type, label, def, {}, 0, 0, {}, hint, showIf};
    return f;
}
Field folder(const QString &key, const QString &label, const QString &def, const QString &hint = {}, const QString &showIf = {})
{
    Field f{key, QStringLiteral("folder"), label, localFolder(def), {}, 0, 0, {}, hint, showIf};
    return f;
}

Action act(const QString &id, const QString &group, const QString &title, const QString &in, const QString &out, const QString &help, const QList<Field> &fields = {})
{
    Action a;
    a.id = id;
    a.group = group;
    a.title = title;
    a.in = in;
    a.out = out;
    a.help = help;
    a.fields = fields;
    return a;
}

QList<Action> build()
{
    const QVariantList taken{opt("number", tr("Add a number")), opt("replace", tr("Replace it")), opt("skip", tr("Leave it out"))};
    const QString patternHint = tr("{name} its name now, {n} a number (001), {date} today, {taken:yyyy} the year a photo was taken");
    const QString textHint = tr("Details fill in: {name}, {text}, {count}, {date}, and what boxes before found out, like {exit}");
    const QString folderHint = tr("Details fill in here too: ~/Pictures/{taken:yyyy}");
    QList<Action> a;

    // ---- Start -----------------------------------------------------------------------------------
    a.append(act("start", "start", tr("Start"), "", "same", tr("What starts the workflow hands its files or text on from here."),
                 {choice("accepts", tr("Takes"), "files", {opt("files", tr("Any file")), opt("pictures", tr("Pictures only")), opt("pdf", tr("PDFs only")),
                                                             opt("text", tr("Text")), opt("nothing", tr("Nothing: it just starts"))},
                         tr("Other files are left alone.")),
                  folder("from", tr("Files to use"), "", tr("For starters that bring no files (set times, logging in, a shortcut, Wi-Fi)."), "accepts=files|pictures|pdf"),
                  choice("which", tr("Which of them"), "new", {opt("new", tr("New since the last run")), opt("all", tr("All of them"))}, {}, "accepts=files|pictures|pdf")}));

    // ---- Files -----------------------------------------------------------------------------------
    {
        a.append(act("files.copy", "files", tr("Copy"), "files", "same", tr("A copy goes into a folder; the copy goes on."),
                     {folder("folder", tr("Into"), "~/Documents", folderHint), choice("taken", tr("If a file has that name"), "number", taken)}));
        Action x = act("files.move", "files", tr("Move"), "files", "same", tr("The files themselves move into a folder."),
                       {folder("folder", tr("Into"), "~/Documents", folderHint), choice("taken", tr("If a file has that name"), "number", taken)});
        x.touchesOriginals = true;
        a.append(x);
        x = act("files.rename", "files", tr("Rename"), "files", "same", tr("The files get new names where they are."), {text("pattern", tr("New name"), "{name}", patternHint)});
        x.touchesOriginals = true;
        a.append(x);
        a.append(act("files.save", "files", tr("Save in a folder"), "files", "same", tr("What the boxes made is saved here; text becomes a text file."),
                     {folder("folder", tr("Folder"), "~/Documents", tr("Details fill in here too: ~/Pictures/{taken:yyyy}/{taken:MMMM}")),
                      text("pattern", tr("Name"), "{name}", patternHint), choice("taken", tr("If a file has that name"), "number", taken)}));
        x = act("files.zip", "files", tr("Make a .zip"), "files", "files", tr("Everything that reaches it, in one .zip."), {text("pattern", tr("Name"), tr("Files {date}"), patternHint)});
        x.gather = true;
        a.append(x);
        a.append(act("files.find", "files", tr("Find"), "", "files", tr("Finds files or folders in a folder; each goes on by itself."),
                     {folder("folder", tr("In"), "~", tr("Empty: in each folder that comes in")),
                      choice("what", tr("Find"), "files", {opt("files", tr("Files")), opt("folders", tr("Folders")), opt("pictures", tr("Pictures")), opt("pdf", tr("PDFs"))}),
                      text("names", tr("Names like"), "", tr("For example *.pdf or report*; empty: any")),
                      toggle("sub", tr("Look in the folders inside too"), false),
                      number("days", tr("Changed in the last"), 0, 0, 3650, tr("days"), tr("0: whenever")),
                      number("most", tr("At most"), 200, 1, 5000, {})}));
        x = act("files.bin", "files", tr("Move to the Bin"), "files", "go", tr("The files go to the Bin, where they can be put back."));
        x.touchesOriginals = true;
        a.append(x);
        a.append(act("files.unzip", "files", tr("Unzip"), "files", "files", tr("What’s in a .zip (or .tar) comes out; each file goes on by itself.")));
    }

    // ---- Zirah Pictures --------------------------------------------------------------------------
    a.append(act("pictures.resize", "pictures", tr("Resize"), "pictures", "pictures", tr("Pictures made smaller (or bigger)."),
                 {number("width", tr("Width"), 1600, 16, 16384, "px"), toggle("keep", tr("Keep its shape"), true, tr("The height follows the width.")),
                  number("height", tr("Height"), 1200, 16, 16384, "px", {}, "keep=false"), toggle("smaller", tr("Only make smaller"), true)}));
    a.append(act("pictures.jpeg", "pictures", tr("Make JPEG"), "pictures", "pictures", tr("Pictures as JPEGs, which most places take."),
                 {number("quality", tr("Quality"), 80, 10, 100, "%", tr("80% looks the same and is much smaller."))}));
    a.append(act("pictures.rotate", "pictures", tr("Rotate"), "pictures", "pictures", tr("Pictures turned."),
                 {choice("turn", tr("Turn"), "auto", {opt("auto", tr("Upright, as the camera says")), opt("90", tr("A quarter right")), opt("180", tr("Upside down")), opt("270", tr("A quarter left"))})}));
    a.append(act("pictures.crop", "pictures", tr("Crop"), "pictures", "pictures", tr("Pictures cut to a shape, keeping the middle."),
                 {choice("shape", tr("Shape"), "square", {opt("square", tr("Square")), opt("4:3", "4:3"), opt("3:2", "3:2"), opt("16:9", "16:9"), opt("9:16", tr("9:16 (upright)"))})}));
    a.append(act("pictures.nolocation", "pictures", tr("Remove location"), "pictures", "pictures", tr("Where a photo was taken is taken out."),
                 {toggle("all", tr("Remove all camera details too"), false)}));

    // ---- Zirah Reader ----------------------------------------------------------------------------
    {
        Action x = act("pdf.make", "pdf", tr("Make a PDF"), "pictures", "pdf", tr("Every picture that reaches it, one a page, in one PDF."),
                       {choice("page", tr("Pages"), "fit", {opt("fit", tr("The size of each picture")), opt("a4", "A4"), opt("letter", tr("Letter"))}), text("pattern", tr("Name"), tr("Pictures {date}"), patternHint)});
        x.gather = true;
        a.append(x);
        x = act("pdf.combine", "pdf", tr("Combine"), "pdf", "pdf", tr("Every PDF that reaches it, one after another, in one."), {text("pattern", tr("Name"), tr("Combined {date}"), patternHint)});
        x.gather = true;
        a.append(x);
        a.append(act("pdf.shrink", "pdf", tr("Shrink"), "pdf", "pdf", tr("Pages become pictures: their text can’t be selected afterwards."),
                     {choice("dpi", tr("Sharpness"), "150", {opt("150", tr("Good for reading (150 dpi)")), opt("100", tr("Smallest (100 dpi)"))}), number("quality", tr("Quality"), 70, 20, 95, "%")}));
        a.append(act("pdf.text", "pdf", tr("Read text"), "pdf", "text", tr("The words on every page, as text."), {}));
    }

    // ---- Text ------------------------------------------------------------------------------------
    {
        a.append(act("text.change", "text", tr("Change text"), "text", "text", tr("Tidies or turns the text that reaches it."),
                     {choice("tool", tr("What to do"), "json",
                             {opt("json", tr("Format JSON")), opt("oneline", tr("Make it one line")), opt("b64dec", tr("Decode base64")), opt("b64enc", tr("Encode as base64")),
                              opt("link", tr("Clean a link")), opt("uuid", tr("A new UUID")), opt("upper", tr("CAPITAL LETTERS")), opt("lower", tr("small letters")),
                              opt("title", tr("Capital First Letters")), opt("trim", tr("Trim spaces and empty lines")), opt("sort", tr("Sort the lines")),
                              opt("unique", tr("Leave out repeated lines")), opt("ask", tr("Ask me which, each time"))},
                             tr("“Ask me which” shows each one’s result before you pick"))}));
        a.append(act("text.replace", "text", tr("Find and replace"), "text", "text", tr("Words in the text swapped for others."),
                     {text("find", tr("Find"), ""), text("with", tr("Replace with"), "", tr("Empty: take it out")), toggle("case", tr("Small and capital letters must match"), false),
                      toggle("pattern", tr("Find is a pattern (a regular expression)"), false)}));
        a.append(act("text.pick", "text", tr("Take part"), "text", "text", tr("Only some of the lines go on."),
                     {choice("mode", tr("Which lines"), "with", {opt("first", tr("The first ones")), opt("last", tr("The last ones")), opt("with", tr("Lines with…")), opt("without", tr("Lines without…"))}),
                      number("lines", tr("How many"), 10, 1, 100000, {}, {}, "mode=first|last"), text("has", tr("Words"), "", {}, QStringLiteral("text"), "mode=with|without")}));
        a.append(act("text.split", "text", tr("Split into items"), "text", "text", tr("Each line (or part) goes on by itself, so the boxes after it run once for each."),
                     {choice("by", tr("Split at"), "lines", {opt("lines", tr("Each line")), opt("blank", tr("Empty lines")), opt("comma", tr("Commas")), opt("own", tr("This…"))}),
                      text("sep", tr("Split at"), ";", {}, QStringLiteral("text"), "by=own"), toggle("skipEmpty", tr("Leave out empty ones"), true)}));
        Action x = act("text.join", "text", tr("Join"), "text", "text", tr("Everything that reaches it, as one text."),
                       {choice("by", tr("Between them"), "lines", {opt("lines", tr("A new line")), opt("blank", tr("An empty line")), opt("comma", tr("A comma")), opt("space", tr("A space"))})});
        x.gather = true;
        a.append(x);
        a.append(act("text.make", "text", tr("Make text"), "", "text", tr("Text you write, with details filled in, for each item that reaches it."),
                     {text("text", tr("Text"), "{name}", textHint, QStringLiteral("lines"))}));
        x = act("clip.get", "text", tr("Take the clipboard"), "", "text", tr("What you copied last comes in as text."));
        x.session = true;
        x.needs = QStringLiteral("clipboard");
        a.append(x);
        x = act("clip.put", "text", tr("Put on the clipboard"), "text", "same", tr("The text is on the clipboard, ready to paste."));
        x.session = true;
        x.needs = QStringLiteral("clipboard");
        a.append(x);
    }

    // ---- Decide and wait -------------------------------------------------------------------------
    {
        Action x = act("decide.if", "decide", tr("If"), "", "same", tr("Items go out of yes or no."),
                       {choice("test", tr("Test"), "bigger", {opt("bigger", tr("Bigger than")), opt("smaller", tr("Smaller than")), opt("wider", tr("Wider than (pictures)")),
                                                             opt("name", tr("Name has")), opt("picture", tr("Is a picture")), opt("pdf", tr("Is a PDF")),
                                                             opt("folder", tr("Is a folder")), opt("older", tr("Older than")), opt("texthas", tr("Text has")),
                                                             opt("empty", tr("Text is empty")), opt("detail", tr("A detail is"))}),
                        number("mb", tr("Size"), 1, 0.01, 100000, "MB", {}, "test=bigger|smaller"),
                        number("px", tr("Width"), 2000, 1, 100000, "px", {}, "test=wider"),
                        text("has", tr("Text"), "", tr("Small and capital letters are the same."), QStringLiteral("text"), "test=name|texthas"),
                        number("days", tr("Days"), 30, 0, 36500, tr("days"), {}, "test=older"),
                        text("key", tr("Detail"), "exit", tr("For example exit, choice, ext"), QStringLiteral("text"), "test=detail"),
                        text("value", tr("Is"), "0", {}, QStringLiteral("text"), "test=detail")});
        x.outs = 2;
        a.append(x);
        a.append(act("flow.wait", "decide", tr("Wait"), "", "same", tr("Waits a while, or until a time, then goes on."),
                     {choice("mode", tr("Wait"), "for", {opt("for", tr("For a while")), opt("until", tr("Until a time"))}),
                      number("minutes", tr("For"), 5, 0.05, 1440, tr("minutes"), {}, "mode=for"),
                      text("time", tr("Until"), "09:00", tr("The next time it’s this o’clock"), QStringLiteral("time"), "mode=until")}));
    }

    // ---- Ask and tell ----------------------------------------------------------------------------
    {
        a.append(act("tell.notify", "tell", tr("Notify me"), "", "same", tr("A notification when items get here."),
                     {text("text", tr("Says"), "{count} done", tr("{count} how many, {name} the first one’s name, and any detail like {exit}"))}));
        Action x = act("ask.text", "tell", tr("Ask for text"), "", "text", tr("A small window asks you to type something; that goes on."),
                       {text("question", tr("Question"), tr("What should it say?")), text("answer", tr("Filled in already"), "", textHint)});
        x.session = true;
        a.append(x);
        x = act("ask.choose", "tell", tr("Choose from a list"), "", "same", tr("A small window asks you to pick one; your pick is the detail {choice}."),
                {text("question", tr("Question"), tr("Which one?")), text("options", tr("The choices"), tr("Yes\nNo"), tr("One a line"), QStringLiteral("lines"))});
        x.session = true;
        a.append(x);
        x = act("ask.show", "tell", tr("Show it"), "", "same", tr("A small window shows the text (or the files) with Copy."), {text("title", tr("Title"), "{name}")});
        x.session = true;
        a.append(x);
        x = act("ask.confirm", "tell", tr("Wait for me"), "", "same", tr("Asks “Go on?” and waits: Stop ends it here."), {text("question", tr("Question"), tr("Go on?"), textHint)});
        x.session = true;
        a.append(x);
    }

    // ---- Apps ------------------------------------------------------------------------------------
    {
        a.append(act("open.thing", "apps", tr("Open"), "", "same", tr("Opens an app, a file, a folder, a link or a Terminal."),
                     {choice("what", tr("Open"), "it", {opt("it", tr("What comes in (a file, folder or link)")), opt("app", tr("An app")), opt("link", tr("A link")),
                                                        opt("folder", tr("A folder")), opt("terminal", tr("Terminal in a folder"))}),
                      text("app", tr("App"), "", {}, QStringLiteral("app"), "what=app"), text("link", tr("Link"), "https://", {}, QStringLiteral("url"), "what=link"),
                      folder("folder", tr("Folder"), "", tr("Empty: the folder of what comes in"), "what=folder|terminal")}));
        a.append(act("notes.add", "apps", tr("Add to a note"), "", "same", tr("A line goes into a note (a text file Notes opens)."),
                     {text("note", tr("Note"), tr("Notes")), folder("folder", tr("In"), "~/Documents"),
                      text("line", tr("Line"), "{date} {name}", textHint, QStringLiteral("lines")),
                      choice("where", tr("Where"), "end", {opt("end", tr("At the end")), opt("start", tr("At the top"))})}));
        Action x = act("mail.draft", "apps", tr("Make an email"), "", "go", tr("Mail opens with an email ready for you to check and send. It never sends by itself."),
                       {text("to", tr("To"), ""), text("subject", tr("Subject"), "{name}", textHint), text("body", tr("Text"), "", textHint, QStringLiteral("lines")),
                        toggle("attach", tr("Attach the files"), true)});
        x.gather = true;
        x.session = true;
        a.append(x);
        x = act("nearby.send", "apps", tr("Send with Nearby Share"), "files", "same", tr("Nearby Share asks who to send them to, then sends."));
        x.gather = true;
        x.session = true;
        a.append(x);
        a.append(act("downloads.get", "apps", tr("Download a link"), "", "go", tr("Zirah Downloads gets it; its own card asks you first."),
                     {text("link", tr("Link"), "", tr("Empty: the link that comes in as text"), QStringLiteral("url")), text("name", tr("Save as"), "", tr("Empty: its own name"))}));
        a.append(act("backup.now", "apps", tr("Back up now"), "", "same", tr("Zirah Backup makes a backup now, as Control Panel › Backup is set."),
                     {toggle("wait", tr("Wait until it’s done"), true)}));
        a.append(act("audio.play", "apps", tr("Music"), "", "same", tr("Plays, pauses or skips in Zirah Audio, or plays the file that comes in."),
                     {choice("do", tr("Do"), "pause", {opt("pause", tr("Pause")), opt("play", tr("Play")), opt("next", tr("Next")), opt("file", tr("Play what comes in"))})}));
    }

    // ---- Computer --------------------------------------------------------------------------------
    {
        const QVariantList onOff{opt("on", tr("On")), opt("off", tr("Off"))};
        a.append(act("computer.dnd", "computer", tr("Do Not Disturb"), "", "same", tr("Notifications wait quietly."), {choice("to", tr("Turn", "switch it: on or off"), "on", onOff)}));
        a.append(act("computer.night", "computer", tr("Night light"), "", "same", tr("Warmer colours for the evening."), {choice("to", tr("Turn", "switch it: on or off"), "on", onOff)}));
        a.append(act("computer.dark", "computer", tr("Dark or light"), "", "same", tr("The look turns dark or light."),
                     {choice("to", tr("Make it"), "on", {opt("on", tr("Dark")), opt("off", tr("Light", "colour schemes: light, not dark"))})}));
        a.append(act("computer.volume", "computer", tr("Volume"), "", "same", tr("The sound’s volume, or silent."),
                     {choice("to", tr("Set"), "level", {opt("level", tr("To a level")), opt("mute", tr("Silent")), opt("unmute", tr("Sound back"))}),
                      number("percent", tr("Level"), 30, 0, 100, "%", {}, "to=level")}));
        a.append(act("computer.lock", "computer", tr("Lock the screen"), "", "same", tr("The screen locks.")));
    }

    // ---- Lockers ---------------------------------------------------------------------------------
    {
        Action x = act("box.run", "lockers", tr("Run in a box"), "", "same", tr("Runs a command in one of your Linux boxes. It can do anything the box can."),
                       {text("box", tr("In the box"), "", {}, QStringLiteral("box")),
                        text("command", tr("Command"), "", tr("$1 is the file or folder that comes in, as the box sees it; details are $WF_NAME, $WF_EXIT…; text comes on its input."), QStringLiteral("command")),
                        folder("folder", tr("In the folder"), "", tr("Empty: the folder of what comes in")),
                        choice("each", tr("Runs"), "each", {opt("each", tr("Once for each")), opt("once", tr("Once for all of them ($1 $2 …)"))}),
                        choice("gives", tr("What goes on"), "same", {opt("same", tr("What came in")), opt("printed", tr("What it printed, as text"))})});
        x.advanced = true;
        a.append(x);
        a.append(act("box.start", "lockers", tr("Start a box"), "", "same", tr("A Linux box or container starts, so it’s ready."), {text("box", tr("Box"), "", {}, QStringLiteral("box"))}));
        a.append(act("box.stop", "lockers", tr("Stop a box"), "", "same", tr("A Linux box or container stops, and its memory is free again."), {text("box", tr("Box"), "", {}, QStringLiteral("box"))}));
    }

    // ---- The professor (the built-in AI, on this computer only) ----------------------------------
    {
        Action x = act("ai.summary", "ai", tr("Summarise"), "text", "text", tr("The professor writes it shorter, on this computer: nothing leaves it."),
                       {choice("length", tr("As"), "three", {opt("one", tr("One sentence")), opt("three", tr("Three sentences")), opt("points", tr("Short points"))})});
        x.session = true;
        x.needs = QStringLiteral("ai");
        a.append(x);
        x = act("ai.rewrite", "ai", tr("Rewrite"), "text", "text", tr("The professor writes it again as you ask, on this computer."),
                {choice("how", tr("Make it"), "plainer", {opt("plainer", tr("Plainer")), opt("shorter", tr("Shorter")), opt("friendlier", tr("Friendlier")), opt("formal", tr("More formal")), opt("own", tr("As I say…"))}),
                 text("own", tr("How"), "", {}, QStringLiteral("text"), "how=own")});
        x.session = true;
        x.needs = QStringLiteral("ai");
        a.append(x);
        x = act("ai.dates", "ai", tr("Find dates"), "text", "text", tr("Dates and times in the text, one a line with what each is for."));
        x.session = true;
        x.needs = QStringLiteral("ai");
        a.append(x);
    }

    // ---- Web -------------------------------------------------------------------------------------
    {
        Action x = act("web.send", "web", tr("Send to a web address"), "", "text", tr("Sends to a web address you allowed for this workflow; the reply goes on as text."),
                       {choice("method", tr("Send as"), "POST", {opt("POST", "POST"), opt("GET", "GET"), opt("PUT", "PUT")}),
                        text("url", tr("Address"), "https://", tr("Only to addresses you allowed for this workflow"), QStringLiteral("url")),
                        choice("body", tr("What it sends"), "it", {opt("it", tr("What comes in")), opt("text", tr("Text you write")), opt("nothing", tr("Nothing"))}, {}, "method=POST|PUT"),
                        text("text", tr("Text"), "", textHint, QStringLiteral("lines"), "body=text")});
        x.needs = QStringLiteral("web");
        a.append(x);
    }

    // ---- Advanced --------------------------------------------------------------------------------
    {
        Action x = act("advanced.command", "advanced", tr("Run a command"), "", "same", tr("Runs shell text for each item, or once for all. It can do anything you can."),
                       {text("command", tr("Command"), "", tr("$1 is the file’s path; details are $WF_NAME, $WF_EXIT…; text comes on its input. It runs as you, with your files and the network."), QStringLiteral("command")),
                        choice("each", tr("Runs"), "each", {opt("each", tr("Once for each")), opt("once", tr("Once for all of them ($1 $2 …)"))}),
                        choice("gives", tr("What goes on"), "same", {opt("same", tr("What came in")), opt("printed", tr("What it printed, as text"))})});
        x.advanced = true;
        a.append(x);
    }
    // Boxes that do their one thing once for everything that reaches them (one
    // notification, one question, one wait), and pass it all on
    static const QStringList once{"tell.notify", "flow.wait", "ask.text", "ask.choose", "ask.show", "ask.confirm", "open.thing", "backup.now",
                                  "audio.play", "computer.dnd", "computer.night", "computer.dark", "computer.volume", "computer.lock",
                                  "box.start", "box.stop", "clip.get", "clip.put"};
    for (Action &x : a)
        if (once.contains(x.id)) x.gather = true;
    return a;
}

QString shortFolder(const QString &path) { return wf::placeWords(path); }

QString num(double v) { return QString::number(v, 'g', 6); }

QString optLabel(const QString &actionId, const QString &key, const QString &value)
{
    if (const Action *a = action(actionId))
        for (const Field &f : a->fields)
            if (f.key == key)
                for (const QVariant &o : f.options)
                    if (o.toMap().value("value").toString() == value) return o.toMap().value("label").toString();
    return value;
}

bool reaches(const Flow &flow, const QString &from, const QString &to, QSet<QString> &seen)
{
    if (from == to) return true;
    if (seen.contains(from)) return false;
    seen.insert(from);
    for (const Wire &w : flow.wiresOutOf(from))
        if (reaches(flow, w.to, to, seen)) return true;
    return false;
}

QString kindOutDepth(const Flow &flow, const QString &nodeId, int port, int depth);

// What reaches a box: the kind every wire into it carries; "files" when they're
// different files, "" when they're more different than that
QString reachingDepth(const Flow &flow, const QString &nodeId, int depth)
{
    QString k;
    for (const Wire &w : flow.wiresInto(nodeId)) {
        const QString c = kindOutDepth(flow, w.from, w.out, depth + 1);
        if (k.isEmpty()) k = c;
        else if (k != c) {
            static const QStringList fileKinds{"pictures", "pdf", "text", "files"};
            return fileKinds.contains(k) && fileKinds.contains(c) ? QStringLiteral("files") : QString();
        }
    }
    return k;
}

QString kindOutDepth(const Flow &flow, const QString &nodeId, int port, int depth)
{
    const Node *n = flow.node(nodeId);
    if (!n || depth > 64) return QStringLiteral("files");
    if (port == kErrPort) {
        const QString k = reachingDepth(flow, nodeId, depth + 1);
        return k.isEmpty() ? QStringLiteral("files") : k;
    }
    const QVariantMap s = withDefaults(*n);
    if (n->action == QLatin1String("start")) {
        const QString a = s.value("accepts").toString();
        if (a == QLatin1String("nothing")) return QStringLiteral("go");
        return a.isEmpty() ? QStringLiteral("files") : a;
    }
    const Action *a = action(n->action);
    if (!a) return QStringLiteral("files");
    // Boxes whose settings say what they give
    if (n->action == QLatin1String("files.find")) {
        const QString w = s.value("what").toString();
        return w == QLatin1String("folders") || w == QLatin1String("pictures") || w == QLatin1String("pdf") ? w : QStringLiteral("files");
    }
    if ((n->action == QLatin1String("advanced.command") || n->action == QLatin1String("box.run")) && s.value("gives").toString() == QLatin1String("printed"))
        return QStringLiteral("text");
    if (a->out != QLatin1String("same")) return a->out;
    // What it took
    const QString k = reachingDepth(flow, nodeId, depth + 1);
    if (k.isEmpty()) return a->in.isEmpty() ? QStringLiteral("files") : a->in;
    // An If on sizes or names passes on what it took; one that asks "is it a picture" knows
    if (n->action == QLatin1String("decide.if") && port == 0) {
        const QString t = s.value("test").toString();
        if (t == QLatin1String("picture")) return QStringLiteral("pictures");
        if (t == QLatin1String("pdf")) return QStringLiteral("pdf");
        if (t == QLatin1String("folder")) return QStringLiteral("folders");
    }
    return k;
}
} // namespace

const QList<Group> &groups()
{
    static const QList<Group> g{{"files", tr("Files"), "files"},
                                {"pictures", tr("Zirah Pictures"), "imageviewer"},
                                {"pdf", tr("Zirah Reader"), "reader"},
                                {"text", tr("Text"), "doctext"},
                                {"decide", tr("Decide and wait"), ""},
                                {"tell", tr("Ask and tell"), "notifications"},
                                {"apps", tr("Apps"), "allapps"},
                                {"computer", tr("Computer"), "controlpanel"},
                                {"lockers", tr("Lockers"), "containers"},
                                {"ai", tr("Professor"), "ai"},
                                {"web", tr("Web"), "network"},
                                {"advanced", tr("Advanced"), "terminal"}};
    return g;
}

const QList<Action> &actions()
{
    static const QList<Action> list = build();
    return list;
}

const Action *action(const QString &id)
{
    for (const Action &a : actions())
        if (a.id == id) return &a;
    return nullptr;
}

QVariantMap defaults(const QString &actionId)
{
    QVariantMap m;
    if (const Action *a = action(actionId))
        for (const Field &f : a->fields) m.insert(f.key, f.def);
    return m;
}

QVariantMap withDefaults(const Node &node)
{
    QVariantMap m = defaults(node.action);
    for (auto it = node.set.cbegin(); it != node.set.cend(); ++it) m.insert(it.key(), it.value());
    return m;
}

bool gathersAll(const Node &node)
{
    const Action *a = action(node.action);
    if (!a) return false;
    if (a->gather) return true;
    return (node.action == QLatin1String("advanced.command") || node.action == QLatin1String("box.run")) && node.set.value("each").toString() == QLatin1String("once");
}

QString summary(const Node &node)
{
    const QVariantMap s = withDefaults(node);
    const QString id = node.action;
    const auto cut = [](const QString &t, int n = 48) { const QString x = t.simplified(); return x.size() > n ? x.left(n - 1) + u'…' : x; };
    const auto quoted = [&](const QString &t) { return u'“' + cut(t, 40) + u'”'; };
    if (id == QLatin1String("start")) {
        const QString a = s.value("accepts").toString();
        if (a == QLatin1String("nothing")) return tr("Nothing: it just starts");
        if (a == QLatin1String("text")) return tr("Text");
        return a == QLatin1String("pictures") ? tr("Pictures only") : a == QLatin1String("pdf") ? tr("PDFs only") : tr("Any file");
    }
    if (id == QLatin1String("files.copy") || id == QLatin1String("files.move")) return shortFolder(s.value("folder").toString());
    if (id == QLatin1String("files.save")) {
        const QString p = s.value("pattern").toString();
        return shortFolder(s.value("folder").toString()) + (p == QLatin1String("{name}") || p.isEmpty() ? QString() : tr(", as ") + p);
    }
    if (id == QLatin1String("files.rename")) return tr("As ") + s.value("pattern").toString();
    if (id == QLatin1String("files.zip") || id == QLatin1String("pdf.combine")) return s.value("pattern").toString();
    if (id == QLatin1String("files.find")) {
        const QString in = s.value("folder").toString().trimmed().isEmpty() ? tr("each folder that comes in") : shortFolder(s.value("folder").toString());
        const QString names = s.value("names").toString().trimmed();
        return optLabel(id, "what", s.value("what").toString()) + (names.isEmpty() ? QString() : u' ' + names) + tr(" in ") + in;
    }
    if (id == QLatin1String("files.bin")) return tr("Can be put back from the Bin");
    if (id == QLatin1String("files.unzip")) return tr("Every file on its own");
    if (id == QLatin1String("pictures.resize")) {
        return s.value("keep").toBool() ? tr("%1 px wide, keeps its shape").arg(num(s.value("width").toDouble()))
                                        : tr("%1 × %2 px").arg(num(s.value("width").toDouble()), num(s.value("height").toDouble()));
    }
    if (id == QLatin1String("pictures.jpeg")) return tr("Quality %1%").arg(num(s.value("quality").toDouble()));
    if (id == QLatin1String("pictures.rotate")) return optLabel(id, "turn", s.value("turn").toString());
    if (id == QLatin1String("pictures.crop")) return s.value("shape").toString() == QLatin1String("square") ? tr("Square") : s.value("shape").toString();
    if (id == QLatin1String("pictures.nolocation")) return s.value("all").toBool() ? tr("And all camera details") : tr("Keeps the camera details");
    if (id == QLatin1String("pdf.make")) {
        const QString p = s.value("page").toString();
        return p == QLatin1String("a4") ? tr("A4 pages") : p == QLatin1String("letter") ? tr("Letter pages") : tr("Pages the size of each picture");
    }
    if (id == QLatin1String("pdf.shrink")) return tr("%1 dpi, quality %2%").arg(s.value("dpi").toString(), num(s.value("quality").toDouble()));
    if (id == QLatin1String("pdf.text")) return tr("Every page");
    if (id == QLatin1String("text.change")) return optLabel(id, "tool", s.value("tool").toString());
    if (id == QLatin1String("text.replace")) return quoted(s.value("find").toString()) + QStringLiteral(" → ") + quoted(s.value("with").toString());
    if (id == QLatin1String("text.pick")) {
        const QString m = s.value("mode").toString();
        if (m == QLatin1String("first") || m == QLatin1String("last")) return optLabel(id, "mode", m) + QStringLiteral(": ") + num(s.value("lines").toDouble());
        return optLabel(id, "mode", m).chopped(1) + u' ' + quoted(s.value("has").toString());
    }
    if (id == QLatin1String("text.split") || id == QLatin1String("text.join")) return optLabel(id, "by", s.value("by").toString());
    if (id == QLatin1String("text.make")) return quoted(s.value("text").toString());
    if (id == QLatin1String("clip.get")) return tr("What you copied last");
    if (id == QLatin1String("clip.put")) return tr("Ready to paste");
    if (id == QLatin1String("decide.if")) {
        const QString t = s.value("test").toString();
        if (t == QLatin1String("bigger") || t == QLatin1String("smaller")) return num(s.value("mb").toDouble()) + QStringLiteral(" MB");
        if (t == QLatin1String("wider")) return num(s.value("px").toDouble()) + QStringLiteral(" px");
        if (t == QLatin1String("name") || t == QLatin1String("texthas")) return quoted(s.value("has").toString());
        if (t == QLatin1String("older")) return tr("%1 days").arg(num(s.value("days").toDouble()));
        if (t == QLatin1String("detail")) return s.value("key").toString() + QStringLiteral(" = ") + s.value("value").toString();
        return {};
    }
    if (id == QLatin1String("flow.wait")) {
        if (s.value("mode").toString() == QLatin1String("until")) return tr("Until %1").arg(s.value("time").toString());
        const double m = s.value("minutes").toDouble();
        return m < 1 ? tr("%1 seconds").arg(qRound(m * 60)) : tr("%1 minutes").arg(num(m));
    }
    if (id == QLatin1String("tell.notify")) return quoted(s.value("text").toString());
    if (id == QLatin1String("ask.text") || id == QLatin1String("ask.choose") || id == QLatin1String("ask.confirm")) return quoted(s.value("question").toString());
    if (id == QLatin1String("ask.show")) return tr("With Copy");
    if (id == QLatin1String("open.thing")) {
        const QString w = s.value("what").toString();
        if (w == QLatin1String("app")) return s.value("app").toString().section(u'.', -1);
        if (w == QLatin1String("link")) return cut(s.value("link").toString());
        if (w == QLatin1String("folder") || w == QLatin1String("terminal")) {
            const QString f = s.value("folder").toString();
            return (w == QLatin1String("terminal") ? tr("Terminal in ") : QString()) + (f.isEmpty() ? tr("its folder") : shortFolder(f));
        }
        return tr("In its own app");
    }
    if (id == QLatin1String("notes.add")) return s.value("note").toString();
    if (id == QLatin1String("mail.draft")) return s.value("to").toString().isEmpty() ? tr("For you to check") : tr("To %1, for you to check").arg(cut(s.value("to").toString(), 30));
    if (id == QLatin1String("nearby.send")) return tr("It asks who to");
    if (id == QLatin1String("downloads.get")) return s.value("link").toString().isEmpty() ? tr("The link that comes in") : cut(s.value("link").toString());
    if (id == QLatin1String("backup.now")) return s.value("wait").toBool() ? tr("Waits until it’s done") : tr("As Control Panel › Backup is set");
    if (id == QLatin1String("audio.play")) return optLabel(id, "do", s.value("do").toString());
    if (id == QLatin1String("computer.dnd") || id == QLatin1String("computer.night") || id == QLatin1String("computer.dark"))
        return optLabel(id, "to", s.value("to").toString());
    if (id == QLatin1String("computer.volume")) {
        const QString t = s.value("to").toString();
        return t == QLatin1String("level") ? num(s.value("percent").toDouble()) + u'%' : optLabel(id, "to", t);
    }
    if (id == QLatin1String("box.run")) {
        const QString c = s.value("command").toString().simplified();
        return (s.value("box").toString().isEmpty() ? QString() : s.value("box").toString() + QStringLiteral(" · ")) + (c.isEmpty() ? tr("No command yet") : c.left(48));
    }
    if (id == QLatin1String("box.start") || id == QLatin1String("box.stop")) return s.value("box").toString().isEmpty() ? tr("No box chosen yet") : s.value("box").toString();
    if (id == QLatin1String("ai.summary")) return optLabel(id, "length", s.value("length").toString());
    if (id == QLatin1String("ai.rewrite")) return s.value("how").toString() == QLatin1String("own") ? quoted(s.value("own").toString()) : optLabel(id, "how", s.value("how").toString());
    if (id == QLatin1String("ai.dates")) return tr("One a line");
    if (id == QLatin1String("web.send")) return s.value("method").toString() + u' ' + cut(QString(s.value("url").toString()).remove(QStringLiteral("https://")), 40);
    if (id == QLatin1String("advanced.command")) {
        const QString c = s.value("command").toString().simplified();
        return c.isEmpty() ? tr("No command yet") : c.left(60);
    }
    return {};
}

QString boxTitle(const Flow &flow, const Node &node)
{
    if (node.action == QLatin1String("start")) {
        if (flow.starters.isEmpty()) return tr("Start");
        const QString first = starterTitle(flow.starters.first().kind);
        return flow.starters.size() == 1 ? first : first + QStringLiteral(" + %1").arg(flow.starters.size() - 1);
    }
    if (node.action == QLatin1String("decide.if")) {
        const QString t = withDefaults(node).value("test").toString();
        if (t == QLatin1String("bigger")) return tr("If bigger than");
        if (t == QLatin1String("smaller")) return tr("If smaller than");
        if (t == QLatin1String("wider")) return tr("If wider than");
        if (t == QLatin1String("name")) return tr("If the name has");
        if (t == QLatin1String("picture")) return tr("If it’s a picture");
        if (t == QLatin1String("pdf")) return tr("If it’s a PDF");
        if (t == QLatin1String("folder")) return tr("If it’s a folder");
        if (t == QLatin1String("older")) return tr("If older than");
        if (t == QLatin1String("texthas")) return tr("If the text has");
        if (t == QLatin1String("empty")) return tr("If the text is empty");
        if (t == QLatin1String("detail")) return tr("If a detail is");
    }
    const Action *a = action(node.action);
    return a ? a->title : node.action;
}

QString kindOut(const Flow &flow, const QString &nodeId) { return kindOutDepth(flow, nodeId, 0, 0); }
QString kindOutOf(const Flow &flow, const QString &nodeId, int port) { return kindOutDepth(flow, nodeId, port, 0); }
QString kindReaching(const Flow &flow, const QString &nodeId) { return reachingDepth(flow, nodeId, 0); }

QString kindIn(const Flow &flow, const QString &nodeId)
{
    const Node *n = flow.node(nodeId);
    const Action *a = n ? action(n->action) : nullptr;
    return a ? a->in : QString();
}

QString canConnect(const Flow &flow, const Wire &wire, QString *suggest)
{
    const Node *from = flow.node(wire.from), *to = flow.node(wire.to);
    if (suggest) suggest->clear();
    if (!from || !to) return tr("That box isn’t there any more.");
    if (wire.from == wire.to) return tr("A box can’t take what it gives.");
    if (to->action == QLatin1String("start")) return tr("Nothing goes into the start: it’s where files come in.");
    const Action *fa = action(from->action), *ta = action(to->action);
    if (!fa || !ta) return tr("Zirah doesn’t know that action.");
    if (wire.out == kErrPort) {
        if (from->action == QLatin1String("start")) return tr("The start has no “didn’t work” plug.");
    } else {
        if (fa->out.isEmpty()) return tr("%1 gives nothing to pass on.").arg(fa->title);
        if (wire.out < 0 || wire.out >= fa->outs) return tr("That plug isn’t there.");
    }
    if (flow.wires.contains(wire)) return tr("Those two are joined already.");
    QSet<QString> seen;
    if (reaches(flow, wire.to, wire.from, seen)) return tr("That would make a loop: items would go round for ever.");
    const QString carried = kindOutOf(flow, wire.from, wire.out);
    if (!kindFits(carried, ta->in)) {
        if (suggest) {
            if (carried == QLatin1String("pictures") && ta->in == QLatin1String("pdf")) *suggest = QStringLiteral("pdf.make");
            else if (carried == QLatin1String("pdf") && ta->in == QLatin1String("text")) *suggest = QStringLiteral("pdf.text");
            else if (carried == QLatin1String("go") && ta->in == QLatin1String("text")) *suggest = QStringLiteral("text.make");
            else if (carried == QLatin1String("folders") && ta->in == QLatin1String("files")) *suggest = QStringLiteral("files.find");
        }
        return tr("%1 takes %2, not %3.").arg(boxTitle(flow, *to), kindWord(ta->in, 2).section(u' ', 1), kindWord(carried, 2).section(u' ', 1));
    }
    return {};
}

QStringList actionsTaking(const QString &kind)
{
    QStringList out;
    for (const Action &a : actions())
        if (a.id != QLatin1String("start") && kindFits(kind, a.in)) out.append(a.id);
    return out;
}

QString starterTitle(const QString &kind)
{
    if (kind == QLatin1String("drop")) return tr("Dropped on its icon");
    if (kind == QLatin1String("files")) return tr("Right-click in Files");
    if (kind == QLatin1String("folder")) return tr("Files change in a folder");
    if (kind == QLatin1String("usb")) return tr("A drive plugged in");
    if (kind == QLatin1String("phone")) return tr("An iPhone plugged in");
    if (kind == QLatin1String("shortcut")) return tr("A keyboard shortcut");
    if (kind == QLatin1String("search")) return tr("From Search");
    if (kind == QLatin1String("terminal")) return tr("From the terminal");
    if (kind == QLatin1String("times")) return tr("At set times");
    if (kind == QLatin1String("login")) return tr("When I log in");
    if (kind == QLatin1String("wifi")) return tr("A Wi-Fi network");
    if (kind == QLatin1String("vpn")) return tr("A VPN on or off");
    if (kind == QLatin1String("online")) return tr("Back online");
    if (kind == QLatin1String("wake")) return tr("Waking or unlocking");
    if (kind == QLatin1String("arrive")) return tr("Files arrive");
    if (kind == QLatin1String("hook")) return tr("A web hook");
    return tr("Start");
}

QString starterLine(const Starter &s)
{
    const QString k = s.kind;
    if (k == QLatin1String("drop")) return tr("Only the files you drop");
    if (k == QLatin1String("files")) return tr("On the files you pick");
    if (k == QLatin1String("folder")) {
        const QString ev = s.set.value("events").toString();
        const QString what = ev == QLatin1String("changed") ? tr("Changed files in ") : ev == QLatin1String("both") ? tr("New or changed files in ")
                           : ev == QLatin1String("gone") ? tr("Files gone from ") : tr("New files in ");
        const QString pats = s.set.value("patterns").toString().simplified();
        return what + shortFolder(s.set.value("folder").toString()) + (pats.isEmpty() ? QString() : QStringLiteral(" · ") + pats);
    }
    if (k == QLatin1String("usb")) {
        const QString l = s.set.value("label").toString();
        return l.isEmpty() ? tr("Any drive") : tr("The drive “%1”").arg(l);
    }
    if (k == QLatin1String("phone")) {
        const QString l = s.set.value("name").toString();
        return (l.isEmpty() ? tr("Any iPhone") : tr("The iPhone “%1”").arg(l)) + tr(" · its photos and videos");
    }
    if (k == QLatin1String("shortcut")) return s.set.value("keys").toString();
    if (k == QLatin1String("search")) return tr("Type its name in Search");
    if (k == QLatin1String("terminal")) return tr("zirah-workflow run, with what’s piped in");
    if (k == QLatin1String("times")) return s.set.value("when").toString() + tr(" · in Zirah Jobs");
    if (k == QLatin1String("login")) return tr("Once a day at most");
    if (k == QLatin1String("wifi")) {
        const QString n = s.set.value("network").toString();
        return (s.set.value("when").toString() == QLatin1String("leave") ? tr("Leaving ") : tr("Joining ")) + (n.isEmpty() ? tr("any network") : n);
    }
    if (k == QLatin1String("vpn")) return s.set.value("when").toString() == QLatin1String("off") ? tr("When the VPN goes off") : tr("When the VPN goes on");
    if (k == QLatin1String("online")) return tr("After being offline");
    if (k == QLatin1String("wake")) {
        const QString w = s.set.value("when").toString();
        return w == QLatin1String("unlock") ? tr("Unlocking the screen") : w == QLatin1String("both") ? tr("Waking up or unlocking") : tr("Waking from sleep");
    }
    if (k == QLatin1String("arrive")) {
        const QString f = s.set.value("from").toString();
        return f == QLatin1String("nearby") ? tr("From Nearby Share") : f == QLatin1String("downloads") ? tr("A download finishing") : tr("Nearby Share or a download");
    }
    if (k == QLatin1String("hook")) return tr("Only programs on this computer can call it");
    return {};
}

bool starterBringsFiles(const QString &kind)
{
    return kind == QLatin1String("drop") || kind == QLatin1String("files") || kind == QLatin1String("folder") || kind == QLatin1String("usb")
        || kind == QLatin1String("phone") || kind == QLatin1String("arrive");
}

bool starterBringsText(const QString &kind) { return kind == QLatin1String("terminal") || kind == QLatin1String("hook"); }

QVariantList startersForQml()
{
    const auto k = [](const QString &kind, bool isNew, bool more) {
        return QVariantMap{{"kind", kind}, {"title", starterTitle(kind)}, {"isNew", isNew}, {"more", more}};
    };
    return {
        QVariantMap{{"group", "you"}, {"title", tr("You start it")},
                    {"kinds", QVariantList{k("shortcut", true, false), k("search", true, false), k("files", false, false), k("drop", false, false), k("terminal", true, false)}}},
        QVariantMap{{"group", "happens"}, {"title", tr("Something happens")},
                    {"kinds", QVariantList{k("folder", false, true), k("usb", false, true), k("phone", true, false), k("wifi", false, true), k("vpn", true, false),
                                           k("online", true, false), k("wake", true, false), k("login", false, false), k("arrive", true, false)}}},
        QVariantMap{{"group", "time"}, {"title", tr("At a time")}, {"kinds", QVariantList{k("times", false, false)}}},
        QVariantMap{{"group", "programs"}, {"title", tr("Your own programs")}, {"kinds", QVariantList{k("hook", true, false)}}},
    };
}

QVariantList catalogForQml()
{
    QVariantList out;
    for (const Group &g : groups()) {
        QVariantList acts;
        for (const Action &a : actions()) {
            if (a.group != g.id) continue;
            QVariantList fields;
            for (const Field &f : a.fields)
                fields.append(QVariantMap{{"key", f.key}, {"type", f.type}, {"label", f.label}, {"def", f.def}, {"options", f.options},
                                          {"min", f.min}, {"max", f.max}, {"unit", f.unit}, {"hint", f.hint}, {"showIf", f.showIf}});
            acts.append(QVariantMap{{"id", a.id}, {"title", a.title}, {"in", a.in}, {"out", a.out}, {"outs", a.outs}, {"gather", a.gather},
                                    {"advanced", a.advanced}, {"touchesOriginals", a.touchesOriginals}, {"help", a.help}, {"fields", fields},
                                    {"session", a.session}, {"needs", a.needs}});
        }
        out.append(QVariantMap{{"id", g.id}, {"name", g.name}, {"fx", g.fx}, {"actions", acts}});
    }
    return out;
}
}
