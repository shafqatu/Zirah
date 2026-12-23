// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Space in front of QML (SpaceCheck, key "space"; board DoctorClean, "Space"):
// what fills the disk that holds home, and the three piles of core/spacescan.h.
// Nothing goes until the person has seen it on the review sheet; what goes is
// one entry of the Doctor's log (undo kind "items"):
//   gone    unused container images, an AI model: fetched again when needed (pick P3)
//   held    settings of removed apps: in the log 30 days, with Undo
//   trash   old downloads, build folders: to the Trash
//   deleted the Trash itself, when it's ticked (it never is by itself)
//
// A row, here and on the review sheet (ReviewSheet.qml):
//   { key, area, icon, name, detail, bytes, size, where: gone|held|trash|good|opens,
//     back (how it comes back), ticked, admin, path?, files: [paths]?, action?, actionLabel? }
//
// glance { tone, toneText, foot, percent (0–100), used, free, total (bytes), usedText,
//          freeText, totalText, canGo (bytes), canGoText, segments: [{ name, bytes, share, kind }] }
//
// act: review | review:SET (SET: safe downloads builds model:ID) | look
#include "area.h"
#include "spacescan.h"

#include <QDateTime>
#include <QFutureWatcher>
#include <QLocale>
#include <QPointer>
#include <QVariantList>
#include <QVariantMap>

#include <atomic>
#include <memory>

namespace doctorui
{
/** "Undo until 22 Jan": when what's held now is let go */
inline QString heldUntil(const QDateTime &now = QDateTime::currentDateTime())
{
    return QLocale().toString(now.addDays(30).date(), QStringLiteral("d MMM"));
}
/** One text for one, the %n form for the rest: Zirah has no English plural file, so tr("%n things") shows "1 things" */
inline QString counted(int n, const QString &one, const QString &many) { return n == 1 ? one : many; }
}

class SpaceCheck : public DoctorArea
{
    Q_OBJECT
    QML_NAMED_ELEMENT(SpaceCheck)
    QML_SINGLETON
    Q_PROPERTY(bool busy READ busy NOTIFY changed)               // looking now
    Q_PROPERTY(bool looked READ looked NOTIFY changed)           // a look has come back
    Q_PROPERTY(QString progress READ progressWords NOTIFY changed)
    Q_PROPERTY(double fraction READ fraction NOTIFY changed)
    // { name ("Kestrel NVMe"), total, free, used, percent, totalText, freeText, usedText }
    Q_PROPERTY(QVariantMap disk READ disk NOTIFY changed)
    Q_PROPERTY(QVariantList segments READ segments NOTIFY changed)
    Q_PROPERTY(QVariantList safe READ safe NOTIFY changed)       // Can go safely
    Q_PROPERTY(QVariantList look READ look NOTIFY changed)       // Look first
    Q_PROPERTY(QVariantList never READ never NOTIFY changed)     // Never touched: { name, text, size }
    Q_PROPERTY(qint64 safeBytes READ safeBytes NOTIFY changed)
    Q_PROPERTY(qint64 lookBytes READ lookBytes NOTIFY changed)
    Q_PROPERTY(bool working READ working NOTIFY changed)         // removing what was ticked
    Q_PROPERTY(QString reviewAsked READ reviewAsked NOTIFY reviewAskedChanged)   // a set the page should open, or ""
    Q_PROPERTY(QString trashFolder READ trashFolder CONSTANT)
public:
    explicit SpaceCheck(QObject *parent);
    ~SpaceCheck() override;
    static SpaceCheck *instance();
    static SpaceCheck *create(QQmlEngine *, QJSEngine *) { return instance(); }

    bool busy() const { return m_busy; }
    bool looked() const { return m_looked; }
    QString progressWords() const { return m_progress; }
    double fraction() const { return m_fraction; }
    QVariantMap disk() const;
    QVariantList segments() const { return m_segments; }
    QVariantList safe() const { return m_safe; }
    QVariantList look() const { return m_look; }
    QVariantList never() const { return m_never; }
    qint64 safeBytes() const;
    qint64 lookBytes() const;
    bool working() const { return m_working; }
    QString reviewAsked() const { return m_reviewAsked; }
    QString trashFolder() const;

    void checkUp() override;
    void stopCheckUp() override;
    void act(const QString &name) override;
    void refreshGlance() override;

    /** Looks again (the page, when it opens and nothing was looked at yet) */
    Q_INVOKABLE void lookAgain();
    /** The rows for the review sheet: safe | downloads | builds | model:ID */
    Q_INVOKABLE QVariantList review(const QString &set) const;
    /** Removes the ticked rows (keys from review()), as one entry of the Doctor's log */
    Q_INVOKABLE void remove(const QStringList &keys);
    /** The page opened the sheet it was asked for */
    Q_INVOKABLE void reviewShown();
    /** Opens a Linux box in Lockers, where it can be removed */
    Q_INVOKABLE void openBox(const QString &name);

signals:
    void changed();
    void reviewAskedChanged();

private:
    struct Result;
    void start(bool forCheckUp);
    void done(const Result &r);
    void build();
    void finishWithFindings();
    void ask(const QString &set);

    bool m_busy = false, m_looked = false, m_working = false, m_forCheckUp = false;
    QString m_progress, m_reviewAsked;
    double m_fraction = -1;
    std::shared_ptr<std::atomic_bool> m_stop;
    std::shared_ptr<Result> m_last;
    doctor::space::Disk m_disk;
    QString m_diskName;
    QVariantList m_segments, m_safe, m_look, m_never;
};
