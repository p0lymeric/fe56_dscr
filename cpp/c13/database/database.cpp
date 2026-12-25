#include "database/database.h"

#include <QDir>
#include <QFile>
#include <QByteArray>

// public
Database::Database(QObject *parent) : QObject(parent) {
}

Database::~Database() {
    this->close();
}

DbOpenResult Database::open(const QString &rDirPath, const QString &rMainDbFileName, const QString &rMessagesDbFileName) {
    this->dirPath = rDirPath;
    this->mainDbFileName = rMainDbFileName;
    this->messagesDbFileName = rMessagesDbFileName;

    this->mainDbFilePath = QDir(this->dirPath).filePath(this->mainDbFileName);
    this->messagesDbFilePath = QDir(this->dirPath).filePath(this->messagesDbFileName);

    if(this->isOpen()) {
        this->close();
    }

    if(!this->dbConn.open(this->mainDbFilePath.toStdString())) {
        return DbOpenResult::FileOpenError;
    }

    DbOpenResult migrationResult = this->migrate();
    if(migrationResult != DbOpenResult::Success) {
        this->close();
        return migrationResult;
    }

    return DbOpenResult::Success;
}

void Database::close() {
    if(this->isOpen()) {
        this->dbConn.close();
    }
}

bool Database::isOpen() const {
    return this->dbConn.is_open();
}

SqliteConnWrapper &Database::getConn() {
    return this->dbConn;
}

bool Database::scopedTransaction(const std::function<bool(Database &)> &fn) {
    if(!this->dbConn.exec("BEGIN")) {
        return false;
    }
    if(fn(*this)) {
        if(!this->dbConn.exec("COMMIT")) {
            this->dbConn.exec("ROLLBACK");
            return false;
        }
    } else {
        this->dbConn.exec("ROLLBACK");
        return false;
    }
    return true;
}

bool Database::executeTrustedSqlFile(const QString &fileName) {
    QFile sqlFile(fileName);
    if(sqlFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QByteArray queries = sqlFile.readAll();
        return this->scopedTransaction([&queries](Database &db) -> bool {
            return db.dbConn.exec_multiple(std::string_view(queries.data(), queries.size()));
        });
    } else {
        return false;
    }
}

// private
DbOpenResult Database::migrate() {
    this->dbConn.exec("PRAGMA foreign_keys = ON;");

    bool fKeyEnableSuccess = false;
    if(!this->dbConn.exec("PRAGMA foreign_keys", [&fKeyEnableSuccess](sqlite3_stmt *stmt) -> bool {
        fKeyEnableSuccess = sqlite3_column_int(stmt, 0) == 1;
        return false;
    }) || !fKeyEnableSuccess) {
        return DbOpenResult::InternalDatabaseError;
    }

    struct DbTriple {
        qint32 appId;
        qint32 userVersion;
        qint32 numTables;
    };

    auto queryDbTriple = [this](QString schemaName) -> std::optional<DbTriple> {
        qint32 appId = 0;
        if(!this->dbConn.exec(QString("PRAGMA %1.application_id").arg(schemaName).toStdString(), [&appId](sqlite3_stmt *stmt) -> bool {
            appId = sqlite3_column_int(stmt, 0);
            return false;
        })) {
            return std::nullopt;
        }

        qint32 userVersion = 0;
        if(!this->dbConn.exec(QString("PRAGMA %1.user_version").arg(schemaName).toStdString(), [&userVersion](sqlite3_stmt *stmt) -> bool {
            userVersion = sqlite3_column_int(stmt, 0);
            return false;
        })) {
            return std::nullopt;
        }

        qint32 numTables = 0;
        if(!this->dbConn.exec(QString("SELECT COUNT(*) FROM %1.sqlite_schema").arg(schemaName).toStdString(), [&numTables](sqlite3_stmt *stmt) -> bool {
            numTables = sqlite3_column_int(stmt, 0);
            return false;
        })) {
            return std::nullopt;
        }

        return DbTriple { appId, userVersion, numTables };
    };

    std::optional<DbTriple> mainDbTriple = queryDbTriple("main");
    if(!mainDbTriple.has_value()) {
        return DbOpenResult::InternalDatabaseError;
    }

    if(mainDbTriple->appId == 0 && mainDbTriple->userVersion == 0 && mainDbTriple->numTables == 0) {
        // Initialize a fresh database
        if(!this->executeTrustedSqlFile(":/sql/init.sql")) {
            return DbOpenResult::DatabaseInitializationError;
        }
    } else if(mainDbTriple->appId == Database::MAIN_APPLICATION_ID) {
        // Migrate an existing database
        if(mainDbTriple->userVersion < 0 || mainDbTriple->userVersion == Database::MAX_MAIN_USER_VERSION) {
            // Negatively versioned databases and databases at the current max revision are not migrated
        } else if(mainDbTriple->userVersion == 0 || mainDbTriple->userVersion > Database::MAX_MAIN_USER_VERSION) {
            // Version 0 databases and databases above the current max revision cannot be used
            return DbOpenResult::SchemaTooNewError;
        } else {
            QString backupFileNameBase = this->mainDbFilePath + QString(".v%1").arg(mainDbTriple->userVersion, 4, 10, '0');
            QString backupFileName = backupFileNameBase + ".updateattempt0.bak";
            for(int i = 1; QFile::exists(backupFileName); i++) {
                backupFileName = backupFileNameBase + QString(".updateattempt%1.bak").arg(i);
            }

            if(!this->dbConn.exec("VACUUM main INTO :file_name", { { ":file_name", backupFileName } })) {
                return DbOpenResult::BackupFailedError;
            }

            if(mainDbTriple->userVersion == 1) {
                if(!this->executeTrustedSqlFile(":/sql/migrate_0001_to_0002.sql")) {
                    return DbOpenResult::DatabaseMigrationError;
                }
            }
            if(mainDbTriple->userVersion <= 2) {
                if(!this->executeTrustedSqlFile(":/sql/migrate_0002_to_0003.sql")) {
                    return DbOpenResult::DatabaseMigrationError;
                }
            }
            if(mainDbTriple->userVersion <= 3) {
                // Split DB
                if(!this->dbConn.exec("ATTACH DATABASE :path AS messages", {
                    { ":path", this->messagesDbFilePath }
                })) {
                    return DbOpenResult::FileOpenError;
                }
                std::optional<DbTriple> messagesDbTriple = queryDbTriple("messages");
                if(!messagesDbTriple.has_value()) {
                    return DbOpenResult::InternalDatabaseError;
                }
                if(messagesDbTriple->appId != 0 || messagesDbTriple->userVersion != 0 || messagesDbTriple->numTables != 0) {
                    return DbOpenResult::DatabaseInitializationError;
                }
                if(!this->executeTrustedSqlFile(":/sql/migrate_0003_to_0004.sql")) {
                    return DbOpenResult::DatabaseMigrationError;
                }
                if(!this->dbConn.exec("DETACH DATABASE messages")) {
                    return DbOpenResult::InternalDatabaseError;
                }
                if(!this->dbConn.exec("VACUUM main")) {
                    return DbOpenResult::InternalDatabaseError;
                }
            }
            // Remember to update MAX_MAIN_USER_VERSION!!!
        }
    } else {
        return DbOpenResult::UnexpectedApplicationIdError;
    }

    if(!this->dbConn.exec("ATTACH DATABASE :path AS messages", {
        { ":path", this->messagesDbFilePath }
    })) {
        return DbOpenResult::FileOpenError;
    }

    std::optional<DbTriple> messagesDbTriple = queryDbTriple("messages");
    if(!messagesDbTriple.has_value()) {
        return DbOpenResult::InternalDatabaseError;
    }

    if(messagesDbTriple->appId == 0 && messagesDbTriple->userVersion == 0 && messagesDbTriple->numTables == 0) {
        // Initialize a fresh database
        if(!this->executeTrustedSqlFile(":/sql/init_messages.sql")) {
            return DbOpenResult::DatabaseInitializationError;
        }
    } else if(messagesDbTriple->appId == Database::MESSAGES_APPLICATION_ID) {
        // Migrate an existing database
        if(messagesDbTriple->userVersion < 0 || messagesDbTriple->userVersion == Database::MAX_MESSAGES_USER_VERSION) {
            // Negatively versioned databases and databases at the current max revision are not migrated
        } else if(messagesDbTriple->userVersion == 0 || messagesDbTriple->userVersion > Database::MAX_MESSAGES_USER_VERSION) {
            // Version 0 databases and databases above the current max revision cannot be used
            return DbOpenResult::SchemaTooNewError;
        } else {
            QString backupFileNameBase = this->messagesDbFilePath + QString(".v%1").arg(messagesDbTriple->userVersion, 4, 10, '0');
            QString backupFileName = backupFileNameBase + ".updateattempt0.bak";
            for(int i = 1; QFile::exists(backupFileName); i++) {
                backupFileName = backupFileNameBase + QString(".updateattempt%1.bak").arg(i);
            }

            if(!this->dbConn.exec("VACUUM messages INTO :file_name", { { ":file_name", backupFileName } })) {
                return DbOpenResult::BackupFailedError;
            }

            // if(messagesDbTriple->userVersion == 1) {
            //     if(!this->executeTrustedSqlFile(":/sql/migrate_messages_0001_to_0002.sql")) {
            //         return DbOpenResult::DatabaseMigrationError;
            //     }
            // }
            // Remember to update MAX_MESSAGES_USER_VERSION!!!
        }
    } else {
        return DbOpenResult::UnexpectedApplicationIdError;
    }

    return DbOpenResult::Success;
}
