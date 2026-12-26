// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// What Zirah's own widgets show, from Zirah's own sources (src/widgets/CONTRACT.md,
// "What feeds the kit"). The host (zirah-widgets) makes one Feeds, gives it the
// kit's WidgetFeed (setTarget) and says which reads the placed widgets have
// (want). Nothing is read for a widget that isn't on the desktop.
//
// The contract's four go into WidgetFeed, so the kit's Battery, Computer,
// Weather and Events (and a person's widget, through the host's feed lines)
// see them:
//   battery   /sys/class/power_supply, every 30 s (as the shell's readBattery)
//   computer  /proc/stat every 2 s (the last 30) and src/common/memory.h
//   weather   Zirah Weather's cache for the first place (wx::Forecast); the
//             host never goes online, the shell's fetcher keeps the cache
//   calendar  the next five events of the next 7 days, from zirah-pim
// Three more are for Zirah's own widgets only, as the QML singleton ZirahFeeds:
//   clocks    the time, the long date, and Zirah Clocks' world clocks
//   notes     the newest note (.txt, .md) in the Notes app's last folder
//   photos    a picture from Pictures, a new one every 10 minutes
#include <QDateTime>
#include <QFileSystemWatcher>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;
class PimClient;
class ClocksClient;

class Feeds : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(ZirahFeeds)
    QML_SINGLETON

    // The contract's shapes exactly (CONTRACT.md), as a person's widget may get them;
    // also written into the target
    Q_PROPERTY(QVariantMap battery READ battery NOTIFY batteryChanged)
    Q_PROPERTY(QVariantMap computer READ computer NOTIFY computerChanged)
    Q_PROPERTY(QVariantMap weather READ weather NOTIFY weatherChanged)
    Q_PROPERTY(QVariantList calendar READ calendar NOTIFY calendarChanged)
    // {time ("17:20", the person's digits), ampm ("" on a 24-hour clock, else "pm"),
    //  date ("Monday 21 December"), world: [{name, time, ampm, day ("" | "Tomorrow" |
    //  "Yesterday"), rel ("+4 h", "−5:30 h", "" same time)}]} (Zirah Clocks' list, panel != false)
    Q_PROPERTY(QVariantMap clocks READ clocks NOTIFY clocksChanged)
    // The battery's more, for Zirah's own widget only: {full, onBattery, left ("2 h 10 min left", "Full in 40 min", "")}
    Q_PROPERTY(QVariantMap power READ power NOTIFY batteryChanged)
    // {has, name ("Shopping list"), text (its first lines), path, folder (its folder's name),
    //  when ("Today, 10:30")}; has false: no note in the folder
    Q_PROPERTY(QVariantMap notes READ notes NOTIFY notesChanged)
    // {has, url (file:), caption (the folder's name, else the file's)}; has false: no pictures
    Q_PROPERTY(QVariantMap photo READ photo NOTIFY photoChanged)
    // Weather has a place: false shows "Pick a place in Zirah Weather"
    Q_PROPERTY(bool weatherPlace READ weatherPlace NOTIFY weatherChanged)
    // Zirah Calendar's service: "" not answered yet, "ok", "off" (it didn't answer)
    Q_PROPERTY(QString calendarState READ calendarState NOTIFY calendarChanged)

  public:
    // (no default: a default-constructible singleton is made by QML itself, not by create())
    explicit Feeds(QObject *parent);
    ~Feeds() override;
    static Feeds *instance();
    static Feeds *create(QQmlEngine *, QJSEngine *);

    /** The kit's WidgetFeed (or any object with battery/computer/weather/calendar
     *  properties or setBattery()… methods): each change is written into it. */
    void setTarget(QObject *widgetFeed);
    /** What the placed widgets read ("battery", "computer", "weather", "calendar",
     *  "clocks", "notes", "photos"): only these are read, the rest stop. */
    Q_INVOKABLE void want(const QStringList &reads);
    QStringList wanted() const { return QStringList(m_want.begin(), m_want.end()); }

    QVariantMap battery() const { return m_battery; }
    QVariantMap power() const { return m_power; }
    QVariantMap computer() const { return m_computer; }
    QVariantMap weather() const { return m_weather; }
    QVariantList calendar() const { return m_calendar; }
    QVariantMap clocks() const { return m_clocks; }
    QVariantMap notes() const { return m_notes; }
    QVariantMap photo() const { return m_photo; }
    bool weatherPlace() const { return m_weatherPlace; }
    QString calendarState() const { return m_calendarState; }

    /** A widget was clicked: its app ("zirah/clock", "zirah/weather", … as in ownwidgets.json). */
    Q_INVOKABLE void open(const QString &widgetId);
    /** The photo frame's next picture now (its menu's "Next picture"). */
    Q_INVOKABLE void nextPhoto();
    /** Pictures (zirah-widgets' ZIRAH_WIDGETS_PICTURE): made-up values in every
     *  feed, and nothing read from now on; PHOTO a picture for the frame. */
    void sample(const QString &photo);

    // ---- worked out on their own (tests) ----------------------------------------
    /** /proc/stat's first line, two samples: the share busy, 0–100. */
    static int cpuBusy(const QByteArray &before, const QByteArray &after);
    /** /sys/class/power_supply under ROOT, as the shell reads it: the contract's three
     *  (present, percent, charging) and full, onBattery, left. */
    static QVariantMap readBattery(const QString &root = QString());
    /** The clock's hours and minutes ("17:20"; "5:20" on a 12-hour clock) and, apart,
     *  its "am"/"pm" ("" on a 24-hour clock): the Clock and World clocks widgets. */
    static QString clockTime(const QTime &t, bool h24);
    static QString clockAmPm(const QTime &t, bool h24);
    /** "Today, 10:30", "Tomorrow", "Wednesday, 9:00": when an event is, said from NOW. */
    static QString whenWords(const QVariantMap &occurrence, const QDateTime &now, bool h24);
    /** The next five of zirah-pim's occurrences, in the contract's calendar shape. */
    static QVariantList nextFive(const QVariantList &occurrences, const QDateTime &now, bool h24);
    /** The newest .txt or .md in FOLDER, as the notes property. */
    static QVariantMap newestNote(const QString &folder, const QDateTime &now, bool h24);
    /** The Notes app's last folder (~/.config/zirah/notes.conf files/lastFolder), else Documents. */
    static QString notesFolder();

  signals:
    void batteryChanged();
    void computerChanged();
    void weatherChanged();
    void calendarChanged();
    void clocksChanged();
    void notesChanged();
    void photoChanged();

  private:
    bool wants(const char *read) const { return m_want.contains(QLatin1String(read)); }
    void push(const char *name, const QVariant &value);

    void readBatteryNow();
    void sampleComputer();
    void readWeather();
    void askCalendar();
    void tickClocks();
    void readNotes();
    void scanPictures();

    QPointer<QObject> m_target;
    QSet<QString> m_want;
    bool m_sample = false;

    QVariantMap m_battery, m_power, m_computer, m_weather, m_clocks, m_notes, m_photo;
    QVariantList m_calendar;
    bool m_weatherPlace = false;
    QString m_calendarState;

    QTimer m_batteryTimer;                  // 30 s
    QTimer m_cpuTimer;                      // 2 s
    QList<int> m_cpuHistory;                // the last 30
    QByteArray m_lastStat;

    QFileSystemWatcher *m_weatherWatch = nullptr;
    QTimer m_weatherSoon, m_weatherMinute;  // 400 ms after a change; each minute (the hour moves on)

    PimClient *m_pim = nullptr;
    QTimer m_calendarTimer;                 // every 5 minutes, and at midnight's turn
    QDate m_calendarDay;

    ClocksClient *m_clocksClient = nullptr;
    QTimer m_minute;                        // on the minute

    QFileSystemWatcher *m_notesWatch = nullptr;
    QTimer m_notesSoon;
    QString m_notesFolder;

    QTimer m_photoTimer;                    // 10 minutes
    QStringList m_pictures;
    QDateTime m_picturesScanned;
    QString m_photoPath;
};
