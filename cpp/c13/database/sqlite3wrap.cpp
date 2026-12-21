#define _CRASH_APP_ON_DB_RUNTIME_ERROR

#include "database/sqlite3wrap.h"

#include <QDebug>
#ifdef _CRASH_APP_ON_DB_RUNTIME_ERROR
// #include <QApplication>
// #include <QMessageBox>
#endif

// Another sqlite3 C++ wrapper
//
// polymeric 2026

void SqliteStmtDeleter::operator()(sqlite3_stmt *p_stmt) const {
    sqlite3_finalize(p_stmt);
}

// std::variant visitor helper
template<class... Ts>
struct overloaded : Ts... { using Ts::operator()...; };
template<class... Ts>
overloaded(Ts...) -> overloaded<Ts...>;

SqliteConnWrapper::SqliteConnWrapper() {
}

SqliteConnWrapper::~SqliteConnWrapper() {
    // TODO this can fail
    this->close();
}

bool SqliteConnWrapper::open(std::string db_path) {
    if(!this->close()) {
        return false;
    }
    this->path = db_path;
    if(sqlite3_open_v2(db_path.c_str(), &this->conn, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr) != SQLITE_OK) {
        // sqlite3 can return a valid conn even if an error were to occur
        // it will write nullptr into ppDb iff it didn't return a valid conn
        // try closing the handle for the unsuccessful attempt
        if(sqlite3_close(this->conn) == SQLITE_OK) {
            qCritical() << "Unable to open sqlite3 database.";
            // zero the pointer and path only if closing was successful
            this->conn = nullptr;
            this->path.clear();
        } else {
            qCritical() << "Unable to open sqlite3 database. The failed connection's handle also refuses to close.";
            // don't let go of the pointer if we couldn't close it
            // probably an untraversable case
            this->conn_refused_to_close = true;
        }
        return false;
    }
    return true;
}

bool SqliteConnWrapper::close() {
    // it's OK to call close with a null pointer
    if(sqlite3_close(this->conn) != SQLITE_OK) {
        qCritical() << "Unable to close sqlite3 connection handle.";
        this->conn_refused_to_close = true;
        return false;
    }
    this->conn = nullptr;
    this->path.clear();
    this->conn_refused_to_close = false;
    return true;
}

bool SqliteConnWrapper::is_open() const {
    return this->conn != nullptr;
}

std::string_view SqliteConnWrapper::db_path() const {
    return this->path;
}

PreparedSqliteStmt SqliteConnWrapper::prepare(std::string_view query) {
    if(this->conn == nullptr) {
        return nullptr;
    }

    sqlite3_stmt *stmt = nullptr;
    // pzTail can be used to execute multiple statements, not applicable to preparing single statements
    if(sqlite3_prepare_v2(this->conn, query.data(), static_cast<int>(query.size()), &stmt, nullptr) != SQLITE_OK) {
#ifdef _CRASH_APP_ON_DB_RUNTIME_ERROR
        qFatal() << "A database error has occurred in a call to sqlite3_prepare_v2:" << sqlite3_errmsg(this->conn);
        // QMessageBox::critical(nullptr, "C13", "A database error has occurred in a call to sqlite3_prepare_v2.");
        // QCoreApplication::exit(1);
#endif
        // sqlite3_finalize tolerates nullptrs
        sqlite3_finalize(stmt);
        return nullptr;
    }

    return PreparedSqliteStmt(stmt);
}

bool SqliteConnWrapper::bind(PreparedSqliteStmt &stmt, const std::list<std::pair<std::string, SqliteBindingDT>> &bindings, bool copy) {
    if(this->conn == nullptr || stmt == nullptr) {
        return false;
    }

    sqlite3_stmt *p_stmt = stmt.get();

    for(const auto &[key, val] : bindings) {
        int parameter_idx = sqlite3_bind_parameter_index(p_stmt, key.c_str());
        int result = std::visit(overloaded {
            [p_stmt, parameter_idx](std::monostate) -> int {
                return sqlite3_bind_null(p_stmt, parameter_idx);
            },
            // [p_stmt, parameter_idx](int32_t i32) -> int {
            //     return sqlite3_bind_int(p_stmt, parameter_idx, i32);
            // },
            [p_stmt, parameter_idx](qint64 i64) -> int {
                return sqlite3_bind_int64(p_stmt, parameter_idx, i64);
            },
            [p_stmt, parameter_idx](double dbl) -> int {
                return sqlite3_bind_double(p_stmt, parameter_idx, dbl);
            },
            // [p_stmt, parameter_idx, copy](std::string_view str) -> int {
            //     // "If a non-negative fourth parameter is provided [...] then that parameter must be the byte offset where the NUL terminator would occur assuming the string were NUL terminated."
            //     // "If the third parameter to sqlite3_bind_text() or [...] is a NULL pointer then the fourth parameter is ignored and the end result is the same as sqlite3_bind_null()."
            //     const char *zData = str.data() == nullptr ? "" : str.data();
            //     if(copy) {
            //         return sqlite3_bind_text64(p_stmt, parameter_idx, zData, str.length(), SQLITE_TRANSIENT, SQLITE_UTF8);
            //     } else {
            //         return sqlite3_bind_text64(p_stmt, parameter_idx, zData, str.length(), SQLITE_STATIC, SQLITE_UTF8);
            //     }
            // },
            [p_stmt, parameter_idx, copy](QStringView qstr) -> int {
                // "If a non-negative fourth parameter is provided [...] then that parameter must be the byte offset where the NUL terminator would occur assuming the string were NUL terminated."
                // "If the third parameter to sqlite3_bind_text() or [...] is a NULL pointer then the fourth parameter is ignored and the end result is the same as sqlite3_bind_null()."
                const char *zData = qstr.data() == nullptr ? reinterpret_cast<const char *>(u"") : reinterpret_cast<const char *>(qstr.data());
                if(copy) {
                    return sqlite3_bind_text64(p_stmt, parameter_idx, zData, qstr.length() * sizeof(QChar), SQLITE_TRANSIENT, SQLITE_UTF16);
                } else {
                    return sqlite3_bind_text64(p_stmt, parameter_idx, zData, qstr.length() * sizeof(QChar), SQLITE_STATIC, SQLITE_UTF16);
                }
            },
            // [p_stmt, parameter_idx, copy](const std::vector<uint8_t> &vec) -> int {
            //     // "If the third parameter to [...] or sqlite3_bind_blob() is a NULL pointer then the fourth parameter is ignored and the end result is the same as sqlite3_bind_null()."
            //     if(vec.empty()) {
            //         return sqlite3_bind_zeroblob(p_stmt, parameter_idx, 0);
            //     }
            //     if(copy) {
            //         return sqlite3_bind_blob64(p_stmt, parameter_idx, vec.data(), vec.size(), SQLITE_TRANSIENT);
            //     } else {
            //         return sqlite3_bind_blob64(p_stmt, parameter_idx, vec.data(), vec.size(), SQLITE_STATIC);
            //     }
            // },
            [p_stmt, parameter_idx, copy](QByteArrayView vec) -> int {
                // "If the third parameter to [...] or sqlite3_bind_blob() is a NULL pointer then the fourth parameter is ignored and the end result is the same as sqlite3_bind_null()."
                if(vec.isEmpty()) {
                    return sqlite3_bind_zeroblob(p_stmt, parameter_idx, 0);
                }
                if(copy) {
                    return sqlite3_bind_blob64(p_stmt, parameter_idx, vec.data(), vec.size(), SQLITE_TRANSIENT);
                } else {
                    return sqlite3_bind_blob64(p_stmt, parameter_idx, vec.data(), vec.size(), SQLITE_STATIC);
                }
            },
        }, val);
        if(result != SQLITE_OK) {
#ifdef _CRASH_APP_ON_DB_RUNTIME_ERROR
            qFatal() << "A database error has occurred in a call to sqlite3_bind_*:" << sqlite3_errmsg(this->conn);
            // QMessageBox::critical(nullptr, "C13", "A database error has occurred in a call to sqlite3_bind_*.");
            // QCoreApplication::exit(1);
#endif
            sqlite3_reset(p_stmt);
            sqlite3_clear_bindings(p_stmt);
            return false;
        }
    }

    return true;
}

bool SqliteConnWrapper::exec(PreparedSqliteStmt &stmt, std::function<bool(sqlite3_stmt *stmt)> row_callback) {
    if(this->conn == nullptr || stmt == nullptr) {
        return false;
    }

    sqlite3_stmt *p_stmt = stmt.get();

    while(true) {
        int result = sqlite3_step(p_stmt);
        switch(result) {
            case SQLITE_ROW:
                if(row_callback && !row_callback(p_stmt)) {
                    sqlite3_reset(p_stmt);
                    sqlite3_clear_bindings(p_stmt);
                    return true;
                }
                continue;
            case SQLITE_DONE:
                sqlite3_reset(p_stmt);
                sqlite3_clear_bindings(p_stmt);
                return true;
            default:
#ifdef _CRASH_APP_ON_DB_RUNTIME_ERROR
                qFatal() << "A database error has occurred in a call to sqlite3_step:" << sqlite3_errmsg(this->conn);
                // QMessageBox::critical(nullptr, "C13", "A database error has occurred in a call to sqlite3_step.");
                // QCoreApplication::exit(1);
#endif
                sqlite3_reset(p_stmt);
                sqlite3_clear_bindings(p_stmt);
                return false;
        }
    }

    // unreachable
}

bool SqliteConnWrapper::exec(std::string_view query, std::function<bool(sqlite3_stmt *stmt)> row_callback) {
    if(this->conn == nullptr) {
        return false;
    }

    PreparedSqliteStmt stmt = this->prepare(query);
    return this->exec(stmt, row_callback);
}

bool SqliteConnWrapper::exec(PreparedSqliteStmt &stmt, const std::list<std::pair<std::string, SqliteBindingDT>> &bindings, std::function<bool(sqlite3_stmt *stmt)> row_callback) {
    if(this->conn == nullptr || stmt == nullptr) {
        return false;
    }

    if(!this->bind(stmt, bindings, false)) {
        return false;
    }
    return this->exec(stmt, row_callback);
}

bool SqliteConnWrapper::exec(std::string_view query, const std::list<std::pair<std::string, SqliteBindingDT>> &bindings, std::function<bool(sqlite3_stmt *stmt)> row_callback) {
    if(this->conn == nullptr) {
        return false;
    }

    PreparedSqliteStmt stmt = this->prepare(query);
    return this->exec(stmt, bindings, row_callback);
}

bool SqliteConnWrapper::exec_multiple(std::string_view queries) {
    if(this->conn == nullptr) {
        return false;
    }

    const char *queries_end = queries.data() + queries.size();

    const char *pzTail = queries.data();
    int bytes_remaining = static_cast<int>(queries.size());
    while(bytes_remaining > 0) {
        sqlite3_stmt *stmt = nullptr;
        if(sqlite3_prepare_v2(this->conn, pzTail, bytes_remaining, &stmt, &pzTail) != SQLITE_OK) {
#ifdef _CRASH_APP_ON_DB_RUNTIME_ERROR
            qFatal() << "A database error has occurred in a call to sqlite3_prepare_v2:" << sqlite3_errmsg(this->conn);
            // QMessageBox::critical(nullptr, "C13", "A database error has occurred in a call to sqlite3_prepare_v2.");
            // QCoreApplication::exit(1);
#endif
            sqlite3_finalize(stmt);
            return false;
        }
        if(stmt == nullptr) {
            break;
        }
        int result;
        while((result = sqlite3_step(stmt)) == SQLITE_ROW);
        if(result == SQLITE_DONE) {
            sqlite3_finalize(stmt);
        } else {
#ifdef _CRASH_APP_ON_DB_RUNTIME_ERROR
            qFatal() << "A database error has occurred in a call to sqlite3_step:" << sqlite3_errmsg(this->conn);
            // QMessageBox::critical(nullptr, "C13", "A database error has occurred in a call to sqlite3_step.");
            // QCoreApplication::exit(1);
#endif
            sqlite3_finalize(stmt);
            return false;
        }
        bytes_remaining = static_cast<int>(queries_end - pzTail);
    }
    return true;
}

SqliteConnWrapper::SqliteReturnDT SqliteConnWrapper::column_any(sqlite3_stmt *stmt, int col) {
    switch(sqlite3_column_type(stmt, col)) {
        case SQLITE_INTEGER:
            return sqlite3_column_int64(stmt, col);
        case SQLITE_FLOAT:
            return sqlite3_column_double(stmt, col);
        case SQLITE_TEXT:
            return SqliteConnWrapper::column_qstring(stmt, col);
        case SQLITE_BLOB:
            return SqliteConnWrapper::column_qbytearray(stmt, col);
        case SQLITE_NULL:
        default:
            return std::monostate();
    }
}

QString SqliteConnWrapper::column_qstring(sqlite3_stmt *stmt, int col) {
    const char16_t *p_text = static_cast<const char16_t *>(sqlite3_column_text16(stmt, col));
    return QString::fromUtf16(p_text, sqlite3_column_bytes16(stmt, col) / 2);
}

QByteArray SqliteConnWrapper::column_qbytearray(sqlite3_stmt *stmt, int col) {
    const char *p_bytes = static_cast<const char *>(sqlite3_column_blob(stmt, col));
    return QByteArray(p_bytes, sqlite3_column_bytes(stmt, col));
}
