#include "maincore.h"

#include <QRandomGenerator>

MainCore::MainCore(QObject *parent) : QObject{parent} {
    QObject::connect(&this->dscrClient, &DscrClient::connected, &this->wsMessageLog, &WsMessageLog::onDscrClientConnected);
    QObject::connect(&this->dscrClient, &DscrClient::textMessageSent, &this->wsMessageLog, &WsMessageLog::onDscrClientTextMessageSent);
    QObject::connect(&this->dscrClient, &DscrClient::textMessageReceived, &this->wsMessageLog, &WsMessageLog::onDscrClientTextMessageReceived);

    QObject::connect(&this->wsMessageLog, &WsMessageLog::connected, &this->transmissionProcessor, &TransmissionProcessor::onWsMessageLogConnected);
    QObject::connect(&this->wsMessageLog, &WsMessageLog::dscrTransmissionSent, &this->transmissionProcessor, &TransmissionProcessor::onWsMessageLogDscrTransmissionSent);
    QObject::connect(&this->wsMessageLog, &WsMessageLog::dscrTransmissionReceived, &this->transmissionProcessor, &TransmissionProcessor::onWsMessageLogDscrTransmissionReceived);
}

MainCore::~MainCore() {
}

bool MainCore::open(const QString &dbDirPath, const QString &mainDbFileName, const QString &messagesDbFileName) {
    if(this->database.open(dbDirPath, mainDbFileName, messagesDbFileName) != DbOpenResult::Success) {
        return false;
    }

    if(!this->settings.init(&this->database)) {
        return false;
    }

    // Initialize or repair default settings
    this->settings.upsertOnAffinityMismatch("dscrClient.callsign", QRandomGenerator::global()->bounded(0, 07777 + 1));
    this->settings.upsertOnAffinityMismatch("dscrClient.url", QString("wss://dscr-relay.dixonary.co.uk"));
    this->settings.upsertOnAffinityMismatch("dscrClient.autoConnectOnStartup", 1);
    this->settings.upsertOnAffinityMismatch("dictionary.beforeUserDefaultMode", static_cast<qint64>(Spacing::Space));
    this->settings.upsertOnAffinityMismatch("dictionary.afterUserDefaultMode", static_cast<qint64>(Spacing::Newline));

    if(!this->dictionary.init(&this->database, &this->settings)) {
        return false;
    }

    if(!this->peerinomicon.init(&this->database, &this->settings)) {
        return false;
    }

    if(!this->wsMessageLog.init(&this->database, &this->settings)) {
        return false;
    }

    if(!this->transmissionProcessor.init(&this->database, &this->settings)) {
        return false;
    }

    // for(int i = 1; i <= 4; i++) {
    //     this->dictionary.importJsonDictionary(QString("C:\\Games\\TMDSDecomp\\save\\DICTIONARY-0 - backup%1.save").arg(i));
    // }
    // for(int i = 5; i <= 49; i++) {
    //     this->dictionary.importJsonDictionary(QString("C:\\Games\\TMDSDecomp\\save\\DICTIONARY-1 - backup%1.save").arg(i));
    // }
    // this->dictionary.importJsonDictionary(QString("C:\\Games\\TMDSDecomp\\save\\DICTIONARY-1.save"));
    // this->dictionary.importJsonDictionary(QString("C:\\Games\\TMDSDecomp\\save\\relay3544.txt"));

    // this->dictionary.exportJsonDictionary("dictionary_export.txt");

    return true;
}

bool MainCore::isOpen() const {
    return this->database.isOpen();
}
