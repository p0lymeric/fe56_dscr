#include "database/transmissionprocessor.h"
#include "protocol/dscrtypes.h"

#include <algorithm>
#include <optional>
#include <QDebug>
#include <QSqlError>

TransmissionProcessor::TransmissionProcessor(QObject *parent) : QObject{parent} {
}

bool TransmissionProcessor::init(Database *pDb, Settings *pSettings) {
    this->db = pDb;
    this->settings = pSettings;

    if(auto stmt = this->db->prepareStatement(R"(
        INSERT INTO memo_transmissions(wsmessage_id, callsign, seq, enc_key, origin, duplicate)
        VALUES(:wsmessage_id, :callsign, :seq, :enc_key, :origin, :duplicate)
    )"); stmt.has_value()) {
        this->prepInsertIntoMemoTransmissions = std::move(*stmt);
    } else {
        return false;
    }
    if(auto stmt = this->db->prepareStatement(R"(
        UPDATE memo_transmissions SET origin=3 WHERE wsmessage_id=:wsmessage_id
    )"); stmt.has_value()) {
        this->prepMarkMFromMeMatched = std::move(*stmt);
    } else {
        return false;
    }

    if(!this->db->scopedTransaction([&](Database &db) -> bool {
        const qint64 META_FLAG_REVISION = 2;
        if(auto flag = pSettings->testAndUpdateMetaFlag("transmissionProcessor.regenerateMemoTransmissions", META_FLAG_REVISION); flag.has_value()) {
            if(!*flag) {
                qInfo() << "Executing transmissionProcessor.regenerateMemoTransmissions task";
                auto truncate = db.prepareStatement(R"(
                    DELETE FROM memo_transmissions
                )"); // scary!

                auto select = db.prepareStatement(R"(
                    SELECT id, session_id, direction, kind, msg
                    FROM log_wsmessages
                    ORDER BY id
                )");

                if(!truncate.has_value() || !select.has_value()) {
                    return false;
                }

                if(!truncate->exec()) {
                    return false;
                }

                select->setForwardOnly(true);
                if(!select->exec()) {
                    return false;
                }
                if(select->lastError().isValid()) {
                    // "Note: To make sure the forward-only query completed successfully, the application should check lastError()
                    // for an error not only after executing the query, but also after navigating the query results."
                    return false;
                }

                QHash<DscrTransmission, qsizetype> rxDeduplicationHash;
                QList<DscrTransmission> rxDeduplicationQueue;
                bool rxDeduplicationActive = false;
                QList<std::tuple<qint64, DscrTransmission, qsizetype>> txUnmatchedBuffer;

                std::optional<qint64> desiredCallsign;
                std::optional<qint64> actualCallsign;
                std::optional<qint64> lastSessionId;

                bool isDuplicate;
                std::optional<qint64> matchedTxId;

                while(select->next()) {
                    qint64 id = select->value(0).toLongLong();
                    qint64 sessionId = select->value(1).toLongLong();
                    TransmissionProcessorDirection direction = static_cast<TransmissionProcessorDirection>(select->value(2).toInt());
                    int kind = select->value(3).toInt();
                    QVariant dbMsg = select->value(4);
                    if(!lastSessionId.has_value() || sessionId != *lastSessionId) {
                        lastSessionId = sessionId;
                        desiredCallsign = std::nullopt;
                        actualCallsign = std::nullopt;
                        rxDeduplicationActive = true;
                        txUnmatchedBuffer.clear();
                    }
                    auto msg = DscrMessage::decode(kind, dbMsg);
                    if(msg.has_value() && !processMessage(
                        desiredCallsign,
                        actualCallsign,
                        id,
                        direction,
                        *msg,
                        rxDeduplicationHash,
                        rxDeduplicationQueue,
                        rxDeduplicationActive,
                        txUnmatchedBuffer,
                        isDuplicate,
                        matchedTxId
                    )) {
                        return false;
                    }
                }
                if(select->lastError().isValid()) {
                    return false;
                }
            }
        } else {
            return false;
        }
        return true;
    })) {
        return false;
    }

    // load the deduplication buffer
    QVector<DscrTransmission> deDupeTransmissions = this->getDbRxTransmissions(TransmissionProcessor::MAX_ITEMS_IN_RX_DEDUPE_BUFFER);
    for(auto &trns : deDupeTransmissions) {
        this->rxDeduplicationQueue.push_back(trns);
        this->rxDeduplicationHash[trns]++;
    }

    return true;
}

QVector<DscrTransmissionDbLinked> TransmissionProcessor::getDbTransmissions(EncKeySelect encKeySelect, int limit, qint64 wsMessageIdBefore) {
    QVector<DscrTransmissionDbLinked> results;

    QStringList encKeyWhereOrFragments;
    if(encKeySelect.showUnkeyed) {
        encKeyWhereOrFragments.append("t.enc_key IS NULL");
    }
    if(encKeySelect.showAllKeyed) {
        encKeyWhereOrFragments.append("t.enc_key IS NOT NULL");
    }
    if(encKeySelect.showKeyed) {
        encKeyWhereOrFragments.append("t.enc_key=:enc_key");
    }
    QString encKeyWhereClause = "0 AND";
    if(!encKeyWhereOrFragments.isEmpty()) {
        encKeyWhereClause = QString("(%1) AND").arg(encKeyWhereOrFragments.join(" OR "));
    }

    auto select = this->db->prepareStatement(QString(R"(
        SELECT t.wsmessage_id, w.time_posix_ms, t.callsign, t.enc_key, t.origin, w.kind, w.msg
        FROM memo_transmissions AS t
        JOIN log_wsmessages AS w
        ON t.wsmessage_id=w.id
        WHERE %1 t.origin IN (0, 1, 2) AND t.duplicate=0 AND t.wsmessage_id<:ws_message_id_before
        ORDER BY t.wsmessage_id DESC
        LIMIT :limit
    )").arg(encKeyWhereClause));

    if(!select.has_value()) {
        return results;
    }

    select->setForwardOnly(true);
    if(encKeySelect.showKeyed) {
        select->bindValue(":enc_key", encKeySelect.encKey);
    }
    select->bindValue(":ws_message_id_before", wsMessageIdBefore);
    select->bindValue(":limit", limit);
    if(!select->exec()) {
        return results;
    }
    if(select->lastError().isValid()) {
        // "Note: To make sure the forward-only query completed successfully, the application should check lastError()
        // for an error not only after executing the query, but also after navigating the query results."
        return results;
    }

    while(select->next()) {
        qint64 msgId = select->value(0).toLongLong();
        QDateTime time = QDateTime::fromMSecsSinceEpoch(select->value(1).toLongLong());
        qint64 callsign = select->value(2).toLongLong();
        QVariant encKey = select->value(3);
        TransmissionProcessorOrigin origin = static_cast<TransmissionProcessorOrigin>(select->value(4).toInt());
        int kind = select->value(5).toInt();
        QVariant msg = select->value(6);
        auto dMsg = DscrMessage::decode(kind, msg);
        if(!dMsg.has_value()) {
            return QVector<DscrTransmissionDbLinked>();
        }
        std::optional<DscrTransmission> trns;
        switch(origin) {
            case TransmissionProcessorOrigin::RFromOther:
            case TransmissionProcessorOrigin::RFromMe:
                trns = DscrTransmission::fromDscrRMessage(*dMsg);
                break;
            case TransmissionProcessorOrigin::MFromMeUnmatched:
                trns = DscrTransmission::fromDscrMMessage(*dMsg, callsign);
                break;
            default:
                break;
        }
        if(!trns.has_value()) {
            return QVector<DscrTransmissionDbLinked>();
        }
        results.append(DscrTransmissionDbLinked {
            time,
            msgId,
            encKey.isNull() ? std::nullopt : std::optional<qint64>(encKey.toLongLong()),
            *trns,
            DscrSpecialSequence::findAll(trns->symbols)
        });
    }
    if(select->lastError().isValid()) {
        return QVector<DscrTransmissionDbLinked>();
    }
    std::reverse(results.begin(), results.end());
    return results;
}

QVector<DscrTransmission> TransmissionProcessor::getDbRxTransmissions(int limit) {
    QVector<DscrTransmission> results;

    auto select = this->db->prepareStatement(R"(
        SELECT w.kind, w.msg
        FROM memo_transmissions AS t
        JOIN log_wsmessages AS w
        ON t.wsmessage_id=w.id
        WHERE t.origin IN (0, 1) AND t.duplicate=0
        ORDER BY t.wsmessage_id DESC
        LIMIT :limit
    )");

    if(!select.has_value()) {
        return results;
    }

    select->setForwardOnly(true);
    select->bindValue(":limit", limit);
    if(!select->exec()) {
        return results;
    }
    if(select->lastError().isValid()) {
        // "Note: To make sure the forward-only query completed successfully, the application should check lastError()
        // for an error not only after executing the query, but also after navigating the query results."
        return results;
    }

    while(select->next()) {
        int kind = select->value(0).toInt();
        QVariant msg = select->value(1);
        auto dMsg = DscrMessage::decode(kind, msg);
        if(!dMsg.has_value()) {
            return QVector<DscrTransmission>();
        }
        auto trns = DscrTransmission::fromDscrRMessage(*dMsg);
        if(!trns.has_value()) {
            return QVector<DscrTransmission>();
        }
        results.append(*trns);
    }
    if(select->lastError().isValid()) {
        return QVector<DscrTransmission>();
    }
    std::reverse(results.begin(), results.end());
    return results;
}

void TransmissionProcessor::onWsMessageLogConnected(const QDateTime &/*time*/, qint64 /*sessionId*/) {
    this->desiredCallsign = std::nullopt;
    this->actualCallsign = std::nullopt;
    this->rxDeduplicationActive = true;
    this->txUnmatchedBuffer.clear();
}
void TransmissionProcessor::onWsMessageLogDscrTransmissionSent(const QDateTime &time, qint64 msgId, const DscrMessage &msg) {
    bool isDuplicate;
    std::optional<qint64> matchedTxId;
    this->processMessage(
        this->desiredCallsign,
        this->actualCallsign,
        msgId,
        TransmissionProcessorDirection::Tx,
        msg,
        this->rxDeduplicationHash,
        this->rxDeduplicationQueue,
        this->rxDeduplicationActive,
        this->txUnmatchedBuffer,
        isDuplicate,
        matchedTxId
    );
    switch(msg.signifier) {
        case 'M': {
            if(this->actualCallsign.has_value()) {
                auto transmission = DscrTransmission::fromDscrMMessage(msg, *this->actualCallsign);
                if(transmission.has_value()) {
                    std::optional<qint64> encKey = std::nullopt;
                    if(transmission->symbols.size() >= 2) {
                        if(transmission->symbols[0] == -65535) {
                            encKey = transmission->symbols[1];
                        }
                    }
                    emit this->dscrTransmissionSent(DscrTransmissionDbLinked {
                        time,
                        msgId,
                        encKey,
                        *transmission,
                        DscrSpecialSequence::findAll(transmission->symbols)
                    });
                }
            }
            break;
        }
        default:
            break;
    }
}
void TransmissionProcessor::onWsMessageLogDscrTransmissionReceived(const QDateTime &time, qint64 msgId, const DscrMessage &msg) {
    bool isDuplicate;
    std::optional<qint64> matchedTxId;
    this->processMessage(
        this->desiredCallsign,
        this->actualCallsign,
        msgId,
        TransmissionProcessorDirection::Rx,
        msg,
        this->rxDeduplicationHash,
        this->rxDeduplicationQueue,
        this->rxDeduplicationActive,
        this->txUnmatchedBuffer,
        isDuplicate,
        matchedTxId
    );
    switch(msg.signifier) {
        case 'R': {
            // Received Message
            if(!isDuplicate) {
                auto transmission = DscrTransmission::fromDscrRMessage(msg);
                if(transmission.has_value()) {
                    std::optional<qint64> encKey = std::nullopt;
                    if(transmission->symbols.size() >= 2) {
                        if(transmission->symbols[0] == -65535) {
                            encKey = transmission->symbols[1];
                        }
                    }
                    if(matchedTxId.has_value()) {
                        emit this->dscrTransmissionReceivedSentEcho(*matchedTxId);
                    }
                    emit this->dscrTransmissionReceived(DscrTransmissionDbLinked {
                        time,
                        msgId,
                        encKey,
                        *transmission,
                        DscrSpecialSequence::findAll(transmission->symbols)
                    });
                }
            }
            break;
        }
        case 'C': {
            // Call signs update
            emit this->callSignsChanged(time, msg.integers);
            break;
        }
    }
}

bool TransmissionProcessor::processMessage(
    std::optional<qint64> &locDesiredCallsign,
    std::optional<qint64> &locActualCallsign,
    qint64 id,
    TransmissionProcessorDirection direction,
    const DscrMessage &msg,
    QHash<DscrTransmission, qsizetype> &locRxDeduplicationHash,
    QList<DscrTransmission> &locRxDeduplicationQueue,
    bool &locRxDeduplicationActive,
    QList<std::tuple<qint64, DscrTransmission, qsizetype>> &locTxUnmatchedBuffer,
    bool &isDuplicate,
    std::optional<qint64> &matchedTxId
) {
    qint64 callsign = 0;
    QVariant seq = QVariant();
    QVariant encKey = QVariant();
    TransmissionProcessorOrigin origin = TransmissionProcessorOrigin::RFromOther;
    bool duplicate = false;
    isDuplicate = false;
    matchedTxId = std::nullopt;
    if(direction == TransmissionProcessorDirection::Tx) {
        switch(msg.signifier) {
            case 'M': {
                if(!locActualCallsign.has_value()) {
                    return true;
                }
                callsign = *locActualCallsign;
                // seq = QVariant();
                if(msg.integers.size() >= 2) {
                    if(msg.integers[0] == -65535) {
                        encKey = msg.integers[1];
                    }
                }
                origin = TransmissionProcessorOrigin::MFromMeUnmatched;
                duplicate = false;
                if(locTxUnmatchedBuffer.size() >= TransmissionProcessor::MAX_M_MSG_IN_TX_UNMATCHED_BUFFER) {
                    locTxUnmatchedBuffer.pop_front();
                }
                locTxUnmatchedBuffer.push_back(std::tuple(id, DscrTransmission { callsign, std::nullopt, msg.integers }, TransmissionProcessor::MAX_R_MSG_BEFORE_DECLARING_TX_UNMATCHED));
                break;
            }
            case 'S':{
                if(msg.integers.size() > 0) {
                    locDesiredCallsign = msg.integers[0];
                }
                return true;
            }
            default:
                return true;
        }
    } else {
        switch(msg.signifier) {
            case 'R': {
                // log_wsmessages.direction: Rx=0, Tx=1
                // memo_transmissions.origin: RFromOther=0, RFromMe=1, MFromMeUnmatched=2, MFromMeMatched=3
                if(msg.integers.size() < 2) {
                    // Nominally a message should be non-empty (>= 3) but we'll tolerate the empty case (== 2)
                    return true;
                }
                callsign = msg.integers[0];
                seq = msg.integers[1];
                if(msg.integers.size() >= 4) {
                    if(msg.integers[2] == -65535) {
                        encKey = msg.integers[3];
                    }
                }
                origin = TransmissionProcessorOrigin::RFromOther;
                // Check for RX duplicate
                DscrTransmission rxTransmission = DscrTransmission { callsign, msg.integers[1], msg.integers.mid(2) };
                if(locRxDeduplicationActive && locRxDeduplicationHash.contains(rxTransmission)) {
                    duplicate = true;
                    isDuplicate = true;
                } else {
                    locRxDeduplicationActive = false;
                    if(locRxDeduplicationQueue.size() >= TransmissionProcessor::MAX_ITEMS_IN_RX_DEDUPE_BUFFER) {
                        auto front = locRxDeduplicationQueue.takeFirst();
                        auto frontit = locRxDeduplicationHash.find(front);
                        if(frontit != locRxDeduplicationHash.end()) {
                            if(frontit.value() == 1) {
                                locRxDeduplicationHash.erase(frontit);
                            } else {
                                frontit.value()--;
                            }
                        }
                    }
                    locRxDeduplicationQueue.push_back(rxTransmission);
                    locRxDeduplicationHash[rxTransmission]++;
                }
                // Check for TX match
                if(!duplicate) {
                    // DscrTransmission rxTransmission = DscrTransmission { callsign, std::nullopt, msg.integers.mid(2) };
                    rxTransmission.sequenceNum = std::nullopt;
                    // call prepMarkMFromMeMatched, delete
                    auto match = std::find_if(locTxUnmatchedBuffer.begin(), locTxUnmatchedBuffer.end(), [&](const auto &v) {
                        return std::get<1>(v) == rxTransmission;
                    });
                    if(match != locTxUnmatchedBuffer.end()) {
                        // NB if the transmission is also an RX duplicate we'll classify it as RFromOther for simplicity
                        origin = TransmissionProcessorOrigin::RFromMe;
                        matchedTxId = std::get<0>(*match);
                        this->db->bindStatement(this->prepMarkMFromMeMatched, {
                            { ":wsmessage_id", std::get<0>(*match) },
                        });
                        if(!this->prepMarkMFromMeMatched.exec()) {
                            this->prepMarkMFromMeMatched.finish();
                            return false;
                        }
                        this->prepMarkMFromMeMatched.finish();
                        locTxUnmatchedBuffer.erase(match);
                    }
                    for(auto &[a, b, c] : locTxUnmatchedBuffer) {
                        c--;
                    }
                    while(!locTxUnmatchedBuffer.isEmpty()) {
                        auto &[a, b, c] = locTxUnmatchedBuffer.front();
                        if(c <= 0) {
                            locTxUnmatchedBuffer.pop_front();
                        } else {
                            break;
                        }
                    }
                }
                break;
            }
            case 'K':
                // Call sign OK
                if(msg.integers.size() > 0) {
                    locActualCallsign = msg.integers[0];
                }
                return true;
            case 'E':
                // Reconnect OK
                locActualCallsign = locDesiredCallsign;
                return true;
            case 'U':
                // Call sign in use
                return true;
            default:
                return true;
        }
    }
    this->db->bindStatement(this->prepInsertIntoMemoTransmissions, {
        { ":wsmessage_id", id },
        { ":callsign", callsign },
        { ":seq", seq },
        { ":enc_key", encKey },
        { ":origin", static_cast<int>(origin) },
        { ":duplicate", duplicate },
    });
    if(!this->prepInsertIntoMemoTransmissions.exec()) {
        this->prepInsertIntoMemoTransmissions.finish();
        return false;
    }
    this->prepInsertIntoMemoTransmissions.finish();
    return true;
}
