#pragma once

#include "protocol/dscrtypes.h"

#include <memory>
#include <optional>
#include <QDateTime>
#include <QTextFormat>
#include <QTextBlockUserData>

enum UserTextFormatProperty {
    MessageIdqint64 = QTextFormat::Property::UserProperty,
    TimeQDateTime,
    SignalIdqint64,
    Callsign,
    OrbPlot,
    Music,
};

class ChatMessageUserData : public QTextBlockUserData {
public:
    struct SharedData {
        QDateTime time;
        qint64 msgId;
        std::optional<qint64> encKey;
        qint64 from;
        QVector<DscrSpecialSequence> specSequences;
    };

    enum class BlockKind {
        Header,
        Attachment,
        Message
    };

    enum class AttachmentKind {
        OrbPlot,
        Music,
    };

    struct HitRange {
        qsizetype start;
        qsizetype end;
    };

    struct HitRangeWithId {
        HitRange range;
        qint64 id;
    };

    union BlockUnion {
        struct {
            ChatMessageUserData::HitRange seq;
            ChatMessageUserData::HitRange callsign;
            ChatMessageUserData::HitRange room;
        } header;
        struct {
            AttachmentKind kind;
            qsizetype idx;
        } attachment;
        struct {
            QVector<ChatMessageUserData::HitRangeWithId> *idRanges;
        } message;
    };

    ChatMessageUserData(std::shared_ptr<ChatMessageUserData::SharedData> pSharedData, BlockKind vKind) {
        this->sharedData = pSharedData;
        this->kind = vKind;
        if(this->kind == ChatMessageUserData::BlockKind::Message) {
            this->localData.message.idRanges = new QVector<ChatMessageUserData::HitRangeWithId>;
        }
    }

    ~ChatMessageUserData() {
        if(this->kind == ChatMessageUserData::BlockKind::Message) {
            delete this->localData.message.idRanges;
        }
    }

    std::shared_ptr<ChatMessageUserData::SharedData> sharedData;
    BlockKind kind;
    BlockUnion localData;
};
