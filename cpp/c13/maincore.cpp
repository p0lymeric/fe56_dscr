#include "maincore.h"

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

    if(!this->dictionary.init(&this->database, &this->settings)) {
        return false;
    }

    if(!this->wsMessageLog.init(&this->database, &this->settings)) {
        return false;
    }

    if(!this->transmissionProcessor.init(&this->database, &this->settings)) {
        return false;
    }

    // BEGIN dscrClient compartment
    // FIXME "insertIfNotExistsOrTypeMalformed"
    // this->settings.upsert("dscrClient.callsign", 01444);
    // this->settings.upsert("dscrClient.url", "wss://dscr-relay.dixonary.co.uk");
    // END dscrClient compartment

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
