#include "conditions.h"
#include "settings.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QTime>

static QString readLine(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QString::fromUtf8(f.read(256)).trimmed();
}

Conditions::Conditions(DownloadSettings *settings, QObject *parent) : QObject(parent), m_settings(settings)
{
    refresh();
    m_timer.setInterval(10000);
    connect(&m_timer, &QTimer::timeout, this, &Conditions::refresh);
    m_timer.start();
    connect(settings, &DownloadSettings::changed, this, &Conditions::changed);
}

void Conditions::refresh()
{
    bool metered = false;
    QString network;
    const QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    const QString mark = runtime + QStringLiteral("/zirah/metered");
    if (!runtime.isEmpty() && QFileInfo::exists(mark)) {
        metered = true;
        network = readLine(mark);   // the network's name, when the writer gives it
    }
    // Zirah's security service says what the network is (Control Panel ›
    // Network: metered or not, guessed for phone hotspots)
    if (!metered) {
        QFile f(QStringLiteral("/run/zirah-net/network.json"));
        if (f.open(QIODevice::ReadOnly)) {
            const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
            if (o.value(QLatin1String("metered")).toBool()) {
                metered = true;
                network = o.value(QLatin1String("name")).toString();
            }
        }
    }

    // Power: any mains or USB supply online means plugged in; batteries' charge averaged
    bool hasBattery = false, discharging = false, mains = false;
    int sum = 0, count = 0;
    const QDir dir(QStringLiteral("/sys/class/power_supply"));
    for (const QString &name : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QString base = dir.filePath(name) + u'/';
        const QString type = readLine(base + QStringLiteral("type"));
        if (type == QLatin1String("Battery")) {
            if (readLine(base + QStringLiteral("scope")) == QLatin1String("Device")) continue;   // a mouse's battery
            hasBattery = true;
            bool ok = false;
            const int cap = readLine(base + QStringLiteral("capacity")).toInt(&ok);
            if (ok) { sum += cap; ++count; }
            if (readLine(base + QStringLiteral("status")) == QLatin1String("Discharging")) discharging = true;
        } else if (type == QLatin1String("Mains") || type == QLatin1String("USB") || type == QLatin1String("USB_C")) {
            if (readLine(base + QStringLiteral("online")) == QLatin1String("1")) mains = true;
        }
    }
    const bool onBattery = hasBattery && discharging && !mains;
    const int percent = count ? sum / count : 100;
    const bool outside = outsideHours();
    if (metered != m_metered || network != m_network || hasBattery != m_hasBattery || onBattery != m_onBattery
        || percent != m_percent || outside != m_lastOutside) {
        m_metered = metered;
        m_network = network;
        m_hasBattery = hasBattery;
        m_onBattery = onBattery;
        m_percent = percent;
        m_lastOutside = outside;
        emit changed();
    }
}

bool Conditions::batteryLow() const
{
    return m_settings->batteryPause() && m_onBattery && m_percent < m_settings->batteryPercent();
}

bool Conditions::outsideHours() const
{
    return secondsUntilOpen() > 0;
}

int Conditions::secondsUntilOpen() const
{
    if (!m_settings->schedule()) return 0;
    const QTime from = QTime::fromString(m_settings->scheduleFrom(), QStringLiteral("HH:mm"));
    const QTime to = QTime::fromString(m_settings->scheduleTo(), QStringLiteral("HH:mm"));
    if (!from.isValid() || !to.isValid() || from == to) return 0;
    const int now = QTime::currentTime().msecsSinceStartOfDay() / 1000;
    const int f = from.msecsSinceStartOfDay() / 1000, t = to.msecsSinceStartOfDay() / 1000;
    const bool inside = f < t ? (now >= f && now < t) : (now >= f || now < t);   // 22:00–06:00 crosses midnight
    if (inside) return 0;
    const int wait = f - now;
    return wait > 0 ? wait : wait + 24 * 3600;
}
