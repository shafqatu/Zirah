#include "rowsmodel.h"

#include <QHash>

namespace zirah
{
RowsModel::RowsModel(const QStringList &roles, QObject *parent) : QAbstractListModel(parent), m_roles(roles) {}

QHash<int, QByteArray> RowsModel::roleNames() const
{
    QHash<int, QByteArray> names;
    for (int i = 0; i < m_roles.size(); ++i) names.insert(Qt::UserRole + 1 + i, m_roles.at(i).toUtf8());
    return names;
}

QVariant RowsModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_rows.size()) return {};
    const int r = role - Qt::UserRole - 1;
    if (r < 0 || r >= m_roles.size()) return {};
    return m_rows.at(index.row()).toMap().value(m_roles.at(r));
}

int RowsModel::indexOf(const QString &key) const
{
    for (int i = 0; i < m_rows.size(); ++i)
        if (m_rows.at(i).toMap().value("key").toString() == key) return i;
    return -1;
}

void RowsModel::setRows(const QVariantList &rows)
{
    const int before = int(m_rows.size());
    QHash<QString, int> wanted;
    for (int i = 0; i < rows.size(); ++i) wanted.insert(rows.at(i).toMap().value("key").toString(), i);
    // 1. Rows that went away
    for (int i = int(m_rows.size()) - 1; i >= 0; --i) {
        if (wanted.contains(m_rows.at(i).toMap().value("key").toString())) continue;
        beginRemoveRows({}, i, i);
        m_rows.removeAt(i);
        endRemoveRows();
    }
    // 2. Walk the new order: keep, move up, or insert; then refresh the data
    for (int i = 0; i < rows.size(); ++i) {
        const QVariantMap row = rows.at(i).toMap();
        const QString key = row.value("key").toString();
        int at = -1;
        for (int j = i; j < m_rows.size(); ++j)
            if (m_rows.at(j).toMap().value("key").toString() == key) { at = j; break; }
        if (at < 0) {
            beginInsertRows({}, i, i);
            m_rows.insert(i, row);
            endInsertRows();
            continue;
        }
        if (at != i) {
            beginMoveRows({}, at, at, {}, i);
            m_rows.move(at, i);
            endMoveRows();
        }
        if (m_rows.at(i).toMap() != row) {
            m_rows[i] = row;
            emit dataChanged(index(i), index(i));
        }
    }
    if (before != m_rows.size()) emit countChanged();
}

void RowsModel::append(const QVariantList &rows)
{
    if (rows.isEmpty()) return;
    beginInsertRows({}, int(m_rows.size()), int(m_rows.size() + rows.size() - 1));
    m_rows += rows;
    endInsertRows();
    emit countChanged();
}

void RowsModel::prepend(const QVariantList &rows, int keepAtMost)
{
    if (rows.isEmpty()) return;
    beginInsertRows({}, 0, int(rows.size()) - 1);
    m_rows = rows + m_rows;
    endInsertRows();
    if (keepAtMost > 0 && m_rows.size() > keepAtMost) {
        beginRemoveRows({}, keepAtMost, int(m_rows.size()) - 1);
        m_rows.resize(keepAtMost);
        endRemoveRows();
    }
    emit countChanged();
}

void RowsModel::clear()
{
    if (m_rows.isEmpty()) return;
    beginResetModel();
    m_rows.clear();
    endResetModel();
    emit countChanged();
}
}
