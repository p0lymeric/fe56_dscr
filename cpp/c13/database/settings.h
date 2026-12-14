#pragma once

#include "database/database.h"

#include <optional>
#include <QObject>
#include <QVariant>

class Settings : public QObject {
    Q_OBJECT
public:
    explicit Settings(QObject *parent = nullptr);

    bool init(Database *pDb);

    QVariant get(const QString &key);
    QVariant get(const QString &key, const QVariant &default_);
    bool upsert(const QString &key, const QVariant &val);

    std::optional<bool> testAndUpdateMetaFlag(const QString &key, qint64 revision);

signals:

private:
    Database *db;

    QSqlQuery prepGetSetting;
    QSqlQuery prepUpsertSetting;

    QSqlQuery prepTestAndUpdateMetaFlag;
};
