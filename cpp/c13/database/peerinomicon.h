#pragma once

#include "database/database.h"
#include "database/settings.h"

#include <QObject>
#include <QSet>

struct Peer {
    bool resident;
    qint64 callsign;
    bool archived;
    QString nickname;
    QString notes;
    bool online;
};

class Peerinomicon : public QObject {
    Q_OBJECT
public:
    explicit Peerinomicon(QObject *parent = nullptr);
    ~Peerinomicon() override;

    bool init(Database *pDb, Settings *pSettings);

    qsizetype getFlatSize() const;
    const Peer &getFlat(qsizetype flatIdx) const;
    const std::optional<Peer> get(qint64 callsign) const;

    bool rename(qint64 callsign, const QString &nickname);

    bool clearOnline();
    bool markOnline(qint64 callsign);
    // bool markOffline(qint64 callsign);

signals:
    // For PeerTableModel
    void dataChanged(qsizetype flatIdxStart, qsizetype flatIdxEndIncl);
    // For PeerTableModel
    void beginInsertRows(qsizetype flatIdxStart, qsizetype flatIdxEndIncl);
    void endInsertRows();
    void beginRemoveRows(qsizetype flatIdxStart, qsizetype flatIdxEndIncl);
    void endRemoveRows();

private:
    bool upsert(qint64 callsign, const QString &nickname, const QString &notes);

    Database *db;
    Settings *settings;

    QVector<Peer> entriesFlat;
    QHash<qint64, qsizetype> callsignToEntriesFlat;
    QSet<qint64> nonResidentCallsigns;
    QSet<qint64> onlineCallsigns;

    PreparedSqliteStmt prepUpsert;
};
