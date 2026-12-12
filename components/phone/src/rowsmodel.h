#pragma once

#include <QAbstractListModel>
#include <QStringList>
#include <QVariantMap>

// A list of rows with named roles, for QML. A new list that only adds rows at
// the end, or changes rows in place, updates the view without resetting it,
// so a thread keeps its scroll position when a message arrives.
class RowsModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)

public:
    // key is the role that tells rows apart (a message's id, a peer).
    RowsModel(const QStringList &roles, const QString &key, QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setRows(const QList<QVariantMap> &rows);
    Q_INVOKABLE QVariantMap get(int row) const;

signals:
    void countChanged();

private:
    QStringList m_roles;
    QString m_key;
    QList<QVariantMap> m_rows;
};
