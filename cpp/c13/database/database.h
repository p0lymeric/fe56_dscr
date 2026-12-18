#pragma once

#include "database/sqlite3wrap.h"

#include <functional>
#include <QHash>
#include <QObject>

class Database : public QObject {
    Q_OBJECT

public:
    static const qint32 APPLICATION_ID = 0x0C13FE56;
    static const qint32 MAX_USER_VERSION = 3;

    explicit Database(QObject *parent = nullptr);
    ~Database() override;

    bool open(const QString &path);
    void close();
    bool isOpen() const;
    SqliteConnWrapper &getConn();

    bool scopedTransaction(const std::function<bool(Database &)> &fn);

    PreparedSqliteStmt prepareStatement(const QString &expression);
    // void bindStatement(PreparedSqliteStmt &prepStmt, const QHash<QString, QVariant> &bindings);
    // PreparedSqliteStmt oneshotStatement(const QString &expression, const QHash<QString, QVariant> &bindings);

signals:

private:
    bool executeTrustedSqlFile(const QString &fileName);
    bool migrate();

    SqliteConnWrapper dbConn;
};
