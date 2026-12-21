#pragma once
// A small NBD client, enough to read a disk QEMU exports on a Unix socket
// (zirah-lockers backup reads a running VM's still picture of its disk this
// way: copy.cpp). Fixed newstyle handshake, NBD_OPT_EXPORT_NAME, simple
// replies to NBD_CMD_READ, then NBD_CMD_DISC. Blocking, with time limits.
// 13 December 2026.
#include <QByteArray>
#include <QString>

namespace lockers
{
class NbdReader
{
public:
    NbdReader() = default;
    ~NbdReader();
    NbdReader(const NbdReader &) = delete;
    NbdReader &operator=(const NbdReader &) = delete;

    bool open(const QString &socketPath, const QByteArray &exportName, QString *why);
    qint64 size() const { return m_size; }
    // Reads length bytes at offset into out (length at most 32 MiB)
    bool read(qint64 offset, quint32 length, char *out, QString *why);
    void close();

private:
    bool sendAll(const void *data, size_t length, QString *why);
    bool readAll(void *data, size_t length, QString *why);

    int m_fd = -1;
    qint64 m_size = 0;
    quint64 m_handle = 1;
};
}
