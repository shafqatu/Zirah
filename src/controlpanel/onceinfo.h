#pragma once
// Control Panel › Security Center › Just this once (src/once/CONTRACT.md):
// the settings (~/.config/zirah/once.json, through src/common/once.h), the
// diary of the last 30 days (~/.local/share/zirah/once/diary.json: what each
// once opened, and what it tried) and the once-lockers open right now
// (/run/user/<uid>/zirah-once). zirah-once writes the last two; this only
// reads them, and can empty the diary. Names in them come from downloads and
// web sites, so they're cut to one plain line here and drawn as plain text.
#include "../common/once.h"

#include <QFileSystemWatcher>
#include <QObject>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantList>

class OnceInfo : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Once)
    QML_SINGLETON
    // Offered, with a question first, for
    Q_PROPERTY(bool askPrograms READ askPrograms NOTIFY settingsChanged)
    Q_PROPERTY(bool askMacros READ askMacros NOTIFY settingsChanged)
    Q_PROPERTY(bool askAttachments READ askAttachments NOTIFY settingsChanged)
    Q_PROPERTY(bool askLinks READ askLinks NOTIFY settingsChanged)
    // Inside a once-locker
    Q_PROPERTY(QString internet READ internet NOTIFY settingsChanged)     // off | ask | on
    Q_PROPERTY(QString clipboard READ clipboard NOTIFY settingsChanged)   // in | both
    Q_PROPERTY(QString files READ files NOTIFY settingsChanged)           // ask | never
    // Newest first: [{key, kind, name, app, started, ended, minutes (-1: not known), online,
    //   password, sites: [{name, times, allowed}], stopped, files, size: "212 MB", programs, kept}]
    Q_PROPERTY(QVariantList diary READ diary NOTIFY diaryChanged)
    // The last 7 days, oldest first: [{day: "Fri", n, today}]
    Q_PROPERTY(QVariantList week READ week NOTIFY diaryChanged)
    Q_PROPERTY(int weekTotal READ weekTotal NOTIFY diaryChanged)
    Q_PROPERTY(int weekKept READ weekKept NOTIFY diaryChanged)            // files kept out of them
    // Open now, oldest first: [{id, kind, name, app, online, started}]
    Q_PROPERTY(QVariantList running READ running NOTIFY runningChanged)

public:
    explicit OnceInfo(QObject *parent = nullptr);
    bool askPrograms() const { return m_settings.askPrograms; }
    bool askMacros() const { return m_settings.askMacros; }
    bool askAttachments() const { return m_settings.askAttachments; }
    bool askLinks() const { return m_settings.askLinks; }
    QString internet() const { return m_settings.internet; }
    QString clipboard() const { return m_settings.clipboard; }
    QString files() const { return m_settings.files; }
    QVariantList diary() const { return m_diary; }
    QVariantList week() const { return m_week; }
    int weekTotal() const { return m_weekTotal; }
    int weekKept() const { return m_weekKept; }
    QVariantList running() const { return m_running; }

    /** One setting, by its name in once.json ("ask.macros", "internet"): "" or why not. */
    Q_INVOKABLE QString set(const QString &key, const QVariant &value);
    /** Empties the diary: "" or why not. */
    Q_INVOKABLE QString clear();
    /** Closes every once-locker that's open and throws it away: "" or why not. */
    Q_INVOKABLE QString throwAll();
    /** "today 14:02", "yesterday 14:02", "Mon 14 Dec 14:02" */
    Q_INVOKABLE QString when(double seconds) const;
    /** Everything read again (the page opens: the days have moved on since) */
    Q_INVOKABLE void refresh();

signals:
    void settingsChanged();
    void diaryChanged();
    void runningChanged();

private:
    void watch();
    void readSettings();
    void readDiary();
    void readRunning();

    zirah::once::Settings m_settings;
    QVariantList m_diary, m_week, m_running;
    int m_weekTotal = 0, m_weekKept = 0;
    QFileSystemWatcher m_watcher;
    QTimer m_soon;   // a locker that starts writes its state many times a second
};
