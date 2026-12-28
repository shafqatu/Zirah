// org.zirah.PrintBox: the printer box's service on the system bus (root;
// zirah-printbox-manage.service, started by D-Bus when asked, quits after two
// minutes idle). The Installer, Control Panel › Printers & Scanners and Zirah
// Scan ask it; it checks each change with polkit, runs one job at a time as
// its own child (`zirah-printbox work …`, work.cpp) and passes the job's
// lines on as the Progress signal. What's in the box (box.json,
// drivers.tsv) everyone may read without asking.
//
//   Install(h deb, s name) → s job       a maker's driver into the box (polkit
//                                         org.zirah.printbox.install: an administrator)
//   AddPrinter(s uri, s address, s ppd, s title, s location) → s job
//   RemovePrinter(s queue) → s job       (org.zirah.printbox.manage)
//   RemoveDriver(s package) → s job
//   RemoveBox() → s job
//   UpdateNow() → s job                  Debian's updates for the box, now (metered or not)
//   State() → s                          box.json, and the job running now
//   signal Progress(s job, s line)       each line of the job; the last has "done" or "error"
#include "common.h"
#include "paths.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusUnixFileDescriptor>
#include <QDBusVariant>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QTimer>
#include <QUuid>

#include <fcntl.h>
#include <functional>
#include <sys/stat.h>
#include <unistd.h>

namespace printbox
{
namespace
{
// Asks polkit whether the caller of msg may do action (the shell's password card may ask),
// then runs done(allowed)
void checkAuthorization(QObject *ctx, const QDBusConnection &conn, const QDBusMessage &msg, const QString &action, std::function<void(bool)> done)
{
    QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.PolicyKit1"), QStringLiteral("/org/freedesktop/PolicyKit1/Authority"),
                                                       QStringLiteral("org.freedesktop.PolicyKit1.Authority"), QStringLiteral("CheckAuthorization"));
    QDBusArgument subject;
    subject.beginStructure();
    subject << QStringLiteral("system-bus-name");
    subject.beginMap(QMetaType::fromType<QString>(), QMetaType::fromType<QDBusVariant>());
    subject.beginMapEntry();
    subject << QStringLiteral("name") << QDBusVariant(msg.service());
    subject.endMapEntry();
    subject.endMap();
    subject.endStructure();
    QDBusArgument details;
    details.beginMap(QMetaType::fromType<QString>(), QMetaType::fromType<QString>());
    details.endMap();
    call << QVariant::fromValue(subject) << action << QVariant::fromValue(details) << uint(1) << QString();
    auto *w = new QDBusPendingCallWatcher(conn.asyncCall(call, 5 * 60 * 1000), ctx);
    QObject::connect(w, &QDBusPendingCallWatcher::finished, ctx, [done](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        bool ok = false;
        const QDBusMessage reply = w->reply();
        if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) {
            const QDBusArgument arg = reply.arguments().first().value<QDBusArgument>();
            arg.beginStructure();
            arg >> ok;
            arg.endStructure();
        }
        done(ok);
    });
}

const QString kTaken = QString::fromLatin1(kState) + QStringLiteral("/taken");
constexpr qint64 kMaxDeb = 2LL * 1024 * 1024 * 1024;   // makers' drivers are megabytes; 2 GB is plenty
}   // namespace

class PrintBox : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.PrintBox1")
public:
    QTimer idle;
    PrintBox()
    {
        idle.setInterval(2 * 60 * 1000);
        idle.setSingleShot(true);
        connect(&idle, &QTimer::timeout, this, [this] {
            if (!m_job) qApp->quit();
            else idle.start();
        });
        idle.start();
    }

public slots:
    QString Install(const QDBusUnixFileDescriptor &deb, const QString &name)
    {
        idle.start();
        if (busy()) return {};
        // The person's file, copied now (they may move or change it while the password is asked)
        QDir().mkpath(kTaken);
        QFile::setPermissions(kTaken, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        const QString copy = kTaken + QStringLiteral("/") + QUuid::createUuid().toString(QUuid::WithoutBraces) + QStringLiteral(".deb");
        if (!deb.isValid() || !copyFd(deb.fileDescriptor(), copy)) {
            sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("The driver couldn't be read."));
            return {};
        }
        const QString shown = name.left(200);
        return start(QStringLiteral("org.zirah.printbox.install"), {QStringLiteral("install"), copy, shown}, copy);
    }

    QString AddPrinter(const QString &uri, const QString &address, const QString &ppd, const QString &title, const QString &location)
    {
        idle.start();
        if (busy()) return {};
        static const QRegularExpression clean(QStringLiteral("^[^\\x00-\\x1f]*$"));
        for (const QString &s : {uri, address, ppd, title, location})
            if (s.size() > 1024 || !clean.match(s).hasMatch()) {
                sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Not a printer."));
                return {};
            }
        return start(QStringLiteral("org.zirah.printbox.manage"), {QStringLiteral("add"), uri, address, ppd, title, location});
    }

    QString RemovePrinter(const QString &queue)
    {
        idle.start();
        if (busy()) return {};
        return start(QStringLiteral("org.zirah.printbox.manage"), {QStringLiteral("remove-printer"), queue.left(127)});
    }

    QString RemoveDriver(const QString &package)
    {
        idle.start();
        if (busy()) return {};
        static const QRegularExpression name(QStringLiteral("^[a-z0-9][a-z0-9+.-]{0,99}$"));
        if (!name.match(package).hasMatch()) {
            sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Not a package's name."));
            return {};
        }
        return start(QStringLiteral("org.zirah.printbox.manage"), {QStringLiteral("remove-driver"), package});
    }

    QString RemoveBox()
    {
        idle.start();
        if (busy()) return {};
        return start(QStringLiteral("org.zirah.printbox.manage"), {QStringLiteral("remove-box")});
    }

    QString UpdateNow()
    {
        idle.start();
        if (busy()) return {};
        return start(QStringLiteral("org.zirah.printbox.manage"), {QStringLiteral("update"), QStringLiteral("--anyway")});
    }

    QString State()
    {
        idle.start();
        QJsonObject o = loadRecord();
        if (m_job) o.insert(QStringLiteral("job"), m_jobId);
        return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
    }

signals:
    void Progress(const QString &job, const QString &line);

private:
    QProcess *m_job = nullptr;
    QString m_jobId;
    bool m_asking = false;

    bool busy()
    {
        if (!m_job && !m_asking) return false;
        sendErrorReply(QDBusError::LimitsExceeded, QStringLiteral("The printer box is busy with something else."));
        return true;
    }

    static bool copyFd(int fd, const QString &to)
    {
        struct stat st {};
        if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size > kMaxDeb || st.st_size < 64) return false;
        QFile in;
        if (!in.open(fd, QIODevice::ReadOnly, QFileDevice::DontCloseHandle)) return false;
        in.seek(0);
        QFile out(to);
        if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
        out.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        qint64 total = 0;
        while (!in.atEnd()) {
            const QByteArray chunk = in.read(1 << 20);
            if (chunk.isEmpty()) break;
            total += chunk.size();
            if (total > kMaxDeb || out.write(chunk) != chunk.size()) {
                out.remove();
                return false;
            }
        }
        out.close();
        return true;
    }

    // polkit first, then the job (as a child of this service: its own cgroup, see letFetcherOut)
    QString start(const QString &action, const QStringList &args, const QString &dropAfter = {})
    {
        const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
        m_asking = true;
        const QDBusMessage msg = message();
        QDBusConnection conn = connection();
        checkAuthorization(this, conn, msg, action, [this, id, args, dropAfter](bool ok) {
            m_asking = false;
            if (!ok) {
                if (!dropAfter.isEmpty()) QFile::remove(dropAfter);
                emit Progress(id, QStringLiteral("{\"error\":\"denied\"}"));
                return;
            }
            runJob(id, args, dropAfter);
        });
        // The id at once; its lines (the first may be the refusal) come as Progress
        return id;
    }

    void runJob(const QString &id, const QStringList &args, const QString &dropAfter)
    {
        idle.stop();
        m_jobId = id;
        m_job = new QProcess(this);
        m_job->setProcessChannelMode(QProcess::SeparateChannels);
        m_job->setStandardInputFile(QProcess::nullDevice());
        auto *buf = new QByteArray;
        connect(m_job, &QProcess::readyReadStandardOutput, this, [this, id, buf] {
            *buf += m_job->readAllStandardOutput();
            qsizetype nl;
            while ((nl = buf->indexOf('\n')) >= 0) {
                const QByteArray line = buf->left(nl).trimmed();
                buf->remove(0, nl + 1);
                if (!line.isEmpty()) emit Progress(id, QString::fromUtf8(line));
            }
        });
        connect(m_job, &QProcess::readyReadStandardError, this, [this] {
            // the job's own words, for the journal
            const QByteArray e = m_job->readAllStandardError();
            if (!e.trimmed().isEmpty()) fprintf(stderr, "%s", e.constData());
        });
        connect(m_job, &QProcess::finished, this, [this, id, buf, dropAfter](int code, QProcess::ExitStatus st) {
            if (!buf->trimmed().isEmpty()) emit Progress(id, QString::fromUtf8(buf->trimmed()));
            delete buf;
            if (st != QProcess::NormalExit) emit Progress(id, QStringLiteral("{\"error\":\"box\",\"detail\":\"the job stopped\"}"));
            Q_UNUSED(code)
            if (!dropAfter.isEmpty()) QFile::remove(dropAfter);
            m_job->deleteLater();
            m_job = nullptr;
            m_jobId.clear();
            idle.start();
        });
        m_job->start(QCoreApplication::applicationFilePath(), QStringList{QStringLiteral("work")} + args);
    }
};

int service()
{
    QDBusConnection bus = QDBusConnection::systemBus();
    PrintBox object;
    if (!bus.registerObject(QString::fromLatin1(kPath), &object, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals)
        || !bus.registerService(QString::fromLatin1(kService))) {
        fprintf(stderr, "org.zirah.PrintBox is taken\n");
        return 1;
    }
    return qApp->exec();
}
}

#include "service.moc"
