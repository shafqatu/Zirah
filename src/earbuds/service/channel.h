#pragma once
// The line to one pair: an L2CAP channel to AirPods, or the serial channel
// BlueZ opened to Galaxy Buds. Nothing waits: what can't be sent now goes later.
#include <QByteArray>
#include <QList>
#include <QObject>

#include <cstdint>
#include <vector>

class QSocketNotifier;

namespace earbuds
{
class Channel : public QObject
{
    Q_OBJECT
  public:
    explicit Channel(QObject *parent = nullptr);
    ~Channel() override;
    /** To AirPods at @address, on a protocol number ("PSM"). opened() or closed() follows. */
    void openApple(const QString &address, int psm);
    /** A channel that's open already */
    void take(int fd);
    void send(const std::vector<uint8_t> &bytes);
    void close();
    bool isOpen() const { return m_fd >= 0 && !m_connecting; }

#ifdef ZIRAH_EARBUDS_TESTING
    /** Tests: gives our end of a line to the pretend AirPods (-1: they don't answer) */
    static int (*testLine)(const QString &address);
#endif

  signals:
    void opened();
    void received(const std::vector<uint8_t> &bytes);
    /** It's gone, or never came: @why for the log */
    void closed(const QString &why);

  private:
    void watch();
    void readable();
    void writable();
    void fail(const QString &why);

    int m_fd = -1;
    bool m_connecting = false;
    QSocketNotifier *m_in = nullptr, *m_out = nullptr;
    QList<std::vector<uint8_t>> m_waiting;
};
}
