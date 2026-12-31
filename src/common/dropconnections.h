#pragma once
// For an object that takes connections on a listening socket it holds as a
// member (QLocalServer, QTcpServer or QSslServer, not a pointer): its
// destructor calls zirah::dropConnections({&m_server}) first.
//
// The sockets a server hands out are the server's children. C++ takes an
// object's members apart, the last declared first, before its QObject part
// goes, so a member server goes while the object still takes signals and
// after the members declared below it are gone. A connection still open is
// then deleted with its server, says "disconnected", and its handler runs on
// freed members: zirah-securityd's finger broker (its SIGSEGV when it
// stopped), Zirah Chat's service, the Clocks agent, the calendars and
// contacts service, Miracast's RTSP side (December 2026).
//
// Here the servers stop listening (a connection not taken in yet goes with
// that), and every connection they gave, open, just hung up or waiting for
// its deleteLater, is cut from all its signals and deleted, while what its
// handlers used is still there. Nothing of theirs runs any more.
//
// (A server made with `new QLocalServer(this)` needs none of this: Qt cuts
// the object's own handlers before it deletes its children.)
#include <QIODevice>
#include <QList>
#include <QLocalServer>
#include <QObject>
#include <QTcpServer>

#include <initializer_list>
#include <utility>

namespace zirah
{
inline void dropConnections(std::initializer_list<QObject *> servers)
{
    QList<QIODevice *> gone;
    for (QObject *server : servers) {
        if (auto *l = qobject_cast<QLocalServer *>(server)) l->close();
        else if (auto *t = qobject_cast<QTcpServer *>(server)) t->close();
        // (the servers' own helpers, a socket notifier, aren't devices)
        for (QIODevice *c : server->findChildren<QIODevice *>(Qt::FindDirectChildrenOnly))
            if (!gone.contains(c)) gone.append(c);
    }
    for (QIODevice *c : std::as_const(gone)) c->disconnect();
    qDeleteAll(gone);
}
}
