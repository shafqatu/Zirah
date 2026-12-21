#include "helpapp.h"

#include "opener.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QFile>
#include <QProcess>
#include <QQmlEngine>
#include <QRegularExpression>

HelpApp *HelpApp::instance()
{
    static HelpApp *one = new HelpApp(qApp);
    return one;
}

HelpApp *HelpApp::create(QQmlEngine *, QJSEngine *)
{
    QQmlEngine::setObjectOwnership(instance(), QQmlEngine::CppOwnership);
    return instance();
}

// The shell does it; nothing is waited for
static bool shell(const char *method, const QVariantList &args)
{
    const QString name = QStringLiteral("org.zirah.Shell");
    const QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected() || !bus.interface()->isServiceRegistered(name)) return false;
    QDBusMessage m = QDBusMessage::createMethodCall(name, QStringLiteral("/org/zirah/Shell"), name, QLatin1String(method));
    m.setArguments(args);
    m.setAutoStartService(false);
    return bus.send(m);
}

bool HelpApp::showMe(const QString &page, int step) const { return shell("ShowMe", {page, step}); }
bool HelpApp::startTour() const { return shell("StartTour", {}); }
bool HelpApp::askProfessor(const QString &question) const { return shell("AskProfessor", {question.simplified().left(300)}); }

bool HelpApp::reports() const
{
    QFile f(QStringLiteral("/usr/share/zirah/problems/receiver"));
    const QByteArray line = f.open(QIODevice::ReadOnly) ? f.readLine(1024).trimmed() : QByteArray();
    return line.startsWith("https://") || line.startsWith("http://");
}

bool HelpApp::reportProblem() const { return QProcess::startDetached(QStringLiteral("zirah-problems"), {}); }

QVariantMap HelpApp::app(const QString &id) const
{
    QString name = zirah::appName(id);
    // Not installed (a Zirah app left out of a build): its id says it, "DiskUsage"
    if (name == id || name.isEmpty()) {
        static const QRegularExpression hump(QStringLiteral("(?<=[a-z])(?=[A-Z])"));
        name = id.section(u'.', -1);
        name.replace(hump, QStringLiteral(" "));
        if (name.startsWith(QLatin1String("firefox"))) name = QStringLiteral("Firefox");
    }
    return {{QStringLiteral("name"), name}, {QStringLiteral("icon"), zirah::appIcon(id)}};
}
