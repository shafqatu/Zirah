#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// What goes between Ludo's computers, and the little web server phones use.
//
// Zirah to Zirah: TLS on port 8150, the host's certificate checked against
// the fingerprint it announced (as Nearby Share checks one); inside, each
// message is 4 bytes of length and a JSON object, at most 64 KB.
// Phones: plain HTTP on the same port (the first byte tells them apart: TLS
// starts with 22), a page, and four small JSON calls (host.cpp).
//
// Only names, moves and reactions travel; tests/tst_ludo.cpp checks the readers.
#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QString>

namespace ludo
{
constexpr quint16 kPort = 8150;          // TCP: the game; UDP: finding games nearby
constexpr int kMaxFrame = 64 * 1024;
constexpr int kVersion = 1;

QByteArray frame(const QJsonObject &message);

class FrameReader
{
public:
    // Adds bytes; the whole messages that came, in order. A frame too big or
    // not a JSON object makes failed() true (the connection is then closed).
    QList<QJsonObject> feed(const QByteArray &bytes);
    bool failed() const { return m_failed; }

private:
    QByteArray m_buffer;
    bool m_failed = false;
};

struct HttpRequest
{
    QByteArray method, path, query;
    QHash<QByteArray, QByteArray> headers;   // names in lower case
    QByteArray body;
    QByteArray param(const QByteArray &name) const;   // from the query
};

// One request per connection, read as it comes, with limits: 8 KB of
// request line and headers, 4 KB of body (nothing the page sends is bigger)
class HttpReader
{
public:
    enum State { More, Done, Failed };
    State feed(const QByteArray &bytes);
    const HttpRequest &request() const { return m_request; }
    int status() const { return m_status; }   // when Failed: the answer to give

private:
    State fail(int status) { m_status = status; return m_state = Failed; }
    QByteArray m_buffer;
    HttpRequest m_request;
    qint64 m_length = -1;
    State m_state = More;
    int m_status = 400;
};

QByteArray httpResponse(int status, const QByteArray &type, const QByteArray &body);

// The code word phones type (or read from the QR code): four letters that
// can't be taken for numbers
QString newCodeWord();
bool sameText(const QString &a, const QString &b);   // in the same time, however much matches
// A name as given: printable, trimmed, at most 24 characters
QString cleanName(const QString &name);
// The quick reactions anyone may send (L8: no typed chat)
bool isReaction(const QString &r);
} // namespace ludo
