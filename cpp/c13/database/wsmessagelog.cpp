#include "database/wsmessagelog.h"
#include "protocol/dscrtypes.h"

// #include <limits>
// #include <QDebug>

WsMessageLog::WsMessageLog(QObject *parent) : QObject{parent} {
}

bool WsMessageLog::init(Database *pDb, Settings *pSettings) {
    this->db = pDb;
    this->settings = pSettings;

    // https://stackoverflow.com/a/79677694
    if(this->prepGetOrInsertServer = this->db->prepareStatement(R"(
        INSERT INTO log_servers(host, port)
        VALUES(:host, :port)
        ON CONFLICT(host, port)
        DO UPDATE SET host=host
        RETURNING id
    )"); this->prepGetOrInsertServer == nullptr) {
        return false;
    }
    if(this->prepInsertAndGetSession = this->db->prepareStatement(R"(
        INSERT INTO log_sessions(server_id, connect_posix_ms)
        VALUES(:server_id, :connect_posix_ms)
        RETURNING id
    )"); this->prepInsertAndGetSession == nullptr) {
        return false;
    }
    if(this->prepInsertWsMessageAndGetId = this->db->prepareStatement(R"(
        INSERT INTO log_wsmessages(session_id, time_posix_ms, direction, kind, msg)
        VALUES(:session_id, :time_posix_ms, :direction, :kind, :msg)
        RETURNING id
    )"); this->prepInsertWsMessageAndGetId == nullptr) {
        return false;
    }

    // if(!this->db->scopedTransaction([&](Database &db) -> bool {
    //     const qint64 META_FLAG_REVISION = 1;
    //     if(auto flag = settings->testAndUpdateMetaFlag("wsMessageLog.applyRowCompression", META_FLAG_REVISION); flag.has_value()) {
    //         if(!*flag) {
    //             qInfo() << "Executing wsMessageLog.applyRowCompression task";
    //             PreparedSqliteStmt select = db.prepareStatement("SELECT id, msg FROM log_wsmessages WHERE id>:id AND kind=0 ORDER BY id LIMIT 1");
    //             PreparedSqliteStmt update = db.prepareStatement("UPDATE log_wsmessages SET msg=:msg, kind=1 WHERE id=:id");
    //             if(select == nullptr || update == nullptr) {
    //                 return false;
    //             }

    //             qint64 id = std::numeric_limits<qint64>::min();

    //             while(true) {
    //                 bool haveResult = false;
    //                 QString text;
    //                 if(!db.getConn().exec(select, { { ":id", id } }, [&id, &haveResult, &text](sqlite3_stmt * stmt) -> bool {
    //                     haveResult = true;
    //                     id = sqlite3_column_int64(stmt, 0);
    //                     const char16_t *p_text = static_cast<const char16_t *>(sqlite3_column_text16(stmt, 0));
    //                     text = QString::fromUtf16(p_text, sqlite3_column_bytes16(stmt, 0) / 2);
    //                     return false;
    //                 })) {
    //                     return false;
    //                 }

    //                 if(!haveResult) {
    //                     break;
    //                 }

    //                 if(auto dscrMessage = DscrMessage::decodeWsMessage(text); dscrMessage.has_value()) {
    //                     if(!db.getConn().exec(update, { { ":id", id }, { ":msg", dscrMessage->encodePacked() } })) {
    //                         return false;
    //                     }
    //                 }
    //             }
    //         }
    //     } else {
    //         return false;
    //     }
    //     return true;
    // })) {
    //     return false;
    // }

    return true;
}

void WsMessageLog::onDscrClientConnected(const QDateTime &time, const QUrl &url) {
    this->currSessionId = std::nullopt;

    this->db->scopedTransaction([&](Database &) {
        std::optional<qint64> serverId = this->getOrInsertServer(url);
        if(!serverId.has_value()) {
            return false;
        }

        std::optional<qint64> sessionId = this->insertAndGetSession(serverId.value(), time);
        if(!sessionId.has_value()) {
            return false;
        }

        this->currSessionId = sessionId;
        emit this->connected(time, *sessionId);

        return true;
    });
}

void WsMessageLog::onDscrClientTextMessageSent(const QDateTime &time, const QString &text) {
    if(!this->currSessionId.has_value()) {
        return;
    }
    if(auto msg = DscrMessage::decodeWsMessage(text); msg.has_value()) {
        // if(auto msgId = this->insertWsMessageAndGetId(this->currSessionId.value(), time, 1, 1, msg->encodePacked()); msgId.has_value()) {
        if(auto msgId = this->insertWsMessageAndGetId(this->currSessionId.value(), time, 1, 0, text); msgId.has_value()) {
            emit dscrTransmissionSent(time, *msgId, *msg);
        }
    } else {
        this->insertWsMessageAndGetId(this->currSessionId.value(), time, 1, 0, text);
    }
}

void WsMessageLog::onDscrClientTextMessageReceived(const QDateTime &time, const QString &text) {
    if(!this->currSessionId.has_value()) {
        return;
    }
    if(auto msg = DscrMessage::decodeWsMessage(text); msg.has_value()) {
        // if(auto msgId = this->insertWsMessageAndGetId(this->currSessionId.value(), time, 0, 1, msg->encodePacked()); msgId.has_value()) {
        if(auto msgId = this->insertWsMessageAndGetId(this->currSessionId.value(), time, 0, 0, text); msgId.has_value()) {
            emit dscrTransmissionReceived(time, *msgId, *msg);
        }
    } else {
        this->insertWsMessageAndGetId(this->currSessionId.value(), time, 0, 0, text);
    }
}

std::optional<qint64> WsMessageLog::getOrInsertServer(const QUrl &url) {
    std::optional<qint64> serverId;
    this->db->getConn().exec(this->prepGetOrInsertServer, {
        { ":host", url.host(QUrl::FullyEncoded) },
        { ":port", url.port(url.scheme() == "wss" ? 443 : 80) },
    }, [&serverId](sqlite3_stmt *stmt) -> bool {
        serverId = sqlite3_column_int64(stmt, 0);
        return false;
    });
    return serverId;
}

std::optional<qint64> WsMessageLog::insertAndGetSession(qint64 serverId, const QDateTime &time) {
    std::optional<qint64> sessionId;
    this->db->getConn().exec(this->prepInsertAndGetSession, {
        { ":server_id", serverId },
        { ":connect_posix_ms", time.toMSecsSinceEpoch() },
    }, [&sessionId](sqlite3_stmt *stmt) -> bool {
        sessionId = sqlite3_column_int64(stmt, 0);
        return false;
    });
    return sessionId;
}

std::optional<qint64> WsMessageLog::insertWsMessageAndGetId(qint64 sessionId, const QDateTime &time, int direction, int kind, const QString &data) {
    std::optional<qint64> msgId;
    this->db->getConn().exec(this->prepInsertWsMessageAndGetId, {
        { ":session_id", sessionId },
        { ":time_posix_ms", time.toMSecsSinceEpoch() },
        { ":direction", direction },
        { ":kind", kind },
        { ":msg", data },
    }, [&msgId](sqlite3_stmt *stmt) -> bool {
        msgId = sqlite3_column_int64(stmt, 0);
        return false;
    });
    return msgId;
}

std::optional<qint64> WsMessageLog::insertWsMessageAndGetId(qint64 sessionId, const QDateTime &time, int direction, int kind, const QByteArray &data) {
    std::optional<qint64> msgId;
    this->db->getConn().exec(this->prepInsertWsMessageAndGetId, {
        { ":session_id", sessionId },
        { ":time_posix_ms", time.toMSecsSinceEpoch() },
        { ":direction", direction },
        { ":kind", kind },
        { ":msg", data },
    }, [&msgId](sqlite3_stmt *stmt) -> bool {
        msgId = sqlite3_column_int64(stmt, 0);
        return false;
    });
    return msgId;
}
