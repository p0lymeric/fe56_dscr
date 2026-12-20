#include "models/chatmodel.h"

#include <algorithm>

ChatModel::ChatModel(QObject *parent) : QObject(parent) {
}

ChatModel::~ChatModel() {}

void ChatModel::init(TransmissionProcessor *pTp, Dictionary *pDictionary, const EncKeySelect &rEncKeySelect) {
    this->tp = pTp;
    this->dictionary = pDictionary;
    this->encKeySelect = rEncKeySelect;

    QObject::connect(this->tp, &TransmissionProcessor::dscrTransmissionSent, this, &ChatModel::onTransmissionProcessorDscrTransmissionSent);
    QObject::connect(this->tp, &TransmissionProcessor::dscrTransmissionReceivedSentEcho, this, &ChatModel::onTransmissionProcessorDscrTransmissionReceivedSentEcho);
    QObject::connect(this->tp, &TransmissionProcessor::dscrTransmissionReceived, this, &ChatModel::onTransmissionProcessorDscrTransmissionReceived);
    QObject::connect(this->dictionary, &Dictionary::dataChanged, this, &ChatModel::onDictionaryDataChanged);
}

void ChatModel::loadHistory(int limit) {
    this->chatMessages = tp->getDbTransmissions(this->encKeySelect, limit);
    emit this->retranslateAll();
}

QSpan<const DscrTransmissionDbLinked> ChatModel::getChatMessages() const {
    return this->chatMessages;
}

void ChatModel::onTransmissionProcessorDscrTransmissionSent(const DscrTransmissionDbLinked &trns) {
    if(
        (this->encKeySelect.showUnkeyed && !trns.encKey.has_value()) ||
        (this->encKeySelect.showAllKeyed && trns.encKey.has_value()) ||
        (this->encKeySelect.showKeyed && trns.encKey.has_value() && encKeySelect.encKey == *trns.encKey)
    ) {
        this->chatMessages.append(trns);
        emit this->appendChatMessage(trns);
    }
}

void ChatModel::onTransmissionProcessorDscrTransmissionReceivedSentEcho(qint64 msgId) {
    auto it = std::lower_bound(this->chatMessages.begin(), this->chatMessages.end(), msgId, [](const DscrTransmissionDbLinked &msg, qint64 id) {
        return msg.msgId < id;
    });
    if(it != this->chatMessages.end() && it->msgId == msgId) {
        this->chatMessages.erase(it);
        emit this->removeChatMessage(msgId);
    }
}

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
