#include "database/settings.h"

Settings::Settings(QObject *parent) : QObject{parent} {
}

bool Settings::init(Database *pDb) {
    this->db = pDb;

    if(auto stmt = this->db->prepareStatement(R"(
        SELECT val
        FROM user_settings
        WHERE key=:key
    )"); stmt.has_value()) {
        this->prepGetSetting = std::move(*stmt);
    } else {
        return false;
    }

    if(auto stmt = this->db->prepareStatement(R"(
        INSERT OR REPLACE INTO user_settings(key, val)
        VALUES(:key, :val)
    )"); stmt.has_value()) {
        this->prepUpsertSetting = std::move(*stmt);
    } else {
        return false;
    }

    if(auto stmt = this->db->prepareStatement(R"(
        INSERT INTO meta_completion_flags(key, revision)
        VALUES(:key, :revision)
        ON CONFLICT(key) DO UPDATE
            SET revision=:revision
            WHERE revision != :revision
        RETURNING key
    )"); stmt.has_value()) {
        this->prepTestAndUpdateMetaFlag = std::move(*stmt);
    } else {
        return false;
    }

    return true;
}

QVariant Settings::get(const QString &key) {
    this->prepGetSetting.bindValue(":key", key);
    if(!this->prepGetSetting.exec() || !this->prepGetSetting.next()) {
        this->prepGetSetting.finish();
        return QVariant();
    }
    QVariant val = this->prepGetSetting.value(0);
    this->prepGetSetting.finish();
    return val;
}

QVariant Settings::get(const QString &key, const QVariant &default_) {
    QVariant result = this->get(key);
    if(!result.isValid()) {
        return default_;
    } else {
        return result;
    }
}

bool Settings::upsert(const QString &key, const QVariant &val) {
    this->prepUpsertSetting.bindValue(":key", key);
    this->prepUpsertSetting.bindValue(":val", val);
    if(!this->prepUpsertSetting.exec()) {
        this->prepUpsertSetting.finish();
        return false;
    }
    this->prepUpsertSetting.finish();
    return true;
}

std::optional<bool> Settings::testAndUpdateMetaFlag(const QString &key, qint64 revision) {
    // NB start revisions at 1 to align general sqlite indexing convention
    this->prepTestAndUpdateMetaFlag.bindValue(":key", key);
    this->prepTestAndUpdateMetaFlag.bindValue(":revision", revision);
    if(!this->prepTestAndUpdateMetaFlag.exec()) {
        this->prepTestAndUpdateMetaFlag.finish();
        return std::nullopt;
    }
    if(!this->prepTestAndUpdateMetaFlag.next()) {
        this->prepTestAndUpdateMetaFlag.finish();
        return true;
    }
    this->prepTestAndUpdateMetaFlag.finish();
    return false;
}
