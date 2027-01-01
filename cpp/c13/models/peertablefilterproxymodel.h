#pragma once

#include <QSortFilterProxyModel>

class PeerTableFilterProxyModel : public QSortFilterProxyModel {
    Q_OBJECT

public:
    explicit PeerTableFilterProxyModel(QObject *parent = nullptr);

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override;

private:
};
