// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QHash>
#include <QHostAddress>
#include <QList>
#include <QObject>
#include <QSet>
#include <QTimer>

class QTcpServer;

// The door a phone sends pages through: a small web server on this
// computer's address on a network the person trusts, open only while Zirah
// PDF shows the code (10 minutes, and each page brings it back to 10).
//
// Everything is under /p/<token>, 128 random bits the code carries; any other
// path is "not found", and an address that keeps guessing is shut out. The
// phone locks each page before sending it, with the key in the code's # part,
// which browsers never send, so this program never has it: pages are written
// as they arrive to <dir>/page-N.locked for Zirah Reader to open.
//
// HTTP is read here, not with QtHttpServer: Qt 6.8's server keeps a request's
// headers and body in memory however big they are (no limits at all), and
// this door can be reached by anything on the network. This reader takes one
// request per connection, refuses a body before reading it when it's too big,
// and writes a page to its file as it comes.
class PhoneDoor : public QObject
{
    Q_OBJECT

public:
    struct Limits {
        qint64 pageBytes = 25 << 20;   // one locked page, as sent
        int pages = 200;               // for one code
        int openSeconds = 600;         // the door's time; each page brings it back to this
        int connections = 16;          // at once
        int perAddress = 8;            // at once, from one address
        int idleMs = 20000;            // a connection quiet this long is closed
        int requestMs = 10 * 60000;    // and one whose request takes longer
        int perMinute = 120;           // requests from one address
        int misses = 20;               // wrong paths before an address is shut out
        int pollMs = 25000;            // how long the phone's "anything for me?" waits
        int pollers = 4;               // phones waiting like that at once
        int uploads = 2;               // pages coming in at once
    };

    explicit PhoneDoor(QObject *parent = nullptr);
    ~PhoneDoor() override;

    void setLimits(const Limits &limits) { m_limits = limits; }
    // Opens on address (a random port, a new token); pages go to dir, which
    // must exist. computerName is shown on the phone. "" or why not.
    QString open(const QHostAddress &address, const QString &dir, const QString &computerName);
    // Closes the door: waiting phones hear it's over, pages half in are dropped
    void close(const QString &why);

    bool isOpen() const { return m_server != nullptr; }
    QString url() const;               // http://address:port/p/token
    QByteArray token() const { return m_token; }
    quint16 port() const { return m_port; }
    qint64 expires() const { return m_expires; }   // seconds since 1970
    int pages() const { return m_pages; }
    // A note on the phone: "take page N again". label is what the phone calls
    // it ("Page 6"), "" for "Page N".
    void askAgain(int page, const QString &label);

    // A short name for the device a browser's User-Agent describes: its
    // model when the browser still says it, else "A phone" or "A tablet"
    static QString deviceName(const QByteArray &userAgent);

signals:
    void joined(const QString &agent);
    // A locked page came in; again is the page it was taken again for, or 0
    void page(int n, const QString &file, int again);
    void expiresChanged(qint64 expires);
    void closed(const QString &why);

private:
    struct Conn;
    void accept();
    void readFrom(Conn *c);
    void readHead(Conn *c, const QByteArray &rest);
    void route(Conn *c, const QByteArray &rest);
    void startPage(Conn *c, const QByteArray &rest);
    void readBody(Conn *c, QByteArray data);
    void finishBody(Conn *c);
    void sendNotes(Conn *c);
    void respond(Conn *c, int status, const QByteArray &type, const QByteArray &body, const QByteArray &extra = {});
    void fail(Conn *c, int status, const char *why, const QByteArray &extra = {});
    void miss(Conn *c);
    void drop(quint64 id);
    bool tooMany(const QHostAddress &peer);
    void keepOpen();
    QByteArray file(const QString &name) const;

    Limits m_limits;
    QTcpServer *m_server = nullptr;
    QByteArray m_token, m_host, m_base;   // m_host: "address:port", as the Host header must say
    QHostAddress m_address;
    quint16 m_port = 0;
    QString m_dir, m_name;
    qint64 m_expires = 0;
    QTimer m_expiry;
    int m_pages = 0, m_uploading = 0, m_serial = 0;
    quint64 m_nextConn = 1;
    QHash<quint64, Conn *> m_conns;
    QHash<QHostAddress, QList<qint64>> m_recent;   // request times (ms) from each address
    QHash<QHostAddress, int> m_misses;
    QSet<QHostAddress> m_shut, m_joined;
    struct Note { int id, page; QString label; };
    QList<Note> m_notes;
    int m_noteSerial = 0;
};
