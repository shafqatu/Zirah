#include "fingerprints.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace
{
const QString kService = QStringLiteral("org.zirah.Security");
const QString kPath = QStringLiteral("/org/zirah/Security/Fingers");
const QString kIface = QStringLiteral("org.zirah.Security.Fingers1");

QDBusMessage method(const QString &name, const QVariantList &args = {})
{
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kIface, name);
    m.setArguments(args);
    return m;
}

// A refusal in plain words (the shell's card was cancelled, too many fingers…)
QString why(const QDBusMessage &r)
{
    const QString n = r.errorName();
    if (n.endsWith(QLatin1String("AccessDenied"))) return QObject::tr("Not changed: the password wasn’t given.");
    if (n.endsWith(QLatin1String("LimitsExceeded"))) return QObject::tr("Up to 5 fingers each. Remove one first.");
    if (n.endsWith(QLatin1String("ServiceUnknown")) || n.endsWith(QLatin1String("UnknownObject")))
        return QObject::tr("Fingerprints aren’t available: the security service isn’t answering.");
    return r.errorMessage();
}
}   // namespace

FingerprintsStatus::FingerprintsStatus(QObject *parent) : QObject(parent)
{
    // Pictures for the docs: made-up people from a file, nothing asked of the system
    if (const QString sample = qEnvironmentVariable("ZIRAH_FINGERS_SAMPLE"); !sample.isEmpty()) {
        QFile f(sample);
        if (f.open(QIODevice::ReadOnly)) {
            const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
            m_status = o.value(QLatin1String("status")).toObject().toVariantMap();
            m_people = o.value(QLatin1String("people")).toArray().toVariantList();
            m_log = o.value(QLatin1String("log")).toArray().toVariantList();
            const QJsonObject e = o.value(QLatin1String("enroll")).toObject();
            if (!e.isEmpty()) {
                m_enrollState = e.value(QLatin1String("state")).toString(QStringLiteral("touch"));
                m_enrollFinger = e.value(QLatin1String("finger")).toString();
                m_stage = e.value(QLatin1String("stage")).toInt();
                m_stages = e.value(QLatin1String("stages")).toInt();
                m_touches = e.value(QLatin1String("touches")).toArray().toVariantList();
            }
            const QJsonObject test = o.value(QLatin1String("test")).toObject();
            m_testState = test.value(QLatin1String("state")).toString();
            m_testSeconds = test.value(QLatin1String("seconds")).toDouble();
        }
        m_sample = true;
        return;
    }
    QDBusConnection bus = QDBusConnection::systemBus();
    bus.connect(kService, kPath, kIface, QStringLiteral("Changed"), this, SLOT(onChanged()));
    bus.connect(kService, kPath, kIface, QStringLiteral("Enroll"), this, SLOT(onEnroll(QString,QString,QString)));
    bus.connect(kService, kPath, kIface, QStringLiteral("State"), this, SLOT(onState(QString,QString,QString)));
    refresh();
}

QString FingerprintsStatus::fingerLabel(const QString &finger)
{
    static const QHash<QString, QString> names{
        {QStringLiteral("left-thumb"), tr("Left thumb")}, {QStringLiteral("left-index-finger"), tr("Left index")},
        {QStringLiteral("left-middle-finger"), tr("Left middle")}, {QStringLiteral("left-ring-finger"), tr("Left ring")},
        {QStringLiteral("left-little-finger"), tr("Left little finger")}, {QStringLiteral("right-thumb"), tr("Right thumb")},
        {QStringLiteral("right-index-finger"), tr("Right index")}, {QStringLiteral("right-middle-finger"), tr("Right middle")},
        {QStringLiteral("right-ring-finger"), tr("Right ring")}, {QStringLiteral("right-little-finger"), tr("Right little finger")}};
    return names.value(finger, finger);
}

void FingerprintsStatus::onChanged() { refresh(); }

void FingerprintsStatus::refresh()
{
    if (m_sample) return;
    QDBusConnection bus = QDBusConnection::systemBus();
    auto *w = new QDBusPendingCallWatcher(bus.asyncCall(method(QStringLiteral("Status")), 5000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<QString> r = *w;
        m_status = r.isError() ? QVariantMap() : QJsonDocument::fromJson(r.value().toUtf8()).object().toVariantMap();
        emit changed();
        if (!m_status.value(QStringLiteral("admin")).toBool()) return;
        // Administrators: everyone's fingers and the last 30 days
        QDBusConnection bus = QDBusConnection::systemBus();
        auto *p = new QDBusPendingCallWatcher(bus.asyncCall(method(QStringLiteral("People")), 5000), this);
        connect(p, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *p) {
            p->deleteLater();
            const QDBusPendingReply<QString> r = *p;
            if (!r.isError()) m_people = QJsonDocument::fromJson(r.value().toUtf8()).array().toVariantList();
            emit changed();
        });
    });
    auto *l = new QDBusPendingCallWatcher(bus.asyncCall(method(QStringLiteral("Log")), 5000), this);
    connect(l, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *l) {
        l->deleteLater();
        const QDBusPendingReply<QString> r = *l;
        if (!r.isError()) m_log = QJsonDocument::fromJson(r.value().toUtf8()).array().toVariantList();
        emit changed();
    });
}

void FingerprintsStatus::setError(const QString &e)
{
    m_error = e;
    emit changed();
}

void FingerprintsStatus::call(const QString &name, const QVariantList &args, const QString &what, bool longWait)
{
    if (m_sample) return;
    m_busy = true;
    setError({});
    // A password question may wait on the shell's card: up to five minutes
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(method(name, args), longWait ? 5 * 60 * 1000 : 30000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, what](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        m_busy = false;
        const bool ok = r.type() != QDBusMessage::ErrorMessage;
        if (!ok) setError(why(r));
        else emit changed();
        emit done(what, ok);
        refresh();
    });
}

void FingerprintsStatus::enroll(const QString &finger, const QString &name)
{
    if (m_sample) return;
    m_enrollFinger = finger;
    m_enrollState = QStringLiteral("asking");
    m_stage = 0;
    m_stages = m_status.value(QStringLiteral("reader")).toMap().value(QStringLiteral("stages")).toInt();
    m_touches.clear();
    emit enrollChanged();
    setError({});
    auto *w = new QDBusPendingCallWatcher(
        QDBusConnection::systemBus().asyncCall(method(QStringLiteral("FingerEnroll"), {finger, name}), 5 * 60 * 1000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<QString> r = *w;
        if (r.isError()) {
            m_enrollState = QStringLiteral("idle");
            setError(why(r.reply()));
            emit enrollChanged();
            return;
        }
        m_enrollToken = r.value();
        if (m_enrollState == QLatin1String("asking")) m_enrollState = QStringLiteral("touch");
        emit enrollChanged();
    });
}

void FingerprintsStatus::onEnroll(const QString &token, const QString &state, const QString &json)
{
    // Signals can come before the reply that names the token: take the first while asking
    if (m_enrollToken.isEmpty() && m_enrollState == QLatin1String("asking")) m_enrollToken = token;
    if (token != m_enrollToken) return;
    const QJsonObject o = QJsonDocument::fromJson(json.toUtf8()).object();
    m_stage = o.value(QLatin1String("stage")).toInt(m_stage);
    if (o.value(QLatin1String("stages")).toInt() > 0) m_stages = o.value(QLatin1String("stages")).toInt();
    const QString result = o.value(QLatin1String("result")).toString();
    if (state == QLatin1String("touch") || state == QLatin1String("retry"))
        m_touches.append(QVariantMap{{"ok", state == QLatin1String("touch")}, {"result", result}});
    m_enrollState = state == QLatin1String("touch") || state == QLatin1String("retry") ? QStringLiteral("touch") : state;
    if (state == QLatin1String("done") || state == QLatin1String("failed")) m_enrollToken.clear();
    if (state == QLatin1String("failed") && result != QLatin1String("cancelled")) {
        setError(result == QLatin1String("enroll-duplicate") ? tr("That finger is set up already (maybe as another one).")
                 : result == QLatin1String("enroll-data-full") ? tr("The reader is full: remove a finger first.")
                 : result == QLatin1String("enroll-disconnected") ? tr("The reader went away. Plug it in and try again.")
                                                                  : tr("That didn’t work. Try again."));
    }
    emit enrollChanged();
}

void FingerprintsStatus::stopEnroll()
{
    if (!m_enrollToken.isEmpty()) QDBusConnection::systemBus().asyncCall(method(QStringLiteral("FingerEnrollStop"), {m_enrollToken}));
    m_enrollToken.clear();
    resetEnroll();
}

void FingerprintsStatus::resetEnroll()
{
    if (m_sample) return;
    m_enrollState = QStringLiteral("idle");
    m_stage = 0;
    m_touches.clear();
    m_enrollFinger.clear();
    emit enrollChanged();
}

void FingerprintsStatus::rename(const QString &finger, const QString &name) { call(QStringLiteral("FingerRename"), {finger, name}, QStringLiteral("rename")); }
void FingerprintsStatus::remove(const QString &finger) { call(QStringLiteral("FingerRemove"), {finger}, QStringLiteral("remove"), true); }
void FingerprintsStatus::removeOf(const QString &user) { call(QStringLiteral("FingerRemoveOf"), {user}, QStringLiteral("removeOf"), true); }
void FingerprintsStatus::setPlace(const QString &place, bool on) { call(QStringLiteral("SetPlace"), {place, on}, QStringLiteral("place"), on); }
void FingerprintsStatus::setComputer(bool on) { call(QStringLiteral("SetComputer"), {on}, QStringLiteral("computer"), true); }

void FingerprintsStatus::usePassword() { call(QStringLiteral("UsePassword"), {}, QStringLiteral("password"), true); }

void FingerprintsStatus::test()
{
    m_testState = QStringLiteral("waiting");
    m_testSeconds = 0;
    emit testChanged();
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(method(QStringLiteral("Test")), 10000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<QString> r = *w;
        if (r.isError()) {
            m_testState.clear();
            setError(tr("No finger to test here now."));
        } else {
            m_testToken = r.value();
        }
        emit testChanged();
    });
}

void FingerprintsStatus::stopTest()
{
    if (!m_testToken.isEmpty()) QDBusConnection::systemBus().asyncCall(method(QStringLiteral("TestStop"), {m_testToken}));
    m_testToken.clear();
    m_testState.clear();
    emit testChanged();
}

void FingerprintsStatus::onState(const QString &token, const QString &state, const QString &json)
{
    if (token.isEmpty() || token != m_testToken) return;
    const QJsonObject o = QJsonDocument::fromJson(json.toUtf8()).object();
    if (state == QLatin1String("stopped")) {
        // A miss ends a test; keep showing it
        if (m_testState != QLatin1String("missed")) m_testState.clear();
        m_testToken.clear();
    } else {
        m_testState = state;
        if (state == QLatin1String("matched")) m_testSeconds = o.value(QLatin1String("seconds")).toDouble();
    }
    emit testChanged();
}
