#pragma once

#include "database/database.h"
#include "database/peerinomicon.h"
#include "database/settings.h"
#include "database/dictionary.h"
#include "database/transmissionprocessor.h"
#include "database/wsmessagelog.h"
#include "network/dscrclient.h"

#include <QObject>

class MainCore : public QObject {
    Q_OBJECT
public:
    explicit MainCore(QObject *parent = nullptr);
    ~MainCore();

    bool open(const QString &dbDirPath, const QString &mainDbFileName, const QString &messagesDbFileName);
    bool isOpen() const;

    Database database;
    Settings settings;
    Dictionary dictionary;
    Peerinomicon peerinomicon;
    WsMessageLog wsMessageLog;
    TransmissionProcessor transmissionProcessor;
    DscrClient dscrClient;

signals:

private:
};
