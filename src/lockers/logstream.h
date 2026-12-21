#pragma once
// A container's log as it grows (podman logs --follow), for the Logs tab:
// each line with its time and whether it came out on standard output or
// standard error, the lines that look like errors or warnings picked out,
// and a filter (text, and all / warnings / errors).
#include "rowsmodel.h"

#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QQmlEngine>

namespace lockers
{
class LogStream : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString name READ name WRITE setName NOTIFY nameChanged)
    Q_PROPERTY(bool follow READ follow WRITE setFollow NOTIFY followChanged)
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY filterChanged)
    Q_PROPERTY(QString level READ level WRITE setLevel NOTIFY filterChanged)      // all | warnings | errors
    Q_PROPERTY(zirah::RowsModel *lines READ lines CONSTANT)                     // roles: key, at, src, text, kind (""|warn|error), hit
    Q_PROPERTY(int warnings READ warnings NOTIFY countsChanged)
    Q_PROPERTY(int errors READ errors NOTIFY countsChanged)
    Q_PROPERTY(int total READ total NOTIFY countsChanged)

  public:
    explicit LogStream(QObject *parent = nullptr);
    ~LogStream() override;
    QString name() const { return m_name; }
    void setName(const QString &n);
    bool follow() const { return m_follow; }
    void setFollow(bool on);
    QString filter() const { return m_filter; }
    void setFilter(const QString &f);
    QString level() const { return m_level; }
    void setLevel(const QString &l);
    zirah::RowsModel *lines() const { return m_lines; }
    int warnings() const { return m_warnings; }
    int errors() const { return m_errors; }
    int total() const { return int(m_all.size()); }
    Q_INVOKABLE void restart();
    Q_INVOKABLE QString allText() const;

  signals:
    void nameChanged();
    void followChanged();
    void filterChanged();
    void countsChanged();
    void appended();

  private:
    void read(QProcess::ProcessChannel channel);
    void add(const QString &line, bool err);
    void rebuild();
    bool shows(const QVariantMap &row) const;

    QString m_name, m_filter, m_level = QStringLiteral("all");
    bool m_follow = true;
    QPointer<QProcess> m_proc;
    QByteArray m_out, m_err;
    QVariantList m_all;
    QVariantList m_pending;
    int m_serial = 0, m_warnings = 0, m_errors = 0;
    zirah::RowsModel *m_lines;
    bool m_flushQueued = false;
};
}
