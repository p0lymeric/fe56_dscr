#include "models/dictionarytablefilterproxymodel.h"

// https://doc.qt.io/qt-6/qsortfilterproxymodel.html

DictionaryTableFilterProxyModel::DictionaryTableFilterProxyModel(QObject *parent) : QSortFilterProxyModel(parent) {
}

bool DictionaryTableFilterProxyModel::filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const {
    QModelIndex index0 = sourceModel()->index(sourceRow, 0, sourceParent);
    QModelIndex index1 = sourceModel()->index(sourceRow, 1, sourceParent);
    return sourceModel()->data(index0).toString().contains(this->filterRegularExpression()) ||
        sourceModel()->data(index1).toString().contains(this->filterRegularExpression());
}
