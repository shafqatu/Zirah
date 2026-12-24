// SPDX-License-Identifier: GPL-3.0-or-later
#include "health.h"
#include "doctorapp.h"
#include "healthread.h"
#include "healthwords.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QSaveFile>
#include <QStandardPaths>
#include <QtConcurrent>

using namespace doctor::health;

static HealthCheck *g_health = nullptr;

namespace
{
QJsonObject readJson(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > 4 * 1024 * 1024) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}

QString historyDir()
{
    const QString d = qEnvironmentVariable("ZIRAH_DISK_HEALTH_DIR");
    return d.isEmpty() ? QStringLiteral("/var/lib/zirah/disk-health") : d;
}

QString batteryFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/zirah/doctor/battery.json");
}

struct Read
{
    Look look;
    QVariantMap battery;
};

Read readAll()
{
    Read r;
    Look &l = r.look;
    const QJsonObject report = diskhealth::read();
    l.reportRead = !report.isEmpty();
    const QVariantList all = disks(report);
    const QDate today = QDate::currentDate();
    for (const QVariant &v : all) {
        QVariantMap d = v.toMap();
        const QString key = d.value(QStringLiteral("key")).toString();
        if (!key.isEmpty() && !key.contains(u'/')) {
            const QJsonObject h = readJson(historyDir() + u'/' + key + QStringLiteral(".json"));
            const QVariantList warm = warmth(h);
            double hottest = 0;
            for (const QVariant &t : warm) hottest = qMax(hottest, t.toDouble());
            // The reading that tells how a disk starts to fail: bad blocks, else what it couldn't read back
            const QString field = d.contains(QStringLiteral("bad")) ? QStringLiteral("bad") : QStringLiteral("media");
            const QVariantList grew = growth(h, field, 8, today);
            d.insert(QStringLiteral("warmth"), warm);
            d.insert(QStringLiteral("hottest"), hottest);
            d.insert(QStringLiteral("growth"), grew);
            d.insert(QStringLiteral("growthOf"), field);
            const QDate since = historySince(h);
            d.insert(QStringLiteral("since"), since.isValid() ? QLocale().toString(since, QStringLiteral("d MMM yyyy")) : QString());
            l.growthOf.insert(key, QJsonArray::fromVariantList(grew));
        }
        l.disks << d;
    }
    l.backupSetUp = diskhealth::backupSetUp();

    // The battery, and Doctor's own sample of it for today
    l.battery = readBattery(qEnvironmentVariable("ZIRAH_POWER_TEST_ROOT"));
    const Battery &b = l.battery;
    QVariantMap m{{QStringLiteral("here"), b.here}};
    if (b.here) {
        const QString file = batteryFile();
        QJsonArray days = readJson(file).value(QLatin1String("days")).toArray();
        const QJsonArray now = remember(days, b, today);
        if (now != days) {
            QDir().mkpath(QFileInfo(file).absolutePath());
            QSaveFile f(file);
            if (f.open(QIODevice::WriteOnly)) {
                f.write(QJsonDocument(QJsonObject{{QStringLiteral("days"), now}}).toJson(QJsonDocument::Compact));
                f.commit();
            }
        }
        days = now;
        l.wear = wearPerMonth(days);
        QVariantList months;
        for (const QVariant &v : perMonth(days, 12)) {
            const QVariantMap p = v.toMap();
            const int month = p.value(QStringLiteral("month")).toString().mid(5, 2).toInt();
            months << QVariantMap{{QStringLiteral("label"), month >= 1 && month <= 12 ? QLocale().monthName(month, QLocale::ShortFormat) : QString()},
                                  {QStringLiteral("health"), qMin(100, p.value(QStringLiteral("health")).toInt())}};
        }
        m.insert(QStringLiteral("health"), b.health() >= 0 ? qMin(100, b.health()) : -1);
        m.insert(QStringLiteral("capacityText"), capacityWords(b));
        m.insert(QStringLiteral("cycles"), b.cycles);
        m.insert(QStringLiteral("capacity"), b.capacity);
        m.insert(QStringLiteral("status"), b.status);
        m.insert(QStringLiteral("limitSupported"), b.limitSupported);
        m.insert(QStringLiteral("limitOn"), b.limitSupported && b.limit > 0 && b.limit <= 80);
        m.insert(QStringLiteral("months"), months);
        m.insert(QStringLiteral("wear"), l.wear);
        m.insert(QStringLiteral("yearAgo"), healthOn(days, today.addDays(-365)));
        m.insert(QStringLiteral("model"), (b.maker + u' ' + b.model).simplified());
    }
    r.battery = m;
    return r;
}
}

HealthCheck::HealthCheck(QObject *parent) : DoctorArea(QStringLiteral("health"), parent) {}

HealthCheck *HealthCheck::instance()
{
    if (!g_health) g_health = new HealthCheck(qApp);
    QJSEngine::setObjectOwnership(g_health, QJSEngine::CppOwnership);
    return g_health;
}

void HealthCheck::look(bool forCheckUp)
{
    m_forCheckUp = m_forCheckUp || forCheckUp;
    if (m_busy) return;
    m_busy = true;
    emit changed();
    auto *w = new QFutureWatcher<Read>(this);
    connect(w, &QFutureWatcher<Read>::finished, this, [this, w] {
        w->deleteLater();
        const Read r = w->result();
        m_disks = r.look.disks;
        m_battery = r.battery;
        m_reportRead = r.look.reportRead;
        m_backupSetUp = r.look.backupSetUp;
        m_findings = findings(r.look);
        m_fine = fine(r.look);
        setGlance(doctor::health::glance(r.look));
        m_busy = false;
        m_read = true;
        emit changed();
        if (m_forCheckUp) {
            m_forCheckUp = false;
            finishCheckUp(m_findings, m_fine);
        }
    });
    w->setFuture(QtConcurrent::run(readAll));
}

void HealthCheck::checkUp()
{
    setChecking(true);
    emit checkUpProgress(tr("Reading the disks’ own reports and the battery"), -1);
    look(true);
}

void HealthCheck::stopCheckUp()
{
    if (!m_forCheckUp) return;
    m_forCheckUp = false;
    finishCheckUp(m_findings, m_fine);
}

void HealthCheck::refreshGlance() { look(false); }

void HealthCheck::act(const QString &name)
{
    if (name == QLatin1String("backup")) {
        diskhealth::backUpNow();
        if (diskhealth::backupSetUp()) DoctorApp::instance()->say(tr("Backing up now, the most important folders first."));
    }
}
