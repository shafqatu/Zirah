#pragma once
// The clipboard as the shell sees it (clipboard history, Super+V; the phone
// link's shared clipboard): a Wayland connection of the shell's own with
// wlr-data-control, which the compositor's gate (src/capture/gate.cpp) gives
// only to /usr/bin/zirah-shell and remote desktop. Apps keep the ordinary
// clipboard: they see it only when they paste.
//
// Every new copy is read once (text, links and file lists up to 1 MB, a
// picture up to 16 MB) and handed on; nothing here keeps it. A copy marked
// secret is never read beyond its marks: Zirah Passwords and the keyring
// add "x-kde-passwordManagerHint: secret" (as KeePassXC does), and Zirah's
// own "application/x-zirah-secret". The primary selection (middle-click) is
// left alone.
#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QStringList>

struct wl_display;
struct wl_registry;
struct wl_seat;
struct zwlr_data_control_manager_v1;
struct zwlr_data_control_device_v1;
struct zwlr_data_control_offer_v1;
struct zwlr_data_control_source_v1;
class QSocketNotifier;

class ClipboardWatch : public QObject
{
    Q_OBJECT
public:
    explicit ClipboardWatch(QObject *parent = nullptr);
    ~ClipboardWatch() override;
    static ClipboardWatch *instance();
    bool ready() const { return m_device != nullptr; }

    /** Put text on the clipboard as an ordinary copy (origin: "history",
        "emoji", "phone"…, so the shell knows the copy it sees is its own). */
    void setText(const QString &text, const QString &origin);
    /** Put several kinds at once (a picture: "image/png"; files:
        "text/uri-list"), the way an app's copy had them. */
    void setData(const QHash<QString, QByteArray> &data, const QString &origin);
    /** What's on the clipboard now, as read (empty when it's secret, or
        nothing was read): the emoji picker puts it back after pasting */
    QHash<QString, QByteArray> lastData() const { return m_last; }
    /** The clipboard's text now, the shell's own copies included: "" when
        it holds no text or a secret (*secret then true), or while a new
        copy is still being read (reading()). For Zirah Workflows' clipboard
        box (workflowbridge.cpp). */
    QString currentText(bool *secret = nullptr) const;
    bool reading() const { return m_reading != nullptr; }
    /** The compositor has said what's on the clipboard since this watch started */
    bool seenSelection() const { return m_generation > 0; }

    // For the Wayland listeners (C callbacks)
    void onGlobal(wl_registry *registry, uint32_t name, const char *interface, uint32_t version);
    void onOffer(zwlr_data_control_offer_v1 *offer);
    void onMime(zwlr_data_control_offer_v1 *offer, const char *mime);
    void onSelection(zwlr_data_control_offer_v1 *offer);
    void onPrimary(zwlr_data_control_offer_v1 *offer);
    void onFinished();
    void onSend(zwlr_data_control_source_v1 *source, const char *mime, int fd);
    void onCancelled(zwlr_data_control_source_v1 *source);
    void stopReading(zwlr_data_control_offer_v1 *keep);

signals:
    /** A new copy with text (plain text, a link, a file list), or secret
        (its text never read: "" then). Not for the shell's own copies. */
    void copied(const QString &text, bool secret);
    /** Any new copy, for clipboard history: what it holds, read whole.
        data: mime → bytes (only the kinds history keeps); secret as above. */
    void copiedData(const QHash<QString, QByteArray> &data, bool secret);

private:
    void connectToCompositor();
    void dispatch();
    void readOffer(zwlr_data_control_offer_v1 *offer, const QStringList &mimes);
    void readNext();
    void endRead();

    wl_display *m_display = nullptr;
    wl_registry *m_registry = nullptr;
    wl_seat *m_seat = nullptr;
    zwlr_data_control_manager_v1 *m_manager = nullptr;
    zwlr_data_control_device_v1 *m_device = nullptr;
    QSocketNotifier *m_notifier = nullptr;
    QHash<zwlr_data_control_offer_v1 *, QStringList> m_offers;   // offers and their kinds
    zwlr_data_control_source_v1 *m_source = nullptr;             // our copy, while it's the clipboard
    QHash<QString, QByteArray> m_sourceData;
    bool m_ownSelection = false;   // the clipboard is the shell's own copy (m_sourceData)
    bool m_noSelection = true;     // nothing is on the clipboard
    bool m_secretSelection = false;
    QHash<QString, QByteArray> m_last;

    // Reading the current copy, one kind after another
    zwlr_data_control_offer_v1 *m_reading = nullptr;
    QStringList m_toRead;
    QHash<QString, QByteArray> m_read;
    bool m_readSecret = false;
    int m_readFd = -1;
    QSocketNotifier *m_readNotifier = nullptr;
    QByteArray m_chunk;
    qint64 m_limit = 0;
    int m_generation = 0;
};
