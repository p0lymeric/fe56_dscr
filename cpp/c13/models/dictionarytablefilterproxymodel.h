#pragma once

#include <QSortFilterProxyModel>

class DictionaryTableFilterProxyModel : public QSortFilterProxyModel {
    Q_OBJECT

public:
    explicit DictionaryTableFilterProxyModel(QObject *parent = nullptr);

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override;

private:
};
