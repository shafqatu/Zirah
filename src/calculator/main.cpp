// zirah-calculator: simple sums for everyone, and science, graphs, units and
// programmer tools when you open it up.
//   zirah-calculator                    the window, as you left it
//   zirah-calculator --advanced --tab graph
//   zirah-calculator --eval "240 + 15%" "f(x) = x^2" "f(3)"   answers on the terminal
//   zirah-calculator --solve "x^2 - 5x + 6 = 0"
#include "appactivation.h"
#include "engine.h"
#include "zirahapp.h"
#include "fullframes.h"
#include "worker.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDBusConnection>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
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
} // namespace

int main(int argc, char *argv[])
{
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
    parser.addOptions({simple, advanced, tab, demo, eval, solve});
    parser.process(app);

    QDBusConnection bus = QDBusConnection::sessionBus();
    // Already open: that window comes forward with this start's token (src/common/appactivation.h)
    if (bus.isConnected() && !zirah::claimOrActivate("org.zirah.Calculator", "/org/zirah/Calculator")) return 0;

    CalcEngine::setStart(parser.isSet(advanced) || parser.isSet(tab) ? QStringLiteral("advanced")
                         : parser.isSet(simple)                      ? QStringLiteral("simple")
                                                                     : QString(),
                         parser.value(tab).toLower(), parser.isSet(demo));

    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    engine.loadFromModule("Zirah.Calculator", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    zirah::paintWholeFramesForAllWindows();
    zirah::snapshotIfAsked();
    return app.exec();
}
