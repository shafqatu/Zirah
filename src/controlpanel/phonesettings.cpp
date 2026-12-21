#include "phonesettings.h"
#include "phonebus.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>

PhoneSettings::PhoneSettings(QObject *parent) : QObject(parent)
{
    const QString sample = qEnvironmentVariable("ZIRAH_PHONE_SAMPLE");
    if (!sample.isEmpty()) {
        m_sample = m_running = true;
        QFile f(sample);
        if (f.open(QIODevice::ReadOnly)) m_status = QJsonDocument::fromJson(f.readAll()).object().value(QLatin1String("status")).toObject().toVariantMap();
        return;
    }
    QDBusConnection::sessionBus().connect(phone::bus::kService, phone::bus::kPath, phone::bus::kInterface, QStringLiteral("Changed"), this, SLOT(refresh()));
    m_refresh.setSingleShot(true);
    m_refresh.setInterval(150);
    connect(&m_refresh, &QTimer::timeout, this, [this] {
        // (The page starts the service: D-Bus activation on the first call)
        phone::bus::call(this, QStringLiteral("Status"), {}, [this](const QJsonValue &v, const QString &err) {
            m_running = err.isEmpty();
            if (err.isEmpty()) m_status = v.toObject().toVariantMap();
            emit changed();
        });
    });
    refresh();
}

void PhoneSettings::refresh()
{
    if (!m_sample && !m_refresh.isActive()) m_refresh.start();
}

void PhoneSettings::call(const QString &method, const QVariantList &args)
{
    if (m_sample) return;
    phone::bus::call(this, method, QJsonArray::fromVariantList(args), [this](const QJsonValue &, const QString &err) {
        m_error = err;
        emit changed();
        refresh();
    });
}

void PhoneSettings::setShare(const QString &phone, const QString &key, bool on) { call(QStringLiteral("SetShare"), {phone, key, on}); }
void PhoneSettings::setApp(const QString &phone, const QString &app, bool on) { call(QStringLiteral("SetApp"), {phone, app, on}); }
void PhoneSettings::setKeep(const QString &mode) { call(QStringLiteral("SetKeep"), {mode}); }
void PhoneSettings::setName(const QString &name) { call(QStringLiteral("SetName"), {name}); }
void PhoneSettings::unlink(const QString &phone) { call(QStringLiteral("Unlink"), {phone}); }
void PhoneSettings::forget(const QString &phone) { call(QStringLiteral("Forget"), {phone}); }
void PhoneSettings::useHere() { call(QStringLiteral("UseHere"), {3600}); }
void PhoneSettings::forgetHotspot(const QString &network) { call(QStringLiteral("ForgetHotspot"), {network}); }

void PhoneSettings::openApp(const QString &page, const QString &phone)
{
    QStringList args;
    if (!page.isEmpty()) args << QStringLiteral("--page") << page;
    if (!phone.isEmpty()) args << QStringLiteral("--phone") << phone;
    QProcess::startDetached(QStringLiteral("zirah-phone"), args);
}
