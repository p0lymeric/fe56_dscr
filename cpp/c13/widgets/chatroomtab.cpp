#include "widgets/chatroomtab.h"
#include "widgets/chatmessageuserdata.h"

#include <memory>
#include <QAbstractTextDocumentLayout>
#include <QClipboard>
#include <QCursor>
#include <QKeySequence>
#include <QMenu>
#include <QScrollBar>
#include <QString>
#include <QStringList>
#include <QTextBlock>
#include <QTextDocumentFragment>
#include <QTextFormat>
#include <QVariant>

ChatroomTab::ChatroomTab(QWidget *parent) :
    QWidget(parent),
    rootLayout(this),
    chatBrowser(this)
{
    this->rootLayout.addWidget(&this->chatBrowser);
    this->chatBrowser.viewport()->setMouseTracking(true);
    // this->chatBrowser.viewport()->installEventFilter(this);
}

ChatroomTab::~ChatroomTab() {
}

void ChatroomTab::init(TransmissionProcessor *pTp, Dictionary *pDictionary, const EncKeySelect &rEncKeySelect) {
    this->tp = pTp;
    this->dictionary = pDictionary;
    this->encKeySelect = rEncKeySelect;

    QObject::connect(&this->chatModel, &ChatModel::appendChatMessage, this, [this](const DscrTransmissionDbLinked &trns) {
        this->pushToChatBrowser(trns);
    });
    QObject::connect(&this->chatModel, &ChatModel::removeChatMessage, this, [this](qint64 msgId, bool scanForwardHint) {
        this->deleteFromChatBrowser(msgId, scanForwardHint);
    });

    QObject::connect(&this->chatModel, &ChatModel::retranslateAll, this, [this]() {
        QScrollBar *vBar = this->chatBrowser.verticalScrollBar();
        int vBarOldPosition = vBar->value();
        bool vBarOldAtBottom = vBarOldPosition == vBar->maximum();
        // QElapsedTimer stopwatch;
        // stopwatch.start();
        // NB: For some reason, surrounding the retranslation in an edit block breaks scrollbar repositioning
        // QTextCursor cur(this->chatBrowser.document());
        // cur.beginEditBlock();
        this->chatBrowser.clear();
        // qDebug() << "clear time" << stopwatch.durationElapsed();
        // stopwatch.start();
        for(auto &chatMsg : chatModel.getChatMessages()) {
            this->pushToChatBrowser(chatMsg);
        }
        // cur.endEditBlock();
        // qDebug() << "retranslate time" << stopwatch.durationElapsed();
        if(vBarOldAtBottom || vBarOldPosition > vBar->maximum()) {
            vBar->setValue(vBar->maximum());
        } else {
            vBar->setValue(vBarOldPosition);
        }
    });

    this->chatBrowser.setContextMenuPolicy(Qt::CustomContextMenu);
    QObject::connect(&this->chatBrowser, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        QMenu *menu = new QMenu(&this->chatBrowser);
        menu->setAttribute(Qt::WA_DeleteOnClose);

        // If there is a selection, retrieve the ChatMessageUserData instances under that selection
        // Otherwise, retrieve the ChatMessageUserData instance under the mouse cursor
        QVector<std::shared_ptr<ChatMessageUserData::SharedData>> cmuSharedDatas;
        if(QTextCursor browserCur = this->chatBrowser.textCursor(); browserCur.hasSelection()) {
            for(QTextBlock block = this->chatBrowser.document()->findBlock(browserCur.selectionStart()); block.isValid() && block.position() < browserCur.selectionEnd(); block = block.next()) {
                if(block.userData() != nullptr) {
                    ChatMessageUserData *cmuData = static_cast<ChatMessageUserData *>(block.userData());
                    if(cmuSharedDatas.isEmpty() || cmuSharedDatas.back() != cmuData->sharedData) {
                        cmuSharedDatas.push_back(cmuData->sharedData);
                    }
                }
            }
        } else {
            QPointF documentPosition = pos + QPointF(this->chatBrowser.horizontalScrollBar()->value(), this->chatBrowser.verticalScrollBar()->value());
            int mousedOverIdx = this->chatBrowser.document()->documentLayout()->hitTest(documentPosition, Qt::HitTestAccuracy::FuzzyHit);
            if(mousedOverIdx >= 0) {
                QTextCursor cur(this->chatBrowser.document());
                cur.setPosition(mousedOverIdx);
                if(cur.block().userData() != nullptr) {
                    ChatMessageUserData *cmuData = static_cast<ChatMessageUserData *>(cur.block().userData());
                    cmuSharedDatas.push_back(cmuData->sharedData);
                }
            }
        }

        // NB data passed to the following lambdas should be by value, by smart pointer,
        // or otherwise guaranteed to outlive the lambda as browser text can change while the menu is open

        // Copy, Copy Signals, Copy Message, Copy Message Signals, Select All
#if QT_CONFIG(clipboard)
        QString selectedText = this->chatBrowser.textCursor().selection().toPlainText();
        QAction *copy = menu->addAction("Copy", &this->chatBrowser, [selectedText]() {
            QGuiApplication::clipboard()->setText(selectedText);
        });
        copy->setShortcut(QKeySequence::Copy);
        copy->setEnabled(this->chatBrowser.textCursor().hasSelection());

        // QAction *copySignals = menu->addAction("Copy Signals", &this->chatBrowser, [cmuSharedDatas]() {
        //     // TODO UNIMPLEMENTED need to retrieve the left and right symbol indices and then emit the string
        // });
        // copySignals->setShortcut(QKeySequence(Qt::ControlModifier | Qt::ShiftModifier | Qt::Key_C));
        // copySignals->setEnabled(!cmuSharedDatas.empty() && this->chatBrowser.textCursor().hasSelection());

        menu->addSeparator();

        QAction *copyMessage = menu->addAction("Copy Message", &this->chatBrowser, [cmuSharedDatas, this]() {
            QStringList messages;
            for(auto &data : cmuSharedDatas) {
                QString builder;
                builder.append(data->trns.msg.sequenceNum.has_value() ? QString::number(*data->trns.msg.sequenceNum) : "???");
                builder.append("  ");
                builder.append(QString::number(data->trns.msg.from, 8));
                if(data->trns.encKey.has_value()) {
                    builder.append(" ");
                    builder.append(this->dictionary->translateSimple(*data->trns.encKey));
                }
                builder.append("\n");
                builder += this->dictionary->translateReformatter(data->trns.msg.symbols);
                messages.push_back(builder);
            }
            QGuiApplication::clipboard()->setText(messages.join("\n\n"));
        });
        // copyMessage->setShortcut(QKeySequence(Qt::ControlModifier | Qt::AltModifier | Qt::Key_C));
        copyMessage->setEnabled(!cmuSharedDatas.empty());

        QAction *copyMessageSignals = menu->addAction("Copy Message Signals", &this->chatBrowser, [cmuSharedDatas]() {
            QString builder;
            bool firstString = true;
            for(auto &data : cmuSharedDatas) {
                if(!firstString) {
                    builder.append("\n\n");
                }
                if(data->trns.msg.sequenceNum.has_value()) {
                    builder.append(QString("|%1 |-2 ").arg(*data->trns.msg.sequenceNum));
                }
                builder.append(QString("|%1 |-2 ").arg(QString::number(data->trns.msg.from, 8)));
                if(data->trns.encKey.has_value()) {
                    builder.append(QString("|%1 |-2 ").arg(*data->trns.encKey));
                }
                builder.append("|-2\n");
                bool firstSymbol = true;
                for(auto symbol : data->trns.msg.symbols) {
                    if(!firstSymbol) {
                        builder.append(" ");
                    }
                    builder.append(QString("|%1").arg(symbol));
                    firstSymbol = false;
                }
                firstString = false;
            }
            QGuiApplication::clipboard()->setText(builder);
        });
        // copyMessageSignals->setShortcut(QKeySequence(Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier | Qt::Key_C));
        copyMessageSignals->setEnabled(!cmuSharedDatas.empty());
#endif

        // menu->addSeparator();

        // QAction *selectAll = menu->addAction("Select All", &this->chatBrowser, &QTextEdit::selectAll);
        // selectAll->setShortcut(QKeySequence::SelectAll);

#if QT_CONFIG(clipboard)
        menu->addSeparator();

        QAction *copyMessageID = menu->addAction("Copy Message ID", &this->chatBrowser, [cmuSharedDatas]() {
            QStringList ids;
            for(auto &data : cmuSharedDatas) {
                ids.push_back(QString::number(data->trns.msgId));
            }
            QGuiApplication::clipboard()->setText(ids.join(", "));
        });
        copyMessageID->setEnabled(!cmuSharedDatas.empty());
#endif

        menu->popup(this->chatBrowser.viewport()->mapToGlobal(pos));
    });

    this->chatModel.init(pTp, pDictionary, rEncKeySelect, 512);
    this->chatModel.loadHistory();
}

QTextBrowser *ChatroomTab::getChatBrowser() {
    return &this->chatBrowser;
}

EncKeySelect const &ChatroomTab::getEncKeySelect() const {
    return this->encKeySelect;
}

QString ChatroomTab::getTabName() {
    // showUnkeyed showAllKeyed showKeyed
    //           0            0         0 (blank string, pathological)
    //           1            0         0 NONE /enc
    //           0            1         0 ALL /enc
    //           1            1         0 /all /enc
    //           0            0         1 word0
    //           1            0         1 NONE /enc , word0
    //           0            1         1 ALL /enc (redundant)
    //           1            1         1 /all /enc (redundant)
    if(this->encKeySelect.showAllKeyed) {
        if(this->encKeySelect.showUnkeyed) {
            // /all /enc
            return this->dictionary->translateSimple({ DscrSpecialEncrypted::Symbol::SkeletonKey, DscrSpecialEncrypted::Symbol::EncryptedMessage });
        } else {
            // ALL /enc
            return this->dictionary->translateSimple({ -110, DscrSpecialEncrypted::Symbol::EncryptedMessage });
        }
    } else {
        QStringList builder;
        if(this->encKeySelect.showUnkeyed) {
            // NONE /enc
            builder.append(this->dictionary->translateSimple({ -111, DscrSpecialEncrypted::Symbol::EncryptedMessage }));
        }
        if(this->encKeySelect.showKeyed) {
            // word0
            builder.append(this->dictionary->translateSimple(this->encKeySelect.encKey));
        }
        // " , "
        return builder.join(" " + this->dictionary->translateSimple(-3) + " ");
    }
}

QString ChatroomTab::getTabNameQTabWidgetEscaped() {
    // https://doc.qt.io/qt-6/qtabwidget.html
    // If the provided text contains an ampersand character ('&'), a shortcut is automatically created for it. [...] (to display an actual ampersand, use '&&').
    return this->getTabName().replace("&", "&&");
}

QString ChatroomTab::getTabNameQMainWindowEscaped() {
    // https://doc.qt.io/qt-6/qwidget.html
    return this->getTabName().replace("[*]", "[*][*]");
}

void ChatroomTab::pushToChatBrowser(const DscrTransmissionDbLinked &trns) {
    // If the vertical scroll bar is at the bottom, later update the scroll to follow the chat
    QScrollBar *vBar = this->chatBrowser.verticalScrollBar();
    int vBarOldPosition = vBar->value();
    bool vBarOldAtBottom = vBarOldPosition == vBar->maximum();

    // Compute the position of the margin, to align chat text and callsign
    // This method only works with monospaced fonts, and even so may be off by a few pixels
    int avgCharWidth = this->chatBrowser.fontMetrics().averageCharWidth();
    int sequenceWidth = avgCharWidth * (3 + 2);

    // Declare the header and message blocks
    QTextBlockFormat headerBlockFormat;
    headerBlockFormat.setTopMargin(6);
    headerBlockFormat.setBottomMargin(0);

    QTextBlockFormat messageBlockFormat;
    messageBlockFormat.setTopMargin(0);
    messageBlockFormat.setLeftMargin(sequenceWidth);

    // Declare individual text formats to style different parts of the message
    QTextCharFormat sequenceFormat;
    QBrush brush(QColor(41, 199, 227), Qt::SolidPattern);
    sequenceFormat.setForeground(brush);

    QTextCharFormat callsignFormat;
    QBrush brush2(QColor(196, 147, 0), Qt::SolidPattern);
    // QBrush brush2(DscrCallsign::calcCanonicalColour(trns.msg.from), Qt::SolidPattern);
    callsignFormat.setForeground(brush2);
    callsignFormat.setFontWeight(QFont::Bold);

    QTextCharFormat channelFormat;
    QBrush brush3(QColor(17, 124, 173), Qt::SolidPattern);
    channelFormat.setForeground(brush3);
    // channelFormat.setFontWeight(QFont::Medium);

    QTextCharFormat linkFormat;
    linkFormat.setForeground(QColor(247, 2, 167));
    linkFormat.setFontUnderline(true);

    QTextCharFormat messageFormat;
    QBrush brush4(QColor(202, 69, 209), Qt::SolidPattern);
    // QBrush brush4(DscrCallsign::calcCanonicalColour(trns.msg.from), Qt::SolidPattern);
    // messageFormat.setForeground(brush3);

    QTextCursor cur(this->chatBrowser.document());
    // Surround the whole edit in an edit block. This appears to eliminate a superlinear time penalty
    // that scales with the number of insertText calls in the block.
    cur.beginEditBlock();
    cur.movePosition(QTextCursor::End);

    auto metadata = std::make_shared<ChatMessageUserData::SharedData>(ChatMessageUserData::SharedData {
        trns,
    });

    cur.insertBlock(headerBlockFormat);
    ChatMessageUserData *headerCmuData = new ChatMessageUserData(metadata, ChatMessageUserData::BlockKind::Header);
    cur.block().setUserData(headerCmuData);
    headerCmuData->localData.header.seq.start = cur.positionInBlock();
    cur.insertText(trns.msg.sequenceNum.has_value() ? QString::number(*trns.msg.sequenceNum).rightJustified(3, '0') : "???", sequenceFormat);
    headerCmuData->localData.header.seq.end = cur.positionInBlock();
    cur.insertText("  ");
    headerCmuData->localData.header.callsign.start = cur.positionInBlock();
    cur.insertText(QString::number(trns.msg.from, 8).rightJustified(4, '0'), callsignFormat);
    headerCmuData->localData.header.callsign.end = cur.positionInBlock();
    if(trns.encKey.has_value() && (this->encKeySelect.showUnkeyed || this->encKeySelect.showAllKeyed)) {
        cur.insertText(" ");
        headerCmuData->localData.header.room.start = cur.positionInBlock();
        cur.insertText(this->dictionary->translateSimple(*trns.encKey).replace('\n', QChar::LineSeparator), channelFormat);
        headerCmuData->localData.header.room.end = cur.positionInBlock();
    } else {
        headerCmuData->localData.header.room.start = 0;
        headerCmuData->localData.header.room.end = 0;
    }

    for(qsizetype i = 0; i < trns.specSequences.size(); i++) {
        if(std::holds_alternative<DscrSpecialPlot>(trns.specSequences[i].attachment)) {
            cur.insertBlock(messageBlockFormat);
            ChatMessageUserData *attachmentCmuData = new ChatMessageUserData(metadata, ChatMessageUserData::BlockKind::Attachment);
            cur.block().setUserData(attachmentCmuData);
            attachmentCmuData->localData.attachment.kind = ChatMessageUserData::AttachmentKind::OrbPlot;
            attachmentCmuData->localData.attachment.idx = i;
            cur.insertText(this->dictionary->translateSimple({DscrSpecialPlot::Symbol::Plot, -163}).replace('\n', QChar::LineSeparator), linkFormat); // PLOT SEE
        } else if(std::holds_alternative<DscrSpecialMusic>(trns.specSequences[i].attachment)) {
            cur.insertBlock(messageBlockFormat);
            ChatMessageUserData *attachmentCmuData = new ChatMessageUserData(metadata, ChatMessageUserData::BlockKind::Attachment);
            cur.block().setUserData(attachmentCmuData);
            attachmentCmuData->localData.attachment.kind = ChatMessageUserData::AttachmentKind::Music;
            attachmentCmuData->localData.attachment.idx = i;
            cur.insertText(this->dictionary->translateSimple({DscrSpecialMusic::Symbol::Music, -332}).replace('\n', QChar::LineSeparator), linkFormat); // music hear
        }
    }

    cur.insertBlock(messageBlockFormat);
    ChatMessageUserData *messageCmuData = new ChatMessageUserData(metadata, ChatMessageUserData::BlockKind::Message);
    cur.block().setUserData(messageCmuData);
    // perhaps better to trim in all views because we display encKey in the header
    // bool trimLeadingEncKey = trns.encKey.has_value() && trns.msg.symbols.size() >= 2 && !(this->encKeySelect.showUnkeyed || this->encKeySelect.showAllKeyed);
    bool trimLeadingEncKey = trns.encKey.has_value() && trns.msg.symbols.size() >= 2;
    QSpan<const qint64> symbols = QSpan<const qint64>(trns.msg.symbols).subspan(trimLeadingEncKey ? 2 : 0);
    // TODO make configurable
    Fe56DesymbolizerConfig config = { true };
    Fe56RDesymbolized desym = fe56_reformatter_desymbolize(&config, this->dictionary->fe56Dictionary, reinterpret_cast<const int64_t *>(symbols.data()), symbols.size());
    QByteArrayView desymUtf8(desym.text.ptr, desym.text.size);
    for(uintptr_t i = 0; i < desym.traces.size; i++) {
        Fe56DesymbolizerTrace *trace = &desym.traces.ptr[i];
        switch(trace->kind.tag) {
            case Known: {
                int tokStart = cur.positionInBlock();
                cur.insertText(QString::fromUtf8(desymUtf8.sliced(trace->span.start, trace->span.end - trace->span.start)).replace('\n', QChar::LineSeparator), messageFormat);
                messageCmuData->localData.message.idRanges->append(ChatMessageUserData::HitRangeWithId {
                    {
                        tokStart,
                        cur.positionInBlock(),
                    },
                    trace->kind.known.id,
                });
                break;
            }
            case Unknown: {
                messageFormat.setForeground(QBrush(QColor(13, 184, 56), Qt::SolidPattern));
                messageFormat.setUnderlineStyle(QTextCharFormat::WaveUnderline);
                int tokStart = cur.positionInBlock();
                cur.insertText(QString::fromUtf8(desymUtf8.sliced(trace->span.start, trace->span.end - trace->span.start)).replace('\n', QChar::LineSeparator), messageFormat);
                messageCmuData->localData.message.idRanges->append(ChatMessageUserData::HitRangeWithId {
                    {
                        tokStart,
                        cur.positionInBlock(),
                    },
                    trace->kind.unknown.id,
                });
                messageFormat.clearForeground();
                messageFormat.setUnderlineStyle(QTextCharFormat::NoUnderline);
                break;
            }
            case WhitespaceOrEmptySep:
                // should work with empty strings
                cur.insertText(QString::fromUtf8(desymUtf8.sliced(trace->span.start, trace->span.end - trace->span.start)).replace('\n', QChar::LineSeparator), messageFormat);
                break;
        }
    }
    fe56_rdesymbolized_free(desym);
    cur.endEditBlock();

    if(vBarOldAtBottom) {
        vBar->setValue(vBar->maximum());
    }
}

void ChatroomTab::deleteFromChatBrowser(qint64 msgId, bool scanForwardHint) {
    bool foundMsgId = false;
    int startPos = -1;
    int endPos = -1;
    QTextBlock startBlock;
    QTextBlock endBlock;
    if(scanForwardHint) {
        for(auto block = this->chatBrowser.document()->firstBlock(); block.isValid(); block = block.next()) {
            if(block.userData() != nullptr) {
                ChatMessageUserData *cmuData = static_cast<ChatMessageUserData *>(block.userData());
                qint64 blockMsgId = cmuData->sharedData->trns.msgId;
                if(!foundMsgId && blockMsgId == msgId) {
                    foundMsgId = true;
                    startPos = block.position() - 1;
                    endPos = block.position() + block.length() - 1;
                    startBlock = block;
                    endBlock = block;
                } else if(foundMsgId && blockMsgId == msgId) {
                    endPos = block.position() + block.length() - 1;
                    endBlock = block;
                } else if(foundMsgId && blockMsgId != msgId) {
                    break;
                } else if(blockMsgId > msgId) {
                    break;
                }
            }
        }
    } else {
        for(auto block = this->chatBrowser.document()->lastBlock(); block.isValid(); block = block.previous()) {
            if(block.userData() != nullptr) {
                ChatMessageUserData *cmuData = static_cast<ChatMessageUserData *>(block.userData());
                qint64 blockMsgId = cmuData->sharedData->trns.msgId;
                if(!foundMsgId && blockMsgId == msgId) {
                    foundMsgId = true;
                    startPos = block.position() - 1;
                    endPos = block.position() + block.length() - 1;
                    startBlock = block;
                    endBlock = block;
                } else if(foundMsgId && blockMsgId == msgId) {
                    startPos = block.position() - 1;
                    startBlock = block;
                } else if(foundMsgId && blockMsgId != msgId) {
                    break;
                } else if(blockMsgId < msgId) {
                    break;
                }
            }
        }
    }
    if(!foundMsgId) {
        return;
    }

    QAbstractTextDocumentLayout *layout = this->chatBrowser.document()->documentLayout();
    // FIXME we could also be scrolled partially above the block to be deleted
    qreal deleteTop = layout->blockBoundingRect(startBlock).top();
    QTextBlock anchor = endBlock.next();
    qreal anchorPositionBefore = anchor.isValid() ? layout->blockBoundingRect(anchor).top() : 0;

    QScrollBar *vBar = this->chatBrowser.verticalScrollBar();
    int vBarOldPosition = vBar->value();
    bool vBarOldAtBottom = vBarOldPosition == vBar->maximum();

    QTextCursor cur(this->chatBrowser.document());
    cur.beginEditBlock();
    cur.setPosition(startPos);
    cur.setPosition(endPos, QTextCursor::KeepAnchor);
    cur.removeSelectedText();
    cur.endEditBlock();

    // Try to reposition the scroll bar to compensate for the deletion
    if(vBarOldAtBottom) {
        vBar->setValue(vBar->maximum());
    } else if(anchor.isValid() && deleteTop < vBarOldPosition) {
        vBar->setValue(vBarOldPosition - qRound(anchorPositionBefore - layout->blockBoundingRect(anchor).top()));
    }
}
