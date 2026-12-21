// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// zirah-viruscheck's window (../CONTRACT.md): which page it shows, the words
// on it, and what the buttons do. The walking and comparing are in
// src/common/viruscheck.h (Checker), the list and what's locked away in
// zirah-virusd (Service).
#include "viruscheck.h"

#include <QDBusMessage>
#include <QObject>
#include <QQmlEngine>
#include <QVariantMap>

#include <functional>

class CheckApp : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Check)
    QML_SINGLETON
    Q_CLASSINFO("D-Bus Interface", "org.zirah.VirusCheck1")
    Q_PROPERTY(QString page READ page NOTIFY changed)              // pick, first, checking, none, found, trouble, how
    Q_PROPERTY(bool shown READ shown NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QVariantMap what READ what NOTIFY changed)          // {kind: drive, folder, file, files; name; path; removable}
    Q_PROPERTY(QVariantMap first READ first NOTIFY changed)        // {size, can, getting, onlyList, steps, problem}
    Q_PROPERTY(QVariantMap progress READ progress NOTIFY changed)  // words and numbers for the checking page
    Q_PROPERTY(QVariantMap result READ result NOTIFY changed)      // the page at the end
    Q_PROPERTY(QVariantMap found READ found NOTIFY changed)
    Q_PROPERTY(QVariantList skipped READ skipped NOTIFY changed)
    Q_PROPERTY(QVariantMap trouble READ trouble NOTIFY changed)
    Q_PROPERTY(QVariantList places READ places NOTIFY changed)

public:
    explicit CheckApp(QObject *parent = nullptr);
    static CheckApp *create(QQmlEngine *, QJSEngine *);
    static void setStart(const QStringList &paths, bool how);

    QString page() const { return m_how ? QStringLiteral("how") : m_page; }
    bool shown() const { return m_shown; }
    bool busy() const { return m_busy; }
    QVariantMap what() const { return m_what; }
    QVariantMap first() const { return m_first; }
    QVariantMap progress() const { return m_progress; }
    QVariantMap result() const { return m_result; }
    QVariantMap found() const { return m_found; }
    QVariantList skipped() const { return m_skipped; }
    QVariantMap trouble() const { return m_trouble; }
    QVariantList places() const { return m_places; }

    Q_INVOKABLE void get();                                  // the first time: yes
    Q_INVOKABLE void stopGetting();
    Q_INVOKABLE void pick(const QString &key);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void hide();
    Q_INVOKABLE void close();                                // hides while it checks, else ends
    Q_INVOKABLE void again();
    Q_INVOKABLE void decide(const QString &choice);          // "lock", "delete", "leave"
    Q_INVOKABLE void unlock(const QString &path, const QString &password);
    Q_INVOKABLE void openOnce();
    Q_INVOKABLE void eject();
    Q_INVOKABLE void showInFiles();
    Q_INVOKABLE void openSettings();
    Q_INVOKABLE void showHow();
    Q_INVOKABLE void closeHow();

    /** Another start of this program (session bus, org.zirah.VirusCheck): the one that's
     *  checking this already comes forward instead. "" is any. */
    Q_SCRIPTABLE bool Show(const QString &path, const QString &token);

signals:
    void changed();
    void unlocked(const QString &path, const QString &word);

private slots:
    void onAction(uint id, const QString &key);
    void onPortal(uint response, const QVariantMap &results);

private:
    void begin(const QStringList &paths);                    // describe it, then the list, then check
    void waitForList(const QStringList &paths);
    void serviceChanged();
    void ready();                                            // the list is as new as it gets
    void checkNow();
    void follow();
    void ended();
    void showEnd();                                          // none or found, from what's left to decide
    void setTrouble(const QString &why);
    QString placeOf(const zirah::viruses::Item &i) const;
    void describe();
    void findPlaces();
    void note(const QString &title, const QString &body, const QVariantList &actions);
    void choose(const QString &title, const QString &folder, bool folders, const std::function<void(const QString &)> &then);
    void sample(const QString &name);

    zirah::viruses::Service m_service;
    zirah::viruses::Checker m_checker;
    QStringList m_paths;
    QString m_page, m_stage;                                 // m_stage: "", asking, getting, list, checking, done
    QVariantMap m_what, m_first, m_progress, m_result, m_found, m_trouble;
    QVariantList m_skipped, m_places;
    QList<zirah::viruses::Item> m_open;                     // known viruses still to decide about
    QString m_drive, m_driveObject, m_done;                  // the stick (udisks), and what was done already
    qint64 m_started = 0, m_listTime = 0;
    int m_away = 0;
    uint m_note = 0;
    bool m_shown = false, m_busy = false, m_how = false, m_listFailed = false, m_sample = false, m_hadFetch = false;
    QTimer m_patience;
    std::function<void(const QString &)> m_chosen;
};
