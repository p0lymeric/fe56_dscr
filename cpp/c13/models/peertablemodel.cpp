#include "models/peertablemodel.h"
#include "database/peerinomicon.h"

// https://doc.qt.io/qt-6/qabstracttablemodel.html

PeerTableModel::PeerTableModel(QObject *parent) : QAbstractTableModel(parent) {
    this->nomicon = nullptr;
}

void PeerTableModel::init(Peerinomicon *pNomicon) {
    this->beginResetModel();
    this->nomicon = pNomicon;
    QObject::connect(this->nomicon, &Peerinomicon::dataChanged, this, [&](qsizetype flatIdxStart, qsizetype flatIdxEndIncl) {
        int rowStart = static_cast<int>(flatIdxStart);
        int rowEndIncl = static_cast<int>(flatIdxEndIncl);
        // Conservative selection so we don't need nomicon to know which columns to target
        emit this->dataChanged(this->index(rowStart, 0), this->index(rowEndIncl, 1));
    });
    QObject::connect(this->nomicon, &Peerinomicon::beginInsertRows, this, [&](qsizetype flatIdxStart, qsizetype flatIdxEndIncl) {
        int rowStart = static_cast<int>(flatIdxStart);
        int rowEndIncl = static_cast<int>(flatIdxEndIncl);
        this->beginInsertRows(QModelIndex(), rowStart, rowEndIncl);
    });
    QObject::connect(this->nomicon, &Peerinomicon::endInsertRows, this, [&]() {
        this->endInsertRows();
    });
    QObject::connect(this->nomicon, &Peerinomicon::beginRemoveRows, this, [&](qsizetype flatIdxStart, qsizetype flatIdxEndIncl) {
        int rowStart = static_cast<int>(flatIdxStart);
        int rowEndIncl = static_cast<int>(flatIdxEndIncl);
        this->beginRemoveRows(QModelIndex(), rowStart, rowEndIncl);
    });
    QObject::connect(this->nomicon, &Peerinomicon::endRemoveRows, this, [&]() {
        this->endRemoveRows();
    });
    this->endResetModel();
}

int PeerTableModel::rowCount(const QModelIndex &parent) const {
    if(parent.isValid()) {
        // "Note: When implementing a table based model, rowCount() should return 0 when the parent is valid."
        return 0;
    }
    if(this->nomicon == nullptr) {
        return 0;
    }
    return this->nomicon->getFlatSize();
}

int PeerTableModel::columnCount(const QModelIndex &parent) const {
    Q_UNUSED(parent)
    return 3;
}

QVariant PeerTableModel::data(const QModelIndex &index, int role) const {
    const Peer &def = this->nomicon->getFlat(index.row());

    switch(role) {
        case Qt::DisplayRole:
            switch(index.column()) {
                case 0: return QString::number(def.callsign, 8).rightJustified(4, '0');
                case 1: return def.online;
                default: return def.nickname;
            }
        case Qt::EditRole:
        case Qt::UserRole:
            switch(index.column()) {
                case 0: return def.callsign;
                case 1: return def.online;
                default: return def.nickname;
            }
        default:
            // "Note: If you do not have a value to return, return an invalid (default-constructed) QVariant."
            return QVariant();
    }
}

QVariant PeerTableModel::headerData(int section, Qt::Orientation orientation, int role) const {
    if(orientation != Qt::Horizontal || role != Qt::DisplayRole) {
        return QAbstractTableModel::headerData(section, orientation, role);
    }
    switch(section) {
        case 0: return "CALLSIGN";
        case 1: return "ONLINE";
        default: return "NICK";
    }
}

Qt::ItemFlags PeerTableModel::flags(const QModelIndex &index) const {
    Qt::ItemFlags flags = QAbstractItemModel::flags(index);
    if (index.column() == 2) {
        flags |= Qt::ItemIsEditable;
    }
    return flags;
}

bool PeerTableModel::setData(const QModelIndex &index, const QVariant &value, int role) {
    if(role != Qt::EditRole) {
        return false;
    }

    qint64 callsign = this->nomicon->getFlat(index.row()).callsign;

    switch(index.column()) {
        case 2: {
            QString word = value.toString();
            return nomicon->rename(callsign, word);
        }
        default: {
            return false;
        }
    }
}
