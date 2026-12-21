#pragma once
// Search's settings (Control Panel › Search), one JSON file of the person's:
// ~/.config/zirah/search.json. The service reads it at start and writes it
// when Control Panel changes something through it (SetSetting).
//
//   on            search works at all (off: the box finds apps and settings only)
//   find          {apps, settings, names, inside, sums, recent}: what the box finds
//   kinds         {text, pdf, office, code, ebook, photo, music, places, ocr}: whose words
//                 and details are read ("places" and "ocr" are off at first)
//   leftOut       folders search never reads ("~/Projects/**/node_modules": every one inside)
//   namesOnly     folders whose files are found by name only
//   recentDays    how long recent things are kept: 7, 30, 90 or 0 (don't keep)
//   battery       "keep" going, "below50" (pause on battery under 50%), "always" pause
//   notBusy       step aside while the processor or the disk is busy
//   pauseFullscreen  pause during full-screen apps and calls
//   pausedUntil   seconds since 1970 ("Pause for an hour")
//   meaning       {words, pictures, mains, away, paused}: search by meaning (off at
//                 first); reads only while charging and while the person is away
#include <QJsonObject>
#include <QString>
#include <QStringList>

class Settings
{
  public:
    Settings();
    static QString path();
    void load();
    bool save() const;

    QJsonObject all() const { return m_all; }
    /** Change one setting ("find.inside", "kinds.ocr", "leftOut", "recentDays", …); "" or why not */
    QString set(const QString &key, const QJsonValue &value);

    bool on() const { return m_all.value("on").toBool(true); }
    bool finds(const QString &what) const { return m_all.value("find").toObject().value(what).toBool(true); }
    bool reads(const QString &group) const;
    /** Search by meaning: words, pictures, mains, away, paused */
    bool means(const QString &what) const { return m_all.value("meaning").toObject().value(what).toBool(); }
    QStringList leftOut() const;
    QStringList namesOnly() const;
    int recentDays() const { return m_all.value("recentDays").toInt(30); }
    QString battery() const { return m_all.value("battery").toString(QStringLiteral("below50")); }
    bool notBusy() const { return m_all.value("notBusy").toBool(true); }
    bool pauseFullscreen() const { return m_all.value("pauseFullscreen").toBool(true); }
    qint64 pausedUntil() const { return qint64(m_all.value("pausedUntil").toDouble(0)); }

    /** "~/x" → the home folder's x */
    static QString expand(const QString &p);
    /** The home folder's x → "~/x" */
    static QString shorten(const QString &p);

  private:
    QJsonObject m_all;
};
