#pragma once
// A list model of rows (QVariantMaps with a "key") that changes in place:
// rows keep their delegates when they stay, move when they move, and only
// what changed is redrawn. For lists that refresh every second or two (Task
// Manager) or grow a lot (Console).
#include <QAbstractListModel>
#include <QStringList>
#include <QVariantList>

namespace zirah
{
class RowsModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)

  public:
    /** roles: the map keys QML sees as delegate properties. */
    explicit RowsModel(const QStringList &roles, QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : int(m_rows.size()); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int count() const { return int(m_rows.size()); }

    /** Make the model hold these rows, by key, with as little change as possible. */
    void setRows(const QVariantList &rows);
    /** Add rows at the end, or at the top (logs, newest first). */
    void append(const QVariantList &rows);
    void prepend(const QVariantList &rows, int keepAtMost = -1);
    void clear();
    Q_INVOKABLE QVariantMap get(int row) const { return m_rows.value(row).toMap(); }
    Q_INVOKABLE int indexOf(const QString &key) const;

  signals:
    void countChanged();

  private:
    QStringList m_roles;
    QVariantList m_rows;
};
}
