#pragma once

#include "database/dictionary.h"

#include <QAbstractTableModel>

class DictionaryTableModel : public QAbstractTableModel {
    Q_OBJECT

public:
    explicit DictionaryTableModel(QObject *parent = nullptr);

    void init(Dictionary *pDictionary);

    int rowCount(const QModelIndex &parent) const override;
    int columnCount(const QModelIndex &parent) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;

    Qt::ItemFlags flags(const QModelIndex &index) const override;
    bool setData(const QModelIndex &index, const QVariant &value, int role) override;

private:
    Dictionary *dictionary;
};
