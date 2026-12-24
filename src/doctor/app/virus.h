// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Viruses (board DoctorAround › Safety, its left card) in front of QML
// (VirusScan). Doctor is the front door: the checking is Virus check's
// (src/viruscheck, its add-on's ClamAV engine), as before. Without the add-on
// this says so and opens Virus check, whose first page offers it; the
// check-up never offers it.
//
// The check-up looks at Downloads with Virus check's own Checker (bounded:
// one folder; stoppable), and only while the add-on is there and the person
// wants it (insideCheckUp, kept in ~/.config/zirah/doctor.json "virus").
// What it found goes into Virus check's list of checks, as the window's own do.
//
//   addon        the engine is added
//   last         the newest check: { when, name, what, files, known, words, tone, detail }
//   recent       up to four: [{ when, name, files, known, words, tone }]
//   downloadsIn  how long Downloads took last time ("About 1 min"), "" not known
#include "area.h"

#include <QPointer>
#include <QQmlEngine>
#include <QVariantList>
#include <QVariantMap>

namespace zirah::viruses { class Checker; }

class VirusScan : public DoctorArea
{
    Q_OBJECT
    QML_NAMED_ELEMENT(VirusScan)
    QML_SINGLETON
    Q_PROPERTY(bool addon READ addon NOTIFY changed)
    Q_PROPERTY(QVariantMap last READ last NOTIFY changed)
    Q_PROPERTY(QVariantList recent READ recent NOTIFY changed)
    Q_PROPERTY(QString downloadsIn READ downloadsIn NOTIFY changed)
    Q_PROPERTY(QString everythingIn READ everythingIn NOTIFY changed)
    Q_PROPERTY(bool insideCheckUp READ insideCheckUp WRITE setInsideCheckUp NOTIFY changed)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(QString progress READ progressWords NOTIFY changed)
public:
    explicit VirusScan(QObject *parent);
    static VirusScan *instance();
    static VirusScan *create(QQmlEngine *, QJSEngine *) { return instance(); }

    bool addon() const { return m_addon; }
    QVariantMap last() const { return m_last; }
    QVariantList recent() const { return m_recent; }
    QString downloadsIn() const { return m_downloadsIn; }
    QString everythingIn() const { return m_everythingIn; }
    bool insideCheckUp() const { return m_inside; }
    void setInsideCheckUp(bool on);
    bool running() const;                        // (in virus.cpp: Checker is only declared here)
    QString progressWords() const { return m_progress; }

    void checkUp() override;
    void stopCheckUp() override;
    /** downloads: Virus check on Downloads; home: on all the person's files; pick: its
     *  "What should I check?" page (sticks, a folder, a file); settings: Security Center › Viruses */
    void act(const QString &name) override;
    void refreshGlance() override;

    /** The setting's file (~/.config/zirah/doctor.json), its own key; tests and the check-up read it */
    static bool downloadsInCheckUp();

signals:
    void changed();

private:
    void ended();
    void readChecks();
    QPointer<zirah::viruses::Checker> m_checker;
    bool m_addon = false, m_inside = true;
    qint64 m_started = 0;
    QVariantMap m_last;
    QVariantList m_recent;
    QString m_downloadsIn, m_everythingIn, m_progress, m_folder;
};
