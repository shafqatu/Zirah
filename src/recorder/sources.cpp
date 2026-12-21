#include "sources.h"

#include "basics.h"
#include "capture.h"

#include <pipewire/extensions/metadata.h>
#include <pipewire/pipewire.h>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>

#include <cmath>
#include <mutex>

namespace Rec
{
namespace
{
int bitsOf(const QString &format)
{
    if (format.startsWith(QLatin1String("S16")) || format.startsWith(QLatin1String("U16")) || format.startsWith(QLatin1String("S8"))) return 16;
    return format.isEmpty() ? 16 : 24;   // S24, S32, F32: more than 16
}

QString kindOf(const QString &name, const QHash<QString, QString> &props)
{
    if (props.value(QStringLiteral("device.api")) == QLatin1String("bluez5") || name.startsWith(QLatin1String("bluez_"))) return QStringLiteral("bluetooth");
    if (props.value(QStringLiteral("device.bus")) == QLatin1String("usb") || name.contains(QLatin1String("usb"))) return QStringLiteral("usb");
    // Made by a program (a loopback, a filter), not a sound card: no device behind it
    if (props.value(QStringLiteral("media.class")).contains(QLatin1String("Virtual"))
        || (!props.contains(QStringLiteral("device.id")) && !props.contains(QStringLiteral("device.api")) && !props.contains(QStringLiteral("api.alsa.path"))))
        return QStringLiteral("virtual");
    if ((props.value(QStringLiteral("device.profile.name")) + name).contains(QLatin1String("line"), Qt::CaseInsensitive)) return QStringLiteral("line");
    return QStringLiteral("mic");
}

QString detailOf(const QString &kind, int channels, int rate)
{
    const QString ch = channels == 1 ? QObject::tr("mono") : channels == 2 ? QObject::tr("stereo") : QObject::tr("%1 channels").arg(channels);
    const QString khz = rate > 0 ? QObject::tr("%1 kHz").arg(rate % 1000 ? QString::number(rate / 1000.0, 'f', 1) : QString::number(rate / 1000)) : QString();
    if (kind == QLatin1String("bluetooth")) return QObject::tr("Bluetooth · lower quality while in use");
    if (kind == QLatin1String("usb")) return QObject::tr("USB · %1").arg(khz.isEmpty() ? ch : ch + QStringLiteral(" · ") + khz);
    if (kind == QLatin1String("line")) return QObject::tr("Line in · %1").arg(ch);
    if (kind == QLatin1String("virtual")) return QObject::tr("Virtual · %1").arg(ch);
    return QObject::tr("Built in · %1").arg(ch);
}

QString nameIn(const char *json)
{
    // The "default" metadata keeps {"name": "alsa_input…"}
    return json ? QJsonDocument::fromJson(QByteArray(json)).object().value(QLatin1String("name")).toString() : QString();
}
}

// PipeWire's registry on its own thread loop: audio nodes as they come and
// go, and the "default" metadata's default input and output
struct Sources::Registry
{
    struct Node
    {
        QString name;
        QHash<QString, QString> props;
    };
    Sources *q = nullptr;
    pw_thread_loop *loop = nullptr;
    pw_context *context = nullptr;
    pw_core *core = nullptr;
    spa_hook coreListener{};
    pw_registry *registry = nullptr;
    spa_hook registryListener{};
    pw_proxy *metadata = nullptr;
    spa_hook metadataListener{};
    int syncSeq = -1;
    std::atomic<bool> synced{false};

    std::mutex lock;   // what follows is read by the window's thread
    QHash<uint32_t, Node> nodes;
    QString defaultSink, defaultSource;

    void changed()
    {
        QMetaObject::invokeMethod(q, [q = q] { q->m_settle.start(); }, Qt::QueuedConnection);
    }

    static void onGlobal(void *data, uint32_t id, uint32_t, const char *type, uint32_t, const spa_dict *props)
    {
        auto *r = static_cast<Registry *>(data);
        if (!props) return;
        if (qstrcmp(type, PW_TYPE_INTERFACE_Metadata) == 0) {
            const char *name = spa_dict_lookup(props, PW_KEY_METADATA_NAME);
            if (r->metadata || qstrcmp(name, "default") != 0) return;
            static const pw_metadata_events events = {.version = PW_VERSION_METADATA_EVENTS, .property = &Registry::onProperty};
            r->metadata = static_cast<pw_proxy *>(pw_registry_bind(r->registry, id, type, PW_VERSION_METADATA, 0));
            if (r->metadata) pw_metadata_add_listener(reinterpret_cast<pw_metadata *>(r->metadata), &r->metadataListener, &events, r);
            return;
        }
        if (qstrcmp(type, PW_TYPE_INTERFACE_Node) != 0) return;
        const char *cls = spa_dict_lookup(props, PW_KEY_MEDIA_CLASS);
        if (!cls || !QByteArray(cls).startsWith("Audio/")) return;
        Node n;
        const spa_dict_item *item;
        spa_dict_for_each(item, props) n.props.insert(QString::fromUtf8(item->key), QString::fromUtf8(item->value));
        n.name = n.props.value(QStringLiteral(PW_KEY_NODE_NAME));
        {
            std::lock_guard<std::mutex> l(r->lock);
            r->nodes.insert(id, n);
        }
        r->changed();
    }

    static void onGlobalRemove(void *data, uint32_t id)
    {
        auto *r = static_cast<Registry *>(data);
        bool had;
        {
            std::lock_guard<std::mutex> l(r->lock);
            had = r->nodes.remove(id) > 0;
        }
        if (had) r->changed();
    }

    static int onProperty(void *data, uint32_t subject, const char *key, const char *, const char *value)
    {
        auto *r = static_cast<Registry *>(data);
        if (subject != PW_ID_CORE) return 0;
        {
            std::lock_guard<std::mutex> l(r->lock);
            if (!key) {
                r->defaultSink.clear();
                r->defaultSource.clear();
            } else if (qstrcmp(key, "default.audio.sink") == 0) {
                r->defaultSink = nameIn(value);
            } else if (qstrcmp(key, "default.audio.source") == 0) {
                r->defaultSource = nameIn(value);
            } else {
                return 0;
            }
        }
        r->changed();
        return 0;
    }

    static void onDone(void *data, uint32_t id, int seq)
    {
        auto *r = static_cast<Registry *>(data);
        if (id == PW_ID_CORE && seq == r->syncSeq) r->synced = true;
    }

    bool start()
    {
        pw_init(nullptr, nullptr);
        loop = pw_thread_loop_new("zirah-recorder-sources", nullptr);
        context = loop ? pw_context_new(pw_thread_loop_get_loop(loop), nullptr, 0) : nullptr;
        core = context ? pw_context_connect(context, nullptr, 0) : nullptr;
        if (!core) return false;
        static const pw_core_events coreEvents = {.version = PW_VERSION_CORE_EVENTS, .done = &Registry::onDone};
        static const pw_registry_events registryEvents = {.version = PW_VERSION_REGISTRY_EVENTS, .global = &Registry::onGlobal,
                                                          .global_remove = &Registry::onGlobalRemove};
        pw_core_add_listener(core, &coreListener, &coreEvents, this);
        registry = pw_core_get_registry(core, PW_VERSION_REGISTRY, 0);
        pw_registry_add_listener(registry, &registryListener, &registryEvents, this);
        syncSeq = pw_core_sync(core, PW_ID_CORE, 0);
        return pw_thread_loop_start(loop) == 0;
    }

    ~Registry()
    {
        if (loop) pw_thread_loop_stop(loop);
        if (metadata) {
            spa_hook_remove(&metadataListener);
            pw_proxy_destroy(metadata);
        }
        if (registry) {
            spa_hook_remove(&registryListener);
            pw_proxy_destroy(reinterpret_cast<pw_proxy *>(registry));
        }
        if (core) {
            spa_hook_remove(&coreListener);
            pw_core_disconnect(core);
        }
        if (context) pw_context_destroy(context);
        if (loop) pw_thread_loop_destroy(loop);
    }
};

Sources::Sources(QObject *parent) : QObject(parent)
{
    m_settle.setSingleShot(true);
    m_settle.setInterval(150);
    connect(&m_settle, &QTimer::timeout, this, &Sources::rebuild);
    m_registry = std::make_unique<Registry>();
    m_registry->q = this;
    if (!m_registry->start()) m_registry.reset();
}

Sources::~Sources()
{
    stopMeters();
    m_registry.reset();
}

Sources *Sources::instance()
{
    static Sources *one = new Sources;
    return one;
}

Sources *Sources::create(QQmlEngine *, QJSEngine *)
{
    QJSEngine::setObjectOwnership(instance(), QJSEngine::CppOwnership);
    return instance();
}

void Sources::setWatching(bool on)
{
    if (on == m_watching) return;
    m_watching = on;
    emit watchingChanged();
}

void Sources::refresh()
{
    if (!m_demo) rebuild();
}

void Sources::refreshNow()
{
    if (m_demo || !m_registry) return;
    // A round trip to PipeWire: everything it knew before has been told by then
    pw_thread_loop_lock(m_registry->loop);
    m_registry->synced = false;
    m_registry->syncSeq = pw_core_sync(m_registry->core, PW_ID_CORE, m_registry->syncSeq);
    pw_thread_loop_unlock(m_registry->loop);
    QElapsedTimer t;
    t.start();
    while (!m_registry->synced && t.elapsed() < 3000) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    rebuild();
}

void Sources::rebuild()
{
    if (m_demo || !m_registry) return;
    QHash<uint32_t, Registry::Node> nodes;
    QString defSink, defSource;
    {
        std::lock_guard<std::mutex> l(m_registry->lock);
        nodes = m_registry->nodes;
        defSink = m_registry->defaultSink;
        defSource = m_registry->defaultSource;
    }
    QVariantList inputs;
    QString outLabel, firstSink, firstSinkLabel;
    int outBits = 16, firstSinkBits = 16;
    QList<uint32_t> ids = nodes.keys();
    std::sort(ids.begin(), ids.end());
    for (uint32_t id : std::as_const(ids)) {
        const Registry::Node &n = nodes[id];
        const QString cls = n.props.value(QStringLiteral(PW_KEY_MEDIA_CLASS));
        if (n.name.isEmpty() || n.name.startsWith(QLatin1String("zirah-recorder"))) continue;
        QString label = n.props.value(QStringLiteral(PW_KEY_NODE_DESCRIPTION));
        if (label.isEmpty()) label = n.props.value(QStringLiteral(PW_KEY_NODE_NICK));
        if (label.isEmpty()) label = n.name;
        const int bits = bitsOf(n.props.value(QStringLiteral("audio.format")));
        int channels = n.props.value(QStringLiteral("audio.channels")).toInt();
        if (channels <= 0) channels = n.props.value(QStringLiteral("audio.position")).count(u',') + 1;
        const int rate = n.props.value(QStringLiteral("audio.rate")).toInt();
        if (cls == QLatin1String("Audio/Sink")) {
            if (firstSink.isEmpty()) {
                firstSink = n.name;
                firstSinkLabel = label;
                firstSinkBits = bits;
            }
            if (n.name == defSink) {
                outLabel = label;
                outBits = bits;
            }
            continue;
        }
        if (!cls.startsWith(QLatin1String("Audio/Source")) && cls != QLatin1String("Audio/Duplex")) continue;
        const QString kind = kindOf(n.name, n.props);
        inputs << QVariantMap{{"name", n.name}, {"label", label}, {"detail", detailOf(kind, channels, rate)}, {"kind", kind},
                              {"channels", std::clamp(channels, 1, 2)}, {"rate", rate}, {"bits", bits}, {"isDefault", n.name == defSource}};
    }
    // No default chosen (or it's gone): the first one is what PipeWire uses
    if (outLabel.isEmpty() && !firstSink.isEmpty()) {
        defSink = firstSink;
        outLabel = firstSinkLabel;
        outBits = firstSinkBits;
    }
    bool haveDefault = false;
    for (const QVariant &v : std::as_const(inputs)) haveDefault = haveDefault || v.toMap().value("isDefault").toBool();
    if (!haveDefault && !inputs.isEmpty()) {
        QVariantMap first = inputs.first().toMap();
        first.insert("isDefault", true);
        inputs[0] = first;
        defSource = first.value("name").toString();
    }
    if (inputs == m_inputs && defSource == m_defaultInput && defSink == m_defaultOutput && outLabel == m_outputLabel && m_available) return;
    m_inputs = inputs;
    m_defaultInput = defSource;
    m_defaultOutput = defSink;
    m_outputLabel = outLabel;
    m_outputBits = outBits;
    m_available = true;
    emit changed();
    if (m_metering) {
        stopMeters();
        startMeters();
    }
}

QVariantMap Sources::input(const QString &name) const
{
    const QString want = name.isEmpty() ? m_defaultInput : name;
    for (const QVariant &v : m_inputs)
        if (v.toMap().value("name").toString() == want) return v.toMap();
    return {};
}

void Sources::setDemo(const QVariantList &inputs, const QVariantMap &levels)
{
    m_demo = true;
    stopMeters();
    m_inputs = inputs;
    m_available = true;
    for (const QVariant &v : inputs)
        if (v.toMap().value("isDefault").toBool()) m_defaultInput = v.toMap().value("name").toString();
    m_outputLabel = tr("Speakers");
    m_defaultOutput = QStringLiteral("demo-speakers");
    m_levels = levels;
    emit changed();
    emit levelsChanged();
}

void Sources::setMetering(bool on)
{
    if (on == m_metering) return;
    m_metering = on;
    if (on && !m_demo) startMeters();
    else if (!on) stopMeters();
    emit meteringChanged();
}

void Sources::startMeters()
{
    // A mono stream for each source and one for this computer's sound; each
    // says its loudest moment about ten times a second
    auto meter = [this](const QString &key, const CaptureInput &in) {
        auto cap = std::make_unique<Capture>();
        auto peak = std::make_shared<float>(0.0f);
        auto count = std::make_shared<int>(0);
        QString why;
        const bool ok = cap->start({in}, 1, [this, key, peak, count](const float *x, int frames) {
            for (int i = 0; i < frames; ++i) *peak = std::max(*peak, std::abs(x[i]));
            *count += frames;
            if (*count < kRate / 10) return;
            const double db = *peak > 0 ? std::max(-90.0, 20 * std::log10(double(*peak))) : -90.0;
            *peak = 0;
            *count = 0;
            QMetaObject::invokeMethod(this, [this, key, db] {
                // Rises at once, falls slowly
                const double old = m_levels.value(key, -90.0).toDouble();
                m_levels.insert(key, std::max(db, old - 6.0));
                emit levelsChanged();
            }, Qt::QueuedConnection);
        }, &why);
        if (ok) m_meters.push_back(std::move(cap));
    };
    for (const QVariant &v : std::as_const(m_inputs)) {
        const QString name = v.toMap().value("name").toString();
        meter(name, CaptureInput{name, false, 1.0f});
    }
    if (m_meterComputer && !m_defaultOutput.isEmpty()) meter(QStringLiteral("computer"), CaptureInput{QString(), true, 1.0f});
}

void Sources::setMeterComputer(bool on)
{
    if (on == m_meterComputer) return;
    m_meterComputer = on;
    if (m_metering && !m_demo) {
        stopMeters();
        startMeters();
    }
    emit meteringChanged();
}

void Sources::stopMeters()
{
    for (auto &m : m_meters) m->stop();
    m_meters.clear();
    if (!m_demo && !m_levels.isEmpty()) {
        m_levels.clear();
        emit levelsChanged();
    }
}
}
