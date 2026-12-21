#include "database/database.h"

#include <QFile>
#include <QByteArray>

// public
Database::Database(QObject *parent) : QObject(parent) {
}

Database::~Database() {
    this->close();
}

bool Database::open(const QString &path) {
    if(this->isOpen()) {
        this->close();
    }
    if(!this->dbConn.open(path.toStdString())) {
        return false;
    }
    if(!this->migrate()) {
        this->close();
        return false;
    }

    return true;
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
        return this->dbConn.exec_multiple(std::string_view(queries.data(), queries.size()));
    } else {
        return false;
    }
}

// private
bool Database::migrate() {
    this->dbConn.exec("PRAGMA foreign_keys = ON;");

    bool fKeyEnableSuccess = false;
    if(!this->dbConn.exec("PRAGMA foreign_keys", [&fKeyEnableSuccess](sqlite3_stmt *stmt) -> bool {
        fKeyEnableSuccess = sqlite3_column_int(stmt, 0) == 1;
        return false;
    }) || !fKeyEnableSuccess) {
        return false;
    }

    qint32 appId = 0;
    if(!this->dbConn.exec("PRAGMA application_id", [&appId](sqlite3_stmt *stmt) -> bool {
        appId = sqlite3_column_int(stmt, 0);
        return false;
    })) {
        return false;
    }

    qint32 userVersion = 0;
    if(!this->dbConn.exec("PRAGMA user_version", [&userVersion](sqlite3_stmt *stmt) -> bool {
        userVersion = sqlite3_column_int(stmt, 0);
        return false;
    })) {
        return false;
    }

    qint32 numTables = 0;
    if(!this->dbConn.exec("SELECT COUNT(*) FROM sqlite_schema", [&numTables](sqlite3_stmt *stmt) -> bool {
        numTables = sqlite3_column_int(stmt, 0);
        return false;
    })) {
        return false;
    }

    if(appId == 0 && userVersion == 0 && numTables == 0) {
        // Initialize a fresh database
        return this->scopedTransaction([](Database &db) -> bool {
            return db.executeTrustedSqlFile(":/sql/init.sql");
        });
    } else if(appId == Database::APPLICATION_ID) {
        // Migrate an existing database
        if(userVersion < 0 || userVersion == Database::MAX_USER_VERSION) {
            // Negatively versioned databases and databases at the current max revision are not migrated
            return true;
        } else if(userVersion == 0 || userVersion > Database::MAX_USER_VERSION) {
            // Version 0 databases and databases above the current max revision cannot be used
            return false;
        }

        QString backupFileNameBase = QString::fromUtf8(this->dbConn.db_path().data(), this->dbConn.db_path().size()) + QString(".v%1").arg(userVersion, 4, 10, '0');
        QString backupFileName = backupFileNameBase + ".updateattempt0.bak";
        for(int i = 1; QFile::exists(backupFileName); i++) {
            backupFileName = backupFileNameBase + QString(".updateattempt%1.bak").arg(i);
        }

        if(!this->dbConn.exec("VACUUM INTO :file_name", { { ":file_name", backupFileName } })) {
            return false;
        }

        return this->scopedTransaction([userVersion](Database &db) -> bool {
            if(userVersion == 1) {
                if(!db.executeTrustedSqlFile(":/sql/migrate_0001_to_0002.sql")) {
                    return false;
                }
            }
            if(userVersion <= 2) {
                if(!db.executeTrustedSqlFile(":/sql/migrate_0002_to_0003.sql")) {
                    return false;
                }
            }
            // Remember to update MAX_USER_VERSION!!!
            return true;
        });
    } else {
        // TODO may be useful to return reason for open failure
        return false;
    }
}
