#pragma once
// Share by link: files for a phone without LocalSend. Nearby Share shows a
// code; the phone's camera opens a page in its browser that lists the files
// and downloads them.
//
// Like Zirah Reader's phone scanning (src/reader/scanhelper/phonedoor.h), whose
// page and encryption this follows: plain HTTP (a phone's browser refuses a
// self-signed certificate), but everything it carries is locked on this
// computer with libsodium's secretbox under a key that only the code's "#"
// part holds, which browsers never send. The page (link/) opens it with
// TweetNaCl's secretbox. Paths are under /l/<token>/ (128 random bits);
// anything else is "not found", and an address that keeps guessing is shut out.
//
// Port 53318 on this computer's address on the network, open while the code
// shows (10 minutes; the security service opens it only on networks you
// trust, as for 53317).
#include <QByteArray>
#include <QHash>
#include <QHostAddress>
#include <QJsonObject>
#include <QObject>
#include <QStringList>
#include <QTimer>

class QTcpServer;
class QTcpSocket;

class LinkDoor : public QObject
{
    Q_OBJECT
public:
    static constexpr quint16 kPort = 53318;
    static constexpr qint64 kChunk = 1 << 20;   // a file goes in 1 MiB pieces, each locked on its own

    explicit LinkDoor(QObject *parent = nullptr);
    ~LinkDoor() override;

    /** Opens for these files on address. "" or why not. */
    QString open(const QHostAddress &address, const QStringList &paths, const QString &computerName, int seconds = 600);
    void close();
    bool isOpen() const { return m_server != nullptr; }

    /** {url, qr: [rows of 0/1], until, files: [{name, size}], fetched} for the window */
    QJsonObject state() const;

signals:
    void changed();

private:
    void onConnection();
    void serve(QTcpSocket *s, const QByteArray &method, const QString &path);
    QByteArray seal(const QByteArray &plain) const;
    QByteArray asset(const QString &name) const;

    QTcpServer *m_server = nullptr;
    QHostAddress m_address;
    QByteArray m_token, m_key;        // the key never leaves except inside the code's "#"
    QStringList m_paths;
    QString m_name;
    qint64 m_until = 0;
    int m_fetched = 0;
    QHash<QString, int> m_misses;
    QTimer m_expire;
};
