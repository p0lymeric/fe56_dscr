#pragma once

#include "database/sqlite3wrap.h"

#include <functional>
#include <QHash>
#include <QObject>

enum class DbOpenResult {
    Success,
    FileOpenError,
    InternalDatabaseError,
    DatabaseInitializationError,
    UnexpectedApplicationIdError,
    SchemaTooNewError,
    BackupFailedError,
    DatabaseMigrationError,
};

class Database : public QObject {
    Q_OBJECT

public:
    static constexpr qint32 MAIN_APPLICATION_ID = 0x0C13FE56;
    static constexpr qint32 MESSAGES_APPLICATION_ID = 0x1C13FE56;
    static constexpr qint32 MAX_MAIN_USER_VERSION = 4;
    static constexpr qint32 MAX_MESSAGES_USER_VERSION = 1;

    explicit Database(QObject *parent = nullptr);
    ~Database() override;

    DbOpenResult open(const QString &rDirPath, const QString &rMainDbFileName, const QString &rMessagesDbFileName);
    void close();
    bool isOpen() const;
    SqliteConnWrapper &getConn();

    bool scopedTransaction(const std::function<bool(Database &)> &fn);

signals:

private:
    bool executeTrustedSqlFile(const QString &fileName);
    DbOpenResult migrate();

    SqliteConnWrapper dbConn;

    QString dirPath;
    QString mainDbFileName;
    QString messagesDbFileName;
    QString mainDbFilePath;
    QString messagesDbFilePath;
};
