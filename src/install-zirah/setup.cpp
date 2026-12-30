#include "setup.h"
#include "onstick.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QFile>
#include <QDate>
#include <QDateTime>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QProcess>
#include <QRandomGenerator>

using IwdInterfaces = QMap<QString, QVariantMap>;
using IwdObjects = QMap<QDBusObjectPath, IwdInterfaces>;
Q_DECLARE_METATYPE(IwdInterfaces)
Q_DECLARE_METATYPE(IwdObjects)

namespace
{
const QString kHelper = QStringLiteral("/usr/libexec/zirah/zirah-install-helper");
bool s_demo = false;
QString s_step;
bool s_stick = false;
QString s_carryFile;

// Development: ZIRAH_INSTALL_HELPER names a program run directly, without
// pkexec (a wrapper around a test build of the helper, for example)
QString devHelper() { return qEnvironmentVariable("ZIRAH_INSTALL_HELPER"); }
void startHelperProcess(QProcess *p, const QStringList &args)
{
    if (!devHelper().isEmpty()) p->start(devHelper(), args);
    else p->start(QStringLiteral("pkexec"), QStringList{kHelper} + args);
}

QString readText(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.read(4096)).trimmed() : QString();
}

// A key from os-release (IMAGE_VERSION=0.1.0)
QString osRelease(const QString &key)
{
    for (const QString &path : {QStringLiteral("/usr/lib/os-release"), QStringLiteral("/etc/os-release")}) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) continue;
        for (const QByteArray &line : f.readAll().split('\n')) {
            if (!line.startsWith(key.toUtf8() + '=')) continue;
            QString v = QString::fromUtf8(line.mid(key.size() + 1)).trimmed();
            if (v.size() >= 2 && (v.startsWith('"') || v.startsWith('\''))) v = v.mid(1, v.size() - 2);
            return v;
        }
    }
    return {};
}
}   // namespace

void Setup::configure(bool demo, const QString &step)
{
    s_demo = demo;
    s_step = step;
}
void Setup::configureStick(bool stick, const QString &carryFile)
{
    s_stick = stick;
    s_carryFile = carryFile;
}
QString Setup::startStep() const { return s_step; }
bool Setup::demo() const { return s_demo; }
QString Setup::medium() const { return zirah::readOnlyStart(); }
bool Setup::stickMode() const { return s_stick; }

Setup::Setup(QObject *parent) : QObject(parent)
{
    // The code for MokManager's password: six digits, fresh for each run
    m_code = QStringLiteral("%1").arg(100000 + QRandomGenerator::system()->bounded(900000));
    m_tick.setInterval(1000);
    connect(&m_tick, &QTimer::timeout, this, &Setup::runChanged);
    readCarry();
    if (s_demo) {
        loadDemo();
        return;
    }
    readFacts();
    refresh();
    findWifi();
}

// What goes to the computer: Welcome's --carry file, or what Try Zirah's
// guest picked on the stick (zirah-welcome-helper guest)
void Setup::readCarry()
{
    if (!s_carryFile.isEmpty()) {
        QFile f(s_carryFile);
        if (f.open(QIODevice::ReadOnly)) m_carry = QJsonDocument::fromJson(f.read(65536)).object().toVariantMap();
    } else if (QFile::exists(QStringLiteral("/run/zirah/guest"))) {
        for (const QString &line : readText(QStringLiteral("/run/zirah/stick-choices")).split('\n')) {
            const int eq = line.indexOf('=');
            if (eq > 0) m_carry.insert(line.left(eq) == QLatin1String("timezone") ? QStringLiteral("timezone") : line.left(eq), line.mid(eq + 1));
        }
    }
    if (s_demo && s_stick && m_carry.isEmpty())
        m_carry = {{"language", "en_US"}, {"languageLabel", "English (United States)"}, {"keyboard", "us"}, {"keyboardLabel", tr("US keyboard")},
                   {"timezone", "Europe/Berlin"}, {"zoneLabel", "Europe/Berlin"}};
    // Labels, when only the codes came (Try Zirah)
    if (!m_carry.isEmpty() && m_carry.value("languageLabel").toString().isEmpty() && !m_carry.value("language").toString().isEmpty()) {
        const QLocale loc(m_carry.value("language").toString());
        m_carry["languageLabel"] = loc.nativeLanguageName().isEmpty() ? m_carry.value("language").toString()
                                                                       : loc.nativeLanguageName() + QStringLiteral(" (") + loc.nativeTerritoryName() + u')';
    }
    if (!m_carry.isEmpty() && m_carry.value("keyboardLabel").toString().isEmpty() && !m_carry.value("keyboard").toString().isEmpty())
        m_carry["keyboardLabel"] = tr("%1 keyboard").arg(m_carry.value("keyboard").toString().toUpper());
    if (!m_carry.isEmpty() && m_carry.value("zoneLabel").toString().isEmpty()) m_carry["zoneLabel"] = m_carry.value("timezone");
}

// The Wi-Fi network the stick is on now, from iwd: its name, when it's one the
// helper can carry (a password, or open)
void Setup::findWifi()
{
    qDBusRegisterMetaType<IwdInterfaces>();
    qDBusRegisterMetaType<IwdObjects>();
    const QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("net.connman.iwd"), QStringLiteral("/"),
                                                             QStringLiteral("org.freedesktop.DBus.ObjectManager"), QStringLiteral("GetManagedObjects"));
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(call, 5000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<IwdObjects> reply = *w;
        if (reply.isError()) return;
        const IwdObjects objects = reply.value();
        QString name;
        for (auto it = objects.cbegin(); it != objects.cend() && name.isEmpty(); ++it) {
            const QVariantMap station = it.value().value(QStringLiteral("net.connman.iwd.Station"));
            if (station.value("State").toString() != QLatin1String("connected")) continue;
            const QDBusObjectPath net = station.value("ConnectedNetwork").value<QDBusObjectPath>();
            const QVariantMap network = objects.value(net).value(QStringLiteral("net.connman.iwd.Network"));
            const QString type = network.value("Type").toString();
            if (type == QLatin1String("psk") || type == QLatin1String("open")) name = network.value("Name").toString();
        }
        if (name == m_wifiName) return;
        m_wifiName = name;
        emit wifiChanged();
    });
}

void Setup::setBringWifi(bool on)
{
    if (on == m_bringWifi) return;
    m_bringWifi = on;
    emit wifiChanged();
}

void Setup::readFacts()
{
    QVariantMap f;
    // Power: a battery's charge, and whether the charger is in
    QVariantMap battery{{"present", false}, {"percent", -1}, {"charging", false}, {"onPower", true}};
    bool mains = false, anyMains = false;
    const QDir ps(QStringLiteral("/sys/class/power_supply"));
    for (const QString &name : ps.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QString dir = ps.filePath(name);
        const QString type = readText(dir + "/type");
        if (type == QLatin1String("Mains")) {
            anyMains = true;
            mains = mains || readText(dir + "/online") == QLatin1String("1");
        } else if (type == QLatin1String("Battery") && readText(dir + "/scope") != QLatin1String("Device")) {
            battery["present"] = true;
            battery["percent"] = readText(dir + "/capacity").toInt();
            const QString status = readText(dir + "/status");
            battery["charging"] = status == QLatin1String("Charging") || status == QLatin1String("Full");
        }
    }
    battery["onPower"] = !battery["present"].toBool() || mains || (!anyMains && battery["charging"].toBool());
    f["battery"] = battery;
    // UEFI and Secure Boot (efivarfs: four attribute bytes, then the value)
    f["uefi"] = QDir(QStringLiteral("/sys/firmware/efi")).exists();
    QFile sb(QStringLiteral("/sys/firmware/efi/efivars/SecureBoot-8be4df61-93ca-11d2-aa0d-00e098032b8c"));
    const QByteArray v = sb.open(QIODevice::ReadOnly) ? sb.read(16) : QByteArray();
    f["secureBoot"] = v.size() >= 5 && v.at(4) == 1;
    // Firmware with Secure Boot has the variable, on or off: Install Zirah
    // then queues Zirah's key either way, so turning it on later just works
    f["secureBootCapable"] = v.size() >= 5;
    // Zirah's key trusted here already (MokManager's list or the firmware's
    // db): no question at the next start. mokutil reads it without root.
    bool enrolled = false;
    if (v.size() >= 5 && QFile::exists(QStringLiteral("/usr/share/zirah/secureboot/zirah-mok.der"))) {
        QProcess t;
        t.start(QStringLiteral("mokutil"), {QStringLiteral("--test-key"), QStringLiteral("/usr/share/zirah/secureboot/zirah-mok.der")});
        if (t.waitForFinished(5000)) {
            // "… is already enrolled" (MokManager's list), "… is already in db" (the firmware's)
            const QString said = QString::fromUtf8(t.readAllStandardOutput() + t.readAllStandardError());
            enrolled = said.contains(QLatin1String("already enrolled")) || said.contains(QLatin1String("already in db"));
        }
    }
    f["mokEnrolled"] = enrolled;
    // The security chip
    const QString tpm = readText(QStringLiteral("/sys/class/tpm/tpm0/tpm_version_major"));
    f["tpm"] = tpm == QLatin1String("2");
    f["tpmVersion"] = tpm;
    // NVMe SSDs the firmware's RAID mode (Intel RST) hides from Linux behind
    // the SATA controller: Linux's ahci counts them (its remapped_nvme), so
    // "Space for Zirah" can say why a disk isn't here (0.9.12). Zirah
    // Doctor's check tells the rarer cases apart too (src/doctor/core/pcread.cpp).
    int hidden = 0;
    const QDir pci(QStringLiteral("/sys/bus/pci/devices"));
    for (const QString &slot : pci.entryList(QDir::Dirs | QDir::System | QDir::NoDotAndDotDot)) {
        if (QFileInfo(pci.filePath(slot) + QStringLiteral("/driver")).symLinkTarget().endsWith(QLatin1String("/ahci")))
            hidden += qMax(0, readText(pci.filePath(slot) + QStringLiteral("/remapped_nvme")).toInt());
    }
    f["hiddenSsds"] = hidden;
    // Zirah's version (mkosi's ImageVersion); the helper's reading of the stick wins below
    f["version"] = osRelease(QStringLiteral("IMAGE_VERSION"));
    f["stick"] = QString();
    f["sealed"] = QFile::exists(QStringLiteral("/dev/mapper/usr"));
    // The memory as it was sold, in GB: MemTotal (a little less than what's
    // fitted) up to whole GiB, then that many GB. Zirah's swap part is as big
    // (install-helper's swapChoice counts the same way).
    {
        QFile mi(QStringLiteral("/proc/meminfo"));
        const QByteArray m = mi.open(QIODevice::ReadOnly) ? mi.read(8192) : QByteArray();
        const int at = m.indexOf("MemTotal:");
        const qint64 kb = at < 0 ? 0 : m.mid(at + 9, 32).trimmed().split(' ').value(0).toLongLong();
        f["memoryBytes"] = double((kb * 1024 + (1ll << 30) - 1) >> 30) * 1e9;
    }
    // beta or rc (scripts/release.conf): the first page says so
    f["stage"] = osRelease(QStringLiteral("ZIRAH_STAGE"));
    m_facts = f;
    emit factsChanged();
}

void Setup::refresh()
{
    if (s_demo || m_loading) return;
    m_loading = true;
    m_disksError.clear();
    emit disksChanged();
    auto *p = new QProcess(this);
    p->setProcessChannelMode(QProcess::SeparateChannels);
    connect(p, &QProcess::finished, this, [this, p](int code) {
        p->deleteLater();
        m_loading = false;
        const QList<QByteArray> lines = p->readAllStandardOutput().trimmed().split('\n');
        const QJsonDocument doc = QJsonDocument::fromJson(lines.isEmpty() ? QByteArray() : lines.last());
        if (doc.isArray()) {
            m_disks = doc.array().toVariantList();
            // The stick: the disk Zirah runs from. A development image's stick
            // has no sealed Zirah on it (found is false) but is still the stick
            // (removable or hot-plugged): "Running from the stick", not "this computer"
            for (const QVariant &d : std::as_const(m_disks)) {
                const QVariantMap m = d.toMap();
                const QVariantMap fx = m.value("zirah").toMap();
                if (m.value("isBootDisk").toBool() && (fx.value("found").toBool() || m.value("removable").toBool())) {
                    m_facts["stick"] = m.value("model").toString();
                    const QVariantList versions = fx.value("versions").toList();
                    if (!versions.isEmpty()) m_facts["version"] = versions.first().toString();
                    emit factsChanged();
                }
            }
        } else if (doc.isObject() && doc.object().contains("error")) {
            m_disksError = doc.object().value("error").toString();
        } else {
            m_disksError = code == 126 || code == 127 ? tr("Looking at the disks needs an administrator.")
                                                      : tr("The disks couldn’t be read.");
        }
        emit disksChanged();
    });
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        p->deleteLater();
        m_loading = false;
        m_disksError = tr("Install Zirah’s helper isn’t on this system.");
        emit disksChanged();
    });
    startHelperProcess(p, {QStringLiteral("list-disks")});
    readCheck();
}

// The check Zirah Doctor kept on the stick of this computer: only on the stick
// (/run/zirah/install-stick; elsewhere it would ask for a password for nothing)
void Setup::readCheck()
{
    if (s_demo || !QFileInfo::exists(QStringLiteral("/run/zirah/install-stick"))) return;
    auto *p = new QProcess(this);
    p->setProcessChannelMode(QProcess::SeparateChannels);
    connect(p, &QProcess::finished, this, [this, p](int code) {
        p->deleteLater();
        const QList<QByteArray> lines = p->readAllStandardOutput().trimmed().split('\n');
        const QJsonObject r = QJsonDocument::fromJson(code == 0 && !lines.isEmpty() ? lines.last() : QByteArray()).object().value("check").toObject();
        QVariantMap c{{"found", false}};
        if (r.value("format").toInt() == 1) {
            int works = 0, step = 0, notyet = 0, untried = 0;
            QVariantList verdicts, steps;
            for (const QJsonValue &v : r.value("parts").toArray()) {
                const QJsonObject part = v.toObject();
                const QString verdict = part.value("verdict").toString();
                if (verdict == QLatin1String("works")) ++works;
                else if (verdict == QLatin1String("step")) ++step;
                else if (verdict == QLatin1String("notyet")) ++notyet;
                else if (verdict == QLatin1String("untried")) ++untried;
                else continue;   // not in this computer
                verdicts << verdict;
                if (verdict == QLatin1String("step")) steps << part.value("step").toString();
            }
            const QDateTime made = QDateTime::fromString(r.value("made").toString(), Qt::ISODate);
            c = {{"found", true}, {"made", QLocale().toString(made.toLocalTime().date(), QLocale::ShortFormat)},
                 {"works", works}, {"step", step}, {"notyet", notyet}, {"untried", untried}, {"verdicts", verdicts}, {"steps", steps}};
        }
        m_check = c;
        emit checkChanged();
    });
    connect(p, &QProcess::errorOccurred, this, [p](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) p->deleteLater(); });
    startHelperProcess(p, {QStringLiteral("check")});
}

void Setup::openCheck()
{
    if (s_demo) return;
    QStringList args{QStringLiteral("--page"), QStringLiteral("computer")};
    if (!m_check.value("found").toBool()) args << QStringLiteral("--check");
    QProcess::startDetached(QStringLiteral("/usr/bin/zirah-doctor"), args);
}

// What goes to the computer: the helper checks each of these again
QByteArray Setup::carryInput() const
{
    QByteArray input;
    for (const char *key : {"language", "keyboard", "variant", "timezone"}) {
        const QString v = m_carry.value(QLatin1String(key)).toString().remove('\n').remove('\r');
        if (!v.isEmpty()) input += QByteArray(key) + '=' + v.toUtf8() + '\n';
    }
    if (m_bringWifi && !m_wifiName.isEmpty()) input += "wifi=" + m_wifiName.toUtf8().replace('\n', "") + '\n';
    return input;
}

void Setup::install(const QString &disk, const QString &mode, double bytesForZirah, double swapBytes)
{
    if (m_running) return;
    QStringList args{disk, mode, QString::number(qint64(bytesForZirah)), m_code};
    // The swap part's size, when the person changed it (else Zirah's choice)
    const QByteArray carry = carryInput();
    if (!carry.isEmpty()) args << QStringLiteral("carry");
    const QByteArray input = (swapBytes >= 0 ? "swap=" + QByteArray::number(qint64(swapBytes)) + '\n' : QByteArray()) + carry;
    m_carried.clear();
    startHelper(QStringLiteral("install"), args, input);
}

void Setup::installOwn(const QString &disk, const QStringList &lines)
{
    if (m_running) return;
    QStringList args{disk, QStringLiteral("own"), QStringLiteral("0"), m_code};
    QByteArray input;
    for (const QString &l : lines) input += l.toUtf8().replace('\n', "").replace('\r', "") + '\n';
    const QByteArray carry = carryInput();
    if (!carry.isEmpty()) args << QStringLiteral("carry");
    input += carry;
    m_carried.clear();
    startHelper(QStringLiteral("install"), args, input);
}

void Setup::repair(const QString &disk)
{
    if (m_running) return;
    // The key is queued whenever the firmware can do Secure Boot, as installing does
    const bool sb = m_facts.value("secureBootCapable").toBool();
    startHelper(QStringLiteral("repair"), sb ? QStringList{disk, m_code} : QStringList{disk});
}

void Setup::copyFiles(const QString &disk, const QString &partition, const QString &secret)
{
    if (m_running) return;
    QByteArray input = secret.toUtf8() + '\n';
    startHelper(QStringLiteral("copy"), {disk, partition}, input);
    input.fill('\0');
}

void Setup::filesRoom(const QString &disk, const QString &secret)
{
    if (m_running) return;
    m_room.clear();
    QByteArray input = secret.toUtf8() + '\n';
    startHelper(QStringLiteral("room"), {disk}, input);
    input.fill('\0');
}

void Setup::shrinkFiles(const QString &disk, double bytes, const QString &kind, const QString &name, const QString &secret)
{
    if (m_running) return;
    m_shrunk.clear();
    QByteArray input = secret.toUtf8() + '\n';
    startHelper(QStringLiteral("shrink"), {disk, QString::number(qint64(bytes)), kind, name.simplified()}, input);
    input.fill('\0');
}

void Setup::reset()
{
    if (m_running) return;
    m_runKind.clear();
    m_finished = false;
    m_error.clear();
    m_errorKind.clear();
    m_copied.clear();
    m_room.clear();
    m_shrunk.clear();
    m_stage.clear();
    m_pct = m_stagePct = 0;
    emit runChanged();
}

void Setup::startHelper(const QString &kind, const QStringList &args, const QByteArray &input)
{
    m_runKind = kind;
    m_running = true;
    m_finished = false;
    m_error.clear();
    m_errorKind.clear();
    m_copied.clear();
    m_mok.clear();
    const bool keyFirst = kind == QLatin1String("copy") || kind == QLatin1String("room") || kind == QLatin1String("shrink");
    m_stage = keyFirst ? QStringLiteral("unlock") : QStringLiteral("prepare");
    m_pct = m_stagePct = 0;
    m_message = tr("Waiting for an administrator");
    m_clock.start();
    m_doneMs = -1;
    m_tick.start();
    emit runChanged();
    if (s_demo) {
        // Pictures: Your files measured at once, as the board's computer has it
        if (kind == QLatin1String("room")) {
            m_room = QVariantMap{{"size", 276e9}, {"used", 182e9}, {"min", 205e9}, {"max", 275e9}, {"names", QStringList{QStringLiteral("Archive")}}};
            m_running = false;
            m_finished = true;
            m_stage = QStringLiteral("done");
            m_tick.stop();
            emit runChanged();
            return;
        }
        // Pictures: copying runs a few seconds and ends as the board draws it
        if (kind == QLatin1String("copy")) {
            m_message = tr("Copying your files: 12.4 GB of 38.2 GB");
            m_stage = QStringLiteral("copy");
            m_pct = 41;
            m_stagePct = 34;
        }
        return;
    }
    m_buffer.clear();
    m_helper = new QProcess(this);
    m_helper->setProcessChannelMode(QProcess::SeparateChannels);
    connect(m_helper, &QProcess::readyReadStandardOutput, this, &Setup::readHelper);
    connect(m_helper, &QProcess::finished, this, [this](int code) { helperDone(code); });
    connect(m_helper, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) helperDone(127);
    });
    // The helper's own words for copying files off, and for making Your files smaller
    const QString command = kind == QLatin1String("copy") ? QStringLiteral("copy-files") : kind == QLatin1String("room") ? QStringLiteral("files-room")
                          : kind == QLatin1String("shrink") ? QStringLiteral("shrink-files") : kind;
    startHelperProcess(m_helper, QStringList{command} + args);
    // Every install reads standard input to its end (swap=, the parts, the
    // carry lines): it's closed even when there's nothing to say
    if (!input.isEmpty()) m_helper->write(input);
    m_helper->closeWriteChannel();
}

void Setup::readHelper()
{
    m_buffer += m_helper->readAllStandardOutput();
    int nl;
    bool changed = false;
    while ((nl = m_buffer.indexOf('\n')) >= 0) {
        const QByteArray line = m_buffer.left(nl);
        m_buffer.remove(0, nl + 1);
        const QJsonObject o = QJsonDocument::fromJson(line).object();
        if (o.isEmpty()) continue;
        if (o.contains("error")) {
            m_error = o.value("error").toString();
            m_errorKind = o.value("kind").toString();
        } else if (o.value("ok").toBool()) {
            m_finished = true;
            m_version = o.value("version").toString();
            m_mok = o.value("mok").toString();
            if (o.contains("carried")) m_carried = {{"items", o.value("carried").toVariant()}, {"wifi", o.value("wifi").toString()}};
            if (m_runKind == QLatin1String("copy")) m_copied = o.toVariantMap();
            if (m_runKind == QLatin1String("room")) m_room = o.toVariantMap();
            if (m_runKind == QLatin1String("shrink")) m_shrunk = o.toVariantMap();
            m_stage = QStringLiteral("done");
            m_pct = m_stagePct = 100;
        } else if (o.contains("stage")) {
            m_stage = o.value("stage").toString();
            m_pct = o.value("pct").toInt();
            m_stagePct = o.value("stagePct").toInt();
            m_message = o.value("message").toString();
        }
        changed = true;
    }
    if (changed) emit runChanged();
}

void Setup::helperDone(int exitCode)
{
    if (m_helper) {
        readHelper();
        m_helper->deleteLater();
        m_helper = nullptr;
    }
    m_running = false;
    m_tick.stop();
    m_doneMs = m_clock.elapsed();
    if (!m_finished && m_error.isEmpty())
        m_error = exitCode == 126 || exitCode == 127
                      ? (m_runKind == QLatin1String("copy") ? tr("Copying files needs an administrator’s permission, and it wasn’t given.")
                         : m_runKind == QLatin1String("room") || m_runKind == QLatin1String("shrink") ? tr("Making Your files smaller needs an administrator’s permission, and it wasn’t given.")
                                                            : tr("Installing needs an administrator’s permission, and it wasn’t given."))
                      : tr("The helper stopped without saying why.");
    emit runChanged();
    refresh();
}

int Setup::elapsed() const
{
    if (m_demoElapsed >= 0) return m_demoElapsed;
    if (m_doneMs >= 0) return int(m_doneMs / 1000);
    return m_clock.isValid() ? int(m_clock.elapsed() / 1000) : 0;
}

int Setup::secondsLeft() const
{
    if (s_demo) return m_finished ? 0 : 180;
    if (!m_running || m_pct < 10) return -1;
    const int e = elapsed();
    return e * (100 - m_pct) / qMax(1, m_pct);
}

void Setup::restart()
{
    if (s_demo) return;
    QProcess::startDetached(QStringLiteral("systemctl"), {QStringLiteral("reboot"), QStringLiteral("--no-wall")});
}

void Setup::powerOff()
{
    if (s_demo) return;
    QProcess::startDetached(QStringLiteral("systemctl"), {QStringLiteral("poweroff"), QStringLiteral("--no-wall")});
}

void Setup::leave(int code)
{
    if (m_running) return;
    QCoreApplication::exit(code);
}

QString Setup::gb(double bytes) const
{
    const double g = bytes / 1e9;
    if (g < 1) return tr("%1 MB").arg(qMax(1, qRound(bytes / 1e6)));
    if (g >= 1000) return tr("%1 TB").arg(QString::number(g / 1000, 'f', g >= 10000 ? 0 : 1));
    if (g >= 100 || qAbs(g - qRound(g)) < 0.05) return tr("%1 GB").arg(qRound(g));
    return tr("%1 GB").arg(QString::number(g, 'f', 1));
}

// The design board's computer: a Samsung SSD with Windows 11 on it (and, for
// Repair, a Zirah that no longer starts), and the SanDisk stick
void Setup::loadDemo()
{
    const double G = 1e9;
    m_code = QStringLiteral("472916");
    // Board PcCheck's laptop: 10 work, 3 after a step, 1 not yet
    m_check = {{"found", true}, {"made", QLocale().toString(QDate(2026, 12, 28), QLocale::ShortFormat)}, {"works", 10}, {"step", 3}, {"notyet", 1}, {"untried", 0},
               {"verdicts", QVariantList{"works", "works", "step", "works", "works", "step", "works", "works", "works", "works", "step", "works", "notyet", "works"}},
               {"steps", QVariantList{"addon:nvidia", "radio-bluetooth", "bitlocker"}}};
    m_facts = {{"battery", QVariantMap{{"present", true}, {"percent", 84}, {"charging", true}, {"onPower", true}}},
               {"uefi", true}, {"secureBoot", true}, {"secureBootCapable", true}, {"mokEnrolled", false}, {"memoryBytes", 16 * G},
               {"tpm", true}, {"tpmVersion", "2"}, {"version", "1.5"}, {"stick", "SanDisk Ultra"}, {"sealed", true}};
    // Pictures of Secure Boot's other cases: off now (Zirah gets the PC
    // ready), Zirah's key trusted already, and firmware without Secure Boot
    if (s_step.endsWith(QLatin1String("-sboff"))) m_facts["secureBoot"] = false;
    if (s_step.endsWith(QLatin1String("-trusted"))) m_facts["mokEnrolled"] = true;
    if (s_step.endsWith(QLatin1String("-nosb"))) { m_facts["secureBoot"] = false; m_facts["secureBootCapable"] = false; }
    // A beta's first page
    if (s_step.endsWith(QLatin1String("-beta"))) m_facts["stage"] = QStringLiteral("beta");
    // Intel RST hiding an SSD: beside the one Zirah sees (-rst), or the only one (-rstonly)
    if (s_step.endsWith(QLatin1String("-rst")) || s_step.endsWith(QLatin1String("-rstonly"))) m_facts["hiddenSsds"] = 1;
    const QVariantMap ssd{
        {"path", "/dev/nvme0n1"}, {"name", "nvme0n1"}, {"model", "Samsung SSD 980"}, {"size", 512 * G}, {"removable", false},
        {"transport", "nvme"}, {"table", "gpt"}, {"isBootDisk", false}, {"inUse", false},
        {"windows", QVariantMap{{"found", true}, {"version", "Windows 11"}, {"bitlocker", false}, {"hibernated", false},
                                {"fastStartup", false}, {"partition", "/dev/nvme0n1p3"}, {"size", 511 * G}, {"used", 214 * G},
                                {"minSize", 226 * G}, {"gapAfter", 0}, {"espSize", 0.1 * G}, {"espFree", 0.07 * G}}},
        {"zirah", QVariantMap{{"found", true}, {"versions", QVariantList{"1.5", "1.4"}}, {"slots", 2}, {"dataBytes", 182 * G},
                               {"encrypted", true},
                               {"kernels", QVariantList{QVariantMap{{"version", "1.5"}, {"triesLeft", 0}, {"triesDone", 3}},
                                                        QVariantMap{{"version", "1.4"}, {"triesLeft", 0}, {"triesDone", 3}}}}}},
        {"freeBytes", 0}, {"minBytes", 40 * G}, {"canInstall", true}, {"canInstallBeside", true}, {"besideWhy", ""},
        {"besideMaxBytes", 282 * G}};
    const QVariantMap stick{{"path", "/dev/sda"}, {"name", "sda"}, {"model", "SanDisk Ultra"}, {"size", 32 * G}, {"removable", true},
                            {"transport", "usb"}, {"table", "gpt"}, {"isBootDisk", true}, {"inUse", true},
                            {"windows", QVariantMap{{"found", false}}},
                            {"zirah", QVariantMap{{"found", true}, {"versions", QVariantList{"1.5"}}}},
                            {"freeBytes", 0}, {"minBytes", 40 * G}, {"canInstall", false}, {"canInstallBeside", false},
                            {"besideWhy", "Zirah runs from this disk."}, {"besideMaxBytes", 0}};
    // A drive plugged in to copy files onto (Repair's "Copy your files")
    const QVariantMap drive{{"path", "/dev/sdb"}, {"name", "sdb"}, {"model", "Samsung T7"}, {"size", 1000 * G}, {"removable", true},
                            {"transport", "usb"}, {"table", "gpt"}, {"isBootDisk", false}, {"inUse", false},
                            {"partitions", QVariantList{QVariantMap{{"path", "/dev/sdb1"}, {"number", 1}, {"fs", "exfat"}, {"label", "T7"},
                                                                    {"size", 1000 * G}, {"used", 391 * G}, {"free", 609 * G}}}},
                            {"windows", QVariantMap{{"found", false}}}, {"zirah", QVariantMap{{"found", false}}},
                            {"freeBytes", 0}, {"minBytes", 40 * G}, {"canInstall", true}, {"canInstallBeside", false},
                            {"besideWhy", "Windows wasn’t found on this disk."}, {"besideMaxBytes", 0}};
    m_disks = {ssd, stick};
    if (s_step.startsWith(QLatin1String("cop"))) m_disks.append(drive);
    if (s_step.endsWith(QLatin1String("-rstonly"))) m_disks = {stick};
    // "Choose my own", as the design board "InstallerOwn" draws it: a 1 TB disk with Windows 11,
    // Ubuntu and empty space (--step own, room, parts, check), and a 2 TB disk with GNOME OS,
    // whose parts are marked as Zirah marks its own (--step cant)
    if (s_step.startsWith(QLatin1String("own")) || s_step.startsWith(QLatin1String("room")) || s_step.startsWith(QLatin1String("parts"))
        || s_step.startsWith(QLatin1String("check")) || s_step.startsWith(QLatin1String("cant"))) {
        const double M = 1024.0 * 1024.0;
        auto part = [](int n, const char *path, double start, double size, const char *type, const char *fs, const char *label,
                       const char *role, const char *system, double used, double free) {
            return QVariantMap{{"path", path}, {"number", n}, {"start", start}, {"size", size}, {"type", type}, {"fs", fs},
                               {"label", label}, {"role", role}, {"system", system}, {"used", used > 0 ? QVariant(used) : QVariant()},
                               {"free", free > 0 ? QVariant(free) : QVariant()}, {"windowsBoot", QString::fromLatin1(path) == u"/dev/nvme0n1p1"},
                               {"canShrink", QString::fromLatin1(role) == u"windows"}};
        };
        const char *esp = "c12a7328-f81f-11d2-ba4b-00a0c93ec93b", *msr = "e3c9e316-0b5c-4db8-817d-f92df00215ae",
                   *bd = "ebd0a0a2-b9e5-4433-87c0-68b6b72699c7", *re = "de94bba4-06d1-4d40-a16a-bfd50179d6ac",
                   *lx = "0fc63daf-8483-4772-8e79-3d69d8477de4";
        const QVariantMap win{{"found", true}, {"version", "Windows 11"}, {"bitlocker", false}, {"hibernated", false},
                              {"fastStartup", false}, {"partition", "/dev/nvme0n1p3"}, {"size", 440 * G}, {"used", 296 * G},
                              {"minSize", 310 * G}, {"gapAfter", 0}, {"espSize", 100 * M}, {"espFree", 70 * M},
                              {"readable", true}, {"ntfsTools", true}};
        const double end = 1000 * G - 34 * 512;
        const QVariantMap own{
            {"path", "/dev/nvme0n1"}, {"name", "nvme0n1"}, {"model", "Samsung SSD 990 PRO"}, {"size", 1000 * G}, {"removable", false},
            {"transport", "nvme"}, {"table", "gpt"}, {"isBootDisk", false}, {"inUse", false},
            {"partitions", QVariantList{part(1, "/dev/nvme0n1p1", 1 * M, 100 * M, esp, "vfat", "EFI system partition", "esp", "", 30 * M, 70 * M),
                                        part(2, "/dev/nvme0n1p2", 101 * M, 16 * M, msr, "", "Microsoft reserved partition", "msr", "", 0, 0),
                                        part(3, "/dev/nvme0n1p3", 117 * M, 440 * G, bd, "ntfs", "Basic data partition", "windows", "", 296 * G, 144 * G),
                                        part(4, "/dev/nvme0n1p4", 117 * M + 440 * G, 1 * G, re, "ntfs", "", "winre", "", 0, 0),
                                        part(5, "/dev/nvme0n1p5", 117 * M + 441 * G, 160 * G, lx, "ext4", "", "linux", "Ubuntu 22.04", 41 * G, 119 * G)}},
            {"windows", win}, {"zirah", QVariantMap{{"found", false}}},
            {"freeBytes", end - (117 * M + 601 * G)}, {"minBytes", 40 * G}, {"canInstall", true}, {"canInstallBeside", true},
            {"besideWhy", ""}, {"besideMaxBytes", 120 * G}, {"canInstallOwn", true}, {"ownWhy", ""}, {"sector", 512},
            {"firstUsable", 1 * M}, {"lastUsable", end}, {"ukiBytes", 84 * M}, {"filesMinBytes", 30 * G}, {"maxPlaces", 4}};
        const QVariantMap cant{
            {"path", "/dev/nvme1n1"}, {"name", "nvme1n1"}, {"model", "WD_BLACK SN770"}, {"size", 2000 * G}, {"removable", false},
            {"transport", "nvme"}, {"table", "gpt"}, {"isBootDisk", false}, {"inUse", false},
            {"partitions", QVariantList{part(1, "/dev/nvme1n1p1", 1 * M, 600 * M, esp, "vfat", "", "esp", "", 200 * M, 400 * M),
                                        part(2, "/dev/nvme1n1p2", 601 * M, 1200 * G, "b921b045-1df0-41c3-af44-4c6f280d3fae", "btrfs", "root-arm64",
                                             "conflict", "GNOME OS", 412 * G, 788 * G)}},
            {"windows", QVariantMap{{"found", false}}}, {"zirah", QVariantMap{{"found", false}}},
            {"freeBytes", 799 * G}, {"minBytes", 40 * G}, {"canInstall", true}, {"canInstallBeside", false},
            {"besideWhy", "Windows wasn’t found on this disk."}, {"besideMaxBytes", 0}, {"canInstallOwn", true}, {"ownWhy", ""},
            {"sector", 512}, {"firstUsable", 1 * M}, {"lastUsable", 2000 * G - 34 * 512}, {"ukiBytes", 84 * M},
            {"filesMinBytes", 30 * G}, {"maxPlaces", 4}};
        m_disks = s_step.startsWith(QLatin1String("cant")) ? QVariantList{cant, own, stick} : QVariantList{own, cant, stick};
    }
    m_mok = QStringLiteral("queued");
    if (s_step.endsWith(QLatin1String("-trusted"))) m_mok = QStringLiteral("enrolled");
    // Pictures of the later steps: halfway through copying, or done
    if (s_step == QLatin1String("copying")) {
        m_runKind = QStringLiteral("copy");
        m_running = true;
        m_stage = QStringLiteral("copy");
        m_pct = 41;
        m_stagePct = 34;
        m_message = QStringLiteral("Copying your files: 12.4 GB of 38.2 GB");
        m_demoElapsed = 95;
    } else if (s_step == QLatin1String("copied")) {
        m_runKind = QStringLiteral("copy");
        m_finished = true;
        m_stage = QStringLiteral("done");
        m_pct = m_stagePct = 100;
        m_copied = {{"files", 18342}, {"bytes", 38.2 * G}, {"skipped", 0}, {"folder", "Zirah files 2026-12-03"}, {"people", 2}};
        m_demoElapsed = 412;
    } else if (s_step == QLatin1String("installing")) {
        m_runKind = QStringLiteral("install");
        m_running = true;
        m_stage = QStringLiteral("copy");
        m_pct = 48;
        m_stagePct = 62;
        m_message = QStringLiteral("Copying Zirah 1.5");
        m_demoElapsed = 170;
    } else if (s_step.startsWith(QLatin1String("done")) || s_step.startsWith(QLatin1String("restart"))) {
        m_runKind = QStringLiteral("install");
        m_finished = true;
        m_stage = QStringLiteral("done");
        m_pct = m_stagePct = 100;
        m_version = QStringLiteral("1.5");
        m_demoElapsed = 348;
        if (s_stick) m_carried = {{"items", QStringList{"language", "keyboard", "timezone", "wifi"}}, {"wifi", "Home"}};
    }
    if (s_stick) m_wifiName = QStringLiteral("Home");
}
