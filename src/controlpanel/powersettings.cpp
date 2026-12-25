#include "powersettings.h"
#include "backlight.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QProcess>
#include <QStandardPaths>

namespace {
const QString kHelper = QStringLiteral("/usr/libexec/zirah/zirah-power-helper");
const QString kButtons = QStringLiteral("/etc/systemd/logind.conf.d/60-zirah-power.conf");
const QString kState = QStringLiteral("/var/lib/zirah/power.conf");
const QString kNow = QStringLiteral("/run/zirah/power");          // what's in force (zirah-power-helper)

QString readText(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).trimmed() : QString();
}

QString sessionPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/session.json");
}
}   // namespace

PowerSettings::PowerSettings(QObject *parent) : QObject(parent)
{
    m_hasLid = !QDir(sys(QStringLiteral("/proc/acpi/button/lid"))).entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty();
    refresh();
    // The charge moves while the page is open (watching): read every 10 s
    // then, not for as long as Control Panel runs (on many laptops each read
    // wakes the battery's controller)
    m_tick.setInterval(10000);
    connect(&m_tick, &QTimer::timeout, this, &PowerSettings::batteryTick);
}

void PowerSettings::setWatching(bool on)
{
    if (on == m_tick.isActive()) return;
    if (on) {
        batteryTick();   // as it is now, after a time away from the page
        m_tick.start();
    } else {
        m_tick.stop();
    }
    emit watchingChanged();
}

void PowerSettings::batteryTick()
{
    const QVariantMap before = m_battery;
    const QString mode = m_modeNow, why = m_modeWhy;
    const int bright = m_brightness;
    readBattery();
    readModes();
    readBrightness();
    if (m_battery != before || mode != m_modeNow || why != m_modeWhy || bright != m_brightness) emit changed();
}

QString PowerSettings::sys(const QString &path) const
{
    static const QString root = qEnvironmentVariable("ZIRAH_POWER_TEST_ROOT");
    return root.isEmpty() ? path : root + path;
}

void PowerSettings::refresh()
{
    readBattery();
    readModes();
    readBrightness();
    readButtons();
    QFile f(sessionPath());
    m_idle = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object().value(QLatin1String("power")).toObject() : QJsonObject();
    emit changed();
}

void PowerSettings::readBattery()
{
    m_battery = {{"present", false}};
    const QDir ps(sys(QStringLiteral("/sys/class/power_supply")));
    for (const QString &name : ps.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::System)) {
        const QString d = ps.filePath(name) + u'/';
        // The computer's own battery, not a mouse's or headphones'
        if (readText(d + QStringLiteral("type")) != QLatin1String("Battery") || readText(d + QStringLiteral("scope")) == QLatin1String("Device")) continue;
        const QString status = readText(d + QStringLiteral("status"));
        const QString state = status == QLatin1String("Charging") ? QStringLiteral("charging") : status == QLatin1String("Full") ? QStringLiteral("full")
                            : status == QLatin1String("Not charging") ? QStringLiteral("not-charging") : QStringLiteral("discharging");
        // Energy (µWh) or charge (µAh), whichever the battery reports
        double now = readText(d + QStringLiteral("energy_now")).toDouble(), full = readText(d + QStringLiteral("energy_full")).toDouble();
        double design = readText(d + QStringLiteral("energy_full_design")).toDouble(), rate = readText(d + QStringLiteral("power_now")).toDouble();
        if (now <= 0) {
            now = readText(d + QStringLiteral("charge_now")).toDouble(); full = readText(d + QStringLiteral("charge_full")).toDouble();
            design = readText(d + QStringLiteral("charge_full_design")).toDouble(); rate = readText(d + QStringLiteral("current_now")).toDouble();
        }
        QString time;
        if (rate > 0 && now > 0) {
            const int minutes = int(60.0 * (state == QLatin1String("charging") ? (full - now) : now) / rate);
            const QString t = minutes >= 60 ? tr("%1 h %2 min").arg(minutes / 60).arg(minutes % 60) : tr("%1 min").arg(minutes);
            time = state == QLatin1String("charging") ? tr("full in about %1").arg(t) : tr("about %1 left").arg(t);
        }
        const QString threshold = readText(d + QStringLiteral("charge_control_end_threshold"));
        m_battery = {{"present", true}, {"percent", readText(d + QStringLiteral("capacity")).toInt()}, {"state", state}, {"time", time},
                     {"health", design > 0 && full > 0 ? qRound(100.0 * full / design) : -1},
                     {"cycles", readText(d + QStringLiteral("cycle_count")).toInt()},
                     {"limitSupported", !threshold.isEmpty()}, {"limitOn", !threshold.isEmpty() && threshold.toInt() <= 80}};
        return;
    }
}

void PowerSettings::readModes()
{
    m_modes.clear();
    // The processor's energy preference (intel_pstate, amd-pstate), or the
    // computer's own platform profile
    const QString epp = readText(sys(QStringLiteral("/sys/devices/system/cpu/cpufreq/policy0/energy_performance_available_preferences")));
    const QString profiles = readText(sys(QStringLiteral("/sys/firmware/acpi/platform_profile_choices")));
    if (epp.contains(QLatin1String("power")) || profiles.contains(QLatin1String("low-power")) || profiles.contains(QLatin1String("quiet")))
        m_modes << QStringLiteral("power-saver");
    if (!epp.isEmpty() || !profiles.isEmpty()) m_modes << QStringLiteral("balanced");
    if (epp.contains(QLatin1String("performance")) || profiles.contains(QLatin1String("performance"))) m_modes << QStringLiteral("performance");
    if (m_modes.size() < 2) m_modes.clear();
    m_mode = QStringLiteral("balanced");
    m_modeBattery.clear();
    m_saverAt = 20;
    m_backgroundWaits = true;
    m_deepSaving = true;
    for (const QString &line : readText(kState).split(u'\n')) {
        if (line.startsWith(QLatin1String("mode="))) m_mode = line.mid(5).trimmed();
        if (line.startsWith(QLatin1String("mode-battery="))) m_modeBattery = line.mid(13).trimmed();
        if (line.startsWith(QLatin1String("saver-at="))) m_saverAt = line.mid(9).trimmed().toInt();
        if (line.startsWith(QLatin1String("background="))) m_backgroundWaits = line.mid(11).trimmed() != QLatin1String("go");
        if (line.startsWith(QLatin1String("deep="))) m_deepSaving = line.mid(5).trimmed() != QLatin1String("off");
    }
    // As the helper takes it when nobody chose one (power-helper.cpp, batteryMode)
    if (m_modeBattery.isEmpty()) m_modeBattery = m_mode == QLatin1String("power-saver") ? m_mode : QStringLiteral("balanced");
    m_modeNow = m_battery.value("present").toBool() && m_battery.value("state") == QLatin1String("discharging") ? m_modeBattery : m_mode;
    m_modeWhy = QStringLiteral("chosen");
    for (const QString &line : readText(kNow).split(u'\n')) {
        if (line.startsWith(QLatin1String("mode="))) m_modeNow = line.mid(5).trimmed();
        if (line.startsWith(QLatin1String("why="))) m_modeWhy = line.mid(4).trimmed();
    }
}

void PowerSettings::readBrightness()
{
    m_brightness = zirah::backlight::read(sys({})).percent();
}

void PowerSettings::readButtons()
{
    m_lid = QStringLiteral("sleep");
    m_powerButton = QStringLiteral("menu");
    for (const QString &line : readText(kButtons).split(u'\n')) {
        if (const QLatin1String pre("# zirah-lid: "); line.startsWith(pre)) m_lid = line.mid(pre.size()).trimmed();
        if (const QLatin1String pre("# zirah-power-button: "); line.startsWith(pre)) m_powerButton = line.mid(pre.size()).trimmed();
    }
}

QVariantMap PowerSettings::idle() const
{
    // The shell's own defaults when nothing was chosen (src/shell/sessionsettings.cpp)
    const bool laptop = m_battery.value("present").toBool();
    QVariantMap m{{"screenOffBattery", laptop ? 120 : 600}, {"screenOffAC", 600}, {"sleepBattery", laptop ? 900 : 0}, {"sleepAC", laptop ? 3600 : 0},
                  {"batteryHz", 1}, {"batteryDim", 1}, {"batteryPlain", 1}};
    for (auto it = m_idle.begin(); it != m_idle.end(); ++it) m.insert(it.key(), it.value().toInt());
    return m;
}

void PowerSettings::helper(const QStringList &args)
{
    m_busy = true;
    m_error.clear();
    emit changed();
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p](int code) {
        p->deleteLater();
        m_busy = false;
        if (code != 0) {
            const QString why = QString::fromUtf8(p->readAllStandardError()).trimmed();
            m_error = code == 126 || code == 127 ? tr("Nothing changed: it wasn’t allowed.") : why.isEmpty() ? tr("That didn’t work.") : why;
        }
        refresh();
        // The shell takes the power button back, or leaves it to the system
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (bus.interface()->isServiceRegistered(QStringLiteral("org.zirah.Shell"))) {
            QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Shell"), QStringLiteral("/org/zirah/Shell"),
                                                            QStringLiteral("org.zirah.Shell"), QStringLiteral("SetPower"));
            m << QStringLiteral("powerButton") << 0;
            bus.call(m, QDBus::NoBlock);
        }
    });
    p->start(QStringLiteral("pkexec"), QStringList{kHelper} + args);
}

void PowerSettings::setMode(const QString &mode)
{
    if (!m_modes.contains(mode) || mode == m_mode) return;
    helper({QStringLiteral("mode"), mode});
}

void PowerSettings::setModeBattery(const QString &mode)
{
    if (!m_modes.contains(mode)) return;
    helper({QStringLiteral("on-battery"), QStringLiteral("mode"), mode});
}

void PowerSettings::setSaverAt(int percent)
{
    if (percent == m_saverAt) return;
    helper({QStringLiteral("on-battery"), QStringLiteral("saver-at"), QString::number(percent)});
}

void PowerSettings::setBackgroundWaits(bool on)
{
    if (on == m_backgroundWaits) return;
    helper({QStringLiteral("on-battery"), QStringLiteral("background"), on ? QStringLiteral("wait") : QStringLiteral("go")});
}

void PowerSettings::setDeepSaving(bool on)
{
    if (on == m_deepSaving) return;
    helper({QStringLiteral("on-battery"), QStringLiteral("deep"), on ? QStringLiteral("on") : QStringLiteral("off")});
}

void PowerSettings::setChargeLimit(bool on) { helper({QStringLiteral("charge-limit"), on ? QStringLiteral("on") : QStringLiteral("off")}); }

void PowerSettings::setLid(const QString &what)
{
    if (!QStringList{"sleep", "lock", "nothing"}.contains(what)) return;
    helper({QStringLiteral("buttons"), what, m_powerButton});
}

void PowerSettings::setPowerButton(const QString &what)
{
    if (!QStringList{"menu", "sleep", "shutdown"}.contains(what)) return;
    helper({QStringLiteral("buttons"), m_lid, what});
}

void PowerSettings::setIdle(const QString &key, int seconds)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.interface()->isServiceRegistered(QStringLiteral("org.zirah.Shell"))) {
        QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Shell"), QStringLiteral("/org/zirah/Shell"),
                                                        QStringLiteral("org.zirah.Shell"), QStringLiteral("SetPower"));
        m << key << seconds;
        bus.call(m, QDBus::Block, 3000);
    }
    m_idle.insert(key, seconds);
    emit changed();
}
