#pragma once

#include "database/database.h"
#include "json_fwd.hpp"

#include <optional>
#include <QObject>

class Settings : public QObject {
    Q_OBJECT

public:
    explicit Settings(QObject *parent = nullptr);

    bool init(Database *pDb);

    std::optional<SqliteConnWrapper::SqliteReturnDT> get(const QString &key);
    SqliteConnWrapper::SqliteReturnDT get(const QString &key, const SqliteConnWrapper::SqliteReturnDT &default_);
    qint64 getInt64(const QString &key, qint64 default_);
    QString getQString(const QString &key, const QString &default_);
    nlohmann::json getJson(const QString &key, const nlohmann::json &default_);

    bool upsert(const QString &key, const SqliteConnWrapper::SqliteBindingDT &val);
    std::optional<bool> upsertOnAffinityMismatch(const QString &key, const SqliteConnWrapper::SqliteBindingDT &val);

    std::optional<bool> testAndUpdateMetaFlag(const QString &key, qint64 revision);

signals:

private:
    Database *db;

    PreparedSqliteStmt prepGetSetting;
    PreparedSqliteStmt prepUpsertSetting;
    PreparedSqliteStmt prepUpsertSettingOnAffinityMismatch;

    PreparedSqliteStmt prepTestAndUpdateMetaFlag;
};
