#include "models/chatmodel.h"
#include "database/transmissionprocessor.h"

ChatModel::ChatModel(QObject *parent) : QObject(parent) {
}

ChatModel::~ChatModel() {}

void ChatModel::init(TransmissionProcessor *pTp, Dictionary *pDictionary, const EncKeySelect &rEncKeySelect) {
    this->tp = pTp;
    this->dictionary = pDictionary;
    this->encKeySelect = rEncKeySelect;

    QObject::connect(this->tp, &TransmissionProcessor::dscrTransmissionSent, this, &ChatModel::onTransmissionProcessorDscrTransmissionSent);
    // QObject::connect(this->tp, &TransmissionProcessor::recievedSentEcho, this, &ChatModel::onTransmissionProcessorDscrTransmissionRecievedSentEcho);
    QObject::connect(this->tp, &TransmissionProcessor::dscrTransmissionReceived, this, &ChatModel::onTransmissionProcessorDscrTransmissionReceived);
    QObject::connect(this->dictionary, &Dictionary::dataChanged, this, &ChatModel::onDictionaryDataChanged);

    this->chatMessages = tp->getDbTransmissions(encKeySelect, 128);
    emit this->retranslateAll();
}

QSpan<const DscrTransmissionDbLinked> ChatModel::getChatMessages() const {
    return this->chatMessages;
}

void ChatModel::onTransmissionProcessorDscrTransmissionSent(const DscrTransmissionDbLinked &trns) {
}

// void ChatModel::onTransmissionProcessorDscrTransmissionRecievedSentEcho(qint64 msgId) {}

void ChatModel::onTransmissionProcessorDscrTransmissionReceived(const DscrTransmissionDbLinked &trns) {
    if(
        (this->encKeySelect.showUnkeyed && !trns.encKey.has_value()) ||
        (this->encKeySelect.showAllKeyed && trns.encKey.has_value()) ||
        (this->encKeySelect.showKeyed && trns.encKey.has_value() && encKeySelect.encKey == *trns.encKey)
    ) {
        this->chatMessages.append(trns);
        emit this->appendChatMessage(trns);
    }
}

void ChatModel::onDictionaryDataChanged(qsizetype /*flatIdxStart*/, qsizetype /*flatIdxEndIncl*/) {
    emit this->retranslateAll();
}
