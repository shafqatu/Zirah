// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Zirah Pictures' narrow door to search by meaning. Pictures is sealed
// (src/seal): it has no session bus, as a picture can be built to attack the
// program showing it. So this service listens on a socket in a folder of its
// own (/run/user/<uid>/zirah-search-pictures/socket), the one thing of it
// Pictures sees, and answers four questions there, one per connection, a line
// of JSON each way:
//
//   {"do":"albums"}                           what Albums() says, and whether it's on
//   {"do":"album","id":"dogs"}                the pictures of one album, newest first
//   {"do":"photos","words":"a red car"}       pictures that show it, closest first
//   {"do":"similar","path":"/home/…/x.jpg"}   the desktop's search box, with that picture in it
//
// Never words from documents, names of other files, settings or the index:
// Pictures learns only which of the pictures it may open anyway fit.
#include "meaning.h"

#include <QHash>
#include <QLocalServer>
#include <QObject>

class QLocalSocket;

class PicturesDoor : public QObject
{
    Q_OBJECT

  public:
    /** shown: turns the service's own paths into the ones the person sees (cloud drives) */
    PicturesDoor(zirah::meaning::Meaning *meaning, std::function<QJsonObject(QJsonObject)> shown, QObject *parent);
    /** `folder`: tests; otherwise /run/user/<uid>/zirah-search-pictures */
    bool listen(const QString &folder = {});

  private:
    void serve(QLocalSocket *s, const QJsonObject &question);
    zirah::meaning::Meaning *m_meaning;
    std::function<QJsonObject(QJsonObject)> m_shown;
    QLocalServer m_server;
    int m_open = 0;
};
