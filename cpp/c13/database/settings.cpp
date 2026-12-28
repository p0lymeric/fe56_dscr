#include "database/settings.h"

#include "json.hpp"

Settings::Settings(QObject *parent) : QObject{parent} {
}

bool Settings::init(Database *pDb) {
    this->db = pDb;

    SqliteConnWrapper &conn = this->db->getConn();

    if(this->prepGetSetting = conn.prepare(R"(
        SELECT val
        FROM user_settings
        WHERE key=:key
    )"); this->prepGetSetting == nullptr) {
        return false;
    }

    if(this->prepUpsertSetting = conn.prepare(R"(
        INSERT OR REPLACE INTO user_settings(key, val)
        VALUES(:key, :val)
    )"); this->prepUpsertSetting == nullptr) {
        return false;
    }

    if(this->prepUpsertSettingOnAffinityMismatch = conn.prepare(R"(
        INSERT INTO user_settings(key, val)
        VALUES(:key, :val)
        ON CONFLICT(key)
        DO UPDATE
            SET val=:val
            WHERE typeof(user_settings.val) != typeof(:val)
        RETURNING key
    )"); this->prepUpsertSettingOnAffinityMismatch == nullptr) {
        return false;
    }

    if(this->prepTestAndUpdateMetaFlag = conn.prepare(R"(
        INSERT INTO meta_completion_flags(key, revision)
        VALUES(:key, :revision)
        ON CONFLICT(key) DO UPDATE
            SET revision=:revision
            WHERE revision != :revision
        RETURNING key
    )"); this->prepTestAndUpdateMetaFlag == nullptr) {
        return false;
    }

    return true;
}

std::optional<SqliteConnWrapper::SqliteReturnDT> Settings::get(const QString &key) {
    SqliteConnWrapper &conn = this->db->getConn();
    std::optional<SqliteConnWrapper::SqliteReturnDT> val;
    conn.exec(this->prepGetSetting, { { ":key", key } }, [&val](sqlite3_stmt *stmt) -> bool {
        val = SqliteConnWrapper::column_any(stmt, 0);
        return false;
    });
    return val;
}

SqliteConnWrapper::SqliteReturnDT Settings::get(const QString &key, const SqliteConnWrapper::SqliteReturnDT &default_) {
    return this->get(key).value_or(default_);
}

qint64 Settings::getInt64(const QString &key, qint64 default_) {
    auto maybeVal = this->get(key, default_);
    if(auto val = std::get_if<qint64>(&maybeVal); val != nullptr) {
        return *val;
    }
    return default_;
}

QString Settings::getQString(const QString &key, const QString &default_) {
    auto maybeVal = this->get(key, default_);
    if(auto val = std::get_if<QString>(&maybeVal); val != nullptr) {
        return *val;
    }
    return default_;
}

nlohmann::json Settings::getJson(const QString &key, const nlohmann::json &default_) {
    SqliteConnWrapper &conn = this->db->getConn();
    nlohmann::json val = nlohmann::json::value_t::discarded;
    conn.exec(this->prepGetSetting, { { ":key", key } }, [&val](sqlite3_stmt *stmt) -> bool {
        val = SqliteConnWrapper::column_json(stmt, 0);
        return false;
    });
    if(val.is_discarded()) {
        return default_;
    }
    return val;
}

bool Settings::upsert(const QString &key, const SqliteConnWrapper::SqliteBindingDT &val) {
    return this->db->getConn().exec(this->prepUpsertSetting, {
        { ":key", key },
        { ":val", val },
    });
}

std::optional<bool> Settings::upsertOnAffinityMismatch(const QString &key, const SqliteConnWrapper::SqliteBindingDT &val) {
    bool inserted = false;
    if(!this->db->getConn().exec(this->prepUpsertSettingOnAffinityMismatch, {
        { ":key", key },
        { ":val", val },
    }, [&inserted](sqlite3_stmt *) -> bool {
        inserted = true;
        return false;
    })) {
        return std::nullopt;
    }
    return inserted;
}

std::optional<bool> Settings::testAndUpdateMetaFlag(const QString &key, qint64 revision) {
    // NB start revisions at 1 to align general sqlite indexing convention
    bool alreadyUpdated = true;
    if(!this->db->getConn().exec(this->prepTestAndUpdateMetaFlag, {
        { ":key", key },
        { ":revision", revision },
    }, [&alreadyUpdated](sqlite3_stmt *) -> bool {
        alreadyUpdated = false;
        return false;
    })) {
        return std::nullopt;
    }
    return alreadyUpdated;
}
