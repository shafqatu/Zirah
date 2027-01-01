#include "clipwatch.h"

#include "wlr-data-control-unstable-v1-client-protocol.h"

#include <QCoreApplication>
#include <QDebug>
#include <QSocketNotifier>
#include <QTimer>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>
#include <wayland-client.h>

namespace {
ClipboardWatch *s_instance = nullptr;

// Our own copies carry this kind, so the shell knows them when they come back
const char *kOwnMime = "application/x-zirah-shell";
const QStringList kTextMimes = {QStringLiteral("text/plain;charset=utf-8"), QStringLiteral("UTF8_STRING"),
                                QStringLiteral("text/plain"), QStringLiteral("TEXT"), QStringLiteral("STRING")};
constexpr qint64 kTextLimit = 1 << 20;            // 1 MB of text
constexpr qint64 kPictureLimit = 16 << 20;        // 16 MB picture

void global(void *data, wl_registry *r, uint32_t name, const char *interface, uint32_t version)
{
    static_cast<ClipboardWatch *>(data)->onGlobal(r, name, interface, version);
}
void globalRemove(void *, wl_registry *, uint32_t) {}
const wl_registry_listener registryListener = {global, globalRemove};

void offerMime(void *data, zwlr_data_control_offer_v1 *offer, const char *mime)
{
    static_cast<ClipboardWatch *>(data)->onMime(offer, mime);
}
const zwlr_data_control_offer_v1_listener offerListener = {offerMime};

void deviceOffer(void *data, zwlr_data_control_device_v1 *, zwlr_data_control_offer_v1 *offer)
{
    static_cast<ClipboardWatch *>(data)->onOffer(offer);
}
void deviceSelection(void *data, zwlr_data_control_device_v1 *, zwlr_data_control_offer_v1 *offer)
{
    static_cast<ClipboardWatch *>(data)->onSelection(offer);
}
void deviceFinished(void *data, zwlr_data_control_device_v1 *)
{
    static_cast<ClipboardWatch *>(data)->onFinished();
}
void devicePrimary(void *data, zwlr_data_control_device_v1 *, zwlr_data_control_offer_v1 *offer)
{
    static_cast<ClipboardWatch *>(data)->onPrimary(offer);
}
const zwlr_data_control_device_v1_listener deviceListener = {deviceOffer, deviceSelection, deviceFinished, devicePrimary};

void sourceSend(void *data, zwlr_data_control_source_v1 *source, const char *mime, int32_t fd)
{
    static_cast<ClipboardWatch *>(data)->onSend(source, mime, fd);
}
void sourceCancelled(void *data, zwlr_data_control_source_v1 *source)
{
    static_cast<ClipboardWatch *>(data)->onCancelled(source);
}
const zwlr_data_control_source_v1_listener sourceListener = {sourceSend, sourceCancelled};
}   // namespace

ClipboardWatch::ClipboardWatch(QObject *parent) : QObject(parent)
{
    s_instance = this;
    connectToCompositor();
}

ClipboardWatch::~ClipboardWatch()
{
    if (s_instance == this) s_instance = nullptr;
    delete m_readNotifier;   // before its fd is closed, as in endRead()
    if (m_readFd >= 0) ::close(m_readFd);
    delete m_notifier;
    for (auto *o : m_offers.keys()) zwlr_data_control_offer_v1_destroy(o);
    if (m_source) zwlr_data_control_source_v1_destroy(m_source);
    if (m_device) zwlr_data_control_device_v1_destroy(m_device);
    if (m_manager) zwlr_data_control_manager_v1_destroy(m_manager);
    if (m_seat) wl_seat_destroy(m_seat);
    if (m_registry) wl_registry_destroy(m_registry);
    if (m_display) wl_display_disconnect(m_display);
}

// One for the whole shell (clipboard history, the phone link), made on first
// use and kept for the shell's life: never owned by a part that may go away
ClipboardWatch *ClipboardWatch::instance()
{
    if (!s_instance && QCoreApplication::instance()) new ClipboardWatch(QCoreApplication::instance());
    return s_instance;
}

void ClipboardWatch::onGlobal(wl_registry *r, uint32_t name, const char *interface, uint32_t version)
{
    if (!strcmp(interface, wl_seat_interface.name) && !m_seat)
        m_seat = static_cast<wl_seat *>(wl_registry_bind(r, name, &wl_seat_interface, std::min(version, 5u)));
    else if (!strcmp(interface, zwlr_data_control_manager_v1_interface.name))
        m_manager = static_cast<zwlr_data_control_manager_v1 *>(
            wl_registry_bind(r, name, &zwlr_data_control_manager_v1_interface, std::min(version, 2u)));
}

void ClipboardWatch::connectToCompositor()
{
    m_display = wl_display_connect(nullptr);
    if (!m_display) return;
    m_registry = wl_display_get_registry(m_display);
    wl_registry_add_listener(m_registry, &registryListener, this);
    wl_display_roundtrip(m_display);
    if (!m_seat || !m_manager) {
        qWarning() << "zirah-shell: clipboard: the compositor didn't offer data-control (zirah-capture's gate)";
        return;
    }
    m_device = zwlr_data_control_manager_v1_get_data_device(m_manager, m_seat);
    zwlr_data_control_device_v1_add_listener(m_device, &deviceListener, this);
    m_notifier = new QSocketNotifier(wl_display_get_fd(m_display), QSocketNotifier::Read, this);
    connect(m_notifier, &QSocketNotifier::activated, this, &ClipboardWatch::dispatch);
    wl_display_flush(m_display);
}

void ClipboardWatch::dispatch()
{
    if (wl_display_dispatch(m_display) < 0) {
        qWarning() << "zirah-shell: clipboard: the connection broke";
        m_notifier->setEnabled(false);
        return;
    }
    wl_display_flush(m_display);
}

void ClipboardWatch::onOffer(zwlr_data_control_offer_v1 *offer)
{
    m_offers.insert(offer, {});
    zwlr_data_control_offer_v1_add_listener(offer, &offerListener, this);
}

void ClipboardWatch::onMime(zwlr_data_control_offer_v1 *offer, const char *mime)
{
    auto it = m_offers.find(offer);
    if (it != m_offers.end()) it->append(QString::fromUtf8(mime));
}

void ClipboardWatch::onPrimary(zwlr_data_control_offer_v1 *offer)
{
    // The middle-click selection: not clipboard history's. Forgotten here
    // too, or the next selection would destroy it a second time
    if (!offer || offer == m_reading) return;
    m_offers.remove(offer);
    zwlr_data_control_offer_v1_destroy(offer);
}

void ClipboardWatch::onFinished()
{
    // The compositor dropped the device (its seat went away): let go of it
    // and ask for a new one a moment later
    if (!m_device) return;
    zwlr_data_control_device_v1_destroy(m_device);
    m_device = nullptr;
    QTimer::singleShot(1000, this, [this] {
        if (m_device || !m_manager || !m_seat) return;
        m_device = zwlr_data_control_manager_v1_get_data_device(m_manager, m_seat);
        zwlr_data_control_device_v1_add_listener(m_device, &deviceListener, this);
        wl_display_flush(m_display);
    });
}

void ClipboardWatch::onSelection(zwlr_data_control_offer_v1 *offer)
{
    // Offers other than the new one are done with
    for (auto it = m_offers.begin(); it != m_offers.end();) {
        if (it.key() != offer && it.key() != m_reading) {
            zwlr_data_control_offer_v1_destroy(it.key());
            it = m_offers.erase(it);
        } else {
            ++it;
        }
    }
    ++m_generation;   // a read of the one before is no longer wanted
    stopReading(offer);
    const QStringList mimes = m_offers.value(offer);
    // What currentText() answers. The shell's own copy only while its source
    // is live: the type alone is one any app could offer
    const bool own = offer && m_source && mimes.contains(QString::fromLatin1(kOwnMime));
    m_noSelection = !offer;
    m_ownSelection = own;
    m_secretSelection = false;
    if (!offer) return;
    if (own) return;
    const bool secret = mimes.contains(QStringLiteral("x-kde-passwordManagerHint"))
                        || mimes.contains(QStringLiteral("application/x-zirah-secret"));
    m_secretSelection = secret;
    m_last.clear();
    if (secret) {
        emit copied(QString(), true);
        emit copiedData({}, true);
        return;
    }
    readOffer(offer, mimes);
}

// A read of an older copy that is still going is dropped, and that offer with it
void ClipboardWatch::stopReading(zwlr_data_control_offer_v1 *keep)
{
    endRead();
    m_toRead.clear();
    m_read.clear();
    m_chunk.clear();
    if (m_reading && m_reading != keep) {
        m_offers.remove(m_reading);
        zwlr_data_control_offer_v1_destroy(m_reading);
    }
    m_reading = nullptr;
}

void ClipboardWatch::readOffer(zwlr_data_control_offer_v1 *offer, const QStringList &mimes)
{
    // What clipboard history keeps: text, a file list, a picture
    QStringList want;
    for (const QString &m : kTextMimes)
        if (mimes.contains(m)) { want.append(m); break; }
    if (mimes.contains(QStringLiteral("text/uri-list"))) want.append(QStringLiteral("text/uri-list"));
    if (mimes.contains(QStringLiteral("image/png"))) want.append(QStringLiteral("image/png"));
    if (want.isEmpty()) return;
    endRead();
    m_reading = offer;
    m_toRead = want;
    m_read.clear();
    readNext();
}

// The pipe's notifier stops watching before its fd is closed. The other way
// round, Qt polls a closed fd ("QSocketNotifier: Invalid socket N and type
// 'Read', disabling..."), and the next pipe can get the same number while the
// old notifier, only deleted later, still watches it and calls its reader.
// deleteLater: this may run inside that notifier's own activated()
void ClipboardWatch::endRead()
{
    if (m_readNotifier) {
        m_readNotifier->setEnabled(false);
        m_readNotifier->disconnect(this);
        m_readNotifier->deleteLater();
        m_readNotifier = nullptr;
    }
    if (m_readFd >= 0) {
        ::close(m_readFd);
        m_readFd = -1;
    }
}

void ClipboardWatch::readNext()
{
    if (m_toRead.isEmpty()) {
        // All read: hand it on
        const QHash<QString, QByteArray> data = m_read;
        m_read.clear();
        m_reading = nullptr;
        QString text;
        for (const QString &m : kTextMimes)
            if (data.contains(m)) text = QString::fromUtf8(data.value(m));
        if (text.isEmpty() && data.contains(QStringLiteral("text/uri-list"))) text = QString::fromUtf8(data.value(QStringLiteral("text/uri-list")));
        m_last = data;
        if (!text.isEmpty()) emit copied(text, false);
        emit copiedData(data, false);
        return;
    }
    const QString mime = m_toRead.takeFirst();
    int fds[2];
    if (pipe2(fds, O_CLOEXEC | O_NONBLOCK) != 0) {
        m_toRead.clear();
        m_read.clear();
        m_reading = nullptr;   // not stuck "reading" (workflowbridge.cpp waits for it)
        return;
    }
    zwlr_data_control_offer_v1_receive(m_reading, mime.toUtf8().constData(), fds[1]);
    ::close(fds[1]);
    wl_display_flush(m_display);
    m_readFd = fds[0];
    m_chunk.clear();
    m_limit = mime.startsWith(QLatin1String("image/")) ? kPictureLimit : kTextLimit;
    const int generation = m_generation;
    QSocketNotifier *const notifier = new QSocketNotifier(m_readFd, QSocketNotifier::Read, this);
    m_readNotifier = notifier;
    // An app that never answers: give up after five seconds. Only on this
    // pipe's own notifier: a later one of the same copy is another read
    QTimer::singleShot(5000, notifier, [this, generation, notifier] {
        if (generation != m_generation || m_readNotifier != notifier) return;
        endRead();
        m_toRead.clear();
        m_reading = nullptr;
    });
    connect(m_readNotifier, &QSocketNotifier::activated, this, [this, mime, generation] {
        char buf[65536];
        bool done = false;
        while (true) {
            const ssize_t n = ::read(m_readFd, buf, sizeof(buf));
            if (n > 0) {
                m_chunk.append(buf, int(n));
                if (m_chunk.size() > m_limit) { m_chunk.clear(); done = true; break; }
                continue;
            }
            if (n == 0) done = true;
            else if (errno != EAGAIN && errno != EINTR) done = true;
            break;
        }
        if (!done) return;
        endRead();
        if (generation != m_generation) return;   // a newer copy came meanwhile
        if (!m_chunk.isEmpty()) m_read.insert(mime, m_chunk);
        m_chunk.clear();
        readNext();
    });
}

QString ClipboardWatch::currentText(bool *secret) const
{
    if (secret) *secret = m_secretSelection;
    if (m_noSelection || m_secretSelection) return {};
    const QHash<QString, QByteArray> &data = m_ownSelection ? m_sourceData : m_last;
    for (const QString &m : kTextMimes)
        if (data.contains(m)) return QString::fromUtf8(data.value(m));
    return QString::fromUtf8(data.value(QStringLiteral("text/uri-list")));
}

void ClipboardWatch::setText(const QString &text, const QString &origin)
{
    QHash<QString, QByteArray> data;
    data.insert(QStringLiteral("text/plain;charset=utf-8"), text.toUtf8());
    setData(data, origin);
}

void ClipboardWatch::setData(const QHash<QString, QByteArray> &data, const QString &origin)
{
    if (!m_device || data.isEmpty()) return;
    Q_UNUSED(origin)
    if (m_source) zwlr_data_control_source_v1_destroy(m_source);
    m_source = zwlr_data_control_manager_v1_create_data_source(m_manager);
    zwlr_data_control_source_v1_add_listener(m_source, &sourceListener, this);
    m_sourceData = data;
    // Text under every name apps ask for
    for (const QString &m : kTextMimes) {
        if (data.contains(m)) {
            const QByteArray text = data.value(m);
            for (const QString &alias : kTextMimes) m_sourceData.insert(alias, text);
            break;
        }
    }
    for (auto it = m_sourceData.cbegin(); it != m_sourceData.cend(); ++it)
        zwlr_data_control_source_v1_offer(m_source, it.key().toUtf8().constData());
    zwlr_data_control_source_v1_offer(m_source, kOwnMime);
    zwlr_data_control_device_v1_set_selection(m_device, m_source);
    wl_display_flush(m_display);
    // Ours from now: the compositor's selection event comes later, and a
    // workflow that puts text on the clipboard may take it the next moment
    // (workflowbridge.cpp). A copy made after this one still replaces it.
    m_noSelection = false;
    m_ownSelection = true;
    m_secretSelection = false;
}

void ClipboardWatch::onSend(zwlr_data_control_source_v1 *source, const char *mime, int fd)
{
    const QByteArray data = source == m_source ? m_sourceData.value(QString::fromUtf8(mime)) : QByteArray();
    // Written apart from the shell's thread: a big picture to a slow app
    // must not hold the desktop up
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) & ~O_NONBLOCK);
    (void)QtConcurrent::run([fd, data] {
        qint64 done = 0;
        while (done < data.size()) {
            const ssize_t n = ::write(fd, data.constData() + done, size_t(data.size() - done));
            if (n <= 0) {
                if (n < 0 && errno == EINTR) continue;
                break;
            }
            done += n;
        }
        ::close(fd);
    });
}

void ClipboardWatch::onCancelled(zwlr_data_control_source_v1 *source)
{
    zwlr_data_control_source_v1_destroy(source);
    if (source == m_source) {
        m_source = nullptr;
        m_sourceData.clear();
    }
}
