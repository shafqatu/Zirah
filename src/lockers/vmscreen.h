#pragma once
// A virtual machine's screen in a Zirah window: a client of QEMU's D-Bus
// display (no SPICE viewer, no GTK).
//
// How it connects: the VM's own control socket (qmp-win.sock) gets one end
// of a socket pair (getfd + add_client "@dbus-display"); the other end is a
// peer-to-peer D-Bus connection to QEMU (QEMU authenticates, we're the
// client). On it we register a listener (Console.RegisterListener with a
// second socket pair): QEMU then calls us with the screen, shared through
// memory (Listener.Unix.Map: ScanoutMap/UpdateMap) or copied (Scanout/
// Update), and its pointer's shape. Keys (as QEMU's key numbers), the
// pointer (absolute, a USB tablet inside), the window's size (SetUIInfo: the
// screen follows the window where the system inside supports it), sound
// (an audio listener, played with Qt Multimedia) and copy and paste
// (QEMU's clipboard, with spice-vdagent inside) go the same way.
//
// GDBus does the D-Bus side, in a thread of its own with its own GLib main
// context, so it works whatever event loop Qt uses; what it gets is handed
// to the Qt thread.
#include <QImage>
#include <QPointer>
#include <QQuickItem>
#include <QSet>
#include <QTimer>

#include <memory>

class QAudioSink;
class QIODevice;

namespace lockers
{
class Qmp;
struct DisplayLink;

class VmScreen : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString name READ name WRITE setName NOTIFY nameChanged)
    // off (not running) | connecting | on | error
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY statusChanged)
    Q_PROPERTY(int guestWidth READ guestWidth NOTIFY guestSizeChanged)
    Q_PROPERTY(int guestHeight READ guestHeight NOTIFY guestSizeChanged)
    // The keyboard goes to the VM (until Ctrl+Alt, or the window loses focus)
    Q_PROPERTY(bool grabbed READ grabbed NOTIFY grabbedChanged)
    // Tell the system inside the window's size (it may follow it)
    Q_PROPERTY(bool followWindow MEMBER m_follow NOTIFY followWindowChanged)
    Q_PROPERTY(bool sound READ sound NOTIFY soundChanged)

public:
    explicit VmScreen(QQuickItem *parent = nullptr);
    ~VmScreen() override;

    QString name() const { return m_name; }
    void setName(const QString &n);
    QString status() const { return m_status; }
    QString statusText() const { return m_statusText; }
    int guestWidth() const { return m_frame.isNull() ? 0 : m_frame.width(); }
    int guestHeight() const { return m_frame.isNull() ? 0 : m_frame.height(); }
    bool grabbed() const { return m_grabbed; }
    bool sound() const { return m_audio != nullptr; }

    Q_INVOKABLE void reconnect();
    Q_INVOKABLE void letGo();
    Q_INVOKABLE void sendCtrlAltDel();

    // From the D-Bus thread (queued to this one)
    void gotFrame(const QImage &img, std::shared_ptr<void> keep);
    void gotUpdate(int x, int y, const QImage &part);
    void gotMapUpdate();
    void gotDisable();
    void gotCursor(const QImage &img, int hx, int hy);
    void gotCursorVisible(bool on);
    void gotAudioInit(int bits, bool isSigned, bool isFloat, int freq, int channels);
    void gotAudio(const QByteArray &pcm);
    void gotAudioVolume(bool mute, double volume);
    void gotAudioEnd();
    void gotClipboard(const QString &text, const QImage &image);
    void linkUp();
    void linkDown(const QString &why);

signals:
    void nameChanged();
    void statusChanged();
    void guestSizeChanged();
    void grabbedChanged();
    void followWindowChanged();
    void soundChanged();

protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
    void geometryChange(const QRectF &n, const QRectF &o) override;
    void keyPressEvent(QKeyEvent *e) override;
    void keyReleaseEvent(QKeyEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void hoverMoveEvent(QHoverEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
    void focusOutEvent(QFocusEvent *e) override;

private:
    void setStatus(const QString &s, const QString &text);
    void start();
    void stop();
    QRectF target() const;
    void pointerAt(QPointF p);
    void sendKey(int code, bool down);
    void releaseAll();
    void setGrabbed(bool on);
    void sendUiInfo();
    void clipboardChanged();

    QString m_name;
    QString m_status = QStringLiteral("off"), m_statusText;
    QPointer<Qmp> m_qmp;
    DisplayLink *m_link = nullptr;
    QImage m_frame;                    // the screen (over shared memory, or our copy)
    std::shared_ptr<void> m_keep;      // keeps the shared memory mapped
    bool m_dirty = false;
    bool m_grabbed = false;
    bool m_follow = true;
    bool m_ctrlAlt = false;            // Ctrl and Alt down with nothing else: lets go on release
    QSet<int> m_down;                  // keys sent down
    QTimer m_retry, m_uiInfo;
    QAudioSink *m_audio = nullptr;
    QIODevice *m_audioOut = nullptr;
    QString m_lastFromGuest;
};
}
