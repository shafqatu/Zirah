#include "vmscreen.h"

#include "qmp.h"
#include "vmconfig.h"
#include "vms.h"

#include <QAudioFormat>
#include <QAudioSink>
#include <QClipboard>
#include <QGuiApplication>
#include <QMediaDevices>
#include <QMimeData>
#include <QPainter>
#include <QQuickWindow>
#include <QSGImageNode>

#include <atomic>
#include <mutex>
#include <thread>

// GLib's headers have struct fields called "signals", Qt's keyword
#undef signals
#include <gio/gio.h>
#include <gio/gunixfdlist.h>
#define signals Q_SIGNALS
#include <sys/mman.h>
#include <sys/socket.h>
#include <unistd.h>

namespace lockers
{
// ---- The D-Bus side (its own thread and GLib main context) -------------------------

namespace
{
const char *kListenerXml =
    "<node>"
    " <interface name='org.qemu.Display1.Listener'>"
    "  <method name='Scanout'><arg type='u' direction='in'/><arg type='u' direction='in'/><arg type='u' direction='in'/><arg type='u' direction='in'/><arg type='ay' direction='in'/></method>"
    "  <method name='Update'><arg type='i' direction='in'/><arg type='i' direction='in'/><arg type='i' direction='in'/><arg type='i' direction='in'/><arg type='u' direction='in'/><arg type='u' direction='in'/><arg type='ay' direction='in'/></method>"
    "  <method name='ScanoutDMABUF'><arg type='h' direction='in'/><arg type='u' direction='in'/><arg type='u' direction='in'/><arg type='u' direction='in'/><arg type='u' direction='in'/><arg type='t' direction='in'/><arg type='b' direction='in'/></method>"
    "  <method name='UpdateDMABUF'><arg type='i' direction='in'/><arg type='i' direction='in'/><arg type='i' direction='in'/><arg type='i' direction='in'/></method>"
    "  <method name='Disable'/>"
    "  <method name='MouseSet'><arg type='i' direction='in'/><arg type='i' direction='in'/><arg type='i' direction='in'/></method>"
    "  <method name='CursorDefine'><arg type='i' direction='in'/><arg type='i' direction='in'/><arg type='i' direction='in'/><arg type='i' direction='in'/><arg type='ay' direction='in'/></method>"
    "  <property name='Interfaces' type='as' access='read'/>"
    " </interface>"
    " <interface name='org.qemu.Display1.Listener.Unix.Map'>"
    "  <method name='ScanoutMap'><arg type='h' direction='in'/><arg type='u' direction='in'/><arg type='u' direction='in'/><arg type='u' direction='in'/><arg type='u' direction='in'/><arg type='u' direction='in'/></method>"
    "  <method name='UpdateMap'><arg type='i' direction='in'/><arg type='i' direction='in'/><arg type='i' direction='in'/><arg type='i' direction='in'/></method>"
    " </interface>"
    "</node>";
const char *kAudioXml =
    "<node>"
    " <interface name='org.qemu.Display1.AudioOutListener'>"
    "  <method name='Init'><arg type='t' direction='in'/><arg type='y' direction='in'/><arg type='b' direction='in'/><arg type='b' direction='in'/><arg type='u' direction='in'/><arg type='y' direction='in'/><arg type='u' direction='in'/><arg type='u' direction='in'/><arg type='b' direction='in'/></method>"
    "  <method name='Fini'><arg type='t' direction='in'/></method>"
    "  <method name='SetEnabled'><arg type='t' direction='in'/><arg type='b' direction='in'/></method>"
    "  <method name='SetVolume'><arg type='t' direction='in'/><arg type='b' direction='in'/><arg type='ay' direction='in'/></method>"
    "  <method name='Write'><arg type='t' direction='in'/><arg type='ay' direction='in'/></method>"
    "  <property name='Interfaces' type='as' access='read'/>"
    " </interface>"
    "</node>";
const char *kClipboardXml =
    "<node>"
    " <interface name='org.qemu.Display1.Clipboard'>"
    "  <method name='Register'/>"
    "  <method name='Unregister'/>"
    "  <method name='Grab'><arg type='u' direction='in'/><arg type='u' direction='in'/><arg type='as' direction='in'/></method>"
    "  <method name='Release'><arg type='u' direction='in'/></method>"
    "  <method name='Request'><arg type='u' direction='in'/><arg type='as' direction='in'/><arg type='s' direction='out'/><arg type='ay' direction='out'/></method>"
    "  <property name='Interfaces' type='as' access='read'/>"
    " </interface>"
    "</node>";
const char *kTextMime = "text/plain;charset=utf-8";

QImage::Format formatOf(quint32 pixman)
{
    switch (pixman) {
    case 0x20020888: case 0x20028888: return QImage::Format_RGB32;          // x8r8g8b8, a8r8g8b8
    case 0x20030888: case 0x20038888: return QImage::Format_RGBX8888;       // x8b8g8r8, a8b8g8r8
    case 0x10020565: return QImage::Format_RGB16;                          // r5g6b5
    case 0x18020888: return QImage::Format_BGR888;                         // r8g8b8
    default: return QImage::Format_RGB32;
    }
}

// Linux key codes (evdev) → QEMU's key numbers (XT scan codes, 0x80 + code
// for the 0xE0-prefixed ones). 1–83 are the same.
int qnumOf(int evdev)
{
    if (evdev >= 1 && evdev <= 83) return evdev;
    switch (evdev) {
    case 86: return 0x56;   case 87: return 0x57;   case 88: return 0x58;   case 89: return 0x73;
    case 92: return 0x79;   case 93: return 0x70;   case 94: return 0x7b;   case 95: return 0x5c;
    case 96: return 0x9c;   case 97: return 0x9d;   case 98: return 0xb5;   case 99: return 0xb7;
    case 100: return 0xb8;  case 102: return 0xc7;  case 103: return 0xc8;  case 104: return 0xc9;
    case 105: return 0xcb;  case 106: return 0xcd;  case 107: return 0xcf;  case 108: return 0xd0;
    case 109: return 0xd1;  case 110: return 0xd2;  case 111: return 0xd3;  case 113: return 0xa0;
    case 114: return 0xae;  case 115: return 0xb0;  case 116: return 0xde;  case 117: return 0x59;
    case 119: return 0xc6;  case 121: return 0x7e;  case 124: return 0x7d;  case 125: return 0xdb;
    case 126: return 0xdc;  case 127: return 0xdd;  case 163: return 0x99;  case 164: return 0xa2;
    case 165: return 0x90;  case 166: return 0xa4;
    default: return 0;
    }
}

struct Mapping {
    void *base = MAP_FAILED;
    size_t len = 0;
    ~Mapping()
    {
        if (base != MAP_FAILED) munmap(base, len);
    }
};
}   // namespace

struct DisplayLink {
    QPointer<VmScreen> screen;
    GMainContext *ctx = nullptr;
    GMainLoop *loop = nullptr;
    std::thread thread;
    std::atomic<GDBusConnection *> conn{nullptr};
    GDBusConnection *listener = nullptr, *audio = nullptr;
    GDBusNodeInfo *listenerInfo = nullptr, *audioInfo = nullptr, *clipInfo = nullptr;
    std::atomic<bool> up{false};
    QByteArray console = "/org/qemu/Display1/Console_0";
    std::mutex mu;
    QByteArray clipText;          // what Zirah's clipboard holds, for the system inside
    std::atomic<quint32> serial{0};
    bool closing = false;

    template<typename F> void post(F fn)
    {
        QPointer<VmScreen> s = screen;
        QMetaObject::invokeMethod(qApp, [s, fn] {
            if (s) fn(s.data());
        }, Qt::QueuedConnection);
    }
    void run(std::function<void()> fn)
    {
        auto *f = new std::function<void()>(std::move(fn));
        g_main_context_invoke_full(ctx, G_PRIORITY_DEFAULT, [](gpointer d) -> gboolean {
            (*static_cast<std::function<void()> *>(d))();
            return G_SOURCE_REMOVE;
        }, f, [](gpointer d) { delete static_cast<std::function<void()> *>(d); });
    }
    void call(const char *path, const char *iface, const char *method, GVariant *args)
    {
        GDBusConnection *c = conn.load();
        if (!c || !up) {
            if (args) g_variant_unref(g_variant_ref_sink(args));
            return;
        }
        g_dbus_connection_call(c, nullptr, path, iface, method, args, nullptr, G_DBUS_CALL_FLAGS_NONE, -1, nullptr, nullptr, nullptr);
    }
};

namespace
{
void startPeer(DisplayLink *l, int fd, GAsyncReadyCallback cb)
{
    GError *err = nullptr;
    GSocket *s = g_socket_new_from_fd(fd, &err);
    if (!s) {
        ::close(fd);
        g_clear_error(&err);
        return;
    }
    GSocketConnection *sc = g_socket_connection_factory_create_connection(s);
    g_object_unref(s);
    g_dbus_connection_new(G_IO_STREAM(sc), nullptr,
                          GDBusConnectionFlags(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT | G_DBUS_CONNECTION_FLAGS_DELAY_MESSAGE_PROCESSING),
                          nullptr, nullptr, cb, l);
    g_object_unref(sc);
}

GVariant *interfacesProperty(GDBusConnection *, const gchar *, const gchar *, const gchar *iface, const gchar *prop, GError **, gpointer)
{
    if (g_strcmp0(prop, "Interfaces") != 0) return nullptr;
    if (g_strcmp0(iface, "org.qemu.Display1.Listener") == 0) {
        const gchar *list[] = {"org.qemu.Display1.Listener.Unix.Map", nullptr};
        return g_variant_new_strv(list, -1);
    }
    return g_variant_new_strv(nullptr, 0);
}

// ---- The screen: QEMU calls these
void listenerCall(GDBusConnection *, const gchar *, const gchar *, const gchar *, const gchar *method, GVariant *p, GDBusMethodInvocation *inv, gpointer data)
{
    auto *l = static_cast<DisplayLink *>(data);
    if (!g_strcmp0(method, "Scanout")) {
        guint32 w, h, stride, fmt;
        GVariant *bytes = nullptr;
        g_variant_get(p, "(uuuu@ay)", &w, &h, &stride, &fmt, &bytes);
        gsize n = 0;
        const void *d = g_variant_get_fixed_array(bytes, &n, 1);
        if (n >= gsize(stride) * h) {
            QImage img = QImage(static_cast<const uchar *>(d), int(w), int(h), int(stride), formatOf(fmt)).copy();
            l->post([img](VmScreen *s) { s->gotFrame(img, nullptr); });
        }
        g_variant_unref(bytes);
    } else if (!g_strcmp0(method, "Update")) {
        gint32 x, y, w, h;
        guint32 stride, fmt;
        GVariant *bytes = nullptr;
        g_variant_get(p, "(iiiiuu@ay)", &x, &y, &w, &h, &stride, &fmt, &bytes);
        gsize n = 0;
        const void *d = g_variant_get_fixed_array(bytes, &n, 1);
        if (w > 0 && h > 0 && n >= gsize(stride) * gsize(h)) {
            QImage part = QImage(static_cast<const uchar *>(d), w, h, int(stride), formatOf(fmt)).copy();
            l->post([x, y, part](VmScreen *s) { s->gotUpdate(x, y, part); });
        }
        g_variant_unref(bytes);
    } else if (!g_strcmp0(method, "ScanoutMap")) {
        gint32 handle;
        guint32 offset, w, h, stride, fmt;
        g_variant_get(p, "(huuuuu)", &handle, &offset, &w, &h, &stride, &fmt);
        GUnixFDList *fds = g_dbus_message_get_unix_fd_list(g_dbus_method_invocation_get_message(inv));
        const int fd = fds ? g_unix_fd_list_get(fds, handle, nullptr) : -1;
        if (fd < 0) {
            g_dbus_method_invocation_return_dbus_error(inv, "org.qemu.Display1.Error", "No shared memory");
            return;
        }
        auto m = std::make_shared<Mapping>();
        m->len = size_t(offset) + size_t(stride) * h;
        m->base = mmap(nullptr, m->len, PROT_READ, MAP_SHARED, fd, 0);
        ::close(fd);
        if (m->base == MAP_FAILED) {
            g_dbus_method_invocation_return_dbus_error(inv, "org.qemu.Display1.Error", "mmap failed");
            return;
        }
        QImage img(static_cast<const uchar *>(m->base) + offset, int(w), int(h), int(stride), formatOf(fmt));
        std::shared_ptr<void> keep = m;
        l->post([img, keep](VmScreen *s) { s->gotFrame(img, keep); });
    } else if (!g_strcmp0(method, "UpdateMap")) {
        l->post([](VmScreen *s) { s->gotMapUpdate(); });
    } else if (!g_strcmp0(method, "Disable")) {
        l->post([](VmScreen *s) { s->gotDisable(); });
    } else if (!g_strcmp0(method, "MouseSet")) {
        gint32 x, y, on;
        g_variant_get(p, "(iii)", &x, &y, &on);
        l->post([on](VmScreen *s) { s->gotCursorVisible(on != 0); });
    } else if (!g_strcmp0(method, "CursorDefine")) {
        gint32 w, h, hx, hy;
        GVariant *bytes = nullptr;
        g_variant_get(p, "(iiii@ay)", &w, &h, &hx, &hy, &bytes);
        gsize n = 0;
        const void *d = g_variant_get_fixed_array(bytes, &n, 1);
        if (w > 0 && h > 0 && w <= 512 && h <= 512 && n >= gsize(w) * gsize(h) * 4) {
            QImage img = QImage(static_cast<const uchar *>(d), w, h, w * 4, QImage::Format_ARGB32).copy();
            l->post([img, hx, hy](VmScreen *s) { s->gotCursor(img, hx, hy); });
        }
        g_variant_unref(bytes);
    } else {
        g_dbus_method_invocation_return_dbus_error(inv, "org.qemu.Display1.Error", "Not supported (no GL)");
        return;
    }
    g_dbus_method_invocation_return_value(inv, nullptr);
}

// ---- Sound: QEMU calls these
void audioCall(GDBusConnection *, const gchar *, const gchar *, const gchar *, const gchar *method, GVariant *p, GDBusMethodInvocation *inv, gpointer data)
{
    auto *l = static_cast<DisplayLink *>(data);
    if (!g_strcmp0(method, "Init")) {
        guint64 id;
        guchar bits, channels;
        gboolean isSigned, isFloat, be;
        guint32 freq, bpf, bps;
        g_variant_get(p, "(tybbuyuub)", &id, &bits, &isSigned, &isFloat, &freq, &channels, &bpf, &bps, &be);
        l->post([=](VmScreen *s) { s->gotAudioInit(bits, isSigned, isFloat, int(freq), channels); });
    } else if (!g_strcmp0(method, "Write")) {
        guint64 id;
        GVariant *bytes = nullptr;
        g_variant_get(p, "(t@ay)", &id, &bytes);
        gsize n = 0;
        const void *d = g_variant_get_fixed_array(bytes, &n, 1);
        const QByteArray pcm(static_cast<const char *>(d), qsizetype(n));
        g_variant_unref(bytes);
        l->post([pcm](VmScreen *s) { s->gotAudio(pcm); });
    } else if (!g_strcmp0(method, "SetVolume")) {
        guint64 id;
        gboolean mute;
        GVariant *vol = nullptr;
        g_variant_get(p, "(tb@ay)", &id, &mute, &vol);
        gsize n = 0;
        const guchar *v = static_cast<const guchar *>(g_variant_get_fixed_array(vol, &n, 1));
        double sum = 0;
        for (gsize i = 0; i < n; ++i) sum += v[i];
        const double level = n ? sum / n / 255.0 : 1.0;
        g_variant_unref(vol);
        l->post([mute, level](VmScreen *s) { s->gotAudioVolume(mute, level); });
    } else if (!g_strcmp0(method, "Fini")) {
        l->post([](VmScreen *s) { s->gotAudioEnd(); });
    }
    g_dbus_method_invocation_return_value(inv, nullptr);
}

// ---- Copy and paste: QEMU calls these on our clipboard object
void clipCall(GDBusConnection *c, const gchar *, const gchar *, const gchar *, const gchar *method, GVariant *p, GDBusMethodInvocation *inv, gpointer data)
{
    auto *l = static_cast<DisplayLink *>(data);
    if (!g_strcmp0(method, "Grab")) {
        // Something was copied inside: ask for it as text, or a picture
        guint32 selection, serial;
        const gchar **mimes = nullptr;
        g_variant_get(p, "(uu^a&s)", &selection, &serial, &mimes);
        if (serial >= l->serial) l->serial = serial;
        const char *want = nullptr;
        for (const gchar **m = mimes; m && *m; ++m) {
            if (!g_strcmp0(*m, kTextMime) || !g_strcmp0(*m, "text/plain")) want = kTextMime;
            else if (!want && !g_strcmp0(*m, "image/png")) want = "image/png";
        }
        g_free(mimes);
        if (selection == 0 && want) {
            const gchar *ask[] = {want, nullptr};
            g_dbus_connection_call(c, nullptr, "/org/qemu/Display1/Clipboard", "org.qemu.Display1.Clipboard", "Request",
                                   g_variant_new("(u^as)", 0u, ask), G_VARIANT_TYPE("(say)"), G_DBUS_CALL_FLAGS_NONE, 5000, nullptr,
                                   [](GObject *src, GAsyncResult *res, gpointer d) {
                                       auto *l = static_cast<DisplayLink *>(d);
                                       GVariant *r = g_dbus_connection_call_finish(G_DBUS_CONNECTION(src), res, nullptr);
                                       if (!r) return;
                                       const gchar *mime = nullptr;
                                       GVariant *bytes = nullptr;
                                       g_variant_get(r, "(&s@ay)", &mime, &bytes);
                                       gsize n = 0;
                                       const void *b = g_variant_get_fixed_array(bytes, &n, 1);
                                       const QByteArray data(static_cast<const char *>(b), qsizetype(n));
                                       const bool image = !g_strcmp0(mime, "image/png");
                                       g_variant_unref(bytes);
                                       g_variant_unref(r);
                                       if (image) l->post([data](VmScreen *s) { s->gotClipboard(QString(), QImage::fromData(data, "PNG")); });
                                       else l->post([data](VmScreen *s) { s->gotClipboard(QString::fromUtf8(data), QImage()); });
                                   },
                                   l);
        }
        g_dbus_method_invocation_return_value(inv, nullptr);
        return;
    }
    if (!g_strcmp0(method, "Request")) {
        // The system inside pastes what Zirah's clipboard holds
        QByteArray text;
        {
            std::lock_guard<std::mutex> g(l->mu);
            text = l->clipText;
        }
        if (text.isEmpty()) {
            g_dbus_method_invocation_return_dbus_error(inv, "org.qemu.Display1.Error", "Nothing to paste");
            return;
        }
        GVariant *bytes = g_variant_new_fixed_array(G_VARIANT_TYPE_BYTE, text.constData(), text.size(), 1);
        g_dbus_method_invocation_return_value(inv, g_variant_new("(s@ay)", kTextMime, bytes));
        return;
    }
    g_dbus_method_invocation_return_value(inv, nullptr);   // Register, Unregister, Release
}

const GDBusInterfaceVTable kListenerVTable = {listenerCall, interfacesProperty, nullptr, {}};
const GDBusInterfaceVTable kAudioVTable = {audioCall, interfacesProperty, nullptr, {}};
const GDBusInterfaceVTable kClipVTable = {clipCall, interfacesProperty, nullptr, {}};

void onClosed(GDBusConnection *, gboolean, GError *error, gpointer data)
{
    auto *l = static_cast<DisplayLink *>(data);
    l->up = false;
    if (l->closing) return;
    const QString why = error ? QString::fromUtf8(error->message) : QString();
    l->post([why](VmScreen *s) { s->linkDown(why); });
}

void onListenerReady(GObject *, GAsyncResult *res, gpointer data)
{
    auto *l = static_cast<DisplayLink *>(data);
    GError *err = nullptr;
    l->listener = g_dbus_connection_new_finish(res, &err);
    if (!l->listener) {
        const QString why = QString::fromUtf8(err->message);
        g_clear_error(&err);
        l->post([why](VmScreen *s) { s->linkDown(why); });
        return;
    }
    for (int i = 0; l->listenerInfo->interfaces[i]; ++i)
        g_dbus_connection_register_object(l->listener, "/org/qemu/Display1/Listener", l->listenerInfo->interfaces[i], &kListenerVTable, l, nullptr, nullptr);
    g_dbus_connection_start_message_processing(l->listener);
}

void onAudioReady(GObject *, GAsyncResult *res, gpointer data)
{
    auto *l = static_cast<DisplayLink *>(data);
    l->audio = g_dbus_connection_new_finish(res, nullptr);
    if (!l->audio) return;
    g_dbus_connection_register_object(l->audio, "/org/qemu/Display1/AudioOutListener", l->audioInfo->interfaces[0], &kAudioVTable, l, nullptr, nullptr);
    g_dbus_connection_start_message_processing(l->audio);
}

// A second socket pair, one end to QEMU with the call, the other ours
void registerPeer(DisplayLink *l, const char *path, const char *iface, const char *method, GAsyncReadyCallback ready)
{
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sv) != 0) return;
    GUnixFDList *fds = g_unix_fd_list_new_from_array(&sv[0], 1);   // takes sv[0]
    // Asynchronous: QEMU answers only after our side has authenticated
    g_dbus_connection_call_with_unix_fd_list(l->conn.load(), nullptr, path, iface, method, g_variant_new("(h)", 0), nullptr,
                                             G_DBUS_CALL_FLAGS_NONE, -1, fds, nullptr, nullptr, nullptr);
    g_object_unref(fds);
    startPeer(l, sv[1], ready);
}

void onConsoles(GObject *src, GAsyncResult *res, gpointer data)
{
    auto *l = static_cast<DisplayLink *>(data);
    GVariant *r = g_dbus_connection_call_finish(G_DBUS_CONNECTION(src), res, nullptr);
    if (r) {
        GVariant *v = nullptr;
        g_variant_get(r, "(v)", &v);
        gsize n = 0;
        const guint32 *ids = static_cast<const guint32 *>(g_variant_get_fixed_array(v, &n, sizeof(guint32)));
        if (n > 0) l->console = QByteArray("/org/qemu/Display1/Console_") + QByteArray::number(ids[0]);
        g_variant_unref(v);
        g_variant_unref(r);
    }
    registerPeer(l, l->console.constData(), "org.qemu.Display1.Console", "RegisterListener", onListenerReady);
    l->up = true;
    l->post([](VmScreen *s) { s->linkUp(); });
    // Copy and paste (only with a clipboard inside: qemu-vdagent)
    g_dbus_connection_call(l->conn.load(), nullptr, "/org/qemu/Display1/Clipboard", "org.qemu.Display1.Clipboard", "Register", nullptr, nullptr,
                           G_DBUS_CALL_FLAGS_NONE, 5000, nullptr, nullptr, nullptr);
    // Sound, when the VM has it
    g_dbus_connection_call(l->conn.load(), nullptr, "/org/qemu/Display1/Audio", "org.freedesktop.DBus.Properties", "Get",
                           g_variant_new("(ss)", "org.qemu.Display1.Audio", "NSamples"), nullptr, G_DBUS_CALL_FLAGS_NONE, 5000, nullptr,
                           [](GObject *src2, GAsyncResult *res2, gpointer d) {
                               auto *l = static_cast<DisplayLink *>(d);
                               GVariant *ok = g_dbus_connection_call_finish(G_DBUS_CONNECTION(src2), res2, nullptr);
                               if (!ok) return;
                               g_variant_unref(ok);
                               registerPeer(l, "/org/qemu/Display1/Audio", "org.qemu.Display1.Audio", "RegisterOutListener", onAudioReady);
                           },
                           l);
}

void onConnReady(GObject *, GAsyncResult *res, gpointer data)
{
    auto *l = static_cast<DisplayLink *>(data);
    GError *err = nullptr;
    GDBusConnection *c = g_dbus_connection_new_finish(res, &err);
    if (!c) {
        const QString why = QString::fromUtf8(err->message);
        g_clear_error(&err);
        l->post([why](VmScreen *s) { s->linkDown(why); });
        return;
    }
    l->conn = c;
    g_signal_connect(c, "closed", G_CALLBACK(onClosed), l);
    g_dbus_connection_register_object(c, "/org/qemu/Display1/Clipboard", l->clipInfo->interfaces[0], &kClipVTable, l, nullptr, nullptr);
    g_dbus_connection_start_message_processing(c);
    g_dbus_connection_call(c, nullptr, "/org/qemu/Display1/VM", "org.freedesktop.DBus.Properties", "Get",
                           g_variant_new("(ss)", "org.qemu.Display1.VM", "ConsoleIDs"), G_VARIANT_TYPE("(v)"), G_DBUS_CALL_FLAGS_NONE, 5000, nullptr,
                           onConsoles, l);
}

DisplayLink *openLink(VmScreen *screen, int fd)
{
    auto *l = new DisplayLink;
    l->screen = screen;
    l->ctx = g_main_context_new();
    l->loop = g_main_loop_new(l->ctx, FALSE);
    l->listenerInfo = g_dbus_node_info_new_for_xml(kListenerXml, nullptr);
    l->audioInfo = g_dbus_node_info_new_for_xml(kAudioXml, nullptr);
    l->clipInfo = g_dbus_node_info_new_for_xml(kClipboardXml, nullptr);
    l->thread = std::thread([l] {
        g_main_context_push_thread_default(l->ctx);
        g_main_loop_run(l->loop);
        g_main_context_pop_thread_default(l->ctx);
    });
    l->run([l, fd] { startPeer(l, fd, onConnReady); });
    return l;
}

void closeLink(DisplayLink *l)
{
    if (!l) return;
    l->run([l] {
        l->closing = true;
        l->up = false;
        for (GDBusConnection *c : {l->conn.load(), l->listener, l->audio})
            if (c) {
                g_dbus_connection_close_sync(c, nullptr, nullptr);
                g_object_unref(c);
            }
        l->conn = nullptr;
        l->listener = l->audio = nullptr;
        g_main_loop_quit(l->loop);
    });
    if (l->thread.joinable()) l->thread.join();
    g_main_loop_unref(l->loop);
    g_main_context_unref(l->ctx);
    g_dbus_node_info_unref(l->listenerInfo);
    g_dbus_node_info_unref(l->audioInfo);
    g_dbus_node_info_unref(l->clipInfo);
    delete l;
}
}   // namespace

// ---- The item ---------------------------------------------------------------------------

VmScreen::VmScreen(QQuickItem *parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents, true);
    setFlag(ItemIsFocusScope, false);
    setActiveFocusOnTab(true);
    setAcceptHoverEvents(true);
    setAcceptedMouseButtons(Qt::AllButtons);
    m_retry.setInterval(2000);
    m_retry.setSingleShot(true);
    connect(&m_retry, &QTimer::timeout, this, &VmScreen::start);
    m_uiInfo.setInterval(400);
    m_uiInfo.setSingleShot(true);
    connect(&m_uiInfo, &QTimer::timeout, this, &VmScreen::sendUiInfo);
    connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, &VmScreen::clipboardChanged);
    connect(this, &QQuickItem::activeFocusChanged, this, [this] { setGrabbed(hasActiveFocus()); });
}

VmScreen::~VmScreen() { stop(); }

void VmScreen::setName(const QString &n)
{
    if (n == m_name) return;
    m_name = n;
    emit nameChanged();
    stop();
    start();
}

void VmScreen::setStatus(const QString &s, const QString &text)
{
    if (s == m_status && text == m_statusText) return;
    m_status = s;
    m_statusText = text;
    emit statusChanged();
}

void VmScreen::reconnect()
{
    stop();
    start();
}

void VmScreen::stop()
{
    m_retry.stop();
    if (m_qmp) {
        m_qmp->close();
        m_qmp->deleteLater();
        m_qmp = nullptr;
    }
    closeLink(m_link);
    m_link = nullptr;
    gotAudioEnd();
}

void VmScreen::start()
{
    if (m_name.isEmpty() || m_qmp || m_link) return;
    if (m_status != QLatin1String("on")) setStatus(QStringLiteral("connecting"), tr("Connecting to %1’s screen…").arg(m_name));
    auto *q = new Qmp(vm::runDir(m_name) + QStringLiteral("/qmp-win.sock"), this);
    m_qmp = q;
    connect(q, &Qmp::failed, this, [this, q] {
        if (m_qmp == q) m_qmp = nullptr;
        q->deleteLater();
        setStatus(QStringLiteral("off"), tr("%1 is stopped.").arg(m_name));
        m_retry.start();
    });
    connect(q, &Qmp::closed, this, [this, q] {
        if (m_qmp == q) m_qmp = nullptr;
        q->deleteLater();
    });
    connect(q, &Qmp::ready, this, [this, q] {
        // One end of a socket pair goes to QEMU as a D-Bus display client
        int sv[2];
        if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sv) != 0) {
            setStatus(QStringLiteral("error"), tr("The screen couldn’t be connected."));
            return;
        }
        q->call(QStringLiteral("getfd"), {{"fdname", "zirah-display"}}, [this, q, sv](const QJsonValue &, const QString &e) {
            ::close(sv[0]);
            if (!e.isEmpty()) {
                ::close(sv[1]);
                setStatus(QStringLiteral("error"), e);
                return;
            }
            q->call(QStringLiteral("add_client"), {{"protocol", "@dbus-display"}, {"fdname", "zirah-display"}}, [this, sv](const QJsonValue &, const QString &e2) {
                if (!e2.isEmpty()) {
                    ::close(sv[1]);
                    setStatus(QStringLiteral("error"), tr("QEMU has no D-Bus display for it: %1").arg(e2));
                    return;
                }
                m_link = openLink(this, sv[1]);
                // The window's other actions go over this connection too
                if (m_qmp) Machines::instance()->useConnectionOf(m_name, m_qmp);
            });
        }, sv[0]);
    });
    q->open();
}

void VmScreen::linkUp()
{
    setStatus(QStringLiteral("on"), QString());
    m_uiInfo.start(50);
    clipboardChanged();
}

void VmScreen::linkDown(const QString &why)
{
    Q_UNUSED(why);
    closeLink(m_link);
    m_link = nullptr;
    if (m_qmp) {
        m_qmp->deleteLater();
        m_qmp = nullptr;
    }
    gotAudioEnd();
    releaseAll();
    setStatus(QStringLiteral("off"), tr("%1 is stopped.").arg(m_name));
    m_retry.start();
}

// ---- The picture

void VmScreen::gotFrame(const QImage &img, std::shared_ptr<void> keep)
{
    const QSize was = m_frame.size();
    m_frame = img;
    m_keep = std::move(keep);
    m_dirty = true;
    if (was != m_frame.size()) emit guestSizeChanged();
    update();
}

void VmScreen::gotUpdate(int x, int y, const QImage &part)
{
    if (m_frame.isNull()) return;
    if (m_keep) {   // was shared memory; from now on our own copy
        m_frame = m_frame.copy();
        m_keep.reset();
    }
    QPainter p(&m_frame);
    p.setCompositionMode(QPainter::CompositionMode_Source);
    p.drawImage(x, y, part);
    m_dirty = true;
    update();
}

void VmScreen::gotMapUpdate()
{
    m_dirty = true;
    update();
}

void VmScreen::gotDisable()
{
    m_frame = QImage();
    m_keep.reset();
    m_dirty = true;
    emit guestSizeChanged();
    update();
}

void VmScreen::gotCursor(const QImage &img, int hx, int hy)
{
    setCursor(QCursor(QPixmap::fromImage(img), hx, hy));
}

void VmScreen::gotCursorVisible(bool on)
{
    if (!on) setCursor(Qt::BlankCursor);
}

QRectF VmScreen::target() const
{
    if (m_frame.isNull() || width() <= 0 || height() <= 0) return {};
    const qreal s = qMin(1.0, qMin(width() / m_frame.width(), height() / m_frame.height()));
    const QSizeF sz(m_frame.width() * s, m_frame.height() * s);
    return QRectF(QPointF((width() - sz.width()) / 2, (height() - sz.height()) / 2), sz);
}

QSGNode *VmScreen::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    auto *node = static_cast<QSGImageNode *>(old);
    if (m_frame.isNull()) {
        delete node;
        return nullptr;
    }
    if (!node) {
        node = window()->createImageNode();
        node->setOwnsTexture(true);
        m_dirty = true;
    }
    if (m_dirty) {
        // A copy for the texture (the shared memory keeps changing under us),
        // opaque: QEMU's x8r8g8b8 leaves the unused byte 0, which a texture
        // would take for alpha (the window behind showed through)
        const QImage rgb = m_frame.format() == QImage::Format_RGB32 ? m_frame : m_frame.convertToFormat(QImage::Format_RGB32);
        node->setTexture(window()->createTextureFromImage(rgb.convertToFormat(QImage::Format_ARGB32_Premultiplied)));
        m_dirty = false;
    }
    const QRectF r = target();
    node->setRect(r);
    node->setFiltering(qFuzzyCompare(r.width(), qreal(m_frame.width())) ? QSGTexture::Nearest : QSGTexture::Linear);
    return node;
}

void VmScreen::geometryChange(const QRectF &n, const QRectF &o)
{
    QQuickItem::geometryChange(n, o);
    if (n.size() != o.size()) {
        m_uiInfo.start();
        update();
    }
}

void VmScreen::sendUiInfo()
{
    if (!m_link || !m_follow || width() < 64 || height() < 64) return;
    const int w = int(width()) & ~7, h = int(height()) & ~1;
    // As a 96 dpi screen
    m_link->call(m_link->console.constData(), "org.qemu.Display1.Console", "SetUIInfo",
                 g_variant_new("(qqiiuu)", guint16(w * 25.4 / 96), guint16(h * 25.4 / 96), 0, 0, guint32(w), guint32(h)));
}

// ---- Keyboard and pointer

void VmScreen::setGrabbed(bool on)
{
    if (on == m_grabbed) return;
    m_grabbed = on;
    if (!on) releaseAll();
    emit grabbedChanged();
}

void VmScreen::letGo()
{
    releaseAll();
    setFocus(false);
    if (window() && window()->contentItem()) window()->contentItem()->forceActiveFocus();
    setGrabbed(false);
}

void VmScreen::sendKey(int code, bool down)
{
    if (!m_link || code <= 0) return;
    if (down) m_down.insert(code);
    else m_down.remove(code);
    m_link->call(m_link->console.constData(), "org.qemu.Display1.Keyboard", down ? "Press" : "Release", g_variant_new("(u)", guint32(code)));
}

void VmScreen::releaseAll()
{
    const QSet<int> down = m_down;
    for (int k : down) sendKey(k, false);
    m_down.clear();
    m_ctrlAlt = false;
}

void VmScreen::sendCtrlAltDel()
{
    for (int k : {0x1d, 0x38, 0xd3}) sendKey(k, true);
    for (int k : {0xd3, 0x38, 0x1d}) sendKey(k, false);
}

void VmScreen::keyPressEvent(QKeyEvent *e)
{
    // Not giving the keyboard to a running machine (stopped, starting, let go):
    // the keys are the window's, so Tab, Esc and the window's keys still work
    if (!m_grabbed || !m_link || m_status != QLatin1String("on")) { e->ignore(); return; }
    e->accept();
    if (e->isAutoRepeat()) return;   // the system inside repeats keys itself
    const int code = qnumOf(int(e->nativeScanCode()) - 8);
    const bool ctrl = code == 0x1d || code == 0x9d, alt = code == 0x38 || code == 0xb8;
    if (ctrl || alt) {
        const bool ctrlDown = m_down.contains(0x1d) || m_down.contains(0x9d) || ctrl;
        const bool altDown = m_down.contains(0x38) || m_down.contains(0xb8) || alt;
        m_ctrlAlt = ctrlDown && altDown;
    } else {
        m_ctrlAlt = false;
    }
    sendKey(code, true);
}

void VmScreen::keyReleaseEvent(QKeyEvent *e)
{
    const int code = qnumOf(int(e->nativeScanCode()) - 8);
    if (!m_down.contains(code) && (!m_grabbed || !m_link)) { e->ignore(); return; }
    e->accept();
    if (e->isAutoRepeat()) return;
    if (m_down.contains(code)) sendKey(code, false);
    // Ctrl+Alt on their own: the keyboard comes back to Zirah
    if (m_ctrlAlt && (code == 0x1d || code == 0x9d || code == 0x38 || code == 0xb8)) letGo();
}

void VmScreen::pointerAt(QPointF p)
{
    const QRectF r = target();
    if (!m_link || r.isEmpty() || !r.contains(p)) return;
    const qreal sx = m_frame.width() / r.width(), sy = m_frame.height() / r.height();
    const guint32 x = guint32(qBound(0.0, (p.x() - r.x()) * sx, m_frame.width() - 1.0));
    const guint32 y = guint32(qBound(0.0, (p.y() - r.y()) * sy, m_frame.height() - 1.0));
    m_link->call(m_link->console.constData(), "org.qemu.Display1.Mouse", "SetAbsPosition", g_variant_new("(uu)", x, y));
}

namespace
{
int buttonOf(Qt::MouseButton b)
{
    switch (b) {
    case Qt::LeftButton: return 0;
    case Qt::MiddleButton: return 1;
    case Qt::RightButton: return 2;
    case Qt::BackButton: return 5;
    case Qt::ForwardButton: return 6;
    default: return -1;
    }
}
}

void VmScreen::mousePressEvent(QMouseEvent *e)
{
    e->accept();
    if (!hasActiveFocus()) forceActiveFocus(Qt::MouseFocusReason);
    pointerAt(e->position());
    const int b = buttonOf(e->button());
    if (m_link && b >= 0) m_link->call(m_link->console.constData(), "org.qemu.Display1.Mouse", "Press", g_variant_new("(u)", guint32(b)));
}

void VmScreen::mouseReleaseEvent(QMouseEvent *e)
{
    e->accept();
    pointerAt(e->position());
    const int b = buttonOf(e->button());
    if (m_link && b >= 0) m_link->call(m_link->console.constData(), "org.qemu.Display1.Mouse", "Release", g_variant_new("(u)", guint32(b)));
}

void VmScreen::mouseMoveEvent(QMouseEvent *e)
{
    e->accept();
    pointerAt(e->position());
}

void VmScreen::hoverMoveEvent(QHoverEvent *e)
{
    pointerAt(e->position());
}

void VmScreen::wheelEvent(QWheelEvent *e)
{
    e->accept();
    if (!m_link) return;
    pointerAt(e->position());
    const QPoint d = e->angleDelta();
    auto click = [this](int b) {
        m_link->call(m_link->console.constData(), "org.qemu.Display1.Mouse", "Press", g_variant_new("(u)", guint32(b)));
        m_link->call(m_link->console.constData(), "org.qemu.Display1.Mouse", "Release", g_variant_new("(u)", guint32(b)));
    };
    for (int i = 0; i < qMax(1, qAbs(d.y()) / 120) && d.y() != 0; ++i) click(d.y() > 0 ? 3 : 4);
    for (int i = 0; i < qMax(1, qAbs(d.x()) / 120) && d.x() != 0; ++i) click(d.x() > 0 ? 7 : 8);
}

void VmScreen::focusOutEvent(QFocusEvent *e)
{
    releaseAll();
    QQuickItem::focusOutEvent(e);
}

// ---- Sound

void VmScreen::gotAudioInit(int bits, bool isSigned, bool isFloat, int freq, int channels)
{
    gotAudioEnd();
    QAudioFormat f;
    f.setSampleRate(freq);
    f.setChannelCount(channels);
    f.setSampleFormat(isFloat ? QAudioFormat::Float : bits == 8 ? QAudioFormat::UInt8 : bits == 32 ? QAudioFormat::Int32 : QAudioFormat::Int16);
    Q_UNUSED(isSigned);
    m_audio = new QAudioSink(QMediaDevices::defaultAudioOutput(), f, this);
    m_audio->setBufferSize(freq * channels * (bits / 8) / 5);   // 200 ms
    m_audioOut = m_audio->start();
    emit soundChanged();
}

void VmScreen::gotAudio(const QByteArray &pcm)
{
    if (m_audioOut) m_audioOut->write(pcm);
}

void VmScreen::gotAudioVolume(bool mute, double volume)
{
    if (m_audio) m_audio->setVolume(mute ? 0.0 : volume);
}

void VmScreen::gotAudioEnd()
{
    if (!m_audio) return;
    m_audio->stop();
    m_audio->deleteLater();
    m_audio = nullptr;
    m_audioOut = nullptr;
    emit soundChanged();
}

// ---- Copy and paste

void VmScreen::gotClipboard(const QString &text, const QImage &image)
{
    m_lastFromGuest = text;
    if (!image.isNull()) QGuiApplication::clipboard()->setImage(image);
    else if (!text.isEmpty()) QGuiApplication::clipboard()->setText(text);
}

void VmScreen::clipboardChanged()
{
    if (!m_link || !m_link->up) return;
    const QString text = QGuiApplication::clipboard()->text();
    if (text.isEmpty() || text == m_lastFromGuest) return;
    {
        std::lock_guard<std::mutex> g(m_link->mu);
        m_link->clipText = text.toUtf8();
    }
    const guint32 serial = ++m_link->serial;
    const gchar *mimes[] = {kTextMime, nullptr};
    m_link->call("/org/qemu/Display1/Clipboard", "org.qemu.Display1.Clipboard", "Grab", g_variant_new("(uu^as)", 0u, serial, mimes));
}
}   // namespace lockers
