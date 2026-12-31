#pragma once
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
    void watch(const QStringList &events = {});
    // Connections made by the caller instead (each time, also again after the
    // compositor restarts): a socket already connected to the path, or -1.
    // The covered screen's connects while holding the shell's group (remotecover.cpp)
    void setConnector(std::function<int(const QByteArray &path)> connector) { m_connector = std::move(connector); }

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
    std::function<int(const QByteArray &)> m_connector;
};
