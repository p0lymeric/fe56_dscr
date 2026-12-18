#include "database/database.h"

#include <QFile>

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

PreparedSqliteStmt Database::prepareStatement(const QString &expression) {
    return this->dbConn.prepare(expression.toStdString());
}

// void Database::bindStatement(PreparedSqliteStmt &prepStmt, const QHash<QString, QVariant> &bindings) {
//     std::list<std::pair<std::string, SqliteConnWrapper::SqliteBindingDTs>> stdBindings;

//     for(auto &[k, v] : bindings.asKeyValueRange()) {

//     }

//     this->dbConn.bind(prepStmt, stdBindings, true);
// }

// PreparedSqliteStmt Database::oneshotStatement(const QString &expression, const QHash<QString, QVariant> &bindings) {
//     std::optional<PreparedSqliteStmt> query = this->prepareStatement(expression);

//     if(!query.has_value()) {
//         return std::nullopt;
//     }

//     this->bindStatement(*query, bindings);

//     if(!query->exec()) {
//         return std::nullopt;
//     }

//     return query;
// }

bool Database::executeTrustedSqlFile(const QString &fileName) {
    // Unfortunately SqliteConnWrapper doesn't support executing multiple SQL
    // statements in one shot. Instead of listing each statement in a
    // C++ array, we provide a dirty parser for embedded text files instead.
    QFile sqlFile(fileName);
    if(sqlFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QString statements;
        while(!sqlFile.atEnd()) {
            QByteArray line = sqlFile.readLine();
            qsizetype commentPos = line.indexOf("--");
            if (commentPos >= 0) {
                line.truncate(commentPos);
            }
            statements += QString::fromUtf8(line).trimmed() + "\n";
        }
        // Will fail to handle cases where the semicolon is used within a statement.
        // If a semicolon is ever needed, the EOS character would need to be substituted.
        for(const QString &rawStatement : statements.split(';')) {
            QString statement = rawStatement.trimmed();
            if(statement.isEmpty()) {
                continue;
            }
            if(!this->dbConn.exec(statement.toStdString())) {
                return false;
            }
        }
        return true;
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
