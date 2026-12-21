#include "earbuds.h"

#include "earbudsbus.h"

#include <QDateTime>
#include <QFile>

namespace
{
constexpr int kHold = 1500;      // ms a change made here is shown before the service's word counts again

// Kept by the service itself; everything else is the earbuds' own (in "set")
bool ours(const QString &key)
{
    return key == QLatin1String("pause") || key == QLatin1String("bySelf") || key == QLatin1String("headsetMode");
}
}

Earbuds::Earbuds(QObject *parent) : QObject(parent)
{
    if (const QString sample = qEnvironmentVariable("ZIRAH_EARBUDS_SAMPLE"); !sample.isEmpty()) {
        m_sample = m_known = true;
        QFile f(sample);
        if (f.open(QIODevice::ReadOnly)) m_said = QJsonDocument::fromJson(f.readAll()).object().value(QLatin1String("status")).toObject().toVariantMap();
        m_status = m_said;
        return;
    }
    m_refresh.setSingleShot(true);
    m_refresh.setInterval(80);
    connect(&m_refresh, &QTimer::timeout, this, &Earbuds::fetch);
    m_flush.setSingleShot(true);
    m_flush.setInterval(120);
    connect(&m_flush, &QTimer::timeout, this, &Earbuds::flush);
    m_settle.setSingleShot(true);
    m_settle.setInterval(kHold + 50);
    connect(&m_settle, &QTimer::timeout, this, &Earbuds::show);
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.connect(earbuds::bus::kService, earbuds::bus::kPath, earbuds::bus::kInterface, QStringLiteral("Changed"), this, SLOT(refresh()));
    bus.connect(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"), QStringLiteral("org.freedesktop.DBus"),
                QStringLiteral("NameOwnerChanged"), this, SLOT(onOwnerChanged(QString, QString, QString)));
    if (earbuds::bus::running()) refresh();
}

void Earbuds::look()
{
    if (m_sample || m_asked) return;
    m_asked = true;
    refresh();
}

void Earbuds::onOwnerChanged(const QString &name, const QString &, const QString &now)
{
    if (name != earbuds::bus::kService) return;
    if (!now.isEmpty()) { refresh(); return; }
    // It went away: nothing is known about any of them
    m_said.clear();
    m_mine.clear();
    m_waiting.clear();
    m_known = false;
    show();
}

void Earbuds::refresh()
{
    if (!m_sample && !m_refresh.isActive()) m_refresh.start();
}

void Earbuds::fetch()
{
    if (!m_asked && !earbuds::bus::running()) return;
    earbuds::bus::call(this, QStringLiteral("Status"), {}, [this](const QJsonValue &v, const QString &err) {
        if (!err.isEmpty()) { m_known = false; m_error = err; emit changed(); return; }
        if (genuine && !genuine()) return;
        m_said = v.toObject().toVariantMap();
        m_known = true;
        show();
    });
}

// What the service said, with what was just changed here on top
void Earbuds::show()
{
    m_status = m_said;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    m_mine.removeIf([now](const Mine &m) { return now - m.at > kHold; });
    if (!m_mine.isEmpty()) {
        QVariantList pairs = m_status.value(QStringLiteral("pairs")).toList();
        for (QVariant &v : pairs) {
            QVariantMap p = v.toMap();
            for (const Mine &m : std::as_const(m_mine)) {
                if (p.value(QStringLiteral("address")).toString() != m.address) continue;
                if (ours(m.key)) { p.insert(m.key, m.value != 0); continue; }
                QVariantMap s = p.value(QStringLiteral("set")).toMap();
                s.insert(m.key, m.value);
                p.insert(QStringLiteral("set"), s);
            }
            v = p;
        }
        m_status.insert(QStringLiteral("pairs"), pairs);
        m_settle.start();
    }
    emit changed();
}

QVariantMap Earbuds::now() const
{
    QVariantMap first;
    for (const QVariant &v : pairs()) {
        const QVariantMap p = v.toMap();
        if (!p.value(QStringLiteral("connected")).toBool()) continue;
        if (p.value(QStringLiteral("ready")).toBool()) return p;
        if (first.isEmpty()) first = p;
    }
    return first;
}

QVariantMap Earbuds::pair(const QString &address) const
{
    for (const QVariant &v : pairs())
        if (const QVariantMap p = v.toMap(); p.value(QStringLiteral("address")).toString().compare(address, Qt::CaseInsensitive) == 0) return p;
    return {};
}

void Earbuds::set(const QString &address, const QString &key, int value)
{
    const Mine mine{address, key, value, QDateTime::currentMSecsSinceEpoch()};
    m_mine.removeIf([&](const Mine &m) { return m.address == address && m.key == key; });
    m_mine.append(mine);
    if (m_sample) { show(); return; }
    show();
    m_waiting.insert(address + QLatin1Char('/') + key, mine);
    if (!m_flush.isActive()) m_flush.start();
}

void Earbuds::flush()
{
    const auto waiting = std::exchange(m_waiting, {});
    for (const Mine &m : waiting) send(QStringLiteral("Set"), {m.address, m.key, m.value});
}

void Earbuds::send(const QString &method, const QVariantList &args)
{
    if (m_sample) return;
    m_error.clear();
    earbuds::bus::call(this, method, QJsonArray::fromVariantList(args), [this](const QJsonValue &, const QString &err) {
        m_error = err;
        if (!err.isEmpty()) m_mine.clear();      // it didn't happen: show what is
        show();
        refresh();
    });
}

void Earbuds::askSerials(const QString &address)
{
    if (m_sample) {
        m_serials.insert(address, QVariantList{QStringLiteral("F4KEXAMPLE01"), QStringLiteral("H7LEXAMPLE02"), QStringLiteral("H7LEXAMPLE03")});
        emit serialsChanged();
        return;
    }
    earbuds::bus::call(this, QStringLiteral("Serials"), {address}, [this, address](const QJsonValue &v, const QString &err) {
        m_error = err;
        if (err.isEmpty()) m_serials.insert(address, v.toArray().toVariantList());
        emit serialsChanged();
        emit changed();
    });
}

void Earbuds::clearError()
{
    m_error.clear();
    emit changed();
}
