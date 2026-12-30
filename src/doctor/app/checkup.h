// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// The check-up (Checkup in QML): asks each part (area.h) in turn to look
// itself over, shows how far it is with a heartbeat instead of a spinner, and
// keeps what was found (core/checkups.h). No score and no scary counts: only
// what is worth a look, most useful first, and what is fine as it is.
#include "checkups.h"

#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantList>

class DoctorArea;

class Checkup : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Checkup)
    QML_SINGLETON
    Q_PROPERTY(bool running READ running NOTIFY changed)
    // [{ key, label, detail, state: wait|now|done|skipped, tone, result, fraction }]
    Q_PROPERTY(QVariantList steps READ steps NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY changed)
    Q_PROPERTY(QString left READ left NOTIFY changed)              // "about a minute left"
    Q_PROPERTY(bool hasResults READ hasResults NOTIFY changed)
    // The Check-up page shows the results (after a check-up, or --results), else its front door
    Q_PROPERTY(bool showing READ showing WRITE setShowing NOTIFY changed)
    Q_PROPERTY(QVariantList findings READ findings NOTIFY changed) // most useful first
    Q_PROPERTY(QVariantList fine READ fine NOTIFY changed)
    Q_PROPERTY(bool stopped READ stopped NOTIFY changed)
    Q_PROPERTY(qint64 lastWhen READ lastWhen NOTIFY changed)
    Q_PROPERTY(QString lastLine READ lastLine NOTIFY changed)      // "2 Dec, 3 things fixed"
    Q_PROPERTY(int worthCount READ worthCount NOTIFY changed)
    Q_PROPERTY(int laterCount READ laterCount NOTIFY changed)      // findings put off with "Later"
    // The past ones, for the monthly page: [{ when, day, tone, words, monthly }]
    Q_PROPERTY(QVariantList past READ past NOTIFY changed)
public:
    explicit Checkup(QObject *parent);
    static Checkup *instance();
    static Checkup *create(QQmlEngine *, QJSEngine *) { return instance(); }

    bool running() const { return m_running; }
    QVariantList steps() const { return m_steps; }
    double progress() const;
    QString left() const;
    bool hasResults() const { return !m_record.isEmpty(); }
    bool showing() const { return m_showing && hasResults(); }
    void setShowing(bool on);
    QVariantList findings() const;
    QVariantList fine() const;
    bool stopped() const;
    qint64 lastWhen() const;
    QString lastLine() const;
    int worthCount() const { return findings().size(); }
    int laterCount() const;
    QVariantList past() const;

    /** Once every part is made: their fixes take findings off the list */
    void watchParts();
    /** The monthly one (zirah-doctor --monthly): kept as monthly, for the weekly report */
    void startMonthly();
    Q_INVOKABLE void start();
    Q_INVOKABLE void stop();
    /** A finding put off: it leaves this check-up's list */
    Q_INVOKABLE void later(const QString &id);

signals:
    void changed();
    void finished();

private:
    void begin(bool monthly);
    void next();
    void stepDone(const QVariantList &found, const QVariantList &fine, bool timedOut);
    void setStep(int i, const QVariantMap &over);
    void finish();
    void onFixed(const QString &id);

    doctor::Checkups m_store;
    QJsonObject m_record;                  // the newest check-up, as kept
    QVariantList m_steps;
    QVariantList m_found, m_fine;
    int m_at = -1;
    bool m_running = false, m_monthly = false, m_stopping = false, m_showing = false;
    QPointer<DoctorArea> m_current;
    QMetaObject::Connection m_done, m_progress;
    QTimer m_guard;
    QElapsedTimer m_clock;
};
