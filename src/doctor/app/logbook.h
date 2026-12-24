// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// The Doctor's log in front of QML (DoctorLog): its entries in words, Undo,
// "Let go now". Every part that changes something writes it here first
// (LogBook::instance()->record(…)), so it can be undone from one place.
#include "doctorlog.h"

#include <QJsonObject>
#include <QObject>
#include <QQmlEngine>
#include <QVariantList>

class LogBook : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(DoctorLog)
    QML_SINGLETON
    Q_PROPERTY(QVariantList entries READ entries NOTIFY changed)
    Q_PROPERTY(qint64 heldBytes READ heldBytes NOTIFY changed)
    Q_PROPERTY(QString held READ held NOTIFY changed)              // "6.3 GB"
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
public:
    explicit LogBook(QObject *parent);
    static LogBook *instance();
    static LogBook *create(QQmlEngine *, QJSEngine *) { return instance(); }

    doctor::Log &log() { return m_log; }
    /** Writes an entry (see doctorlog.h) and tells the page. Returns its id. */
    QString record(const QJsonObject &entry);

    QVariantList entries() const { return m_entries; }
    qint64 heldBytes() const { return m_held; }
    QString held() const;
    bool busy() const { return m_busy; }

    Q_INVOKABLE void undo(const QString &id);
    Q_INVOKABLE void letGoNow();
    Q_INVOKABLE void reload();

signals:
    void changed();
    /** A line under the page: what was done, or why it couldn't be */
    void said(const QString &text);

private:
    void undoNofail(const QString &id, const QString &mount);
    doctor::Log m_log;
    QVariantList m_entries;
    qint64 m_held = 0;
    bool m_busy = false;
};
