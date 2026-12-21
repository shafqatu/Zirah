// zirah-portal-testclient: plays an app asking to see the screen, and reads
// the frames it gets. Not installed; tests/run-tests.sh drives it.
//
//   zirah-portal-testclient cast [--direct] [--types N] [--cursor N] [--persist N]
//                                 [--seconds S] [--stop-after S] [--min-frames N] [--app-id ID]
//       --direct      call the backend's own interface (org.freedesktop.impl.portal.*)
//                     instead of going through xdg-desktop-portal
//       --stop-after  call org.zirah.ScreenShare.Stop() after S seconds and wait for Closed
//   zirah-portal-testclient screenshot [--interactive] [--direct]
//   zirah-portal-testclient pickcolor [--direct]
//   zirah-portal-testclient access [--direct]     (through the portal: the camera's question)
//
// Prints one JSON line with what happened; exits 0 when it went as expected.
#include "dbustypes.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingReply>
#include <QDBusUnixFileDescriptor>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>
#include <QUrl>

#include <pipewire/pipewire.h>
#include <spa/param/video/format-utils.h>
#include <spa/pod/builder.h>

#include <atomic>
#include <cstdio>
#include <unistd.h>

using namespace portal;

namespace
{
const QString kDesktop = QStringLiteral("org.freedesktop.portal.Desktop");
const QString kBackend = QStringLiteral("org.freedesktop.impl.portal.desktop.zirah");
const QString kPath = QStringLiteral("/org/freedesktop/portal/desktop");

QJsonObject g_report;
bool g_direct = false;
int g_token = 0;

[[noreturn]] void finish(bool ok)
{
    g_report.insert(QStringLiteral("ok"), ok);
    std::printf("%s\n", QJsonDocument(g_report).toJson(QJsonDocument::Compact).constData());
    std::fflush(stdout);
    std::_Exit(ok ? 0 : 1);
}

QString senderPart()
{
    QString s = QDBusConnection::sessionBus().baseService().mid(1);
    s.replace('.', '_');
    return s;
}

// Waits for org.freedesktop.portal.Request::Response on one path
class ResponseWaiter : public QObject
{
    Q_OBJECT

  public:
    uint code = 99;
    QVariantMap results;
    bool got = false;
    explicit ResponseWaiter(const QString &path)
    {
        QDBusConnection::sessionBus().connect(kDesktop, path, QStringLiteral("org.freedesktop.portal.Request"),
                                              QStringLiteral("Response"), this, SLOT(onResponse(uint, QVariantMap)));
    }
    bool wait(int ms)
    {
        QEventLoop loop;
        connect(this, &ResponseWaiter::arrived, &loop, &QEventLoop::quit);
        QTimer::singleShot(ms, &loop, &QEventLoop::quit);
        if (!got) loop.exec();
        return got;
    }
  signals:
    void arrived();
  public slots:
    void onResponse(uint c, const QVariantMap &r)
    {
        code = c;
        results = r;
        got = true;
        emit arrived();
    }
};

class ClosedWaiter : public QObject
{
    Q_OBJECT

  public:
    bool got = false;
    ClosedWaiter(const QString &service, const QString &path, const QString &interface)
    {
        QDBusConnection::sessionBus().connect(service, path, interface, QStringLiteral("Closed"), this, SLOT(onClosed()));
    }
    bool wait(int ms)
    {
        QEventLoop loop;
        connect(this, &ClosedWaiter::arrived, &loop, &QEventLoop::quit);
        QTimer::singleShot(ms, &loop, &QEventLoop::quit);
        if (!got) loop.exec();
        return got;
    }
  signals:
    void arrived();
  public slots:
    void onClosed()
    {
        got = true;
        emit arrived();
    }
};

// One portal call that answers through a Request: either the frontend's
// (call, then wait for Response) or the backend's own (the reply is the answer)
struct Outcome { uint code = 99; QVariantMap results; QString error; };

Outcome frontendCall(const QString &interface, const QString &method, QVariantList args, QVariantMap options)
{
    const QString token = QStringLiteral("t%1").arg(++g_token);
    options.insert(QStringLiteral("handle_token"), token);
    args << options;
    const QString path = QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2").arg(senderPart(), token);
    ResponseWaiter waiter(path);
    QDBusMessage msg = QDBusMessage::createMethodCall(kDesktop, kPath, interface, method);
    msg.setArguments(args);
    const QDBusMessage reply = QDBusConnection::sessionBus().call(msg, QDBus::Block, 30000);
    Outcome out;
    if (reply.type() == QDBusMessage::ErrorMessage) {
        out.error = reply.errorMessage();
        return out;
    }
    if (!waiter.wait(30000)) {
        out.error = QStringLiteral("no Response");
        return out;
    }
    out.code = waiter.code;
    out.results = waiter.results;
    return out;
}

Outcome directCall(const QString &interface, const QString &method, const QVariantList &args)
{
    QDBusMessage msg = QDBusMessage::createMethodCall(kBackend, kPath, interface, method);
    msg.setArguments(args);
    const QDBusMessage reply = QDBusConnection::sessionBus().call(msg, QDBus::Block, 30000);
    Outcome out;
    if (reply.type() == QDBusMessage::ErrorMessage) {
        out.error = reply.errorMessage();
        return out;
    }
    out.code = reply.arguments().value(0).toUInt();
    const QVariant r = reply.arguments().value(1);
    out.results = r.canConvert<QDBusArgument>() ? qdbus_cast<QVariantMap>(r) : r.toMap();
    return out;
}

QDBusObjectPath requestPath()
{
    return QDBusObjectPath(QStringLiteral("/org/freedesktop/portal/desktop/request/%1/t%2").arg(senderPart()).arg(++g_token));
}

// ---- reading the PipeWire stream -----------------------------------------------------

struct Reader
{
    pw_thread_loop *loop = nullptr;
    pw_context *context = nullptr;
    pw_core *core = nullptr;
    pw_stream *stream = nullptr;
    spa_hook listener{};
    std::atomic<int> frames{0};
    std::atomic<int> width{0}, height{0}, format{0};
    std::atomic<uint32_t> centre{0};
    std::atomic<int> sizes{0};   // formats agreed (more than one: the size changed)
    QString state;
};

void onReaderParam(void *data, uint32_t id, const spa_pod *param)
{
    auto *r = static_cast<Reader *>(data);
    if (!param || id != SPA_PARAM_Format) return;
    spa_video_info_raw info{};
    if (spa_format_video_raw_parse(param, &info) < 0) return;
    r->width = int(info.size.width);
    r->height = int(info.size.height);
    r->format = int(info.format);
    ++r->sizes;
}

void onReaderProcess(void *data)
{
    auto *r = static_cast<Reader *>(data);
    pw_buffer *b = pw_stream_dequeue_buffer(r->stream);
    if (!b) return;
    spa_data &d = b->buffer->datas[0];
    if (d.data && d.chunk->size > 0 && r->width > 0) {
        const int stride = d.chunk->stride > 0 ? d.chunk->stride : r->width * 4;
        const auto *px = static_cast<const uint8_t *>(d.data) + (r->height / 2) * stride + (r->width / 2) * 4;
        r->centre = uint32_t(px[0]) | uint32_t(px[1]) << 8 | uint32_t(px[2]) << 16 | uint32_t(px[3]) << 24;
        ++r->frames;
    }
    pw_stream_queue_buffer(r->stream, b);
}

void onReaderState(void *data, pw_stream_state, pw_stream_state state, const char *error)
{
    auto *r = static_cast<Reader *>(data);
    r->state = QString::fromUtf8(pw_stream_state_as_string(state));
    if (error) r->state += QStringLiteral(": ") + QString::fromUtf8(error);
}

const pw_stream_events kReaderEvents = [] {
    pw_stream_events e{};
    e.version = PW_VERSION_STREAM_EVENTS;
    e.state_changed = onReaderState;
    e.param_changed = onReaderParam;
    e.process = onReaderProcess;
    return e;
}();

bool startReader(Reader &r, int fd, uint32_t node, QString *error)
{
    pw_init(nullptr, nullptr);
    r.loop = pw_thread_loop_new("testclient", nullptr);
    pw_thread_loop_start(r.loop);
    pw_thread_loop_lock(r.loop);
    r.context = pw_context_new(pw_thread_loop_get_loop(r.loop), nullptr, 0);
    // Through the portal: only the fd xdg-desktop-portal gave us, which sees just our node
    r.core = fd >= 0 ? pw_context_connect_fd(r.context, fd, nullptr, 0) : pw_context_connect(r.context, nullptr, 0);
    if (!r.core) {
        pw_thread_loop_unlock(r.loop);
        *error = QStringLiteral("can't connect to PipeWire");
        return false;
    }
    r.stream = pw_stream_new(r.core, "zirah-portal-testclient",
                             pw_properties_new(PW_KEY_MEDIA_TYPE, "Video", PW_KEY_MEDIA_CATEGORY, "Capture",
                                               PW_KEY_MEDIA_ROLE, "Screen", nullptr));
    pw_stream_add_listener(r.stream, &r.listener, &kReaderEvents, &r);
    uint8_t buffer[1024];
    spa_pod_builder b = SPA_POD_BUILDER_INIT(buffer, sizeof buffer);
    spa_rectangle def{640, 480}, min{1, 1}, max{8192, 8192};
    spa_fraction fdef{30, 1}, fmin{0, 1}, fmax{120, 1};
    const spa_pod *params[1] = {static_cast<const spa_pod *>(spa_pod_builder_add_object(&b,
        SPA_TYPE_OBJECT_Format, SPA_PARAM_EnumFormat,
        SPA_FORMAT_mediaType, SPA_POD_Id(SPA_MEDIA_TYPE_video),
        SPA_FORMAT_mediaSubtype, SPA_POD_Id(SPA_MEDIA_SUBTYPE_raw),
        SPA_FORMAT_VIDEO_format, SPA_POD_CHOICE_ENUM_Id(3, SPA_VIDEO_FORMAT_BGRx, SPA_VIDEO_FORMAT_BGRx, SPA_VIDEO_FORMAT_BGRA),
        SPA_FORMAT_VIDEO_size, SPA_POD_CHOICE_RANGE_Rectangle(&def, &min, &max),
        SPA_FORMAT_VIDEO_framerate, SPA_POD_CHOICE_RANGE_Fraction(&fdef, &fmin, &fmax)))};
    const int res = pw_stream_connect(r.stream, PW_DIRECTION_INPUT, node,
                                      pw_stream_flags(PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS), params, 1);
    pw_thread_loop_unlock(r.loop);
    if (res < 0) {
        *error = QStringLiteral("pw_stream_connect failed");
        return false;
    }
    return true;
}

void stopReader(Reader &r)
{
    if (!r.loop) return;
    pw_thread_loop_lock(r.loop);
    if (r.stream) pw_stream_destroy(r.stream);
    r.stream = nullptr;
    pw_thread_loop_unlock(r.loop);
}

void spin(int ms)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

// ---- the tests -----------------------------------------------------------------------

void cast(const QStringList &args)
{
    auto value = [&](const QString &name, int fallback) {
        const int i = args.indexOf(name);
        return i >= 0 && i + 1 < args.size() ? args.at(i + 1).toInt() : fallback;
    };
    const uint types = uint(value(QStringLiteral("--types"), 3));
    const uint cursor = uint(value(QStringLiteral("--cursor"), 2));
    const uint persist = uint(value(QStringLiteral("--persist"), 0));
    const int seconds = value(QStringLiteral("--seconds"), 3);
    const int stopAfter = value(QStringLiteral("--stop-after"), -1);
    const int minFrames = value(QStringLiteral("--min-frames"), 20);
    const int ai = args.indexOf(QStringLiteral("--app-id"));
    const QString appId = ai >= 0 && ai + 1 < args.size() ? args.at(ai + 1) : QStringLiteral("org.example.Meetly");
    const QString screenCast = g_direct ? QStringLiteral("org.freedesktop.impl.portal.ScreenCast") : QStringLiteral("org.freedesktop.portal.ScreenCast");

    // CreateSession
    QString session;
    Outcome o;
    if (g_direct) {
        session = QStringLiteral("/org/freedesktop/portal/desktop/session/%1/s1").arg(senderPart());
        o = directCall(screenCast, QStringLiteral("CreateSession"),
                       {QVariant::fromValue(requestPath()), QVariant::fromValue(QDBusObjectPath(session)), appId, QVariantMap()});
    } else {
        o = frontendCall(screenCast, QStringLiteral("CreateSession"), {}, {{QStringLiteral("session_handle_token"), QStringLiteral("s1")}});
        session = o.results.value(QStringLiteral("session_handle")).toString();
    }
    g_report.insert(QStringLiteral("createSession"), int(o.code));
    if (o.code != 0 || session.isEmpty()) {
        g_report.insert(QStringLiteral("error"), o.error);
        finish(false);
    }

    // SelectSources
    const QVariantMap select{{QStringLiteral("types"), types}, {QStringLiteral("cursor_mode"), cursor},
                             {QStringLiteral("persist_mode"), persist}};
    o = g_direct ? directCall(screenCast, QStringLiteral("SelectSources"),
                              {QVariant::fromValue(requestPath()), QVariant::fromValue(QDBusObjectPath(session)), appId, select})
                 : frontendCall(screenCast, QStringLiteral("SelectSources"), {QVariant::fromValue(QDBusObjectPath(session))}, select);
    g_report.insert(QStringLiteral("selectSources"), int(o.code));
    if (o.code != 0) {
        g_report.insert(QStringLiteral("error"), o.error);
        finish(false);
    }

    // Start
    o = g_direct ? directCall(screenCast, QStringLiteral("Start"),
                              {QVariant::fromValue(requestPath()), QVariant::fromValue(QDBusObjectPath(session)), appId, QString(), QVariantMap()})
                 : frontendCall(screenCast, QStringLiteral("Start"), {QVariant::fromValue(QDBusObjectPath(session)), QString()}, {});
    g_report.insert(QStringLiteral("start"), int(o.code));
    if (o.code != 0) {
        g_report.insert(QStringLiteral("error"), o.error);
        finish(o.code == 1 && args.contains(QStringLiteral("--expect-denied")));
    }
    const Streams streams = qdbus_cast<Streams>(o.results.value(QStringLiteral("streams")));
    if (streams.isEmpty()) {
        g_report.insert(QStringLiteral("error"), QStringLiteral("no streams"));
        finish(false);
    }
    const Stream st = streams.first();
    QJsonObject props;
    for (auto it = st.properties.cbegin(); it != st.properties.cend(); ++it) {
        if (it.value().canConvert<QDBusArgument>()) {
            const IntPair p = qdbus_cast<IntPair>(it.value());
            props.insert(it.key(), QJsonArray{p.a, p.b});
        } else {
            props.insert(it.key(), QJsonValue::fromVariant(it.value()));
        }
    }
    g_report.insert(QStringLiteral("node"), int(st.nodeId));
    g_report.insert(QStringLiteral("stream"), props);
    g_report.insert(QStringLiteral("restore"), o.results.contains(QStringLiteral("restore_data")) || o.results.contains(QStringLiteral("restore_token")));
    if (args.contains(QStringLiteral("--expect-denied"))) finish(false);

    // The PipeWire connection: through the portal, the fd it hands out
    int fd = -1;
    if (!g_direct) {
        QDBusMessage msg = QDBusMessage::createMethodCall(kDesktop, kPath, screenCast, QStringLiteral("OpenPipeWireRemote"));
        msg.setArguments({QVariant::fromValue(QDBusObjectPath(session)), QVariantMap()});
        const QDBusMessage reply = QDBusConnection::sessionBus().call(msg);
        if (reply.type() == QDBusMessage::ErrorMessage) {
            g_report.insert(QStringLiteral("error"), reply.errorMessage());
            finish(false);
        }
        fd = ::dup(qdbus_cast<QDBusUnixFileDescriptor>(reply.arguments().value(0)).fileDescriptor());
    }
    Reader reader;
    QString error;
    if (!startReader(reader, fd, st.nodeId, &error)) {
        g_report.insert(QStringLiteral("error"), error);
        finish(false);
    }

    const QString closedService = g_direct ? kBackend : kDesktop;
    const QString closedInterface = g_direct ? QStringLiteral("org.freedesktop.impl.portal.Session") : QStringLiteral("org.freedesktop.portal.Session");
    ClosedWaiter closed(closedService, session, closedInterface);
    QElapsedTimer clock;
    clock.start();
    bool stopped = false;
    while (clock.elapsed() < seconds * 1000) {
        spin(100);
        if (stopAfter >= 0 && !stopped && clock.elapsed() >= stopAfter * 1000) {
            QDBusMessage stop = QDBusMessage::createMethodCall(kBackend, kPath,
                                                               QStringLiteral("org.zirah.ScreenShare"), QStringLiteral("Stop"));
            QDBusConnection::sessionBus().call(stop);
            stopped = true;
            g_report.insert(QStringLiteral("closedAfterStop"), closed.wait(3000));
            break;
        }
        if (closed.got) break;
    }
    g_report.insert(QStringLiteral("frames"), reader.frames.load());
    g_report.insert(QStringLiteral("seconds"), double(clock.elapsed()) / 1000.0);
    g_report.insert(QStringLiteral("size"), QJsonArray{reader.width.load(), reader.height.load()});
    g_report.insert(QStringLiteral("formats"), reader.sizes.load());
    g_report.insert(QStringLiteral("format"), reader.format.load() == SPA_VIDEO_FORMAT_BGRx ? "BGRx" : reader.format.load() == SPA_VIDEO_FORMAT_BGRA ? "BGRA" : "other");
    g_report.insert(QStringLiteral("centre"), QStringLiteral("%1").arg(reader.centre.load(), 8, 16, QLatin1Char('0')));
    g_report.insert(QStringLiteral("readerState"), reader.state);
    g_report.insert(QStringLiteral("closed"), closed.got);
    stopReader(reader);
    bool ok = reader.frames.load() >= minFrames;
    if (stopAfter >= 0) ok = ok && g_report.value(QStringLiteral("closedAfterStop")).toBool();
    if (args.contains(QStringLiteral("--expect-closed"))) ok = ok && closed.got;
    finish(ok);
}

void screenshot(const QStringList &args)
{
    const bool interactive = args.contains(QStringLiteral("--interactive"));
    Outcome o = g_direct ? directCall(QStringLiteral("org.freedesktop.impl.portal.Screenshot"), QStringLiteral("Screenshot"),
                                      {QVariant::fromValue(requestPath()), QStringLiteral("org.example.Meetly"), QString(),
                                       QVariantMap{{QStringLiteral("interactive"), interactive}}})
                         : frontendCall(QStringLiteral("org.freedesktop.portal.Screenshot"), QStringLiteral("Screenshot"), {QString()},
                                        {{QStringLiteral("interactive"), interactive}});
    g_report.insert(QStringLiteral("response"), int(o.code));
    if (!o.error.isEmpty()) g_report.insert(QStringLiteral("error"), o.error);
    const QString uri = o.results.value(QStringLiteral("uri")).toString();
    g_report.insert(QStringLiteral("uri"), uri);
    const QImage image(QUrl(uri).toLocalFile());
    g_report.insert(QStringLiteral("image"), QJsonArray{image.width(), image.height()});
    if (args.contains(QStringLiteral("--expect-denied"))) finish(o.code == 1);
    finish(o.code == 0 && !image.isNull());
}

void access()
{
    // xdg-desktop-portal's own question (direct: as the frontend would ask it;
    // through the portal: the camera portal asks it before an app may use one)
    if (!g_direct) {
        const Outcome o = frontendCall(QStringLiteral("org.freedesktop.portal.Camera"), QStringLiteral("AccessCamera"), {}, {});
        g_report.insert(QStringLiteral("response"), int(o.code));
        if (!o.error.isEmpty()) g_report.insert(QStringLiteral("error"), o.error);
        finish(o.code == 0);
    }
    const Choices choices{Choice{QStringLiteral("remember"), QStringLiteral("Remember"), {}, QStringLiteral("true")},
                          Choice{QStringLiteral("quality"), QStringLiteral("Quality"),
                                 {{QStringLiteral("low"), QStringLiteral("Low")}, {QStringLiteral("high"), QStringLiteral("High")}},
                                 QStringLiteral("high")}};
    const Outcome o = directCall(QStringLiteral("org.freedesktop.impl.portal.Access"), QStringLiteral("AccessDialog"),
                                 {QVariant::fromValue(requestPath()), QStringLiteral("org.example.Meetly"), QString(),
                                  QStringLiteral("Allow Meetly to Use the Camera?"), QStringLiteral("Meetly wants to access camera devices."),
                                  QString(), QVariantMap{{QStringLiteral("choices"), QVariant::fromValue(choices)}}});
    g_report.insert(QStringLiteral("response"), int(o.code));
    if (!o.error.isEmpty()) g_report.insert(QStringLiteral("error"), o.error);
    QJsonArray answered;
    for (const StringPair &p : qdbus_cast<StringPairs>(o.results.value(QStringLiteral("choices"))))
        answered << QJsonArray{p.first, p.second};
    g_report.insert(QStringLiteral("choices"), answered);
    finish(o.code == 0 && answered.size() == 2);
}

void pickColor()
{
    Outcome o = g_direct ? directCall(QStringLiteral("org.freedesktop.impl.portal.Screenshot"), QStringLiteral("PickColor"),
                                      {QVariant::fromValue(requestPath()), QStringLiteral("org.example.Meetly"), QString(), QVariantMap()})
                         : frontendCall(QStringLiteral("org.freedesktop.portal.Screenshot"), QStringLiteral("PickColor"), {QString()}, {});
    g_report.insert(QStringLiteral("response"), int(o.code));
    if (!o.error.isEmpty()) g_report.insert(QStringLiteral("error"), o.error);
    const QVariant c = o.results.value(QStringLiteral("color"));
    if (c.canConvert<QDBusArgument>()) {
        const Colour colour = qdbus_cast<Colour>(c);
        g_report.insert(QStringLiteral("color"), QJsonArray{colour.r, colour.g, colour.b});
    }
    finish(o.code == 0 && c.isValid());
}
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    registerPortalTypes();
    const QStringList args = app.arguments();
    g_direct = args.contains(QStringLiteral("--direct"));
    const QString what = args.value(1);
    g_report.insert(QStringLiteral("test"), what + (g_direct ? QStringLiteral(" (direct)") : QString()));
    if (what == QLatin1String("cast")) cast(args);
    else if (what == QLatin1String("screenshot")) screenshot(args);
    else if (what == QLatin1String("pickcolor")) pickColor();
    else if (what == QLatin1String("access")) access();
    std::fprintf(stderr, "usage: zirah-portal-testclient cast|screenshot|pickcolor [--direct] …\n");
    return 2;
}

#include "testclient.moc"
