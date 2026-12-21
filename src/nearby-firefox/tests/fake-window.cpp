// A stand-in for Nearby Share's window on the test bus: takes
// org.zirah.NearbyWindow and writes each Compose(text, title) to LOG as one
// JSON line, and its own arguments to LOG's name with .args. Tests only.
//   zirah-nearby-window-fake LOG [--page send --compose-next]
#include <QCoreApplication>
#include <QDBusConnection>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>

class Window : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.NearbyWindow")
public:
    QString log;
public slots:
    Q_SCRIPTABLE void Show(const QString &, const QStringList &) {}
    Q_SCRIPTABLE void Compose(const QString &text, const QString &title)
    {
        QFile f(log);
        if (!f.open(QIODevice::Append)) return;
        f.write(QJsonDocument(QJsonObject{{"text", text}, {"title", title}}).toJson(QJsonDocument::Compact) + '\n');
    }
};

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    if (argc < 2) return 2;
    Window w;
    w.log = QString::fromLocal8Bit(argv[1]);
    // The arguments it was started with, beside the log (the test checks --compose-next)
    QFile args(w.log.chopped(4) + QStringLiteral(".args"));
    if (args.open(QIODevice::WriteOnly)) args.write(app.arguments().mid(2).join(u' ').toUtf8());
    args.close();   // now: the test stops this program with a signal
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.registerObject("/", &w, QDBusConnection::ExportScriptableSlots) || !bus.registerService("org.zirah.NearbyWindow")) return 1;
    return app.exec();
}

#include "fake-window.moc"
