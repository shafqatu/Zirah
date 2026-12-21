#pragma once
// Security Center › Diary (src/diary/CONTRACT.md; canvas boards LockerDiary
// and LockerRewind): what the pages show and do. Everything comes from, and is
// done by, the zirah-diary command; nothing here reads a diary itself. Names
// in it (apps, files, sites) were chosen by anyone, so the pages draw them as
// plain text and this cuts them to one plain line.
//
// A putting back runs as a unit of its own, so closing this window in the
// middle doesn't touch it.
#include <QObject>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantMap>

#include <functional>

class QJsonObject;
class QProcess;

class DiaryInfo : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Diary)
    QML_SINGLETON
    // As the command answers (CONTRACT.md), {} until it has
    Q_PROPERTY(QVariantMap week READ week NOTIFY weekChanged)
    Q_PROPERTY(QVariantMap day READ day NOTIFY dayChanged)
    Q_PROPERTY(QVariantMap ways READ ways NOTIFY waysChanged)
    Q_PROPERTY(QVariantMap since READ since NOTIFY sinceChanged)
    Q_PROPERTY(QVariantMap settings READ settings NOTIFY settingsChanged)
    Q_PROPERTY(QVariantList apps READ apps NOTIFY appsChanged)
    // The service answered, or said nothing at all
    Q_PROPERTY(bool answered READ answered NOTIFY weekChanged)
    Q_PROPERTY(bool silent READ silent NOTIFY weekChanged)
    // A putting back: {key, name, undo, step, part, state: "going" | "done" | "failed", error, day, at, version, skipped}; {} for none
    Q_PROPERTY(QVariantMap going READ going NOTIFY goingChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)       // a setting is being changed (it may be asking for the password)
    Q_PROPERTY(QString picture READ picture CONSTANT)        // pictures only (ZIRAH_DIARY_SAMPLE_OPEN)

public:
    explicit DiaryInfo(QObject *parent = nullptr);

    QVariantMap week() const { return m_week; }
    QVariantMap day() const { return m_day; }
    QVariantMap ways() const { return m_ways; }
    QVariantMap since() const { return m_since; }
    QVariantMap settings() const { return m_settings; }
    QVariantList apps() const { return m_apps; }
    bool answered() const { return m_answered; }
    bool silent() const { return m_silent; }
    QVariantMap going() const { return m_going; }
    bool busy() const { return m_busy; }
    QString picture() const;

    /** The week, read again; every half minute while a page shows it (watching). */
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void watching(bool on);
    Q_INVOKABLE void look(const QString &key, const QString &day);
    Q_INVOKABLE void lookBack(const QString &key);
    Q_INVOKABLE void lookSince(const QString &key, const QString &way);
    Q_INVOKABLE void readSettings();
    Q_INVOKABLE void readApps();

    Q_INVOKABLE void set(const QVariantMap &change);
    /** One app's diary and its ways back, or all of them with "". */
    Q_INVOKABLE void clear(const QString &key);
    Q_INVOKABLE void putBack(const QString &key, const QString &name, const QString &way, bool skipUpdate);
    Q_INVOKABLE void undo(const QString &key, const QString &name);
    Q_INVOKABLE void skip(const QString &key, bool on);
    Q_INVOKABLE void goingSeen();
    /** Files, at this file's older versions. */
    Q_INVOKABLE void openOlder(const QString &path);
    /** Its page in Zirah Store, or its box in Lockers (a Windows app's is in Software: the page goes there). */
    Q_INVOKABLE void openMayUse(const QString &key);

    /** A file as a line says it: {name, where} ("Budget 2027.ods", "Documents"). */
    Q_INVOKABLE QVariantMap fileWords(const QString &path) const;
    /** "48 kB" */
    Q_INVOKABLE QString sizeWords(double bytes) const;

signals:
    void weekChanged();
    void dayChanged();
    void waysChanged();
    void sinceChanged();
    void settingsChanged();
    void appsChanged();
    void goingChanged();
    void busyChanged();
    void said(const QString &text);

private:
    using Then = std::function<void(const QJsonObject &, int)>;
    /** One question; an earlier one of the same kind that still runs is forgotten. */
    void ask(const QString &kind, const QStringList &args, Then then);
    void go(const QStringList &args, const QVariantMap &about);

    QVariantMap m_week, m_day, m_ways, m_since, m_settings, m_going;
    QVariantList m_apps;
    QHash<QString, QProcess *> m_asking;
    QTimer m_again;
    QString m_key, m_date;
    bool m_answered = false, m_silent = false, m_busy = false;
};
