#pragma once

#include "database/dictionary.h"
#include "database/transmissionprocessor.h"
#include "protocol/dscrtypes.h"

#include <QObject>
#include <QDateTime>
#include <QSpan>

class ChatModel : public QObject {
    Q_OBJECT

public:
    explicit ChatModel(QObject *parent = nullptr);
    ~ChatModel();

    void init(TransmissionProcessor *pTp, Dictionary *pDictionary, const EncKeySelect &rEncKeySelect, qsizetype vLimit);

    void loadHistory();
    void loadHistory(qsizetype vLimit);

    QSpan<const DscrTransmissionDbLinked> getChatMessages() const;

public slots:
    void onTransmissionProcessorDscrTransmissionSent(const DscrTransmissionDbLinked &trns);
    void onTransmissionProcessorDscrTransmissionReceivedSentEcho(qint64 msgId);
    void onTransmissionProcessorDscrTransmissionReceived(const DscrTransmissionDbLinked &trns);
    void onDictionaryDataChanged(qsizetype flatIdxStart, qsizetype flatIdxEndIncl);

signals:
    void appendChatMessage(const DscrTransmissionDbLinked &trns);
    void removeChatMessage(qint64 msgId, bool scanForwardHint);
    void retranslateAll();

private:
    TransmissionProcessor *tp;
    Dictionary *dictionary;
    EncKeySelect encKeySelect;

    qsizetype limit;

    QVector<DscrTransmissionDbLinked> chatMessages;
};
