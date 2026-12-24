#pragma once
// The socket between a walled widget and its courier (descriptor 3 in both;
// src/widgets/CONTRACT.md, "Widget ↔ courier"): frames of a 4-byte
// big-endian length and a JSON object, and after an object whose "size"
// isn't 0, one more frame of that many bytes, its body. Non-blocking both
// ways; whatever is too big, or isn't a frame, closes it.
#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QPair>

class QSocketNotifier;

namespace zirah::widgetnet
{
// What a link reads: whole messages, out of the bytes as they come
class FrameReader
{
public:
    explicit FrameReader(qsizetype maxBody) : m_maxBody(maxBody) {}
    // False once something arrived that isn't a frame, or is too big
    bool append(const QByteArray &more);
    bool next(QJsonObject *head, QByteArray *body);
    static QByteArray frame(const QJsonObject &head, const QByteArray &body);
private:
    bool parse();
    qsizetype m_maxBody;
    QByteArray m_buffer;
    QJsonObject m_head;        // a head whose body hasn't come yet
    bool m_haveHead = false;
    QList<QPair<QJsonObject, QByteArray>> m_done;
};

class Link : public QObject
{
    Q_OBJECT
public:
    // Takes `fd` (made non-blocking); bodies it reads may be up to maxBody
    Link(int fd, qsizetype maxBody, QObject *parent = nullptr);
    ~Link() override;
    void send(const QJsonObject &head, const QByteArray &body = {});
    bool isOpen() const { return m_fd >= 0; }
    void close();
signals:
    void message(const QJsonObject &head, const QByteArray &body);
    void closed();
private:
    void readSome();
    void writeSome();
    int m_fd = -1;
    FrameReader m_reader;
    QByteArray m_out;
    QSocketNotifier *m_read = nullptr, *m_write = nullptr;
};
}
