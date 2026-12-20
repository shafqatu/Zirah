#pragma once
// Puts a picture on the clipboard right after a shortcut (Alt+Print…).
//
// Wayland takes a copy only with the number of something the person just did
// in this program. Qt sends the number of the last key or click it got here;
// a picture taken with a shortcut has neither (the keys went to the window in
// front), so Qt sent 0, the compositor refused it, and the card still said
// "copied" (found on 20 Dec 2026). What this program does get is the keyboard,
// for the moment of the flash, and that has a number too, which Qt doesn't
// use. So the copy is made here, with the newer of the two.
//
// The PNG is made beside the app's own thread and is the only kind offered:
// every app reads it, and it keeps a window's see-through shadow.
#include <QByteArray>
#include <QFuture>
#include <QImage>
#include <QObject>

struct wl_array;
struct wl_data_device;
struct wl_data_device_manager;
struct wl_data_offer;
struct wl_data_source;
struct wl_keyboard;
struct wl_surface;

class Clipper : public QObject
{
    Q_OBJECT
public:
    explicit Clipper(QObject *parent = nullptr);
    ~Clipper() override;
    /** The keyboard is with one of this app's windows. */
    bool hasKeyboard() const { return m_focused; }
    /** False when the compositor would refuse it: nothing was copied. */
    bool copy(const QImage &image);
    /** A picture copied here is still what people paste: this app has to stay. */
    bool owns() const { return m_source != nullptr; }

    // From Wayland
    void entered(uint32_t serial) { m_focused = true; m_entered = serial; }
    void left() { m_focused = false; }
    void selectionIs(wl_data_offer *offer);
    void send(wl_data_source *source, int fd);
    void cancelled(wl_data_source *source);

private:
    void connectTo();
    wl_data_device_manager *m_manager = nullptr;
    wl_data_device *m_device = nullptr;
    wl_keyboard *m_keyboard = nullptr;
    wl_data_source *m_source = nullptr;
    wl_data_offer *m_offer = nullptr;
    QFuture<QByteArray> m_png;
    uint32_t m_entered = 0;
    bool m_focused = false;
};
