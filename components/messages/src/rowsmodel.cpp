#include "rowsmodel.h"

RowsModel::RowsModel(const QStringList &roles, const QString &key, QObject *parent)
    : QAbstractListModel(parent), m_roles(roles), m_key(key) {}

int RowsModel::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : int(m_rows.size()); }

QVariant RowsModel::data(const QModelIndex &index, int role) const {
    const int column = role - Qt::UserRole;
    if (!index.isValid() || index.row() >= m_rows.size() || column < 0 || column >= m_roles.size())
        return {};
    return m_rows.at(index.row()).value(m_roles.at(column));
}

QHash<int, QByteArray> RowsModel::roleNames() const {
    QHash<int, QByteArray> names;
    for (int i = 0; i < m_roles.size(); ++i)
        names.insert(Qt::UserRole + i, m_roles.at(i).toUtf8());
    return names;
}

QVariantMap RowsModel::get(int row) const { return row >= 0 && row < m_rows.size() ? m_rows.at(row) : QVariantMap(); }

void RowsModel::setRows(const QList<QVariantMap> &rows) {
    const qsizetype kept = qMin(m_rows.size(), rows.size());
    bool sameKeys = rows.size() >= m_rows.size();
    for (qsizetype i = 0; sameKeys && i < kept; ++i)
        sameKeys = m_rows.at(i).value(m_key) == rows.at(i).value(m_key);
    if (!sameKeys) {
        beginResetModel();
        m_rows = rows;
        endResetModel();
        emit countChanged();
        return;
    }
    for (qsizetype i = 0; i < kept; ++i) {
        if (m_rows.at(i) != rows.at(i)) {
            m_rows[i] = rows.at(i);
            emit dataChanged(index(int(i)), index(int(i)));
        }
    }
    if (rows.size() > m_rows.size()) {
        beginInsertRows({}, int(m_rows.size()), int(rows.size()) - 1);
        m_rows += rows.mid(m_rows.size());
        endInsertRows();
        emit countChanged();
    }
}
