#pragma once
// The desktop's side of Calendar and Contacts' service (src/pim, zirah-pim):
// today's events for the clock's panel (under the month, which keeps its
// week column), the next event as a pill in the top bar from 15 minutes
// before (Control Panel › Desktop & Dock › Top bar › Next event; 0 is off)
// and while it lasts, and reminders as Zirah notifications with Snooze,
// Open and Join. The service fires reminders, so they come while Calendar is
// closed; while the screen is shared, banners don't say what the event is.
#include <QHash>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class PimClient;
class QJSEngine;
class QQmlEngine;

class Agenda : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Agenda)
    QML_SINGLETON
    Q_PROPERTY(bool connected READ connected NOTIFY changed)
    // Today's events (occurrences: allDay first, then by time)
    Q_PROPERTY(QVariantList events READ events NOTIFY changed)
    // Tomorrow's first timed event, for the panel's last line
    Q_PROPERTY(QVariantMap tomorrow READ tomorrow NOTIFY changed)
    // Days ("yyyy-mm-dd") of this month and next with something on (the month's dots)
    Q_PROPERTY(QStringList busy READ busy NOTIFY changed)
    // The next event while the pill shows it: the occurrence plus words, started; {} otherwise
    Q_PROPERTY(QVariantMap pill READ pill NOTIFY changed)
    Q_PROPERTY(int pillMinutes READ pillMinutes NOTIFY changed)

  public:
    explicit Agenda(QObject *parent = nullptr);
    static Agenda *instance();
    static Agenda *create(QQmlEngine *, QJSEngine *);

    bool connected() const;
    QVariantList events() const;
    QVariantMap tomorrow() const;
    QStringList busy() const;
    QVariantMap pill() const;
    int pillMinutes() const;

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void setPillMinutes(int minutes);
    /** "" today, "yyyy-mm-dd", an occurrence's key, or "new". */
    Q_INVOKABLE void openCalendar(const QString &what);
    Q_INVOKABLE void join(const QString &link);

  signals:
    void changed();

  private:
    void remind(const QVariantMap &note);
    void onAction(uint id, const QString &key);
    PimClient *m_pim = nullptr;
    QVariantMap m_today;
    QTimer m_tick;
    QHash<uint, QVariantMap> m_notes;   // notification → its reminder
};
