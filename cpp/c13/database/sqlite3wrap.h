#pragma once

#include <functional>
#include <list>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <QByteArray>
#include <QByteArrayView>
#include <QString>
#include <QStringView>

#include "sqlite3.h"
#include "json_fwd.hpp"

// Another sqlite3 C++ wrapper
//
// polymeric 2026

struct SqliteStmtDeleter {
    void operator()(sqlite3_stmt *p_stmt) const;
};

using PreparedSqliteStmt = std::unique_ptr<sqlite3_stmt, SqliteStmtDeleter>;

class SqliteConnWrapper {
public:
    using SqliteBindingDT = std::variant<std::monostate, qint64, double, QStringView, QByteArrayView, std::reference_wrapper<const nlohmann::json>>;
    using SqliteReturnDT = std::variant<std::monostate, qint64, double, QString, QByteArray>;

    SqliteConnWrapper();
    ~SqliteConnWrapper();
    SqliteConnWrapper(const SqliteConnWrapper &other) = delete;
    SqliteConnWrapper &operator=(const SqliteConnWrapper &other) = delete;
    SqliteConnWrapper(SqliteConnWrapper &&other) = delete;
    SqliteConnWrapper &operator=(SqliteConnWrapper &&other) = delete;

    bool open(std::string db_path);
    bool close();
    bool is_open() const;
    std::string_view db_path() const;

    PreparedSqliteStmt prepare(std::string_view query);
    bool bind(PreparedSqliteStmt &stmt, const std::list<std::pair<std::string, SqliteBindingDT>> &bindings, bool copy);

    bool exec(PreparedSqliteStmt &stmt, std::function<bool(sqlite3_stmt *stmt)> row_callback = {});
    bool exec(std::string_view query, std::function<bool(sqlite3_stmt *stmt)> row_callback = {});
    bool exec(PreparedSqliteStmt &stmt, const std::list<std::pair<std::string, SqliteBindingDT>> &bindings, std::function<bool(sqlite3_stmt *stmt)> row_callback = {});
    bool exec(std::string_view query, const std::list<std::pair<std::string, SqliteBindingDT>> &bindings, std::function<bool(sqlite3_stmt *stmt)> row_callback = {});

    bool exec_multiple(std::string_view queries);

    static SqliteConnWrapper::SqliteReturnDT column_any(sqlite3_stmt *stmt, int col);
    static QString column_qstring(sqlite3_stmt *stmt, int col);
    static QByteArray column_qbytearray(sqlite3_stmt *stmt, int col);
    static nlohmann::json column_json(sqlite3_stmt *stmt, int col);

private:
    // the sqlite3 handle. if conn is NULL, there is no active connection.
    sqlite3 *conn = nullptr;
    // the database path associated with conn. if conn is NULL, this is empty.
    std::string path;
    // set if a previous close operation failed at closing conn
    // unset when conn is successfully closed
    bool conn_refused_to_close = false;
};
