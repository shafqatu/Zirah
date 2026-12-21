#pragma once
// Control Panel › Security Center › Viruses (src/viruscheck/CONTRACT.md, the
// canvas board VirusAround): the list of known viruses and its age, when a
// check is made or offered, the last checks, and what's locked away. The
// checker is an add-on; zirah-virusd (org.zirah.Viruses) fetches its list
// and keeps the locked-away files. All of that is src/common/viruscheck.h;
// this puts it in words.
#include "../common/viruscheck.h"

#include <QFileSystemWatcher>
#include <QObject>
#include <QQmlEngine>
#include <QVariantList>

class VirusInfo : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Viruses)
    QML_SINGLETON
    Q_PROPERTY(bool here READ here NOTIFY changed)               // the checker is on this computer
    Q_PROPERTY(bool offered READ offered NOTIFY changed)         // …or can be fetched
    Q_PROPERTY(bool busy READ busy NOTIFY changed)               // the checker or its list is coming in, or something is being put back
    Q_PROPERTY(double progress READ progress NOTIFY changed)     // of that, 0…1, or -1
    Q_PROPERTY(QString listLine READ listLine NOTIFY changed)    // "From today, 06:12 · 3.6 million"
    Q_PROPERTY(bool listOld READ listOld NOTIFY changed)         // more than a week, or a newer one couldn't be fetched
    Q_PROPERTY(QString sizeLine READ sizeLine NOTIFY changed)
    Q_PROPERTY(QString firstSize READ firstSize CONSTANT)
    Q_PROPERTY(bool programs READ programs WRITE setPrograms NOTIFY changed)
    Q_PROPERTY(bool sticks READ sticks WRITE setSticks NOTIFY changed)
    // Newest first: [{kind, name, when: "Today, 10:21 · 1,240 files", result: "1 locked away", bad}]
    Q_PROPERTY(QVariantList checks READ checks NOTIFY changed)
    // Newest first: [{id, name, line: "Sara's stick, today · Win.Trojan.MadeUp-1", left, leftLine, part}]
    Q_PROPERTY(QVariantList away READ away NOTIFY changed)

public:
    explicit VirusInfo(QObject *parent = nullptr);
    bool here() const;
    bool offered() const;
    bool busy() const;
    double progress() const;
    QString listLine() const;
    bool listOld() const;
    QString sizeLine() const;
    QString firstSize() const;
    bool programs() const { return m_settings.programs; }
    bool sticks() const { return m_settings.sticks; }
    void setPrograms(bool on);
    void setSticks(bool on);
    QVariantList checks() const { return m_checks; }
    QVariantList away() const { return m_away; }

    /** Everything read again (the page opens). */
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void fetchList();
    Q_INVOKABLE void get();                      // the checker, then its list
    Q_INVOKABLE void remove();
    Q_INVOKABLE void putBack(const QString &id); // asks for the password
    Q_INVOKABLE void deleteNow(const QString &id);
    Q_INVOKABLE void forget();                   // the last checks
    Q_INVOKABLE void check();                    // "Check for viruses", its own window
    Q_INVOKABLE void how();

signals:
    void changed();
    /** A line for the window's foot. */
    void said(const QString &text);

private:
    void read();
    void serviceChanged();
    /** inside: in the middle of a line ("today, 10:21") */
    QString when(qint64 seconds, bool inside = false) const;

    zirah::viruses::Service m_service;
    zirah::viruses::Settings m_settings;
    QVariantList m_checks, m_away;
    QFileSystemWatcher m_watcher;
    bool m_listNext = false, m_moving = false, m_sample = false;
};
