#include "catalog.h"

#include <QDir>
#include <QSet>

namespace wf
{
namespace
{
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
Field toggle(const QString &key, const QString &label, bool def, const QString &hint = {})
{
    Field f{key, QStringLiteral("toggle"), label, def, {}, 0, 0, {}, hint, {}};
    return f;
}
Field text(const QString &key, const QString &label, const QString &def, const QString &hint = {}, const QString &type = QStringLiteral("text"), const QString &showIf = {})
{
    Field f{key, type, label, def, {}, 0, 0, {}, hint, showIf};
    return f;
}
Field folder(const QString &key, const QString &label, const QString &def, const QString &hint = {})
{
    Field f{key, QStringLiteral("folder"), label, localFolder(def), {}, 0, 0, {}, hint, {}};
    return f;
}

const QVariantList kTaken{opt("number", "Add a number"), opt("replace", "Replace it"), opt("skip", "Leave it out")};
const QString kPatternHint = QStringLiteral("{name} its name now, {n} a number (001), {date} today (2026-12-04)");

QList<Action> build()
{
    QList<Action> a;
    a.append({"start", "start", "Start", "", "same", 1, false, false, false, "What starts the workflow hands its files on from here.",
              {choice("accepts", "Takes", "files", {opt("files", "Any file"), opt("pictures", "Pictures only"), opt("pdf", "PDFs only")},
                      "Other files are left alone."),
               folder("from", "Files to use", "", "For starters that bring no files (set times, logging in, a shortcut, Wi-Fi)."),
               choice("which", "Which of them", "new", {opt("new", "New since the last run"), opt("all", "All of them")})}});

    a.append({"files.copy", "files", "Copy", "files", "same", 1, false, false, false, "A copy goes into a folder; the copy goes on.",
              {folder("folder", "Into", "~/Documents"), choice("taken", "If a file has that name", "number", kTaken)}});
    a.append({"files.move", "files", "Move", "files", "same", 1, false, false, true, "The files themselves move into a folder.",
              {folder("folder", "Into", "~/Documents"), choice("taken", "If a file has that name", "number", kTaken)}});
    a.append({"files.rename", "files", "Rename", "files", "same", 1, false, false, true, "The files get new names where they are.",
              {text("pattern", "New name", "{name}", kPatternHint)}});
    a.append({"files.save", "files", "Save in a folder", "files", "same", 1, false, false, false, "What the boxes made is saved here.",
              {folder("folder", "Folder", "~/Documents"), text("pattern", "Name", "{name}", kPatternHint), choice("taken", "If a file has that name", "number", kTaken)}});
    a.append({"files.zip", "files", "Make a .zip", "files", "files", 1, true, false, false, "Everything that reaches it, in one .zip.",
              {text("pattern", "Name", "Files {date}", kPatternHint)}});

    a.append({"pictures.resize", "pictures", "Resize", "pictures", "pictures", 1, false, false, false, "Pictures made smaller (or bigger).",
              {number("width", "Width", 1600, 16, 16384, "px"), toggle("keep", "Keep its shape", true, "The height follows the width."),
               number("height", "Height", 1200, 16, 16384, "px", {}, "keep=false"), toggle("smaller", "Only make smaller", true)}});
    a.append({"pictures.jpeg", "pictures", "Make JPEG", "pictures", "pictures", 1, false, false, false, "Pictures as JPEGs, which most places take.",
              {number("quality", "Quality", 80, 10, 100, "%", "80% looks the same and is much smaller.")}});
    a.append({"pictures.rotate", "pictures", "Rotate", "pictures", "pictures", 1, false, false, false, "Pictures turned.",
              {choice("turn", "Turn", "auto", {opt("auto", "Upright, as the camera says"), opt("90", "A quarter right"), opt("180", "Upside down"), opt("270", "A quarter left")})}});
    a.append({"pictures.crop", "pictures", "Crop", "pictures", "pictures", 1, false, false, false, "Pictures cut to a shape, keeping the middle.",
              {choice("shape", "Shape", "square", {opt("square", "Square"), opt("4:3", "4:3"), opt("3:2", "3:2"), opt("16:9", "16:9"), opt("9:16", "9:16 (upright)")})}});
    a.append({"pictures.nolocation", "pictures", "Remove location", "pictures", "pictures", 1, false, false, false, "Where a photo was taken is taken out.",
              {toggle("all", "Remove all camera details too", false)}});

    a.append({"pdf.make", "pdf", "Make a PDF", "pictures", "pdf", 1, true, false, false, "Every picture that reaches it, one a page, in one PDF.",
              {choice("page", "Pages", "fit", {opt("fit", "The size of each picture"), opt("a4", "A4"), opt("letter", "Letter")}), text("pattern", "Name", "Pictures {date}", kPatternHint)}});
    a.append({"pdf.combine", "pdf", "Combine", "pdf", "pdf", 1, true, false, false, "Every PDF that reaches it, one after another, in one.",
              {text("pattern", "Name", "Combined {date}", kPatternHint)}});
    a.append({"pdf.shrink", "pdf", "Shrink", "pdf", "pdf", 1, false, false, false, "Pages become pictures: their text can’t be selected afterwards.",
              {choice("dpi", "Sharpness", "150", {opt("150", "Good for reading (150 dpi)"), opt("100", "Smallest (100 dpi)")}),
               number("quality", "Quality", 70, 20, 95, "%")}});
    a.append({"pdf.text", "pdf", "Read text", "pdf", "text", 1, false, false, false, "The words on every page, as a text file.", {}});

    a.append({"decide.if", "decide", "If", "files", "same", 2, false, false, false, "Files go out of yes or no.",
              {choice("test", "Test", "bigger", {opt("bigger", "Bigger than"), opt("smaller", "Smaller than"), opt("wider", "Wider than (pictures)"),
                                                 opt("name", "Name has"), opt("picture", "Is a picture"), opt("pdf", "Is a PDF")}),
               number("mb", "Size", 1, 0.01, 100000, "MB", {}, "test=bigger|smaller"),
               number("px", "Width", 2000, 1, 100000, "px", {}, "test=wider"),
               text("has", "Text", "", "Small and capital letters are the same.", QStringLiteral("text"), "test=name")}});
    a.append({"tell.notify", "tell", "Notify me", "files", "same", 1, false, false, false, "A notification when files get here.",
              {text("text", "Says", "{count} done", "{count} how many, {name} the first one’s name")}});
    a.append({"advanced.command", "advanced", "Run a command", "files", "same", 1, false, true, false, "Runs shell text for each file. It can do anything you can.",
              {text("command", "Command", "", "$1 is the file’s path. It runs as you, with your files and the network.", QStringLiteral("command"))}});
    return a;
}

QString shortFolder(const QString &path) { return wf::placeWords(path); }

QString num(double v)
{
    return QString::number(v, 'g', 6);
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

QString kindOutDepth(const Flow &flow, const QString &nodeId, int depth)
{
    const Node *n = flow.node(nodeId);
    if (!n || depth > 64) return QStringLiteral("files");
    if (n->action == QLatin1String("start")) {
        const QString a = withDefaults(*n).value("accepts").toString();
        return a.isEmpty() ? QStringLiteral("files") : a;
    }
    const Action *a = action(n->action);
    if (!a) return QStringLiteral("files");
    if (a->out != QLatin1String("same")) return a->out;
    // What it took: the kind every wire into it carries, or "files" if they differ
    QString k;
    for (const Wire &w : flow.wiresInto(nodeId)) {
        const QString c = kindOutDepth(flow, w.from, depth + 1);
        if (k.isEmpty()) k = c;
        else if (k != c) return QStringLiteral("files");
    }
    if (k.isEmpty()) return a->in.isEmpty() ? QStringLiteral("files") : a->in;
    // An If on sizes or names passes on what it took; one that asks "is it a picture" knows
    if (n->action == QLatin1String("decide.if")) {
        const QString t = withDefaults(*n).value("test").toString();
        if (t == QLatin1String("picture")) return QStringLiteral("pictures");
        if (t == QLatin1String("pdf")) return QStringLiteral("pdf");
    }
    return k;
}
} // namespace

const QList<Group> &groups()
{
    static const QList<Group> g{{"files", "Files", "files"}, {"pictures", "Zirah Pictures", "imageviewer"}, {"pdf", "Zirah Reader", "reader"},
                                {"decide", "Decide", ""}, {"tell", "Tell me", "notifications"}, {"advanced", "Advanced", "terminal"}};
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

QString summary(const Node &node)
{
    const QVariantMap s = withDefaults(node);
    const QString id = node.action;
    if (id == QLatin1String("start")) {
        const QString a = s.value("accepts").toString();
        return a == QLatin1String("pictures") ? QStringLiteral("Pictures only") : a == QLatin1String("pdf") ? QStringLiteral("PDFs only") : QStringLiteral("Any file");
    }
    if (id == QLatin1String("files.copy") || id == QLatin1String("files.move")) return shortFolder(s.value("folder").toString());
    if (id == QLatin1String("files.save")) {
        const QString p = s.value("pattern").toString();
        return shortFolder(s.value("folder").toString()) + (p == QLatin1String("{name}") || p.isEmpty() ? QString() : QStringLiteral(", as ") + p);
    }
    if (id == QLatin1String("files.rename")) return QStringLiteral("As ") + s.value("pattern").toString();
    if (id == QLatin1String("files.zip") || id == QLatin1String("pdf.combine")) return s.value("pattern").toString();
    if (id == QLatin1String("pictures.resize")) {
        QString t = s.value("keep").toBool() ? QStringLiteral("%1 px wide, keeps its shape").arg(num(s.value("width").toDouble()))
                                             : QStringLiteral("%1 × %2 px").arg(num(s.value("width").toDouble()), num(s.value("height").toDouble()));
        return t;
    }
    if (id == QLatin1String("pictures.jpeg")) return QStringLiteral("Quality %1%").arg(num(s.value("quality").toDouble()));
    if (id == QLatin1String("pictures.rotate")) {
        const QString t = s.value("turn").toString();
        return t == QLatin1String("90") ? QStringLiteral("A quarter right") : t == QLatin1String("180") ? QStringLiteral("Upside down")
             : t == QLatin1String("270") ? QStringLiteral("A quarter left") : QStringLiteral("Upright, as the camera says");
    }
    if (id == QLatin1String("pictures.crop")) return s.value("shape").toString() == QLatin1String("square") ? QStringLiteral("Square") : s.value("shape").toString();
    if (id == QLatin1String("pictures.nolocation")) return s.value("all").toBool() ? QStringLiteral("And all camera details") : QStringLiteral("Keeps the camera details");
    if (id == QLatin1String("pdf.make")) {
        const QString p = s.value("page").toString();
        return p == QLatin1String("a4") ? QStringLiteral("A4 pages") : p == QLatin1String("letter") ? QStringLiteral("Letter pages") : QStringLiteral("Pages the size of each picture");
    }
    if (id == QLatin1String("pdf.shrink")) return QStringLiteral("%1 dpi, quality %2%").arg(s.value("dpi").toString(), num(s.value("quality").toDouble()));
    if (id == QLatin1String("pdf.text")) return QStringLiteral("Every page");
    if (id == QLatin1String("decide.if")) {
        const QString t = s.value("test").toString();
        if (t == QLatin1String("bigger") || t == QLatin1String("smaller")) return num(s.value("mb").toDouble()) + QStringLiteral(" MB");
        if (t == QLatin1String("wider")) return num(s.value("px").toDouble()) + QStringLiteral(" px");
        if (t == QLatin1String("name")) return u'“' + s.value("has").toString() + u'”';
        return {};
    }
    if (id == QLatin1String("tell.notify")) return u'“' + s.value("text").toString() + u'”';
    if (id == QLatin1String("advanced.command")) {
        const QString c = s.value("command").toString().simplified();
        return c.isEmpty() ? QStringLiteral("No command yet") : c.left(60);
    }
    return {};
}

QString boxTitle(const Flow &flow, const Node &node)
{
    if (node.action == QLatin1String("start")) {
        if (flow.starters.isEmpty()) return QStringLiteral("Start");
        const QString first = starterTitle(flow.starters.first().kind);
        return flow.starters.size() == 1 ? first : first + QStringLiteral(" + %1").arg(flow.starters.size() - 1);
    }
    if (node.action == QLatin1String("decide.if")) {
        const QString t = withDefaults(node).value("test").toString();
        if (t == QLatin1String("bigger")) return QStringLiteral("If bigger than");
        if (t == QLatin1String("smaller")) return QStringLiteral("If smaller than");
        if (t == QLatin1String("wider")) return QStringLiteral("If wider than");
        if (t == QLatin1String("name")) return QStringLiteral("If the name has");
        if (t == QLatin1String("picture")) return QStringLiteral("If it’s a picture");
        if (t == QLatin1String("pdf")) return QStringLiteral("If it’s a PDF");
    }
    const Action *a = action(node.action);
    return a ? a->title : node.action;
}

QString kindOut(const Flow &flow, const QString &nodeId) { return kindOutDepth(flow, nodeId, 0); }

QString kindIn(const Flow &flow, const QString &nodeId)
{
    const Node *n = flow.node(nodeId);
    const Action *a = n ? action(n->action) : nullptr;
    return a ? a->in : QString();
}

QString canConnect(const Flow &flow, const Wire &wire, QString *suggest)
{
    const Node *from = flow.node(wire.from), *to = flow.node(wire.to);
    if (!from || !to) return QStringLiteral("That box isn’t there any more.");
    if (wire.from == wire.to) return QStringLiteral("A box can’t take what it gives.");
    if (to->action == QLatin1String("start")) return QStringLiteral("Nothing goes into the start: it’s where files come in.");
    const Action *fa = action(from->action), *ta = action(to->action);
    if (!fa || !ta) return QStringLiteral("Zirah doesn’t know that action.");
    if (fa->out.isEmpty()) return QStringLiteral("%1 gives nothing to pass on.").arg(fa->title);
    if (wire.out < 0 || wire.out >= fa->outs) return QStringLiteral("That plug isn’t there.");
    if (flow.wires.contains(wire)) return QStringLiteral("Those two are joined already.");
    QSet<QString> seen;
    if (reaches(flow, wire.to, wire.from, seen)) return QStringLiteral("That would make a loop: files would go round for ever.");
    const QString carried = kindOut(flow, wire.from);
    if (!kindFits(carried, ta->in)) {
        if (suggest) {
            if (carried == QLatin1String("pictures") && ta->in == QLatin1String("pdf")) *suggest = QStringLiteral("pdf.make");
            else if (carried == QLatin1String("pdf") && ta->in == QLatin1String("text")) *suggest = QStringLiteral("pdf.text");
            else suggest->clear();
        }
        return QStringLiteral("%1 takes %2, not %3.").arg(boxTitle(flow, *to), kindWord(ta->in, 2).section(u' ', 1), kindWord(carried, 2).section(u' ', 1));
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
    static const QHash<QString, QString> t{{"drop", "Dropped on its icon"}, {"files", "Right-click in Files"}, {"folder", "New files in a folder"},
                                           {"usb", "A USB drive plugged in"}, {"shortcut", "A keyboard shortcut"}, {"times", "At set times"},
                                           {"login", "When I log in"}, {"wifi", "Joining a Wi-Fi network"}};
    return t.value(kind, QStringLiteral("Start"));
}

QString starterLine(const Starter &s)
{
    if (s.kind == QLatin1String("drop")) return QStringLiteral("Only the files you drop");
    if (s.kind == QLatin1String("files")) return QStringLiteral("On the files you pick");
    if (s.kind == QLatin1String("folder")) return QStringLiteral("In ") + shortFolder(s.set.value("folder").toString());
    if (s.kind == QLatin1String("usb")) {
        const QString l = s.set.value("label").toString();
        return l.isEmpty() ? QStringLiteral("Any drive") : QStringLiteral("The drive “%1”").arg(l);
    }
    if (s.kind == QLatin1String("shortcut")) return s.set.value("keys").toString();
    if (s.kind == QLatin1String("times")) return s.set.value("when").toString() + QStringLiteral(" · in Zirah Jobs");
    if (s.kind == QLatin1String("login")) return QStringLiteral("Once a day at most");
    if (s.kind == QLatin1String("wifi")) return s.set.value("network").toString();
    return {};
}

bool starterBringsFiles(const QString &kind)
{
    return kind == QLatin1String("drop") || kind == QLatin1String("files") || kind == QLatin1String("folder") || kind == QLatin1String("usb");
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
                                    {"advanced", a.advanced}, {"touchesOriginals", a.touchesOriginals}, {"help", a.help}, {"fields", fields}});
        }
        out.append(QVariantMap{{"id", g.id}, {"name", g.name}, {"fx", g.fx}, {"actions", acts}});
    }
    return out;
}
}
