#pragma once
// Microsoft 365 and Outlook.com calendars and contacts through Microsoft
// Graph (EWS is being switched off): the calendars, their events (series and
// single ones; changed times of a series stay as Outlook shows them) turned
// into iCalendar text, contacts into vCards, and changes made here sent
// back. Invitations are answered with Graph's accept/decline, so Microsoft
// tells the organizer. Needs a sign-in token with Calendars.ReadWrite and
// Contacts.ReadWrite, which needs Zirah's own registration with Microsoft.
#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QString>

#include <functional>
#include <memory>

class QNetworkAccessManager;

namespace pim
{
struct GraphItem
{
    QString id, changeKey;
    QByteArray text;     // iCalendar or vCard
};

class Graph : public QObject
{
    Q_OBJECT

  public:
    Graph(QNetworkAccessManager *nam, const QString &account, QObject *parent = nullptr);
    ~Graph() override;
    void setToken(const QString &token) { m_token = token; }

    using Done = std::function<void(bool ok, const QString &error)>;
    /** [{id, name, color, readOnly, isDefault}] */
    void calendars(std::function<void(const QJsonArray &, const QString &error)> done);
    void events(const QString &calendarId, std::function<void(const QList<GraphItem> &, const QString &error)> done);
    void contacts(std::function<void(const QList<GraphItem> &, const QString &error)> done);
    /** A new event (id empty) or a change; `fields` as ical::details() gives them. The new id comes back. */
    void saveEvent(const QString &calendarId, const QString &id, const QJsonObject &fields,
                   std::function<void(const QString &id, const QString &error)> done);
    void deleteEvent(const QString &id, Done done);
    /** accept, tentativelyAccept or decline; sendResponse false says nothing to the organizer. */
    void answer(const QString &id, const QString &how, const QString &comment, bool sendResponse, Done done);
    void saveContact(const QString &id, const QJsonObject &card, std::function<void(const QString &id, const QString &error)> done);
    void deleteContact(const QString &id, Done done);

    static QByteArray eventToIcs(const QJsonObject &e);
    static QJsonObject fieldsToEvent(const QJsonObject &fields);
    static QByteArray contactToVcard(const QJsonObject &c);
    static QJsonObject cardToContact(const QJsonObject &card);

  signals:
    void traffic(const QString &account, qint64 bytes);

  private:
    void call(const QByteArray &verb, const QString &path, const QJsonObject &body,
              std::function<void(int status, const QJsonObject &reply, const QString &error)> done);
    void pages(const QString &path, QJsonArray *into, std::function<void(const QString &error)> done);
    QNetworkAccessManager *m_nam;
    QString m_account, m_token;
    std::shared_ptr<bool> m_alive;
};
}
