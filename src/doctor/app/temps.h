// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Temporary files in front of QML (TempFiles, key "temps"; board DoctorClean,
// "Temporary files"; pick P5; core/tempscan.h): only those older than 10 days
// that no program has open. What goes waits in the Doctor's log 30 days when it
// can (the same file system as the log); what's in memory (/tmp on Debian 13)
// goes for good, as a restart would take it anyway, and the sheet says so.
//
// row  { key: tmp|vartmp|partial|open, name, detail, bytes, size, canGo, canGoText, why, tone }
// kept { area, icon, name, text, size }      the caches that stay on purpose
// ages [{ label, bytes, size, old }]         today, 1–10 days, 10–30 days, 1–3 months, older
// glance { tone, toneText, foot, canGo (bytes), canGoText }
// act: review | look
#include "area.h"
#include "tempscan.h"

#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include <atomic>
#include <memory>

class TempFiles : public DoctorArea
{
    Q_OBJECT
    QML_NAMED_ELEMENT(TempFiles)
    QML_SINGLETON
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool looked READ looked NOTIFY changed)
    Q_PROPERTY(bool working READ working NOTIFY changed)
    Q_PROPERTY(QVariantList rows READ rows NOTIFY changed)
    Q_PROPERTY(QVariantList kept READ kept NOTIFY changed)
    Q_PROPERTY(QVariantList ages READ ages NOTIFY changed)
    Q_PROPERTY(qint64 totalBytes READ totalBytes NOTIFY changed)
    Q_PROPERTY(qint64 canGoBytes READ canGoBytes NOTIFY changed)
    Q_PROPERTY(qint64 newerBytes READ newerBytes NOTIFY changed)
    Q_PROPERTY(qint64 openBytes READ openBytes NOTIFY changed)
    Q_PROPERTY(bool allHeld READ allHeld NOTIFY changed)        // everything that can go waits in the log (none of it in memory)
    Q_PROPERTY(bool reviewAsked READ reviewAsked NOTIFY changed)
public:
    explicit TempFiles(QObject *parent);
    ~TempFiles() override;
    static TempFiles *instance();
    static TempFiles *create(QQmlEngine *, QJSEngine *) { return instance(); }

    bool busy() const { return m_busy; }
    bool looked() const { return m_looked; }
    bool working() const { return m_working; }
    QVariantList rows() const { return m_rows; }
    QVariantList kept() const { return m_kept; }
    QVariantList ages() const;
    qint64 totalBytes() const { return m_scan.bytes(); }
    qint64 canGoBytes() const { return m_scan.bytes({}, 1); }
    qint64 newerBytes() const { return m_scan.bytes({}, 2); }
    qint64 openBytes() const { return m_scan.bytes({}, 3); }
    /** What can go and would wait in the Doctor's log (on the disk, on the log's own file system): Space counts it */
    qint64 diskBytes() const;
    bool allHeld() const;
    bool reviewAsked() const { return m_reviewAsked; }

    void checkUp() override;
    void stopCheckUp() override;
    void act(const QString &name) override;
    void refreshGlance() override;

    Q_INVOKABLE void lookAgain();
    /** The piles that can go, one row each, for the review sheet (space.h's row shape) */
    Q_INVOKABLE QVariantList review() const;
    /** Removes the old ones of the ticked piles (keys from review()), looking once more first */
    Q_INVOKABLE void remove(const QStringList &keys);
    /** Everything diskBytes() counts (Space's review sheet): only what waits in the log */
    void removeAll();
    Q_INVOKABLE void reviewShown();

signals:
    void changed();

private:
    void start(bool forCheckUp);
    void build();
    void finishWithFindings();
    bool held(const QString &pile) const;
    QString pileName(const QString &pile) const;
    doctor::temps::Roots roots() const;

    bool m_busy = false, m_looked = false, m_working = false, m_forCheckUp = false, m_reviewAsked = false;
    bool m_tmpInMemory = false;
    QStringList m_holdable;    // the piles on the log's own file system: held there, not gone for good
    doctor::temps::Scan m_scan;
    QVariantList m_rows, m_kept;
    qint64 m_keptBytes[4] = {0, 0, 0, 0};
    std::shared_ptr<std::atomic_bool> m_stop;
};
