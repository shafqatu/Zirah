// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Exact copies in front of QML (CopyFinder, key "copies"; board DoctorClean,
// "Duplicates"; core/copyfinder.h). It looks only when asked (the page's
// button, or the check-up), on a thread of its own with gentle priorities, and
// can be stopped. One of each group stays (the person can pick another); the
// others go to the Trash, as one entry of the Doctor's log.
//
// group { index, name, kind: image|video|archive|doc|other, each, bytes, spare,
//         spareText, count, keep, files: [{ path, folder, day }] }
// glance { tone, toneText, foot, groups, copies, spare (bytes), spareText }
// act: review | look
#include "area.h"
#include "copyfinder.h"

#include <QThreadPool>
#include <QVariantList>
#include <QVariantMap>

#include <atomic>
#include <memory>

class CopyFinder : public DoctorArea
{
    Q_OBJECT
    QML_NAMED_ELEMENT(CopyFinder)
    QML_SINGLETON
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool looked READ looked NOTIFY changed)
    Q_PROPERTY(bool stopped READ stopped NOTIFY changed)        // the last look was stopped before the end
    Q_PROPERTY(QString progress READ progressWords NOTIFY changed)
    Q_PROPERTY(double fraction READ fraction NOTIFY changed)
    Q_PROPERTY(QVariantList groups READ groups NOTIFY changed)
    Q_PROPERTY(int groupCount READ groupCount NOTIFY changed)
    Q_PROPERTY(int copyCount READ copyCount NOTIFY changed)
    Q_PROPERTY(qint64 spareBytes READ spareBytes NOTIFY changed)
    // { looked, sameSize, sameEdges, sameHash, exact }: how many were left after each step
    Q_PROPERTY(QVariantMap counts READ counts NOTIFY changed)
    Q_PROPERTY(bool working READ working NOTIFY changed)
    Q_PROPERTY(bool reviewAsked READ reviewAsked NOTIFY changed)
public:
    explicit CopyFinder(QObject *parent);
    ~CopyFinder() override;
    static CopyFinder *instance();
    static CopyFinder *create(QQmlEngine *, QJSEngine *) { return instance(); }

    bool busy() const { return m_busy; }
    bool looked() const { return m_looked; }
    bool stopped() const { return m_stopped; }
    QString progressWords() const { return m_progress; }
    double fraction() const { return m_fraction; }
    QVariantList groups() const;
    int groupCount() const { return int(m_groups.size()); }
    int copyCount() const;
    qint64 spareBytes() const;
    QVariantMap counts() const;
    bool working() const { return m_working; }
    bool reviewAsked() const { return m_reviewAsked; }

    void checkUp() override;
    void stopCheckUp() override;
    void act(const QString &name) override;
    void refreshGlance() override;

    Q_INVOKABLE void lookAgain();
    Q_INVOKABLE void stop();
    /** Keeps file `file` of group `group` instead */
    Q_INVOKABLE void keep(int group, int file);
    /** The copies that would go, one row each, for the review sheet (space.h's row shape) */
    Q_INVOKABLE QVariantList review() const;
    /** Moves the ticked copies (keys from review()) to the Trash */
    Q_INVOKABLE void trash(const QStringList &keys);
    Q_INVOKABLE void reviewShown();

signals:
    void changed();

private:
    void start(bool forCheckUp);
    void finishWithFindings();

    bool m_busy = false, m_looked = false, m_stopped = false, m_working = false, m_forCheckUp = false, m_reviewAsked = false;
    QString m_progress;
    double m_fraction = -1;
    QList<doctor::copies::Group> m_groups;
    doctor::copies::Counts m_counts;
    std::shared_ptr<std::atomic_bool> m_stop;
    QThreadPool m_pool;        // its own thread: the gentle priorities stay there
};
