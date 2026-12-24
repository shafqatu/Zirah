#pragma once
// (A copy of the shell's client, src/shell/wayfire.h: the screenshot app asks for
// the window list, the focused window and output, and "Scroll for me".)
#include <QJsonObject>
#include <QLocalSocket>
#include <QObject>
#include <functional>
#include <queue>

// Client for Wayfire's IPC socket ($WAYFIRE_SOCKET). Messages both ways are
// a 32-bit little-endian length followed by JSON. Requests are answered in
// order; events ("event" key) arrive in between once we subscribe.
class WayfireIpc : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool connected READ connected NOTIFY connectedChanged)
public:
    using Reply = std::function<void(const QJsonObject &)>;
    explicit WayfireIpc(QObject *parent = nullptr);
    ~WayfireIpc() override;

    bool connected() const { return m_socket.state() == QLocalSocket::ConnectedState; }
    void call(const QString &method, const QJsonObject &data = {}, Reply reply = {});
    // Connect now if not yet (a local socket answers at once); false without Wayfire.
    bool waitConnected(int ms = 300);
    void watch(const QStringList &events = {});

signals:
    void connectedChanged();
    void event(const QString &name, const QJsonObject &data);

private:
    void connectToCompositor();
    void readIncoming();

    QLocalSocket m_socket;
    QByteArray m_buffer;
    std::queue<Reply> m_pending;
    int m_retries = 0;
};
