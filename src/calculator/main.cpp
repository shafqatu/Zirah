// zirah-calculator: simple sums for everyone, and science, graphs, units and
// programmer tools when you open it up.
//   zirah-calculator                    the window, as you left it
//   zirah-calculator --advanced --tab graph
//   zirah-calculator --eval "240 + 15%" "f(x) = x^2" "f(3)"   answers on the terminal
//   zirah-calculator --solve "x^2 - 5x + 6 = 0"
//   zirah-calculator --mcp                       a tool for AI apps (mcp.h)
//   zirah-calculator --advanced --add "1284.40 * 17.5%" …   lines added to the worksheet
//                                                 (Ask Professor's "Open in Calculator")
#include "appactivation.h"
#include "engine.h"
#include "mcp.h"
#include "zirahapp.h"
#include "fullframes.h"
#include "worker.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QRegularExpression>
#include <QTimer>
#include <cstdio>

namespace
{
void print(const QString &s) { std::fputs((s + u'\n').toUtf8().constData(), stdout); }

// --eval and --solve: no window, answers on standard output
int answerOnTerminal(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QStringList args = app.arguments().mid(1);
    const bool degrees = args.removeAll(QStringLiteral("--degrees")) > 0;
    CalcWorker worker;
    if (!worker.load()) {
        print(QStringLiteral("zirah-calculator: libqalculate's definitions didn't load"));
        return 1;
    }
    if (args.value(0) == QLatin1String("--solve")) {
        const QVariantMap r = worker.solve(args.mid(1).join(u' '), degrees);
        if (r.contains(QStringLiteral("equation"))) print(r.value(QStringLiteral("equation")).toString());
        for (const QVariant &v : r.value(QStringLiteral("steps")).toList()) {
            const QVariantMap s = v.toMap();
            print(QStringLiteral("  %1. %2    (%3)").arg(s.value(QStringLiteral("n")).toString(), s.value(QStringLiteral("math")).toString(),
                                                      s.value(QStringLiteral("why")).toString()));
        }
        if (r.contains(QStringLiteral("error"))) { print(r.value(QStringLiteral("error")).toString()); return 2; }
        print(r.value(QStringLiteral("answer")).toString());
        if (r.contains(QStringLiteral("approx"))) print(r.value(QStringLiteral("approx")).toString());
        if (!r.value(QStringLiteral("note")).toString().isEmpty()) print(r.value(QStringLiteral("note")).toString());
        return 0;
    }
    const CalcWorker::Sheet sheet = worker.sheet(args.mid(1), degrees);
    int failed = 0;
    for (const QVariant &v : sheet.lines) {
        const QVariantMap r = v.toMap();
        const QString kind = r.value(QStringLiteral("kind")).toString();
        QString answer = kind == QLatin1String("error") ? QStringLiteral("error: ") + r.value(QStringLiteral("error")).toString()
                                                        : r.value(QStringLiteral("result")).toString();
        if (kind == QLatin1String("error")) ++failed;
        const QString note = r.value(QStringLiteral("note")).toString();
        print(r.value(QStringLiteral("input")).toString() + QStringLiteral("  →  ") + answer + (note.isEmpty() ? QString() : QStringLiteral("    (") + note + u')'));
    }
    return failed ? 2 : 0;
}

// --add: lines another app (Ask Professor) hands over for the worksheet. They
// come from an AI's answer, so only plain sums go in: nothing that reaches
// outside a calculation (libqalculate's command, plot, save, load, export…),
// no quoted text, a few short lines.
QStringList plainSums(const QStringList &given)
{
    static const QRegularExpression outside(
        QStringLiteral("\\b(command|plot|save|load|export|register|stack|title|message|warning|error|csv)\\b|[\"'`$\\\\]"),
        QRegularExpression::CaseInsensitiveOption);
    QStringList out;
    for (QString line : given) {
        line = line.simplified();
        if (line.isEmpty() || line.size() > 300 || outside.match(line).hasMatch()) continue;
        bool plain = true;
        for (const QChar c : std::as_const(line))
            if (c.category() == QChar::Other_Control || c.category() == QChar::Other_Format) plain = false;
        if (plain) out << line;
        if (out.size() >= 24) break;
    }
    return out;
}

// The window's worksheet takes them (Main.qml's addLines), now or once it's there
void addToWorksheet(QObject *root, const QStringList &lines)
{
    if (!root || lines.isEmpty()) return;
    if (root->metaObject()->indexOfMethod("addLines(QVariant)") < 0) return;
    QMetaObject::invokeMethod(root, "addLines", Q_ARG(QVariant, QVariant(lines)));
}

// A copy already open gets them over the session bus
class Worksheet : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Calculator.Worksheet")
  public:
    QQmlApplicationEngine *engine = nullptr;
  public slots:
    Q_SCRIPTABLE void AddLines(const QStringList &lines)
    {
        if (engine && !engine->rootObjects().isEmpty()) addToWorksheet(engine->rootObjects().constFirst(), plainSums(lines));
    }
};
} // namespace

int main(int argc, char *argv[])
{
    // Before anything else: the tool for AI apps walls itself in first thing
    for (int i = 1; i < argc; ++i)
        if (qstrcmp(argv[i], "--mcp") == 0) return calcmcp::serve(argc, argv);
    for (int i = 1; i < argc; ++i)
        if (qstrcmp(argv[i], "--eval") == 0 || qstrcmp(argv[i], "--solve") == 0) return answerOnTerminal(argc, argv);

    zirah::prepareRendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName("zirah-calculator");
    app.setOrganizationName("Zirah");
    app.setApplicationDisplayName(QObject::tr("Calculator"));
    app.setDesktopFileName("org.zirah.Calculator");
    QIcon::setFallbackThemeName("Adwaita");
    QIcon::setThemeName("Papirus");

    QCommandLineParser parser;
    parser.setApplicationDescription("Sums, science, graphs and unit conversions");
    parser.addHelpOption();
    const QCommandLineOption simple("simple", "Open the simple keypad");
    const QCommandLineOption advanced("advanced", "Open the worksheet with science, graphs and units");
    const QCommandLineOption tab("tab", "With --advanced: graph, solve, units or programmer", "tab");
    const QCommandLineOption demo("demo", "Fill in the design's examples (nothing is saved)");
    const QCommandLineOption eval("eval", "Print the answers to worksheet lines and quit (add --degrees for degrees)");
    const QCommandLineOption solve("solve", "Solve an equation, step by step where it can, and quit");
    const QCommandLineOption mcp("mcp", "Answer AI apps' sums over standard input and output (an MCP server) and quit when it ends");
    const QCommandLineOption add("add", "Add these lines to the worksheet (with --advanced)");
    parser.addOptions({simple, advanced, tab, demo, eval, solve, mcp, add});
    parser.addPositionalArgument("lines", "With --add: the lines");
    parser.process(app);
    const QStringList added = parser.isSet(add) ? plainSums(parser.positionalArguments()) : QStringList();

    QDBusConnection bus = QDBusConnection::sessionBus();
    Worksheet worksheet;
    if (bus.isConnected()) bus.registerObject("/org/zirah/Calculator/Worksheet", &worksheet, QDBusConnection::ExportScriptableSlots);
    // Already open: that window comes forward with this start's token (src/common/appactivation.h)
    if (bus.isConnected() && !zirah::claimOrActivate("org.zirah.Calculator", "/org/zirah/Calculator")) {
        bus.unregisterObject("/org/zirah/Calculator/Worksheet");
        if (!added.isEmpty()) {
            QDBusMessage call = QDBusMessage::createMethodCall("org.zirah.Calculator", "/org/zirah/Calculator/Worksheet",
                                                               "org.zirah.Calculator.Worksheet", "AddLines");
            call << added;
            bus.call(call, QDBus::Block, 3000);
        }
        return 0;
    }

    CalcEngine::setStart(parser.isSet(advanced) || parser.isSet(tab) ? QStringLiteral("advanced")
                         : parser.isSet(simple)                      ? QStringLiteral("simple")
                                                                     : QString(),
                         parser.value(tab).toLower(), parser.isSet(demo));

    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    engine.loadFromModule("Zirah.Calculator", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    worksheet.engine = &engine;
    if (!added.isEmpty()) QTimer::singleShot(0, &app, [&engine, added] { addToWorksheet(engine.rootObjects().value(0), added); });
    zirah::paintWholeFramesForAllWindows();
    zirah::snapshotIfAsked();
    return app.exec();
}

#include "main.moc"
