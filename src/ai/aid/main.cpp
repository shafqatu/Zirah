// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-aid: Zirah's AI service (see aid.h). Runs as root, started on
// demand by the system bus (org.zirah.AI) and at start-up when a download
// waits (zirah-aid-resume.service).
#include "aid.h"
#include "meaningservice.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSocketNotifier>

#include <cstdio>

#include <csignal>
#include <sys/socket.h>
#include <unistd.h>

namespace {
int g_signalFd[2] = {-1, -1};
void onSignal(int) { const char c = 1; (void)!::write(g_signalFd[0], &c, 1); }
}   // namespace

// For testing from a terminal: `zirah-aid --ask "question" [--explain]`
// asks the running service and prints the answer as it streams, then the
// result (model, time, suggestions) as JSON
class Asker : public QObject
{
    Q_OBJECT
public:
    QString id;
public slots:
    void token(const QString &i, const QString &t) { if (i == id) { std::fputs(t.toUtf8().constData(), stdout); std::fflush(stdout); } }
    void done(const QString &i, const QString &r) { if (i == id) { std::printf("\n%s\n", r.toUtf8().constData()); QCoreApplication::exit(0); } }
    void failed(const QString &i, const QString &w) { if (i == id) { std::fprintf(stderr, "failed: %s\n", w.toUtf8().constData()); QCoreApplication::exit(1); } }
};

static int ask(const QString &question, bool explain)
{
    QDBusConnection bus = QDBusConnection::systemBus();
    Asker asker;
    for (const char *name : {"Token", "Done", "Failed"})
        bus.connect(QStringLiteral("org.zirah.AI"), QStringLiteral("/org/zirah/AI"), QStringLiteral("org.zirah.AI1"), QString::fromLatin1(name), &asker,
                    name[0] == 'T' ? SLOT(token(QString,QString)) : name[0] == 'D' ? SLOT(done(QString,QString)) : SLOT(failed(QString,QString)));
    QJsonObject req{{"source", "Terminal"}, {"kind", explain ? "security" : "typed"}, {"purpose", explain ? "explain" : "chat"},
                    {"messages", QJsonArray{QJsonObject{{"role", "user"}, {"content", question}}}}};
    if (!explain)
        req.insert(QStringLiteral("suggest"), QJsonObject{{"pages", QJsonArray{QJsonObject{{"id", "displays"}, {"label", "Displays"}}, QJsonObject{{"id", "privacy"}, {"label", "Privacy"}}}},
                                                          {"apps", QJsonArray()},
                                                          {"settings", QJsonArray{QJsonObject{{"key", "nightLight"}, {"label", "Night light"}, {"values", QJsonArray{"on", "off"}}}}}});
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.AI"), QStringLiteral("/org/zirah/AI"), QStringLiteral("org.zirah.AI1"), QStringLiteral("Ask"));
    m << QString::fromUtf8(QJsonDocument(req).toJson(QJsonDocument::Compact));
    QDBusPendingReply<QString> r = bus.asyncCall(m, 60000);
    r.waitForFinished();
    if (r.isError()) { std::fprintf(stderr, "refused: %s\n", r.error().message().toUtf8().constData()); return 1; }
    asker.id = r.value();
    return QCoreApplication::exec();
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-aid"));
    const QStringList args = app.arguments();
    if (args.size() >= 3 && args.at(1) == QLatin1String("--ask")) return ask(args.at(2), args.contains(QStringLiteral("--explain")));
    ::socketpair(AF_UNIX, SOCK_STREAM, 0, g_signalFd);
    QSocketNotifier notifier(g_signalFd[1], QSocketNotifier::Read);
    QObject::connect(&notifier, &QSocketNotifier::activated, &app, [] {
        char c;
        (void)!::read(g_signalFd[1], &c, 1);
        QCoreApplication::quit();
    });
    std::signal(SIGTERM, onSignal);
    std::signal(SIGINT, onSignal);

    AiService service;
    if (!service.start()) return 1;
    // Search by meaning's model, beside the professor's AI (src/meaning)
    zirah::meaning::MeaningService meaning;
    meaning.start();
    const int rc = app.exec();
    meaning.stop();
    service.stop();
    return rc;
}

#include "main.moc"
