// A stand-in for Zirah Downloads on the session bus, for tests/bridge_test.py
// (built as zirah-downloads-fake, never installed):
//
//   zirah-downloads-fake CONFIG LOG
//
// CONFIG is JSON, read again on every call:
//   enabled, minBytes   FirefoxSettings' answer ("settingsShape": "bad" answers {"enabled": "yes"})
//   status, download    HandOver's answer
//   taken               TakeBack's answer
//   error               a D-Bus error name to answer every call with
//   replyDelayMs        answer this much later
//   startDelayMs        wait this long before taking the name (read once, at start)
// LOG gets one JSON line per call: the method, its arguments with their D-Bus
// types, and who called (pid, program, the parent's program), which is what
// the real Downloads checks before it takes a hand-over. Only made-up data.
#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusUnixFileDescriptor>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QThread>
#include <QTimer>

#include <unistd.h>

#include "peer.h"   // src/browser-helpers

namespace
{
QString exeOf(qint64 pid)
{
    char target[4096];
    const QByteArray path = "/proc/" + QByteArray::number(pid) + "/exe";
    const ssize_t n = ::readlink(path.constData(), target, sizeof target - 1);
    return n > 0 ? QString::fromLocal8Bit(target, qsizetype(n)) : QString();
}

qint64 parentOf(qint64 pid)
{
    QFile f("/proc/" + QString::number(pid) + "/stat");
    if (!f.open(QIODevice::ReadOnly)) return 0;
    const QByteArray stat = f.readAll();
    const QList<QByteArray> rest = stat.mid(stat.lastIndexOf(')') + 2).split(' ');
    return rest.size() > 1 ? rest.at(1).toLongLong() : 0;
}

/** A value and its D-Bus type, as JSON. */
QJsonValue typed(const QVariant &v)
{
    if (v.canConvert<QDBusArgument>() && v.metaType() == QMetaType::fromType<QDBusArgument>()) {
        const QDBusArgument arg = v.value<QDBusArgument>();
        const QString sig = arg.currentSignature();
        if (sig == "aa{sv}") {
            QJsonArray list;
            for (const QVariantMap &m : qdbus_cast<QList<QVariantMap>>(arg)) {
                QJsonObject o;
                for (auto it = m.cbegin(); it != m.cend(); ++it) o.insert(it.key(), typed(it.value()));
                list.append(o);
            }
            return QJsonObject{{"type", sig}, {"value", list}};
        }
        return QJsonObject{{"type", sig}};
    }
    QString type = v.metaType().name();
    if (type == "QString") type = "s";
    else if (type == "bool") type = "b";
    else if (type == "qlonglong") type = "x";
    else if (type == "qulonglong") type = "t";
    else if (type == "int") type = "i";
    return QJsonObject{{"type", type}, {"value", QJsonValue::fromVariant(v)}};
}
}

class Fake : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Downloads")

  public:
    Fake(QString config, QString log) : m_config(std::move(config)), m_log(std::move(log)) {}

    QJsonObject config() const
    {
        QFile f(m_config);
        return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
    }

  public slots:
    QVariantMap FirefoxSettings()
    {
        const QJsonObject c = config();
        record("FirefoxSettings", {});
        QVariantMap answer{{"enabled", c.value("enabled").toBool(true)}, {"minBytes", qlonglong(c.value("minBytes").toDouble(20971520))}};
        if (c.value("settingsShape").toString() == "bad") answer = {{"enabled", QStringLiteral("yes")}};
        if (later(c, {answer})) return {};
        return answer;
    }

    QString HandOver(const QVariantMap &item, QString &download)
    {
        const QJsonObject c = config();
        QJsonObject args;
        for (auto it = item.cbegin(); it != item.cend(); ++it) args.insert(it.key(), typed(it.value()));
        record("HandOver", args);
        const QString status = c.value("status").toString("accepted");
        download = status == "accepted" ? c.value("download").toString("dl-1") : QString();
        if (later(c, {status, download})) return {};
        return status;
    }

    bool TakeBack(const QString &download)
    {
        const QJsonObject c = config();
        record("TakeBack", QJsonObject{{"download", download}});
        const bool taken = c.value("taken").toBool(true);
        if (later(c, {taken})) return false;
        return taken;
    }

    void Show()
    {
        record("Show", {});
        later(config(), {});
    }

    // The bridge for a Chrome-type browser hands over its connection to the
    // browser first: logged with the browser at its far end, as the real
    // Downloads reads it (src/browser-helpers/peer.h)
    void SpeakFor(const QDBusUnixFileDescriptor &socket)
    {
        const char *why = "no socket";
        const zirah_browser *b = socket.isValid() ? zirah_browser_peer(socket.fileDescriptor(), &why) : nullptr;
        record("SpeakFor", QJsonObject{{"browser", b ? QString::fromUtf8(b->id) : QString()}, {"why", b ? QString() : QString::fromUtf8(why)}});
    }

  private:
    /** Answer with an error, or after a delay, when the config says so. True when the answer is taken care of. */
    bool later(const QJsonObject &c, const QVariantList &values)
    {
        const QString error = c.value("error").toString();
        const int delay = c.value("replyDelayMs").toInt(0);
        if (error.isEmpty() && delay <= 0) return false;
        setDelayedReply(true);
        const QDBusMessage reply = error.isEmpty() ? message().createReply(values) : message().createErrorReply(error, "test");
        QTimer::singleShot(qMax(delay, 0), this, [conn = connection(), reply] { conn.send(reply); });
        return true;
    }

    void record(const QString &method, const QJsonObject &args)
    {
        const qint64 pid = connection().interface()->servicePid(message().service()).value();
        const QJsonObject line{{"method", method},
                               {"signature", message().signature()},
                               {"args", args},
                               {"pid", pid},
                               {"exe", exeOf(pid)},
                               {"parentExe", exeOf(parentOf(pid))}};
        QFile f(m_log);
        if (f.open(QIODevice::Append)) f.write(QJsonDocument(line).toJson(QJsonDocument::Compact) + "\n");
    }

    QString m_config, m_log;
};

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    if (argc < 3) return 2;
    qDBusRegisterMetaType<QList<QVariantMap>>();
    Fake fake(QString::fromLocal8Bit(argv[1]), QString::fromLocal8Bit(argv[2]));
    if (const int delay = fake.config().value("startDelayMs").toInt(0); delay > 0) QThread::msleep(ulong(delay));
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.registerObject("/org/zirah/Downloads", &fake, QDBusConnection::ExportAllSlots)) return 1;
    if (!bus.registerService("org.zirah.Downloads")) return 1;
    return app.exec();
}

#include "fake-downloads.moc"
