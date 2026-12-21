#pragma once
// Task Manager's data: what runs on this computer (from /proc, grouped by
// the service or app it belongs to), how busy the processor, memory, disk
// and network are over the last minute, and the system's services.
// Read every 1.5 seconds on a worker thread.
#include <QAbstractItemModel>
#include <QHash>
#include <QObject>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantList>

namespace zirah { class RowsModel; }

class SystemMonitor : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Monitor)
    QML_SINGLETON
    Q_PROPERTY(QVariantList groups READ groups NOTIFY updated)        // process rows, grouped
    Q_PROPERTY(QAbstractItemModel *processes READ processes CONSTANT) // the rows shown: headers and rows, filtered and sorted
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY viewChanged)
    Q_PROPERTY(QString sortBy READ sortBy WRITE setSortBy NOTIFY viewChanged)    // name, cpu, mem, disk
    Q_PROPERTY(QVariantMap totals READ totals NOTIFY updated)         // cpu, memory, disk, network (percent / rates)
    Q_PROPERTY(QVariantList resources READ resources NOTIFY updated)  // [{ id, label, short, big, model, color, history, max, stats }]
    Q_PROPERTY(QVariantList memoryParts READ memoryParts NOTIFY updated)
    Q_PROPERTY(QVariantList topMemory READ topMemory NOTIFY updated)
    Q_PROPERTY(QVariantList services READ services NOTIFY servicesChanged)
    Q_PROPERTY(int processCount READ processCount NOTIFY updated)
    Q_PROPERTY(bool paused READ paused WRITE setPaused NOTIFY pausedChanged)

  public:
    explicit SystemMonitor(QObject *parent = nullptr);
    QVariantList groups() const { return m_groups; }
    QVariantMap totals() const { return m_totals; }
    QVariantList resources() const { return m_resources; }
    QVariantList memoryParts() const { return m_memoryParts; }
    QVariantList topMemory() const { return m_topMemory; }
    QVariantList services() const { return m_services; }
    int processCount() const { return m_processCount; }
    bool paused() const { return m_paused; }
    void setPaused(bool p);
    QAbstractItemModel *processes() const;
    QString filter() const { return m_filter; }
    void setFilter(const QString &f);
    QString sortBy() const { return m_sortBy; }
    void setSortBy(const QString &s);
    Q_INVOKABLE QVariantMap row(const QString &key) const;

    /** End every process of a row; force kills what ignores the polite ask. "" or why not. */
    Q_INVOKABLE QString endTask(const QString &key, bool force);
    Q_INVOKABLE void refreshServices();

    struct Sample;   // one reading of /proc, made on the worker

  signals:
    void updated();
    void servicesChanged();
    void pausedChanged();
    void viewChanged();

  private:
    void tick();
    void apply(const Sample &s);
    void rebuildView();
    zirah::RowsModel *m_view;
    QString m_filter, m_sortBy = "name";

    QTimer m_timer;
    bool m_busy = false, m_paused = false;
    // previous reading, for rates
    QHash<int, quint64> m_lastProcTicks;
    QHash<int, quint64> m_lastProcIo;
    quint64 m_lastTotalTicks = 0, m_lastIdleTicks = 0;
    quint64 m_lastDiskSectors = 0, m_lastDiskBusyMs = 0, m_lastNetBytesIn = 0, m_lastNetBytesOut = 0;
    qint64 m_lastAt = 0;
    QHash<QString, QList<double>> m_history;   // resource → last 60 values
    QHash<QString, QString> m_unitNames;       // unit → description (from services)
    QString m_cpuModel;
    QVariantList m_groups, m_resources, m_memoryParts, m_topMemory, m_services;
    QVariantMap m_totals;
    QHash<QString, QList<int>> m_groupPids;    // row key → pids
    QHash<QString, bool> m_groupMine;
    int m_processCount = 0;
};
