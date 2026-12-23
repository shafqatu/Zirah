// zirah-workflows: Zirah Workflows, workflows drawn as diagrams.
//   zirah-workflows                          the window: your workflows
//   zirah-workflows --open ID                one workflow, in its diagram
//   zirah-workflows --new [--files FILE…]    a new one (from Files' "New workflow from these…")
//   zirah-workflows FILE.fxflow              a workflow someone sent: brought in, view only
//   zirah-workflows --run ID [--by STARTER] [FILE…]
//                                             runs it (hands over to /usr/libexec/zirah-workflow-run;
//                                             the desktop, Files and Zirah Jobs start it so)
//   zirah-workflows --ask ID                  the small window a running workflow asks
//                                             through (its agent starts it: Ask me)
//   zirah-workflows --screenshot OUT.png --theme NAME [--dark] --step STEP
//                                             the window as a step of the design shows it
#include "activation.h"
#include "appactivation.h"
#include "zirahapp.h"
#include "fullframes.h"
#include "workflowsapp.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QUrl>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QSocketNotifier>
#include <cerrno>
#include <cstdio>
#include <sys/stat.h>
#include <cstring>
#include <unistd.h>
#include <vector>

namespace
{
// --run: no window, no Qt: straight to the runner, with its options first
int handOverToRunner(int argc, char *argv[])
{
    std::vector<std::string> by, rest;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--run") == 0) continue;
        if (std::strcmp(argv[i], "--by") == 0 && i + 1 < argc) { by = {"--by", argv[++i]}; continue; }
        rest.emplace_back(argv[i]);
    }
    std::vector<char *> args;
    static char runner[] = "/usr/libexec/zirah-workflow-run";
    args.push_back(runner);
    for (auto &s : by) args.push_back(s.data());
    if (!rest.empty() && rest.front().rfind("--", 0) != 0) args.push_back(const_cast<char *>("--"));
    for (auto &s : rest) args.push_back(s.data());
    args.push_back(nullptr);
    // "--" keeps file names that start with "--" from being read as options; the runner takes the id after it
    execv(runner, args.data());
    std::perror("zirah-workflows: the runner didn't start");
    return 127;
}

// A start, said as org.freedesktop.Application's Open: "zirah-workflows:open/ID",
// "zirah-workflows:new" (then the files, as file:// links), a .fxflow's file:// link
const char kService[] = "org.zirah.Workflows";
const char kPath[] = "/org/zirah/Workflows";

QStringList startAsUris(const QVariantMap &start)
{
    QStringList uris;
    if (start.contains("open")) uris << QStringLiteral("zirah-workflows:open/") + start.value("open").toString();
    if (start.contains("file")) uris << QUrl::fromLocalFile(start.value("file").toString()).toString();
    if (start.value("new").toBool()) {
        uris << QStringLiteral("zirah-workflows:new");
        for (const QString &f : start.value("files").toStringList()) uris << QUrl::fromLocalFile(QFileInfo(f).absoluteFilePath()).toString();
    }
    return uris;
}

QVariantMap startFromUris(const QStringList &uris)
{
    QVariantMap start;
    QStringList files;
    for (const QString &u : uris) {
        if (const QLatin1String pre("zirah-workflows:open/"); u.startsWith(pre)) start.insert("open", u.mid(pre.size()));
        else if (u == QLatin1String("zirah-workflows:new")) start.insert("new", true);
        else if (const QUrl url(u); url.isLocalFile()) files << url.toLocalFile();
    }
    if (start.value("new").toBool()) start.insert("files", files);
    else if (!files.isEmpty() && files.first().endsWith(QLatin1String(".fxflow"))) start.insert("file", files.first());
    return start;
}

// True when this copy is the window (it now answers at org.zirah.Workflows);
// false when the window that's open took the start over (quit then)
bool handedOver(const QVariantMap &start)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return true;
    auto *object = new QObject(QCoreApplication::instance());
    auto *activation = new zirah::AppActivation(object);
    activation->onOpen = [](const QStringList &uris) {
        if (WorkflowsApp *shown = WorkflowsApp::windowApp()) shown->startWith(startFromUris(uris));
    };
    bus.registerObject(QString::fromLatin1(kPath), object, QDBusConnection::ExportAdaptors);
    if (bus.registerService(QString::fromLatin1(kService))) return true;
    bus.unregisterObject(QString::fromLatin1(kPath));
    delete object;
    const QStringList uris = startAsUris(start);
    if (uris.isEmpty()) return !zirah::activateRunning(QString::fromLatin1(kService), QString::fromLatin1(kPath));
    QDBusMessage call = QDBusMessage::createMethodCall(QString::fromLatin1(kService), QString::fromLatin1(kPath),
                                                      QStringLiteral("org.freedesktop.Application"), QStringLiteral("Open"));
    call << uris << zirah::activationPlatformData(zirah::takeActivationToken());
    const QDBusMessage reply = bus.call(call, QDBus::Block, 5000);
    return reply.type() != QDBusMessage::ReplyMessage;   // no answer: be the window ourselves
}
} // namespace

int main(int argc, char *argv[])
{
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], "--run") == 0) return handOverToRunner(argc, argv);

    zirah::prepareRendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName("zirah-workflows");
    app.setOrganizationName("Zirah");
    app.setApplicationDisplayName(QObject::tr("Zirah Workflows"));
    app.setDesktopFileName("org.zirah.Workflows");
    QIcon::setFallbackThemeName("Adwaita");
    QIcon::setThemeName("Papirus");

    QStringList args = app.arguments().mid(1);
    QVariantMap start;
    QVariantMap demo;
    for (int i = 0; i < args.size(); ++i) {
        const QString a = args.at(i);
        if (a == QLatin1String("--open") && i + 1 < args.size()) start.insert("open", args.at(++i));
        else if (a == QLatin1String("--new")) start.insert("new", true);
        else if (a == QLatin1String("--ask") && i + 1 < args.size()) start.insert("ask", args.at(++i));
        else if (a == QLatin1String("--files")) { start.insert("files", args.mid(i + 1)); break; }
        else if (a == QLatin1String("--screenshot") && i + 1 < args.size()) qputenv("ZIRAH_SNAPSHOT", args.at(++i).toLocal8Bit());
        else if (a == QLatin1String("--theme") && i + 1 < args.size()) demo.insert("theme", args.at(++i));
        else if (a == QLatin1String("--step") && i + 1 < args.size()) demo.insert("step", args.at(++i));
        else if (a == QLatin1String("--dark")) demo.insert("dark", true);
        else if (a == QLatin1String("--try-file") && i + 1 < args.size()) demo.insert("tryFile", QFileInfo(args.at(++i)).absoluteFilePath());
        else if (a == QLatin1String("--sample-library")) return WorkflowsApp::makeSamples() ? 0 : 1;
        else if (!a.startsWith(QLatin1String("--")) && a.endsWith(QLatin1String(".fxflow"))) start.insert("file", QFileInfo(a).absoluteFilePath());
    }
    if (!demo.isEmpty()) {
        if (!demo.contains("theme")) demo.insert("theme", "Frosted");
        if (!demo.contains("step")) demo.insert("step", "Your workflows");
        start.insert("demo", demo);
    }

    // One window: a start with a window already open hands it what was asked
    // (Zirah Jobs' "Open in Zirah Workflows", Files' "New workflow from
    // these…", a .fxflow opened) and that window comes forward
    // (Ask me's window is its own: it never takes over the main one)
    const bool asking = start.contains("ask") || demo.value("step").toString() == QLatin1String("Ask me");
    if (!asking && !start.contains("demo") && qEnvironmentVariableIsEmpty("ZIRAH_SNAPSHOT") && !handedOver(start)) return 0;

    // Ask me's window, opened by the agent: it goes when the agent closes its
    // input (the question was answered elsewhere, or the run went)
    if (start.contains("ask")) {
        struct stat st{};
        if (::fstat(STDIN_FILENO, &st) == 0 && S_ISFIFO(st.st_mode)) {
            auto *in = new QSocketNotifier(STDIN_FILENO, QSocketNotifier::Read, &app);
            QObject::connect(in, &QSocketNotifier::activated, &app, [in] {
                char b[256];
                const ssize_t n = ::read(STDIN_FILENO, b, sizeof b);
                if (n == 0 || (n < 0 && errno != EINTR && errno != EAGAIN)) {
                    in->setEnabled(false);
                    QCoreApplication::quit();
                }
            });
        }
    }

    WorkflowsApp::setStart(start);
    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    engine.loadFromModule("Zirah.Workflows", asking ? "AskWindow" : "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    zirah::paintWholeFramesForAllWindows();
    zirah::snapshotIfAsked();
    return app.exec();
}
