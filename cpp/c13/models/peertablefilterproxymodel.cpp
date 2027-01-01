#include "models/peertablefilterproxymodel.h"

// https://doc.qt.io/qt-6/qsortfilterproxymodel.html

PeerTableFilterProxyModel::PeerTableFilterProxyModel(QObject *parent) : QSortFilterProxyModel(parent) {
}

bool PeerTableFilterProxyModel::filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const {
    QModelIndex index0 = sourceModel()->index(sourceRow, 0, sourceParent);
    QModelIndex index1 = sourceModel()->index(sourceRow, 2, sourceParent);
    return sourceModel()->data(index0).toString().contains(this->filterRegularExpression()) ||
        sourceModel()->data(index1).toString().contains(this->filterRegularExpression());
}
