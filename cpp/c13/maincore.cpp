#include "maincore.h"

#include <QRandomGenerator>
#include <QUrl>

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

bool MainCore::open(const MainCore::LaunchOptions &launchOptions) {
    if(this->database.open(launchOptions.dbDirPath, launchOptions.mainDbFileName, launchOptions.messagesDbFileName) != DbOpenResult::Success) {
        return false;
    }

    if(!this->settings.init(&this->database)) {
        return false;
    }

    // Initialize or repair default settings
    if(launchOptions.callsign.has_value() && launchOptions.callsign >= 0 && launchOptions.callsign <= 07777) {
        this->settings.upsert("dscrClient.callsign", *launchOptions.callsign);
    } else {
        this->settings.upsertOnAffinityMismatch("dscrClient.callsign", QRandomGenerator::global()->bounded(0, 07777 + 1));
    }
    if(launchOptions.url.has_value() && QUrl(*launchOptions.url).isValid()) {
        this->settings.upsert("dscrClient.url", *launchOptions.url);
    } else {
        this->settings.upsertOnAffinityMismatch("dscrClient.url", QString("wss://dscr-relay.dixonary.co.uk"));
    }
    this->settings.upsertOnAffinityMismatch("dscrClient.autoConnectOnStartup", 1);
    this->settings.upsertOnAffinityMismatch("dictionary.beforeUserDefaultMode", static_cast<qint64>(Spacing::Space));
    this->settings.upsertOnAffinityMismatch("dictionary.afterUserDefaultMode", static_cast<qint64>(Spacing::Newline));

    if(!this->dictionary.init(&this->database, &this->settings)) {
        return false;
    }

    if(!this->wsMessageLog.init(&this->database, &this->settings)) {
        return false;
    }

    if(!this->transmissionProcessor.init(&this->database, &this->settings)) {
        return false;
    }

    if(launchOptions.dictionaryImportPath.has_value()) {
        this->dictionary.importJsonDictionary(*launchOptions.dictionaryImportPath);
    }

    if(launchOptions.dictionaryExportPath.has_value()) {
        this->dictionary.exportJsonDictionary(*launchOptions.dictionaryExportPath);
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
