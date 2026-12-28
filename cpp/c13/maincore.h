#pragma once

#include "database/database.h"
#include "database/settings.h"
#include "database/dictionary.h"
#include "database/transmissionprocessor.h"
#include "database/wsmessagelog.h"
#include "network/dscrclient.h"

#include <optional>
#include <QObject>
#include <QString>

class MainCore : public QObject {
    Q_OBJECT
public:
    struct LaunchOptions {
        QString dbDirPath;
        QString mainDbFileName;
        QString messagesDbFileName;
        std::optional<QString> dictionaryImportPath;
        std::optional<QString> dictionaryExportPath;
        std::optional<qint64> callsign;
        std::optional<QString> url;
    };

    explicit MainCore(QObject *parent = nullptr);
    ~MainCore();

    bool open(const MainCore::LaunchOptions &launchOptions);
    bool isOpen() const;

    Database database;
    Settings settings;
    Dictionary dictionary;
    WsMessageLog wsMessageLog;
    TransmissionProcessor transmissionProcessor;
    DscrClient dscrClient;

signals:

private:
};
