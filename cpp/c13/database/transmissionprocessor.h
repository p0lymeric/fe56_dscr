#pragma once

#include "database/database.h"
#include "database/settings.h"
#include "protocol/dscrtypes.h"

#include <optional>
#include <limits>
#include <tuple>
#include <QDateTime>
#include <QObject>
#include <QUrl>
#include <QList>
#include <QHash>

enum class TransmissionProcessorDirection {
    Rx = 0,
    Tx = 1,
};

enum class TransmissionProcessorOrigin {
    RFromOther = 0,
    RFromMe = 1,
    MFromMeUnmatched = 2,
    MFromMeMatched = 3
};

class TransmissionFilter {
public:
    struct MemoInfo {
        qint64 callsign;
        std::optional<qint64> seq;
        std::optional<qint64> encKey;
        TransmissionProcessorOrigin origin;
        bool duplicate;
    };

    struct Result {
        std::optional<MemoInfo> memoInfo;
        std::optional<qint64> matchedTxId;
    };

    static constexpr int MAX_ITEMS_IN_RX_DEDUPE_BUFFER = 128;
    static constexpr int MAX_R_MSG_BEFORE_DECLARING_TX_UNMATCHED = 16;
    static constexpr int MAX_M_MSG_IN_TX_UNMATCHED_BUFFER = 16;

    TransmissionFilter::Result processMessage(qint64 id, TransmissionProcessorDirection direction, const DscrMessage &msg);
    // void reset();
    void onNewSession();
    void pushTransmission(const DscrTransmission &trns);
    std::optional<qint64> getActualCallsign() const;

private:
    std::optional<qint64> desiredCallsign;
    std::optional<qint64> actualCallsign;

    QHash<DscrTransmission, qsizetype> rxDeduplicationHash;
    QList<DscrTransmission> rxDeduplicationQueue;
    bool rxDeduplicationActive = false;

    QList<std::tuple<qint64, DscrTransmission, qsizetype>> txUnmatchedBuffer;
};

class TransmissionProcessor : public QObject {
    Q_OBJECT

public:
    explicit TransmissionProcessor(QObject *parent = nullptr);

    bool init(Database *pDb, Settings *pSettings);

    QVector<DscrTransmissionDbLinked> getDbTransmissions(EncKeySelect encKeySelect, qint64 limit, qint64 wsMessageIdBefore = std::numeric_limits<qint64>::max());

public slots:
    void onWsMessageLogConnected(const QDateTime &time, qint64 sessionId);
    void onWsMessageLogDscrTransmissionSent(const QDateTime &time, qint64 msgId, const DscrMessage &msg);
    void onWsMessageLogDscrTransmissionReceived(const QDateTime &time, qint64 msgId, const DscrMessage &msg);

signals:
    void dscrTransmissionSent(const DscrTransmissionDbLinked &trns);
    void dscrTransmissionReceivedSentEcho(qint64 msgId);
    void dscrTransmissionReceived(const DscrTransmissionDbLinked &trns);
    void callSignsChanged(const QDateTime &time, const QVector<qint64> &callSigns);

private:
    QVector<DscrTransmission> getDbRxTransmissions(qint64 limit);
    bool pushFilterResult(qint64 msgId, const TransmissionFilter::Result &result);

    bool taskRegenerateMemoTransmissions();

    Database *db;
    Settings *settings;

    TransmissionFilter filter;

    PreparedSqliteStmt prepInsertIntoMemoTransmissions;
    PreparedSqliteStmt prepMarkMFromMeMatched;
};
