#include "client.h"
#include "phonebus.h"

#include <QDBusConnection>
#include <QFile>
#include <QJsonDocument>

PhoneClient::PhoneClient(QObject *parent) : QObject(parent)
{
    const QString sample = qEnvironmentVariable("ZIRAH_PHONE_SAMPLE");
    if (!sample.isEmpty()) { loadSample(sample); return; }
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.connect(phone::bus::kService, phone::bus::kPath, phone::bus::kInterface, QStringLiteral("Changed"), this, SLOT(refresh()));
    m_refresh.setSingleShot(true);
    m_refresh.setInterval(120);
    connect(&m_refresh, &QTimer::timeout, this, [this] {
        call(QStringLiteral("Status"), {}, [this](const QJsonValue &v) {
            m_running = true;
            m_status = v.toObject().toVariantMap();
            const QVariantList list = phones();
            bool have = false;
            for (const QVariant &p : list) have = have || p.toMap().value(QStringLiteral("id")).toString() == m_current;
            if (!have) {
                m_current = list.isEmpty() ? QString() : list.first().toMap().value(QStringLiteral("id")).toString();
                m_threadId.clear();
                m_thread.clear();
                emit threadChanged();
            }
            // No phone linked: the window starts on "Can I see my phone's messages?"
            if (list.isEmpty() && m_page != QLatin1String("answer") && m_page != QLatin1String("works") && m_page != QLatin1String("link")) {
                m_page = QStringLiteral("answer");
                emit pageChanged();
            }
            // Still linking, but the engine isn't listening (it restarted, or its ten minutes ran out)
            if ((m_step == QLatin1String("android-app") || m_step == QLatin1String("android-key")) && !m_status.value(QStringLiteral("looking")).toBool())
                call(QStringLiteral("Look"), {true});
            emit statusChanged();
            emit currentChanged();
            refreshPage();
        });
    });
    // The service starts on the first call (D-Bus activation)
    refresh();
}

void PhoneClient::loadSample(const QString &path)
{
    m_sample = true;
    QFile f(path);
    if (f.open(QIODevice::ReadOnly)) m_sampleData = QJsonDocument::fromJson(f.readAll()).object();
    m_running = true;
    m_status = m_sampleData.value(QLatin1String("status")).toObject().toVariantMap();
    m_current = m_sampleData.value(QLatin1String("current")).toString();
    if (m_current.isEmpty() && !phones().isEmpty()) m_current = phones().first().toMap().value(QStringLiteral("id")).toString();
    m_page = m_sampleData.value(QLatin1String("page")).toString(QStringLiteral("messages"));
    m_step = m_sampleData.value(QLatin1String("step")).toString();
    m_sheet = m_sampleData.value(QLatin1String("sheet")).toString();
    m_threadId = m_sampleData.value(QLatin1String("threadId")).toString();
    m_pictures = m_sampleData.value(QLatin1String("pictures")).toObject().toVariantMap();
    refreshPage();
}

void PhoneClient::call(const QString &method, const QJsonArray &args, std::function<void(const QJsonValue &)> then)
{
    if (m_sample) return;
    phone::bus::call(this, method, args, [this, then](const QJsonValue &v, const QString &err) {
        if (!err.isEmpty()) { fail(err); return; }
        if (then) then(v);
    });
}

void PhoneClient::fail(const QString &why)
{
    m_error = why;
    emit errorChanged();
}

void PhoneClient::refresh()
{
    if (m_sample) return;
    if (!m_refresh.isActive()) m_refresh.start();
}

void PhoneClient::refreshPage()
{
    const QString id = m_current;
    if (m_sample) {
        m_threads = m_sampleData.value(QLatin1String("threads")).toObject().value(id).toArray().toVariantList();
        m_notes = m_sampleData.value(QLatin1String("notes")).toObject().value(id).toArray().toVariantList();
        m_calls = m_sampleData.value(QLatin1String("calls")).toObject().value(id).toArray().toVariantList();
        if (m_threadId.isEmpty() && !m_threads.isEmpty()) m_threadId = m_threads.first().toMap().value(QStringLiteral("id")).toString();
        m_thread = m_sampleData.value(QLatin1String("thread")).toObject().value(id).toObject().value(m_threadId).toObject().toVariantMap();
        emit threadsChanged();
        emit threadChanged();
        emit notesChanged();
        return;
    }
    if (id.isEmpty()) return;
    call(QStringLiteral("Threads"), {id}, [this, id](const QJsonValue &v) {
        if (id != m_current) return;
        m_threads = v.toArray().toVariantList();
        emit threadsChanged();
        // The newest conversation shows at first (not marked read until it's picked)
        if (m_threadId.isEmpty() && !m_threads.isEmpty()) {
            m_threadId = m_threads.first().toMap().value(QStringLiteral("id")).toString();
            call(QStringLiteral("Thread"), {id, m_threadId, false}, [this, id](const QJsonValue &t) {
                if (id != m_current) return;
                m_thread = t.toObject().toVariantMap();
                emit threadChanged();
            });
        }
    });
    if (!m_threadId.isEmpty())
        call(QStringLiteral("Thread"), {id, m_threadId, false}, [this, id](const QJsonValue &v) {
            if (id != m_current) return;
            m_thread = v.toObject().toVariantMap();
            emit threadChanged();
        });
    call(QStringLiteral("Notifications"), {id}, [this, id](const QJsonValue &v) {
        if (id != m_current) return;
        m_notes = v.toArray().toVariantList();
        emit notesChanged();
    });
    call(QStringLiteral("Calls"), {id}, [this, id](const QJsonValue &v) {
        if (id != m_current) return;
        m_calls = v.toArray().toVariantList();
        emit notesChanged();
    });
}

void PhoneClient::setCurrent(const QString &id)
{
    if (id == m_current) return;
    m_current = id;
    m_threadId.clear();
    m_thread.clear();
    m_threads.clear();
    m_notes.clear();
    emit currentChanged();
    emit threadChanged();
    emit threadsChanged();
    emit notesChanged();
    refreshPage();
}

QVariantMap PhoneClient::phone() const
{
    for (const QVariant &p : phones())
        if (p.toMap().value(QStringLiteral("id")).toString() == m_current) return p.toMap();
    return {};
}

void PhoneClient::setPage(const QString &p)
{
    if (p == m_page) return;
    m_page = p;
    // Linking starts at its first step (which listens for phones; a phone the
    // shell just linked goes on to what it shares: main.cpp). Leaving it stops listening.
    if (p == QLatin1String("link") && m_step.isEmpty())
        setStep(QStringLiteral("android-app"));
    else if (p != QLatin1String("link") && !m_step.isEmpty())
        setStep(QString());
    emit pageChanged();
}

void PhoneClient::setStep(const QString &s)
{
    if (s == m_step) return;
    m_step = s;
    // Linking an Android phone: unknown phones heard are shown while its steps are open
    const bool android = s.startsWith(QLatin1String("android"));
    call(QStringLiteral("Look"), {android && s != QLatin1String("android-allow")});
    if (s == QLatin1String("iphone-pair")) visible();
    emit pageChanged();
}

void PhoneClient::setSheet(const QString &s)
{
    if (s == m_sheet) return;
    m_sheet = s;
    emit pageChanged();
}

void PhoneClient::openThread(const QString &id)
{
    m_threadId = id;
    if (m_sample) {
        m_thread = m_sampleData.value(QLatin1String("thread")).toObject().value(m_current).toObject().value(id).toObject().toVariantMap();
        emit threadChanged();
        return;
    }
    call(QStringLiteral("Thread"), {m_current, id, false}, [this, id](const QJsonValue &v) {
        if (id != m_threadId) return;
        m_thread = v.toObject().toVariantMap();
        emit threadChanged();
    });
    call(QStringLiteral("MarkRead"), {m_current, id});
}

void PhoneClient::older() { if (!m_threadId.isEmpty()) call(QStringLiteral("Thread"), {m_current, m_threadId, true}); }

void PhoneClient::send(const QString &text, const QStringList &to)
{
    QJsonObject o{{"phone", m_current}, {"text", text}};
    if (to.isEmpty()) o.insert(QStringLiteral("thread"), m_threadId);
    else o.insert(QStringLiteral("to"), QJsonArray::fromStringList(to));
    call(QStringLiteral("Send"), {o}, [this](const QJsonValue &v) {
        if (!v.toString().isEmpty()) openThread(v.toString());
        emit sent();
    });
}

void PhoneClient::reply(const QString &note, const QString &text) { call(QStringLiteral("Reply"), {m_current, note, text}); }
void PhoneClient::act(const QString &note, const QString &action) { call(QStringLiteral("Act"), {m_current, note, action}); }
void PhoneClient::dismiss(const QString &note) { call(QStringLiteral("Dismiss"), {m_current, note}); }
void PhoneClient::ring(bool on) { call(QStringLiteral("Ring"), {m_current, on}); }
void PhoneClient::mute() { call(QStringLiteral("Mute"), {m_current}); }
void PhoneClient::media(const QString &action) { call(QStringLiteral("Media"), {m_current, action}); }
void PhoneClient::look(bool on) { call(QStringLiteral("Look"), {on}); }
void PhoneClient::addAddress(const QString &address) { call(QStringLiteral("AddAddress"), {address}); }
void PhoneClient::pair(const QString &id) { call(QStringLiteral("Pair"), {id}); }
void PhoneClient::answerPair(const QString &id, bool yes)
{
    call(QStringLiteral("AnswerPair"), {id, yes}, [this, id, yes](const QJsonValue &) {
        if (!yes) return;
        m_current = id;
        setStep(QStringLiteral("android-allow"));
        emit currentChanged();
    });
}
void PhoneClient::visible() { call(QStringLiteral("Visible"), {}); }
void PhoneClient::addIphone(const QString &address)
{
    call(QStringLiteral("AddIphone"), {address}, [this](const QJsonValue &v) {
        if (!v.toString().isEmpty()) m_current = v.toString();
        setStep(QStringLiteral("iphone-switches"));
        emit currentChanged();
    });
}
void PhoneClient::unlink(const QString &id) { call(QStringLiteral("Unlink"), {id}); }
void PhoneClient::setShare(const QString &key, bool on) { call(QStringLiteral("SetShare"), {m_current, key, on}); }
void PhoneClient::setApp(const QString &app, bool on) { call(QStringLiteral("SetApp"), {m_current, app, on}); }

void PhoneClient::picture(const QString &key)
{
    if (m_pictures.contains(key)) return;
    call(QStringLiteral("Picture"), {m_current, key}, [this, key](const QJsonValue &v) {
        const QString b64 = v.toString();
        if (b64.isEmpty()) {
            // Not here yet: the phone sends it; asked again in a moment
            if (++m_pictureTries[key] <= 20) QTimer::singleShot(1500, this, [this, key] { if (!m_pictures.contains(key)) picture(key); });
            return;
        }
        m_pictures.insert(key, QStringLiteral("data:image/jpeg;base64,") + b64);
        emit picturesChanged();
    });
}

void PhoneClient::findNames(const QString &query)
{
    if (m_sample) {
        emit namesFound(m_sampleData.value(QLatin1String("names")).toArray().toVariantList());
        return;
    }
    call(QStringLiteral("Names"), {m_current, query}, [this](const QJsonValue &v) { emit namesFound(v.toArray().toVariantList()); });
}
