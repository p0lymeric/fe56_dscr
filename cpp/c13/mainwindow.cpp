#include "mainwindow.h"
#include "database/transmissionprocessor.h"
#include "models/messagecompleter.h"
#include "ui_mainwindow.h"
#include "database/dictionary.h"
#include "protocol/dscrgoodies.h"
#include "widgets/chatmessageuserdata.h"
#include "widgets/chatroomtab.h"

#include <algorithm>
#include <variant>
#include <QAbstractTextDocumentLayout>
#include <QCoreApplication>
#include <QClipboard>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QHash>
#include <QMenu>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QScrollBar>
#include <QTabWidget>
#include <QTextBlock>

MainWindow::MainWindow(MainCore *core, QWidget *parent) :
    QMainWindow(parent),
    ui(new Ui::MainWindow),
    core(core),
    serverConnectDialog(this)
{
    this->ui->setupUi(this);

    QObject::connect(this->ui->messageEditor, &QTextEdit::textChanged, this, &MainWindow::onMessageEditorTextChanged);
    QObject::connect(&this->core->transmissionProcessor, &TransmissionProcessor::callSignsChanged, this, &MainWindow::onDscrClientCallSignsChanged);

    // QObject::connect(&this->core->transmissionProcessor, &TransmissionProcessor::dscrTransmissionReceived, this, [this](const DscrTransmissionDbLinked &trns) {
    //     // TODO need to implement per-channel muting
    //     this->leitmotifPlayer.load(DscrCallsign::calcCanonicalLeitmotif(trns.msg.from));
    //     this->leitmotifPlayer.play();
    // });

    this->peerTableModel.init(&this->core->peerinomicon); // run before setting peersModel model
    this->peerModel.setSourceModel(&this->peerTableModel);
    this->peerModel.setSortRole(Qt::UserRole);
    this->peerModel.setFilterCaseSensitivity(Qt::CaseInsensitive);
    this->peerModel.sort(0, Qt::AscendingOrder);
    this->ui->peerList->setModel(&this->peerModel);
    this->ui->peerList->setSelectionBehavior(QAbstractItemView::SelectRows);
    this->ui->peerList->setSelectionMode(QAbstractItemView::SingleSelection);
    this->ui->peerList->setEditTriggers(QAbstractItemView::DoubleClicked);
    this->ui->peerList->verticalHeader()->hide();
    this->ui->peerList->horizontalHeader()->setStretchLastSection(true);

    QObject::connect(this->ui->dictionaryFilterEdit, &QLineEdit::textChanged, &this->dictionaryModel, &QSortFilterProxyModel::setFilterFixedString);
    this->dictionaryTableModel.init(&this->core->dictionary); // run before setting dictionaryTable model
    this->dictionaryModel.setSourceModel(&this->dictionaryTableModel);
    this->dictionaryModel.setFilterCaseSensitivity(Qt::CaseInsensitive);
    this->dictionaryModel.sort(0, Qt::DescendingOrder);
    this->ui->dictionaryTable->setModel(&this->dictionaryModel);
    this->ui->dictionaryTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    this->ui->dictionaryTable->setSelectionMode(QAbstractItemView::SingleSelection);
    this->ui->dictionaryTable->setEditTriggers(QAbstractItemView::DoubleClicked);
    this->ui->dictionaryTable->verticalHeader()->hide();
    this->ui->dictionaryTable->horizontalHeader()->setStretchLastSection(true);

    this->ui->inspector->viewport()->setMouseTracking(true);
    this->ui->inspector->viewport()->installEventFilter(this);

    this->ui->messageEditor->viewport()->setMouseTracking(true);
    this->ui->messageEditor->viewport()->installEventFilter(this);
    this->ui->messageEditor->installEventFilter(this);
    this->instantMouseoverToolTip.setWindowFlags(Qt::ToolTip);
    this->instantMouseoverToolTip.setAttribute(Qt::WA_TransparentForMouseEvents);
    this->instantGlorp.setWindowFlags(Qt::ToolTip);
    this->instantGlorp.setAttribute(Qt::WA_TransparentForMouseEvents);
    this->instantGlorp.setFixedSize(100, 100);

    // Show in dictionary or populate add box on clicking hyperlink
    QObject::connect(this->ui->addDictionaryButton, &QPushButton::clicked, this, [&](bool) {
        bool id_ok = false;
        qint64 id = this->ui->addDictionaryId->text().toLongLong(&id_ok);
        if(id_ok && id < 0) {
            this->core->dictionary.add(id);
            this->selectDictionaryEntry(id);
        }
    });

    QObject::connect(&this->core->dictionary, &Dictionary::dataChanged, this, [this](qsizetype /*flatIdxStart*/, qsizetype /*flatIdxEndIncl*/) {
        this->onMessageEditorTextChanged();
        for(int i = 0; i < this->ui->tabWidget->count(); i++) {
            if(auto *room = qobject_cast<ChatroomTab *>(this->ui->tabWidget->widget(i))) {
                this->ui->tabWidget->setTabText(i, room->getTabNameQTabWidgetEscaped());
            }
        }
        ChatroomTab *room = qobject_cast<ChatroomTab *>(this->ui->tabWidget->currentWidget());
        this->setWindowTitle(room != nullptr ? room->getTabNameQMainWindowEscaped() : "");
    });
    this->onMessageEditorTextChanged();

    QObject::connect(this->ui->dictionaryTable->selectionModel(), &QItemSelectionModel::currentRowChanged, this, [this](const QModelIndex &current, const QModelIndex &/*previous*/) {
        if(current.row() != -1) {
            this->ui->dictionaryLongEditor->load(this->core->dictionary.getDefinitionFlat(this->dictionaryModel.mapToSource(current).row()));
        } else {
            this->ui->dictionaryLongEditor->clear();
        }
    });

    this->ui->dictionaryLongEditor->init(&this->core->dictionary);

    QObject::connect(this->ui->tabWidget, &QTabWidget::currentChanged, this, [this](int index) {
        ChatroomTab *room = qobject_cast<ChatroomTab *>(this->ui->tabWidget->widget(index));
        this->setWindowTitle(room != nullptr ? room->getTabNameQMainWindowEscaped() : "");
    });

    // ChatroomTab instance allocations will become owned by the tab widget
    // this->ui->tabWidget->setTabsClosable(true);
    // QObject::connect(this->ui->tabWidget, &QTabWidget::tabCloseRequested, this, [this](int index) {
    //     QWidget *chatroomTab = ui->tabWidget->widget(index);
    //     this->ui->tabWidget->removeTab(index);
    //     chatroomTab->deleteLater();
    // });
    // NONE /enc
    this->createNewChatroomTab(EncKeySelect { true, false, false, 0 });
    // /all
    this->createNewChatroomTab(EncKeySelect { true, true, false, 0 });
    // /enc 7070
    // this->createNewChatroomTab(EncKeySelect { false, false, true, 7070 });

    this->ui->messageEditor->setContextMenuPolicy(Qt::CustomContextMenu);
    QObject::connect(this->ui->messageEditor, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        QMenu *menu = this->ui->messageEditor->createStandardContextMenu();
        menu->setAttribute(Qt::WA_DeleteOnClose);

        // Copy Signals, Copy Message Formatted, Copy Message Signals
#if QT_CONFIG(clipboard)

        // menu->addSeparator();

        // QAction *copySignals = menu->addAction("Copy Signals", &this->chatBrowser, [cmuSharedDatas]() {
        //     // TODO UNIMPLEMENTED need to retrieve the left and right symbol indices and then emit the string
        // });
        // copySignals->setShortcut(QKeySequence(Qt::ControlModifier | Qt::ShiftModifier | Qt::Key_C));
        // copySignals->setEnabled(!cmuSharedDatas.empty() && this->chatBrowser.textCursor().hasSelection());

        menu->addSeparator();

        // NOTE we don't insert implicit encryption keys here

        QAction *copyMessage = menu->addAction("Copy Message Formatted", this->ui->messageEditor, [this]() {
            // TODO should uninterpreted message fragments be space delimited and included?
            QGuiApplication::clipboard()->setText(this->core->dictionary.translateReformatter(this->signalsToSend));
        });
        // copyMessage->setShortcut(QKeySequence(Qt::ControlModifier | Qt::AltModifier | Qt::Key_C));
        copyMessage->setEnabled(this->signalsToSendValid && !this->signalsToSend.empty());

        QAction *copyMessageSignals = menu->addAction("Copy Message Signals", this->ui->messageEditor, [this]() {
            QString builder;
            bool firstSymbol = true;
            for(auto symbol : this->signalsToSend) {
                if(!firstSymbol) {
                    builder.append(" ");
                }
                builder.append(QString("|%1").arg(symbol));
                firstSymbol = false;
            }
            QGuiApplication::clipboard()->setText(builder);
        });
        // copyMessageSignals->setShortcut(QKeySequence(Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier | Qt::Key_C));
        copyMessageSignals->setEnabled(this->signalsToSendValid && !this->signalsToSend.empty());
#endif

        menu->popup(this->ui->messageEditor->mapToGlobal(pos));
    });
    // completer is deleted by the parent (this) automatically
    MessageCompleter *completer = new MessageCompleter(this);
    completer->setModel(&this->dictionaryTableModel);
    completer->setCompletionColumn(1);
    this->ui->messageEditor->setCompleter(completer);

    // this->serverConnectDialog.setAttribute(Qt::WA_StyledBackground);
    this->serverConnectDialog.setWindowFlag(Qt::Dialog);
    QObject::connect(this->ui->connectionPill, &QPushButton::clicked, this, [this](bool) {
        this->serverConnectDialog.adjustSize();
        this->serverConnectDialog.raise();
        this->serverConnectDialog.show();
    });

    // this->core->dscrClient.open(QUrl("ws://127.0.0.1:3101"), true);
    if(this->core->settings.getInt64("dscrClient.autoConnectOnStartup", 1)) {
        this->core->dscrClient.open(QUrl(this->core->settings.getQString("dscrClient.url", "wss://dscr-relay.dixonary.co.uk")), true);
    }
    this->core->dscrClient.register_(this->core->settings.getInt64("dscrClient.callsign", 01445), false);
}

MainWindow::~MainWindow() {
    delete ui;
}

bool MainWindow::eventFilterChatBrowser(QTextBrowser *browser, QEvent *event) {
    switch(event->type()) {
        case QEvent::MouseMove: {
            QMouseEvent *eventMouse = static_cast<QMouseEvent *>(event);
            QPointF documentPosition = eventMouse->pos() + QPointF(browser->horizontalScrollBar()->value(), browser->verticalScrollBar()->value());
            int mousedOverIdx = browser->document()->documentLayout()->hitTest(documentPosition, Qt::HitTestAccuracy::ExactHit);
            if(mousedOverIdx >= 0) {
                QTextCursor cur(browser->document());
                cur.setPosition(mousedOverIdx);
                // need an inclusive selection otherwise hit detection will be offset leftwards
                cur.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor);
                // qDebug() << cur.charFormat();
                if(cur.block().userData() == nullptr) {
                    break;
                }
                ChatMessageUserData *cmuData = static_cast<ChatMessageUserData *>(cur.block().userData());
                if(cmuData->kind == ChatMessageUserData::BlockKind::Header && cmuData->localData.header.seq.start < cur.positionInBlock() && cur.positionInBlock() <= cmuData->localData.header.seq.end) {
                    QString toolTip = cmuData->sharedData->trns.time.toString("yyyy-MM-dd HH:mm:ss t");
                    toolTip.append("\n#");
                    toolTip.append(QString::number(cmuData->sharedData->trns.msgId));
                    toolTip.append("\n");
                    toolTip.append(QString::number(cmuData->sharedData->trns.msg.symbols.size()));
                    // TODO plural
                    toolTip.append(" signals");
                    this->instantMouseoverToolTip.setText(toolTip);
                    this->instantMouseoverToolTip.adjustSize();
                    this->instantMouseoverToolTip.move(eventMouse->globalPosition().toPoint() + QPoint(15, 15));
                    this->instantMouseoverToolTip.show();
                } else if(cmuData->kind == ChatMessageUserData::BlockKind::Header && cmuData->localData.header.callsign.start < cur.positionInBlock() && cur.positionInBlock() <= cmuData->localData.header.callsign.end) {
                    QColor colour = DscrCallsign::calcCanonicalColour(cmuData->sharedData->trns.msg.from);
                    auto peer = this->core->peerinomicon.get(cmuData->sharedData->trns.msg.from);
                    this->instantMouseoverToolTip.setText(
                        QString("<span style='color: %1;'>%2%3</span>")
                            .arg(colour.name())
                            .arg(QString::number(cmuData->sharedData->trns.msg.from, 8).rightJustified(4, '0'))
                            .arg(peer.has_value() ? "<br>" + QString(peer->nickname).toHtmlEscaped() : "")
                    );
                    this->instantMouseoverToolTip.adjustSize();
                    this->instantMouseoverToolTip.move(eventMouse->globalPosition().toPoint() + QPoint(15, 15));
                    this->instantMouseoverToolTip.show();
                } else if(cmuData->kind == ChatMessageUserData::BlockKind::Header && cmuData->sharedData->trns.encKey.has_value() && cmuData->localData.header.room.start < cur.positionInBlock() && cur.positionInBlock() <= cmuData->localData.header.room.end) {
                    this->instantMouseoverToolTip.setText(QString::number(*cmuData->sharedData->trns.encKey));
                    this->instantMouseoverToolTip.adjustSize();
                    this->instantMouseoverToolTip.move(eventMouse->globalPosition().toPoint() + QPoint(15, 15));
                    this->instantMouseoverToolTip.show();
                } else if(cmuData->kind == ChatMessageUserData::BlockKind::Message) {
                    auto bisectCandidate = std::lower_bound(
                        cmuData->localData.message.idRanges->cbegin(),
                        cmuData->localData.message.idRanges->cend(),
                        cur.positionInBlock(),
                        [](const ChatMessageUserData::HitRangeWithId& hit, int position) -> bool {
                            return hit.range.end < position;
                        }
                    );
                    if(bisectCandidate != cmuData->localData.message.idRanges->cend() && bisectCandidate->range.start < cur.positionInBlock()) {
                        this->instantMouseoverToolTip.setText(QString::number(bisectCandidate->id));
                        this->instantMouseoverToolTip.adjustSize();
                        this->instantMouseoverToolTip.move(eventMouse->globalPosition().toPoint() + QPoint(15, 15));
                        this->instantMouseoverToolTip.show();
                    } else {
                        // FIXME this is slightly incorrect if the cursor were to cross between showing instantMouseoverToolTip and instantGlorp
                        // we would not hide the other in that case
                        this->instantMouseoverToolTip.hide();
                        browser->viewport()->unsetCursor();
                        this->instantGlorp.hide();
                    }
                } else if(cmuData->kind == ChatMessageUserData::BlockKind::Attachment && cmuData->localData.attachment.kind == ChatMessageUserData::AttachmentKind::OrbPlot) {
                    browser->viewport()->setCursor(Qt::PointingHandCursor);
                    this->instantGlorp.load53(std::get<DscrSpecialPlot>(cmuData->sharedData->trns.specSequences[cmuData->localData.attachment.idx].attachment));
                    // FIXME forces a redraw every mouseover, should probably perform a value-based dirty check in load53 and define updateIfDirty
                    this->instantGlorp.update();
                    this->instantGlorp.move(eventMouse->globalPosition().toPoint() + QPoint(15, 15));
                    this->instantGlorp.show();
                } else if(cmuData->kind == ChatMessageUserData::BlockKind::Attachment && cmuData->localData.attachment.kind == ChatMessageUserData::AttachmentKind::Music) {
                    browser->viewport()->setCursor(Qt::PointingHandCursor);
                } else {
                    // FIXME this is slightly incorrect if the cursor were to cross between showing instantMouseoverToolTip and instantGlorp
                    // we would not hide the other in that case
                    this->instantMouseoverToolTip.hide();
                    browser->viewport()->unsetCursor();
                    this->instantGlorp.hide();
                }
            } else {
                // TODO may be edge cases where we don't see a MouseMove but still want to close the tooltip
                this->instantMouseoverToolTip.hide();
                // TODO not all cases where this should be called are covered but the cursor appears to be unset reliably in reality
                browser->viewport()->unsetCursor();
                this->instantGlorp.hide();
            }
            break;
        }
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonDblClick: {
            QMouseEvent *eventMouse = static_cast<QMouseEvent *>(event);
            QPointF documentPosition = eventMouse->pos() + QPointF(browser->horizontalScrollBar()->value(), browser->verticalScrollBar()->value());
            int mousedOverIdx = browser->document()->documentLayout()->hitTest(documentPosition, Qt::HitTestAccuracy::ExactHit);
            if(mousedOverIdx >= 0) {
                QTextCursor cur(browser->document());
                cur.setPosition(mousedOverIdx);
                // need an inclusive selection otherwise hit detection will be offset leftwards
                cur.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor);
                // qDebug() << cur.charFormat();
                if(cur.block().userData() == nullptr) {
                    break;
                }
                ChatMessageUserData *cmuData = static_cast<ChatMessageUserData *>(cur.block().userData());
                auto mouseButton = eventMouse->button();
                auto modifiers = eventMouse->modifiers();
                if(mouseButton == Qt::LeftButton && cmuData->kind == ChatMessageUserData::BlockKind::Header && cmuData->localData.header.callsign.start < cur.positionInBlock() && cur.positionInBlock() <= cmuData->localData.header.callsign.end) {
                    this->myMusicPlayer.load(DscrCallsign::calcCanonicalLeitmotif(cmuData->sharedData->trns.msg.from));
                    this->myMusicPlayer.play();
                } else if(mouseButton == Qt::LeftButton && cmuData->kind == ChatMessageUserData::BlockKind::Header && cmuData->sharedData->trns.encKey.has_value() && cmuData->localData.header.room.start < cur.positionInBlock() && cur.positionInBlock() <= cmuData->localData.header.room.end) {
                    if(!this->selectDictionaryEntry(*cmuData->sharedData->trns.encKey)) {
                        this->ui->addDictionaryId->setText(QString::number(*cmuData->sharedData->trns.encKey));
                    }
                } else if((mouseButton == Qt::LeftButton || mouseButton == Qt::MiddleButton) && cmuData->kind == ChatMessageUserData::BlockKind::Message) {
                    auto bisectCandidate = std::lower_bound(
                        cmuData->localData.message.idRanges->cbegin(),
                        cmuData->localData.message.idRanges->cend(),
                        cur.positionInBlock(),
                        [](const ChatMessageUserData::HitRangeWithId& hit, int position) -> bool {
                            return hit.range.end < position;
                        }
                    );
                    if(bisectCandidate != cmuData->localData.message.idRanges->cend() && bisectCandidate->range.start < cur.positionInBlock()) {
                        if(mouseButton == Qt::MiddleButton || (mouseButton == Qt::LeftButton && modifiers & Qt::ControlModifier)) {
                            this->insertSymbolInMessageEditor(bisectCandidate->id);
                        } else if(mouseButton == Qt::LeftButton) {
                            if(!this->selectDictionaryEntry(bisectCandidate->id)) {
                                this->ui->addDictionaryId->setText(QString::number(bisectCandidate->id));
                            }
                        }
                    }
                } else if(mouseButton == Qt::LeftButton && cmuData->kind == ChatMessageUserData::BlockKind::Attachment && cmuData->localData.attachment.kind == ChatMessageUserData::AttachmentKind::OrbPlot) {
                    this->ui->glOrPViewer->load53(std::get<DscrSpecialPlot>(cmuData->sharedData->trns.specSequences[cmuData->localData.attachment.idx].attachment));
                    this->ui->glOrPViewer->update();
                } else if(mouseButton == Qt::LeftButton && cmuData->kind == ChatMessageUserData::BlockKind::Attachment && cmuData->localData.attachment.kind == ChatMessageUserData::AttachmentKind::Music) {
                    this->myMusicPlayer.load(std::get<DscrSpecialMusic>(cmuData->sharedData->trns.specSequences[cmuData->localData.attachment.idx].attachment));
                    this->myMusicPlayer.play();
                }
            }
            break;
        }
        case QEvent::Leave: {
            this->instantMouseoverToolTip.hide();
            break;
        }
        default:
            break;
    }
    return false;
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event) {
    // qDebug() << watched->objectName() << event->type();
    if(QTextBrowser *browser = qobject_cast<QTextBrowser *>(watched->parent())) {
        this->eventFilterChatBrowser(browser, event);
    } else if(watched == this->ui->messageEditor->viewport()) {
        switch(event->type()) {
            case QEvent::MouseMove: {
                QMouseEvent *eventMouse = static_cast<QMouseEvent *>(event);
                // qDebug() << eventMouse->pos();
                // qDebug() << this->ui->messageEditor->document()->documentLayout()->hitTest(eventMouse->pos(), Qt::HitTestAccuracy::ExactHit);
                QPointF documentPosition = eventMouse->pos() + QPointF(this->ui->messageEditor->horizontalScrollBar()->value(), this->ui->messageEditor->verticalScrollBar()->value());
                int mousedOverIdx = this->ui->messageEditor->document()->documentLayout()->hitTest(documentPosition, Qt::HitTestAccuracy::ExactHit);
                if(mousedOverIdx >= 0) {
                    QVariant idProp;
                    for(auto sel : this->ui->messageEditor->extraSelections()) {
                        if(mousedOverIdx >= sel.cursor.selectionStart() && mousedOverIdx < sel.cursor.selectionEnd()) {
                            idProp = sel.format.property(UserTextFormatProperty::SignalIdqint64);
                        }
                    }
                    if(idProp.isValid()) {
                        // qDebug() << idProp.toLongLong();
                        this->instantMouseoverToolTip.setText(QString::number(idProp.toLongLong()));
                        this->instantMouseoverToolTip.adjustSize();
                        this->instantMouseoverToolTip.move(eventMouse->globalPosition().toPoint() + QPoint(15, 15));
                        this->instantMouseoverToolTip.show();
                    } else {
                        this->instantMouseoverToolTip.hide();
                    }
                } else {
                    // TODO may be edge cases where we don't see a MouseMove but still want to close the tooltip
                    this->instantMouseoverToolTip.hide();
                }
                break;
            }
            case QEvent::MouseButtonPress:
            case QEvent::MouseButtonDblClick: {
                QMouseEvent *eventMouse = static_cast<QMouseEvent *>(event);
                QPointF documentPosition = eventMouse->pos() + QPointF(this->ui->messageEditor->horizontalScrollBar()->value(), this->ui->messageEditor->verticalScrollBar()->value());
                int mousedOverIdx = this->ui->messageEditor->document()->documentLayout()->hitTest(documentPosition, Qt::HitTestAccuracy::ExactHit);
                if(mousedOverIdx >= 0) {
                    QVariant idProp;
                    for(auto sel : this->ui->messageEditor->extraSelections()) {
                        if(mousedOverIdx >= sel.cursor.selectionStart() && mousedOverIdx < sel.cursor.selectionEnd()) {
                            idProp = sel.format.property(UserTextFormatProperty::SignalIdqint64);
                        }
                    }
                    if(idProp.isValid()) {
                        // qDebug() << idProp.toLongLong();
                        if(!this->selectDictionaryEntry(idProp.toLongLong())) {
                            this->ui->addDictionaryId->setText(QString::number(idProp.toLongLong()));
                        }
                        // this->dictionaryModel.
                    }
                }
                break;
            }
            case QEvent::Leave: {
                this->instantMouseoverToolTip.hide();
                break;
            }
            default:
                break;
        }
    } else if (watched == this->ui->messageEditor) {
        switch(event->type()) {
            case QEvent::KeyPress: {
                QKeyEvent *eventKey = static_cast<QKeyEvent *>(event);
                if((eventKey->key() == Qt::Key_Enter || eventKey->key() == Qt::Key_Return) && (eventKey->modifiers() & Qt::ControlModifier)) {
                    if(this->signalsToSendValid) {
                        if(this->signalsToSend.size() > 0) {
                            bool transmitBeforeClear = false;
                            bool clear = false;
                            bool alreadyEncrypted = false;
                            switch(this->signalsToSend[0]) {
                                case DscrSpecialEncrypted::Symbol::AddKey: {
                                    if(this->signalsToSend.size() == 2) {
                                        int index = this->findOrCreateChatroomTab(EncKeySelect { false, false, true, this->signalsToSend[1] });
                                        this->ui->tabWidget->setCurrentIndex(index);
                                        clear = true;
                                    }
                                    break;
                                }
                                case DscrSpecialEncrypted::Symbol::RemoveKey: {
                                    if(this->signalsToSend.size() == 2) {
                                        this->deleteChatroomTab(EncKeySelect { false, false, true, this->signalsToSend[1] });
                                        // this->ui->tabWidget->setCurrentIndex(noneEncIndex);
                                        clear = true;
                                    }
                                    break;
                                }
                                case DscrSpecialEncrypted::Symbol::EncryptedMessage: {
                                    if(this->signalsToSend.size() >= 3) {
                                        int index = this->findOrCreateChatroomTab(EncKeySelect { false, false, true, this->signalsToSend[1] });
                                        this->ui->tabWidget->setCurrentIndex(index);
                                        transmitBeforeClear = true;
                                        alreadyEncrypted = true;
                                    }
                                    break;
                                }
                                default: {
                                    transmitBeforeClear = true;
                                    break;
                                }
                            }
                            if(transmitBeforeClear) {
                                QVector<qint64> modifiedSignalsToSend = this->signalsToSend;
                                ChatroomTab *room = qobject_cast<ChatroomTab *>(this->ui->tabWidget->currentWidget());
                                if(!alreadyEncrypted && room != nullptr && room->getEncKeySelect().isSingleEncKeyRoom()) {
                                    modifiedSignalsToSend.prepend(room->getEncKeySelect().encKey);
                                    modifiedSignalsToSend.prepend(DscrSpecialEncrypted::Symbol::EncryptedMessage);
                                }
                                qDebug() << "Send" << modifiedSignalsToSend;
                                if(this->core->dscrClient.sendDscrTransmission(modifiedSignalsToSend)) {
                                    this->ui->messageEditor->clear();
                                    this->ui->signalViz->clear();
                                } else {
                                    qDebug() << "Send failed";
                                }
                            } else if(clear) {
                                this->ui->messageEditor->clear();
                                this->ui->signalViz->clear();
                            }
                        }
                    } else {
                        qDebug() << "signalsToSendValid is false";
                    }
                    // prevent Ctrl+Enter from generating a newline
                    return true;
                }
                break;
            }
            default:
                break;
        }
    }
    return false;
}

static QVector<qsizetype> makeUtf8ToUtf16Map(const QString &str) {
    QVector<qsizetype> map;
    qsizetype utf16Coord = 0;
    for(QChar qc : str) {
        char16_t u = qc.unicode();
        int utf8Len =
            u < 0x0080 ? 1 : // 1b codepoints (ASCII)
            u < 0x0800 ? 2 : // 2b codepoints
            u < 0xD800 ? 3 : // 3b codepoints, partially interrupted by surrogates
            u < 0xDC00 ? 4 : // high surrogates
            u < 0xE000 ? 0 : // low surrogates
            3; // u <= 0xFFFF, rest of 3b codepoints
        for(int i = 0; i < utf8Len; i++) {
            map.append(utf16Coord);
        }
        utf16Coord++;
    }
    // one past end to map utf8 length to utf16 length
    map.append(utf16Coord);
    return map;
}

void MainWindow::onMessageEditorTextChanged() {
    // QElapsedTimer stopwatch;
    // stopwatch.start();

    const QString text = ui->messageEditor->toPlainText();
    const QByteArray textUtf8 = text.toUtf8();
    QVector<qsizetype> utf8ToUtf16Map = makeUtf8ToUtf16Map(text);

    // TODO make configurable
    Fe56SymbolizerConfig config = { false, false };

    Fe56RSymbolized symbolized = fe56_mwis_symbolize(&config, this->core->dictionary.fe56Dictionary, reinterpret_cast<const uint8_t *>(textUtf8.constData()), textUtf8.size());
    Fe56RVec_SymbolizerToken &tokens = symbolized.tokens;
    Fe56RVec_SymbolizerTrace &traces = symbolized.traces;

    // qDebug() << "translate time" << stopwatch.durationElapsed();
    // stopwatch.start();

    this->signalsToSendValid = !symbolized.has_error;
    this->signalsToSend.clear();
    for(uintptr_t i = 0; i < tokens.size; i++) {
        auto token = tokens.ptr[i];
        signalsToSend.append(token.id);
    }

    if(this->signalsToSendValid) {
        this->messageEditorAttachments = DscrSpecialSequence::findAll(signalsToSend);
    } else {
        this->messageEditorAttachments.clear();
    }

    this->ui->inspector->clear();
    QTextCursor cur(ui->inspector->document());

    QTextCharFormat linkFormat;
    linkFormat.setForeground(QColor(247, 2, 167));
    linkFormat.setFontUnderline(true);

    auto metadata = std::make_shared<ChatMessageUserData::SharedData>(ChatMessageUserData::SharedData {
        DscrTransmissionDbLinked {
            QDateTime(),
            0,
            std::nullopt,
            DscrTransmission {
                0,
                std::nullopt,
                {},
            },
            this->messageEditorAttachments
        }
    });
    cur.insertBlock();
    // TODO count implicit encryption key
    cur.insertText(QString("%1 ").arg(this->signalsToSend.size()));
    cur.insertText(this->core->dictionary.translateSimple({ -42, -23 }).replace('\n', QChar::LineSeparator)); // SYMBOL COUNT
    QTextBlockFormat messageBlockFormat;
    for(qsizetype i = 0; i < this->messageEditorAttachments.size(); i++) {
        if(std::holds_alternative<DscrSpecialPlot>(this->messageEditorAttachments[i].attachment)) {
            cur.insertBlock(messageBlockFormat);
            ChatMessageUserData *attachmentCmuData = new ChatMessageUserData(metadata, ChatMessageUserData::BlockKind::Attachment);
            cur.block().setUserData(attachmentCmuData);
            attachmentCmuData->localData.attachment.kind = ChatMessageUserData::AttachmentKind::OrbPlot;
            attachmentCmuData->localData.attachment.idx = i;
            cur.insertText(this->core->dictionary.translateSimple({DscrSpecialPlot::Symbol::Plot, -163}).replace('\n', QChar::LineSeparator), linkFormat); // PLOT SEE
        } else if(std::holds_alternative<DscrSpecialMusic>(this->messageEditorAttachments[i].attachment)) {
            cur.insertBlock(messageBlockFormat);
            ChatMessageUserData *attachmentCmuData = new ChatMessageUserData(metadata, ChatMessageUserData::BlockKind::Attachment);
            cur.block().setUserData(attachmentCmuData);
            attachmentCmuData->localData.attachment.kind = ChatMessageUserData::AttachmentKind::Music;
            attachmentCmuData->localData.attachment.idx = i;
            cur.insertText(this->core->dictionary.translateSimple({DscrSpecialMusic::Symbol::Music, -332}).replace('\n', QChar::LineSeparator), linkFormat); // music hear
        }
    }

    QString signalVizText;
    QString quickCompilerText;

    QList<QTextEdit::ExtraSelection> selections;
    bool parity = false;
    for(uintptr_t i = 0; i < traces.size; i++) {
        const Fe56SymbolizerTrace &trace = traces.ptr[i];
        QTextCharFormat fmt;
        switch(trace.kind.tag) {
        case Token:
            fmt.setUnderlineStyle(QTextCharFormat::SingleUnderline);
            fmt.setUnderlineColor(parity ? QColor(0x00, 0x00, 0xff) : QColor(0xff, 0x00, 0xff));
            fmt.setProperty(UserTextFormatProperty::SignalIdqint64, static_cast<qint64>(trace.kind.token.id));
            parity ^= true;
            signalVizText += QString("|%1").arg(trace.kind.token.id);
            quickCompilerText += this->core->dictionary.translateSimple(trace.kind.token.id) + " ";
            break;
        case TokenBig:
            fmt.setUnderlineStyle(QTextCharFormat::SpellCheckUnderline);
            fmt.setUnderlineColor(QColor(0xff, 0x00, 0x00));
            signalVizText += "|~";
            quickCompilerText += text.sliced(utf8ToUtf16Map[trace.span.start], utf8ToUtf16Map[trace.span.end] - utf8ToUtf16Map[trace.span.start]) + " ";
            break;
        case TokenAmbiguousAlt:
            fmt.setUnderlineStyle(QTextCharFormat::WaveUnderline);
            fmt.setUnderlineColor(QColor(0xff, 0xff, 0x00));
            signalVizText += QString("|%1?%2").arg(trace.kind.token_ambiguous_alt.id).arg(trace.kind.token_ambiguous_alt.id_alt);
            quickCompilerText += text.sliced(utf8ToUtf16Map[trace.span.start], utf8ToUtf16Map[trace.span.end] - utf8ToUtf16Map[trace.span.start]) + " ";
            break;
        case TokenAmbiguous:
            fmt.setUnderlineStyle(QTextCharFormat::WaveUnderline);
            fmt.setUnderlineColor(QColor(0xff, 0xff, 0x00));
            signalVizText += QString("|%1?").arg(trace.kind.token_ambiguous.id);
            quickCompilerText += text.sliced(utf8ToUtf16Map[trace.span.start], utf8ToUtf16Map[trace.span.end] - utf8ToUtf16Map[trace.span.start]) + " ";
            break;
        case Unconsumed:
            fmt.setUnderlineStyle(QTextCharFormat::SpellCheckUnderline);
            fmt.setUnderlineColor(QColor(0xff, 0x00, 0x00));
            signalVizText += "|!";
            quickCompilerText += text.sliced(utf8ToUtf16Map[trace.span.start], utf8ToUtf16Map[trace.span.end] - utf8ToUtf16Map[trace.span.start]) + " ";
            break;
        case Whitespace:
            continue;
        }
        QTextEdit::ExtraSelection sel;
        sel.cursor = QTextCursor(ui->messageEditor->document());
        sel.cursor.setPosition(utf8ToUtf16Map[trace.span.start]);
        sel.cursor.setPosition(utf8ToUtf16Map[trace.span.end], QTextCursor::KeepAnchor);
        sel.format = fmt;
        selections.append(sel);
    }
    fe56_rsymbolized_free(symbolized);
    // FIXME the program globally starts to lag with several hundred cursors
    ui->messageEditor->setExtraSelections(selections);
    ui->signalViz->setText(signalVizText);
    ui->quickCompiler->setText(quickCompilerText);
    // qDebug() << "format time" << stopwatch.durationElapsed();
}

void MainWindow::onDscrClientCallSignsChanged(const QDateTime &time, const QVector<qint64> &callSigns) {
    Q_UNUSED(time)
    this->core->peerinomicon.clearOnline();
    for(qint64 callsign : callSigns) {
        this->core->peerinomicon.markOnline(callsign);
    }
}

bool MainWindow::selectDictionaryEntry(qint64 id) {
    this->ui->dictionaryFilterEdit->clear();
    auto s = this->ui->dictionaryTable->model()->match(this->ui->dictionaryTable->model()->index(0, 0), Qt::DisplayRole, id, 1, Qt::MatchExactly);
    if(!s.isEmpty()) {
        this->ui->dictionaryTable->selectionModel()->setCurrentIndex(s.first(), QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        this->ui->dictionaryTable->scrollTo(s.first(), QAbstractItemView::PositionAtCenter);
        return true;
    }
    return false;
}

bool MainWindow::insertSymbolInMessageEditor(qint64 id) {
    QTextCursor cur(this->ui->messageEditor->document());
    cur.movePosition(QTextCursor::End);
    cur.beginEditBlock();
    if(!cur.atBlockStart() && !cur.block().text().endsWith(" ")) {
        cur.insertText(" ");
    }
    // TODO this assumes the translator will emit |<id> and not @<id>_UNDEF
    // (which it is currently hardcoded to do for display)
    cur.insertText(this->core->dictionary.translateReformatter(id));
    cur.endEditBlock();
    // TODO return false if inserting would create ambiguity
    // TODO insert at cursor?
    return true;
}

int MainWindow::findOrCreateChatroomTab(EncKeySelect const &encKeySelect) {
    for(int i = 0; i < this->ui->tabWidget->count(); i++) {
        if(auto *room = qobject_cast<ChatroomTab *>(this->ui->tabWidget->widget(i))) {
            if(room->getEncKeySelect() == encKeySelect) {
                return i;
            }
        }
    }
    return this->createNewChatroomTab(encKeySelect);
}

int MainWindow::createNewChatroomTab(EncKeySelect const &encKeySelect) {
    ChatroomTab *chatroom = new ChatroomTab;
    chatroom->getChatBrowser()->viewport()->installEventFilter(this);
    chatroom->init(&this->core->transmissionProcessor, &this->core->dictionary, encKeySelect);
    return this->ui->tabWidget->addTab(chatroom, chatroom->getTabNameQTabWidgetEscaped());
}

void MainWindow::deleteChatroomTab(EncKeySelect const &encKeySelect) {
    for(int i = 0; i < this->ui->tabWidget->count(); i++) {
        if(auto *room = qobject_cast<ChatroomTab *>(this->ui->tabWidget->widget(i))) {
            if(room->getEncKeySelect() == encKeySelect) {
                this->ui->tabWidget->removeTab(i);
                room->deleteLater();
                break;
            }
        }
    }
}
