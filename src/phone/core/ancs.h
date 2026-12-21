#pragma once
// Apple Notification Center Service (ANCS): an iPhone's notifications over
// Bluetooth LE, read by Zirah's own client (BlueZ 5.82 has none). Only the
// bytes are here, so they can be checked without a phone; the bridge
// (bridge/bluez.cpp) only carries them to and from the iPhone, and all of
// this runs inside the sealed engine.
//
//   Notification Source (notify): 8 bytes per event
//     EventID, EventFlags, CategoryID, CategoryCount, NotificationUID (u32 LE)
//   Control Point (write): commands
//     0 Get Notification Attributes: UID, then attribute ids (Title,
//       Subtitle and Message with a u16 LE maximum length)
//     1 Get App Attributes: the app's id, NUL, attribute ids (0 DisplayName)
//     2 Perform Notification Action: UID, ActionID (0 positive, 1 negative)
//   Data Source (notify): the answers, in pieces of up to the link's size,
//     put back together here: command, UID or app id, then per attribute
//     id, u16 LE length, UTF-8 bytes.
#include <QByteArray>
#include <QList>
#include <QPair>
#include <QString>

namespace phone::ancs
{
inline constexpr const char *kService = "7905f431-b5ce-4e99-a40f-4b1e122d00d0";
inline constexpr const char *kNotificationSource = "9fbf120d-6301-42d9-8c58-25e699a21dbd";
inline constexpr const char *kControlPoint = "69d1d8f3-45e1-49a8-9821-9bbdfdaad9d9";
inline constexpr const char *kDataSource = "22eac6e9-24d6-4bb5-be44-b36ace7c7bfb";

enum Event : quint8 { Added = 0, Modified = 1, Removed = 2 };
enum Flag : quint8 { Silent = 1, Important = 2, PreExisting = 4, PositiveAction = 8, NegativeAction = 16 };
enum Category : quint8 {
    Other = 0, IncomingCall = 1, MissedCall = 2, Voicemail = 3, Social = 4, Schedule = 5, Email = 6,
    News = 7, HealthAndFitness = 8, BusinessAndFinance = 9, Location = 10, Entertainment = 11
};

struct SourceEvent
{
    quint8 event = 0, flags = 0, category = 0, count = 0;
    quint32 uid = 0;
};
/** One Notification Source event (8 bytes). */
bool parseSource(const QByteArray &bytes, SourceEvent *out);
QString categoryName(quint8 category);

/** Control Point commands */
QByteArray getNotificationAttributes(quint32 uid);
QByteArray getAppAttributes(const QString &appId);
QByteArray performAction(quint32 uid, bool positive);

struct Attributes
{
    quint32 uid = 0;
    QString appId, title, subtitle, message, date, positive, negative;
};

/**
 * Data Source pieces back into answers. Answers to the notification
 * command must carry the seven attributes getNotificationAttributes() asks
 * for, in its order (iOS answers in the order asked).
 */
class Reassembler
{
  public:
    void add(const QByteArray &piece);
    QList<Attributes> takeNotifications();
    QList<QPair<QString, QString>> takeApps();   // app id, display name
    void clear() { m_buf.clear(); }
    int pending() const { return int(m_buf.size()); }

  private:
    // >0 bytes used by a whole answer at the start, 0 incomplete, -1 garbage
    int parseOne();
    QByteArray m_buf;
    QList<Attributes> m_notes;
    QList<QPair<QString, QString>> m_apps;
};

/** ANCS's date, "yyyyMMdd'T'HHmmSS" (the iPhone's local time), as seconds; 0 if unreadable. */
qint64 parseDate(const QString &s);
}
