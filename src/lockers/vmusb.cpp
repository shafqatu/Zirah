// zirah-vm-usb: Lockers' small system helper, for the two things about USB
// devices the person can't do alone.
//
// 1. Opens a USB device for a virtual machine, after the person at this
//    computer pressed Give. USB device files belong to root, and QEMU runs
//    as the person, so this opens the one device asked for and hands the
//    open file back (D-Bus, type h); Lockers passes it on to QEMU (add-fd,
//    usb-host hostdevice=/dev/fdset/N). Only USB device files
//    (/dev/bus/usb/BBB/DDD, character devices), only for a caller polkit
//    allows (org.zirah.lockers.usb: the person at the computer), and only
//    once that person said Give on the shell's card (the Asked signal; the
//    answer counts only from their kernel-protected shell, src/capture/
//    capture.h). Until 9 December 2026 any program of theirs could take
//    any USB device, a security key or the keyboard too, without a question.
//    A keyboard, mouse, security key or card reader then takes their
//    password as well (org.zirah.lockers.usb-input).
// 2. Turns hardware access for Linux boxes on or off for the computer
//    (SetBoxDevices): the flag /etc/zirah/devboards, without which
//    70-zirah-devboards.rules gives nobody debug probes, JTAG cables or USB
//    serial ports. polkit org.zirah.lockers.devboards (the person at the
//    computer), or org.zirah.lockers.devboards-admin (an administrator)
//    to turn it on at the Strict level. The flag's path unit then runs
//    `zirah-vm-usb --apply-devboards` (zirah-devboards-apply.service):
//    devices plugged in now get their access again or lose it.
//
// Nothing else. Started by D-Bus when asked; quits after a minute idle.
#include "../common/protectedcaller.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusUnixFileDescriptor>
#include <QDBusReply>
#include <QDBusVariant>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTimer>

#include <fcntl.h>
#include <functional>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/xattr.h>
#include <unistd.h>

namespace
{
const QString kFlag = QStringLiteral("/etc/zirah/devboards");

// Asks polkit whether the caller of msg may do action (interaction allowed:
// the shell's own password card), then runs done(allowed)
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
    auto *w = new QDBusPendingCallWatcher(conn.asyncCall(call, 2 * 60 * 1000), ctx);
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

QString securityLevel()
{
    QFile f(QStringLiteral("/var/lib/zirah-security/state.json"));
    if (!f.open(QIODevice::ReadOnly)) return QStringLiteral("standard");
    return QJsonDocument::fromJson(f.readAll()).object().value(QLatin1String("level")).toString(QStringLiteral("standard"));
}

// The udev database's properties of a device file ("E:KEY=VALUE" lines)
QHash<QString, QString> udevProperties(const QString &devNumbers)
{
    QHash<QString, QString> props;
    QFile f(QStringLiteral("/run/udev/data/c") + devNumbers);
    if (!f.open(QIODevice::ReadOnly)) return props;
    for (const QByteArray &l : f.readAll().split('\n'))
        if (l.startsWith("E:")) {
            const int eq = l.indexOf('=');
            if (eq > 2) props.insert(QString::fromUtf8(l.mid(2, eq - 2)), QString::fromUtf8(l.mid(eq + 1)));
        }
    return props;
}

// --apply-devboards (zirah-devboards-apply.service, after the flag changed):
// without the flag, the ACLs the person got on Zirah's devices go at once;
// then udev looks at those devices again, so with the flag they get theirs
int applyDevboards()
{
    const bool on = QFile::exists(kFlag);
    int stripped = 0;
    if (!on) {
        for (const QString &cls : {QStringLiteral("/sys/class/tty"), QStringLiteral("/sys/class/hidraw"), QStringLiteral("/sys/bus/usb/devices")}) {
            for (const QFileInfo &fi : QDir(cls).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
                QFile dev(fi.filePath() + QStringLiteral("/dev")), uevent(fi.filePath() + QStringLiteral("/uevent"));
                if (!dev.open(QIODevice::ReadOnly) || !uevent.open(QIODevice::ReadOnly)) continue;
                const QString numbers = QString::fromLatin1(dev.readAll()).trimmed();
                if (udevProperties(numbers).value(QStringLiteral("ZIRAH_BOX_DEVICE")).isEmpty()) continue;
                QString name;
                for (const QByteArray &l : uevent.readAll().split('\n'))
                    if (l.startsWith("DEVNAME=")) name = QString::fromUtf8(l.mid(8));
                if (name.isEmpty() || name.contains(QLatin1String(".."))) continue;
                const QString path = QStringLiteral("/dev/") + name;
                struct stat st {};
                if (lstat(path.toLocal8Bit().constData(), &st) != 0 || !S_ISCHR(st.st_mode)) continue;
                // Removing the access list leaves the file's own mode (root's)
                if (removexattr(path.toLocal8Bit().constData(), "system.posix_acl_access") == 0) ++stripped;
            }
        }
    }
    QProcess p;
    p.start(QStringLiteral("udevadm"), {QStringLiteral("trigger"), QStringLiteral("--action=change"), QStringLiteral("--property-match=ZIRAH_BOX_DEVICE=?*")});
    p.waitForFinished(30000);
    qInfo("Hardware access for Linux boxes is %s%s", on ? "on" : "off",
          on ? "" : qPrintable(QStringLiteral(" (access taken from %1 device file(s) plugged in now)").arg(stripped)));
    return p.exitCode();
}

// What a USB device file is, from the kernel's own record of it (sysfs):
// its name, maker and kind, and whether it is "sensitive": a keyboard,
// mouse, security key (all HID) or smart-card reader, which inside a virtual
// machine could type or sign in as the person, so giving one takes their
// password too. Empty if it isn't a USB device that is there now.
QVariantMap describeUsb(const QString &path)
{
    struct stat st {};
    if (stat(path.toLocal8Bit().constData(), &st) != 0 || !S_ISCHR(st.st_mode) || major(st.st_rdev) != 189) return {};
    const QString dir = QFileInfo(QStringLiteral("/sys/dev/char/189:%1").arg(minor(st.st_rdev))).canonicalFilePath();
    if (!dir.startsWith(QLatin1String("/sys/devices/"))) return {};
    auto read = [](const QString &file) {
        QFile f(file);
        if (!f.open(QIODevice::ReadOnly)) return QString();
        QString text = QString::fromUtf8(f.read(256)).trimmed();
        // What the device says about itself: no line breaks or control characters on the card
        text.removeIf([](QChar c) { return c.category() == QChar::Other_Control || c.category() == QChar::Other_Format; });
        return text.left(80);
    };
    // Every interface of every configuration, from the device's own
    // descriptors: there for a device USBGuard keeps blocked too, which has
    // no interface folders yet (and could switch configuration later)
    bool hid = false, keyboard = false, mouse = false, smartcard = false;
    QFile raw(dir + QStringLiteral("/descriptors"));
    if (!raw.open(QIODevice::ReadOnly)) return {};
    const QByteArray d = raw.read(65536);
    for (qsizetype at = 0; at + 2 <= d.size();) {
        const int length = quint8(d[at]), type = quint8(d[at + 1]);
        if (length < 2 || at + length > d.size()) break;
        if (type == 4 && length >= 9) {   // an interface
            const int cls = quint8(d[at + 5]), protocol = quint8(d[at + 7]);
            if (cls == 0x03) {
                hid = true;
                keyboard = keyboard || protocol == 1;
                mouse = mouse || protocol == 2;
            }
            if (cls == 0x0b) smartcard = true;
        }
        at += length;
    }
    const QString kind = keyboard ? QStringLiteral("keyboard") : mouse ? QStringLiteral("mouse") : hid ? QStringLiteral("input")
                       : smartcard ? QStringLiteral("smartcard") : QStringLiteral("usb");
    return QVariantMap{{QStringLiteral("name"), read(dir + QStringLiteral("/product"))},
                       {QStringLiteral("maker"), read(dir + QStringLiteral("/manufacturer"))},
                       {QStringLiteral("kind"), kind},
                       {QStringLiteral("sensitive"), hid || smartcard}};
}

// Opens the device and hands it back to the one who asked
void openAndReply(QDBusConnection conn, const QDBusMessage &msg, const QString &path)
{
    const int fd = ::open(path.toLocal8Bit().constData(), O_RDWR | O_CLOEXEC | O_NOFOLLOW);
    struct stat st {};
    // USB device files are character devices of major 189
    if (fd < 0 || fstat(fd, &st) != 0 || !S_ISCHR(st.st_mode) || major(st.st_rdev) != 189) {
        if (fd >= 0) ::close(fd);
        conn.send(msg.createErrorReply(QDBusError::Failed, QStringLiteral("That device isn't there any more.")));
        return;
    }
    QDBusMessage r = msg.createReply(QVariant::fromValue(QDBusUnixFileDescriptor(fd)));
    ::close(fd);
    conn.send(r);
}

}   // namespace

class VmUsb : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.VmUsb1")
public:
    QTimer idle;
    VmUsb()
    {
        idle.setInterval(60000);
        idle.setSingleShot(true);
        connect(&idle, &QTimer::timeout, qApp, &QCoreApplication::quit);
        idle.start();
    }

public slots:
    // Giving a USB device to a virtual machine (Lockers): the person at the
    // computer (polkit), then the question on the shell's card, answered only
    // by the kernel-protected shell of that person (src/capture/capture.h);
    // a keyboard, mouse, security key or card reader then takes their
    // password too. @box is the machine's name, for the card.
    QDBusUnixFileDescriptor Open(const QString &path) { return OpenFor(path, QString()); }

    QDBusUnixFileDescriptor OpenFor(const QString &path, const QString &box)
    {
        idle.start();
        static const QRegularExpression re(QStringLiteral("^/dev/bus/usb/[0-9]{3}/[0-9]{3}$"));
        const QVariantMap device = re.match(path).hasMatch() ? describeUsb(path) : QVariantMap();
        if (device.isEmpty()) {
            sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Not a USB device that is plugged in."));
            return {};
        }
        if (m_pending.size() >= 8) {
            sendErrorReply(QDBusError::LimitsExceeded, QStringLiteral("Too many devices are waiting for an answer."));
            return {};
        }
        setDelayedReply(true);
        const QDBusMessage msg = message();
        QDBusConnection conn = connection();
        checkAuthorization(this, conn, msg, QStringLiteral("org.zirah.lockers.usb"), [this, msg, conn, path, box, device](bool ok) mutable {
            if (!ok) {
                conn.send(msg.createErrorReply(QDBusError::AccessDenied, QStringLiteral("Only the person at this computer can give USB devices to a virtual machine.")));
                return;
            }
            // (one answer from the bus: nobody when it can't say, refused)
            const zirah::BusCaller who = zirah::busCaller(conn, msg);
            if (!who.known()) {
                conn.send(msg.createErrorReply(QDBusError::AccessDenied, QStringLiteral("Who asked couldn't be told.")));
                return;
            }
            const QString id = QString::number(++m_next) + QLatin1Char('-') + QString::number(QDateTime::currentMSecsSinceEpoch() % 1000000);
            Pending &p = m_pending[id];
            p.msg = msg;
            p.path = path;
            p.uid = who.uid;
            p.sensitive = device.value(QStringLiteral("sensitive")).toBool();
            p.timer = new QTimer(this);
            p.timer->setSingleShot(true);
            connect(p.timer, &QTimer::timeout, this, [this, id] { finish(id, false, QStringLiteral("Nobody answered on the card in time.")); });
            p.timer->start(kAskSeconds * 1000);
            idle.stop();
            p.question = device;
            p.question.insert(QStringLiteral("box"), box.left(80));
            p.question.insert(QStringLiteral("seconds"), kAskSeconds);
            // Every account on the bus hears the signal: only the id and whose
            // question it is. The shell then asks for the rest (Details), which
            // goes only to that account.
            emit Asked(id, p.uid);
        });
        return {};
    }

    // What the card shows: the device, the machine, who asked
    QVariantMap Details(const QString &id)
    {
        const auto it = m_pending.constFind(id);
        const zirah::BusCaller who = zirah::busCaller(connection(), message());
        if (it == m_pending.cend() || !who.known() || who.uid != it->uid) {
            sendErrorReply(QDBusError::AccessDenied, QStringLiteral("No such question for you."));
            return {};
        }
        return it->question;
    }

    // The person's answer on the shell's card
    void Answer(const QString &id, bool give)
    {
        auto it = m_pending.find(id);
        if (it == m_pending.end()) {
            sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("That question was answered already."));
            return;
        }
        // Its user and whether it's the protected shell, from one answer
        const zirah::BusCaller who = zirah::busCaller(connection(), message());
        if (!who.known() || who.uid != it->uid || !zirah::callerIsProtected(who, zirah_trust::protected_program::shell)) {
            sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Only the desktop's own card can answer."));
            return;
        }
        finish(id, give, QStringLiteral("You chose not to give it."));
    }

signals:
    void Asked(const QString &id, uint uid);
    void Closed(const QString &id);

private:
    static constexpr int kAskSeconds = 60;
    struct Pending {
        QDBusMessage msg;
        QString path;
        uint uid = 0;
        bool sensitive = false;
        QVariantMap question;
        QTimer *timer = nullptr;
    };
    QHash<QString, Pending> m_pending;
    quint64 m_next = 0;

    void finish(const QString &id, bool give, const QString &why)
    {
        auto it = m_pending.find(id);
        if (it == m_pending.end()) return;
        const Pending p = *it;
        m_pending.erase(it);
        p.timer->deleteLater();
        emit Closed(id);
        if (m_pending.isEmpty()) idle.start();
        // Also from the timer, outside any call: the bus this service is on
        QDBusConnection conn = QDBusConnection::systemBus();
        if (!give) {
            conn.send(p.msg.createErrorReply(QDBusError::AccessDenied, why));
            return;
        }
        if (!p.sensitive) {
            openAndReply(conn, p.msg, p.path);
            return;
        }
        // It could type or sign in as the person: their password too
        checkAuthorization(this, conn, p.msg, QStringLiteral("org.zirah.lockers.usb-input"), [conn, p](bool ok) mutable {
            if (!ok) conn.send(p.msg.createErrorReply(QDBusError::AccessDenied, QStringLiteral("It wasn't given: the password wasn't given.")));
            else openAndReply(conn, p.msg, p.path);
        });
    }

public slots:
    // Hardware access for Linux boxes on this computer (the flag the udev
    // rules test). Turning it on at Strict takes an administrator.
    void SetBoxDevices(bool on)
    {
        idle.start();
        setDelayedReply(true);
        const QDBusMessage msg = message();
        QDBusConnection conn = connection();
        const QString action = on && securityLevel() == QLatin1String("strict") ? QStringLiteral("org.zirah.lockers.devboards-admin")
                                                                               : QStringLiteral("org.zirah.lockers.devboards");
        checkAuthorization(this, conn, msg, action, [msg, conn, on](bool ok) mutable {
            if (!ok) {
                conn.send(msg.createErrorReply(QDBusError::AccessDenied, on ? QStringLiteral("Hardware access for Linux boxes wasn't turned on.")
                                                                            : QStringLiteral("Only the person at this computer can turn it off.")));
                return;
            }
            bool done = true;
            if (on) {
                QSaveFile f(kFlag);
                done = f.open(QIODevice::WriteOnly);
                if (done) {
                    f.write(QStringLiteral("# Zirah: the person at the computer may use debug probes, JTAG cables and USB serial ports\n"
                                           "# (70-zirah-devboards.rules), and Lockers passes them into Linux boxes that have\n"
                                           "# the \"USB and serial devices\" switch on. Delete this file to turn it off for everyone.\n"
                                           "since=%1\n").arg(QDateTime::currentDateTimeUtc().toString(Qt::ISODate)).toUtf8());
                    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther);
                    done = f.commit();
                }
            } else if (QFile::exists(kFlag)) {
                done = QFile::remove(kFlag);
            }
            conn.send(done ? msg.createReply() : msg.createErrorReply(QDBusError::Failed, QStringLiteral("Couldn't change %1.").arg(kFlag)));
        });
    }

    bool BoxDevices() const { return QFile::exists(kFlag); }
};

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    if (app.arguments().contains(QStringLiteral("--apply-devboards"))) return applyDevboards();
    QDBusConnection bus = QDBusConnection::systemBus();
    VmUsb object;
    if (!bus.registerObject(QStringLiteral("/org/zirah/VmUsb"), &object, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals)
        || !bus.registerService(QStringLiteral("org.zirah.VmUsb")))
        return 1;
    return app.exec();
}

#include "vmusb.moc"
