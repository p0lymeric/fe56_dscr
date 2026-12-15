#include "mainwindow.h"
#include "ui_mainwindow.h"
#include "database/dictionary.h"
#include "protocol/dscrtypes.h"
#include "protocol/dscrgoodies.h"

#include <variant>
#include <QAbstractTextDocumentLayout>
#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QHash>
#include <QSqlQuery>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QScrollBar>
#include <QTextBlock>

enum UserTextFormatProperty {
    MessageIdqint64 = QTextFormat::Property::UserProperty,
    TimeQDateTime,
    SignalIdqint64,
    Callsign,
    OrbPlot,
    Music,
};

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

MainWindow::MainWindow(MainCore *core, QWidget *parent) :
    QMainWindow(parent),
    ui(new Ui::MainWindow),
    core(core)
{
    this->ui->setupUi(this);

    QObject::connect(this->ui->messageEditor, &QTextEdit::textChanged, this, &MainWindow::onMessageEditorTextChanged);
    QObject::connect(&this->core->transmissionProcessor, &TransmissionProcessor::callSignsChanged, this, &MainWindow::onDscrClientCallSignsChanged);

    QObject::connect(&this->chatModelUnenc, &ChatModel::appendChatMessage, this, [this](const DscrTransmissionDbLinked &trns) {
        // TODO need to implement per-channel muting
        // this->leitmotifPlayer.load(DscrCallsign::calcCanonicalLeitmotif(trns.msg.from));
        // this->leitmotifPlayer.play();
        this->pushToChatBrowser(trns, this->ui->chatBrowser);
    });
    QObject::connect(&this->chatModelAll, &ChatModel::appendChatMessage, this, [this](const DscrTransmissionDbLinked &trns) {
        this->pushToChatBrowser(trns, this->ui->chatBrowser2);
    });
    QObject::connect(&this->chatModelUnenc, &ChatModel::removeChatMessage, this, [this](qint64 msgId) {
        this->deleteFromChatBrowser(msgId, this->ui->chatBrowser);
    });
    QObject::connect(&this->chatModelAll, &ChatModel::removeChatMessage, this, [this](qint64 msgId) {
        this->deleteFromChatBrowser(msgId, this->ui->chatBrowser2);
    });

    this->ui->usersList->setModel(&this->usersModel);
    this->ui->usersList->setEditTriggers(QAbstractItemView::NoEditTriggers);

    QObject::connect(this->ui->dictionaryFilterEdit, &QLineEdit::textChanged, &this->dictionaryModel, &QSortFilterProxyModel::setFilterFixedString);
    this->dictionaryTableModel.init(&this->core->dictionary); // run before setting dictionaryTable model
    this->dictionaryModel.setSourceModel(&this->dictionaryTableModel);
    this->dictionaryModel.setFilterCaseSensitivity(Qt::CaseInsensitive);
    this->ui->dictionaryTable->setModel(&this->dictionaryModel);
    this->ui->dictionaryTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    this->ui->dictionaryTable->setSelectionMode(QAbstractItemView::SingleSelection);
    this->ui->dictionaryTable->setEditTriggers(QAbstractItemView::DoubleClicked);
    this->ui->dictionaryTable->verticalHeader()->hide();
    this->ui->dictionaryTable->horizontalHeader()->setStretchLastSection(true);

    // TODO per chat browser instance
    this->ui->chatBrowser->viewport()->setMouseTracking(true);
    this->ui->chatBrowser->viewport()->installEventFilter(this);
    this->ui->chatBrowser2->viewport()->setMouseTracking(true);
    this->ui->chatBrowser2->viewport()->installEventFilter(this);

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

    auto lambdaRetranslate = [&](ChatModel &chatModel, QTextBrowser *browser) {
        emit this->onMessageEditorTextChanged();
        QScrollBar *vBar = browser->verticalScrollBar();
        int vBarOldPosition = vBar->value();
        bool vBarOldAtBottom = vBarOldPosition == vBar->maximum();
        // QElapsedTimer stopwatch;
        // stopwatch.start();
        // NB: For some reason, surrounding the retranslation in an edit block breaks scrollbar repositioning
        // QTextCursor cur(browser->document());
        // cur.beginEditBlock();
        browser->clear();
        // qDebug() << "clear time" << stopwatch.durationElapsed();
        // stopwatch.start();
        for(auto &chatMsg : chatModel.getChatMessages()) {
            this->pushToChatBrowser(chatMsg, browser);
        }
        // cur.endEditBlock();
        // qDebug() << "retranslate time" << stopwatch.durationElapsed();
        if(vBarOldAtBottom || vBarOldPosition > vBar->maximum()) {
            vBar->setValue(vBar->maximum());
        } else {
            vBar->setValue(vBarOldPosition);
        }
    };

    QObject::connect(&this->chatModelUnenc, &ChatModel::retranslateAll, this, [=]() {
        lambdaRetranslate(this->chatModelUnenc, this->ui->chatBrowser);
    });
    QObject::connect(&this->chatModelAll, &ChatModel::retranslateAll, this, [=]() {
        lambdaRetranslate(this->chatModelAll, this->ui->chatBrowser2);
    });
    // temp to force a retranslate
    // QObject::connect(this->ui->connectionPill, &QPushButton::clicked, this, [=](bool) {
    //     lambdaRetranslate(this->ui->chatBrowser);
    //     lambdaRetranslate(this->ui->chatBrowser2);
    // });

    QObject::connect(this->ui->dictionaryTable->selectionModel(), &QItemSelectionModel::currentRowChanged, this, [this](const QModelIndex &current, const QModelIndex &/*previous*/) {
        if(current.row() != -1) {
            this->ui->dictionaryLongEditor->load(this->core->dictionary.getDefinitionFlat(this->dictionaryModel.mapToSource(current).row()));
        } else {
            this->ui->dictionaryLongEditor->clear();
        }
    });

    QObject::connect(this->ui->dictionaryLongEditor, &DictionaryLongEditor::saveButtonClicked, this, [this](qint64 origSignal, const Definition &def) {
        this->core->dictionary.reannotate(origSignal, def.desc, static_cast<int>(def.formatBefore), static_cast<int>(def.formatAfter), def.breakOnDouble);
        if(def.word != "") {
            this->core->dictionary.rename(origSignal, def.word);
        }
        if(origSignal != def.signal) {
            this->core->dictionary.relink(origSignal, def.signal);
        }
        if(auto defNew = this->core->dictionary.getDefinition(def.signal); defNew.has_value()) {
            this->ui->dictionaryLongEditor->load(*defNew);
        }
    });

    this->chatModelUnenc.init(&this->core->transmissionProcessor, &this->core->dictionary, EncKeySelect { true, false, false, 0 });
    this->chatModelAll.init(&this->core->transmissionProcessor, &this->core->dictionary, EncKeySelect { true, true, false, 0 });

    this->core->dscrClient.register_(this->core->settings.get("dscrClient.callsign", 01445).toLongLong(), false);
    this->core->dscrClient.open(QUrl(this->core->settings.get("dscrClient.url", "wss://dscr-relay.dixonary.co.uk").toString()), true);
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
                QTextCharFormat format = cur.charFormat();
                QTextBlockFormat bFormat = cur.blockFormat();
                QVariant msgIdProp = bFormat.property(UserTextFormatProperty::MessageIdqint64);
                QVariant timeProp = format.property(UserTextFormatProperty::TimeQDateTime);
                QVariant callsignProp = format.property(UserTextFormatProperty::Callsign);
                QVariant idProp = format.property(UserTextFormatProperty::SignalIdqint64);
                QVariant plotProp = format.property(UserTextFormatProperty::OrbPlot);
                QVariant musicProp = format.property(UserTextFormatProperty::Music);
                if(timeProp.isValid()) {
                    // qDebug() << timeProp.toDateTime();
                    QString toolTip = timeProp.toDateTime().toString("yyyy-MM-dd HH:mm:ss t");
                    if(msgIdProp.isValid()) {
                        toolTip.append("\n#");
                        toolTip.append(QString::number(msgIdProp.toLongLong()));
                    }
                    this->instantMouseoverToolTip.setText(toolTip);
                    this->instantMouseoverToolTip.adjustSize();
                    this->instantMouseoverToolTip.move(eventMouse->globalPosition().toPoint() + QPoint(15, 15));
                    this->instantMouseoverToolTip.show();
                } else if(callsignProp.isValid()) {
                    QColor colour = DscrCallsign::calcCanonicalColour(callsignProp.toLongLong());
                    this->instantMouseoverToolTip.setText(QString("<span style='color: %1;'>%2</span>").arg(colour.name()).arg(QString::number(callsignProp.toLongLong(), 8).rightJustified(4, '0')));
                    this->instantMouseoverToolTip.adjustSize();
                    this->instantMouseoverToolTip.move(eventMouse->globalPosition().toPoint() + QPoint(15, 15));
                    this->instantMouseoverToolTip.show();
                } else if(idProp.isValid()) {
                    // qDebug() << idProp.toLongLong();
                    this->instantMouseoverToolTip.setText(QString::number(idProp.toLongLong()));
                    this->instantMouseoverToolTip.adjustSize();
                    this->instantMouseoverToolTip.move(eventMouse->globalPosition().toPoint() + QPoint(15, 15));
                    this->instantMouseoverToolTip.show();
                } else if(plotProp.isValid()) {
                    browser->viewport()->setCursor(Qt::PointingHandCursor);
                    this->instantGlorp.load53(plotProp.value<DscrSpecialPlot>());
                    // FIXME forces a redraw every mouseover, should probably perform a value-based dirty check in load53 and define updateIfDirty
                    this->instantGlorp.update();
                    this->instantGlorp.move(eventMouse->globalPosition().toPoint() + QPoint(15, 15));
                    this->instantGlorp.show();
                } else if(musicProp.isValid()) {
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
        case QEvent::MouseButtonPress: {
            QMouseEvent *eventMouse = static_cast<QMouseEvent *>(event);
            QPointF documentPosition = eventMouse->pos() + QPointF(browser->horizontalScrollBar()->value(), browser->verticalScrollBar()->value());
            int mousedOverIdx = browser->document()->documentLayout()->hitTest(documentPosition, Qt::HitTestAccuracy::ExactHit);
            if(mousedOverIdx >= 0 && eventMouse->button() == Qt::LeftButton) {
                QTextCursor cur(browser->document());
                cur.setPosition(mousedOverIdx);
                // need an inclusive selection otherwise hit detection will be offset leftwards
                cur.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor);
                // qDebug() << cur.charFormat();
                QTextCharFormat format = cur.charFormat();
                QVariant callsignProp = format.property(UserTextFormatProperty::Callsign);
                QVariant idProp = format.property(UserTextFormatProperty::SignalIdqint64);
                QVariant plotProp = format.property(UserTextFormatProperty::OrbPlot);
                QVariant musicProp = format.property(UserTextFormatProperty::Music);
                if(callsignProp.isValid()) {
                    this->myMusicPlayer.load(DscrCallsign::calcCanonicalLeitmotif(callsignProp.toLongLong()));
                    this->myMusicPlayer.play();
                } else if(idProp.isValid()) {
                    if(!this->selectDictionaryEntry(idProp.toLongLong())) {
                        this->ui->addDictionaryId->setText(QString::number(idProp.toLongLong()));
                    }
                } else if(plotProp.isValid()) {
                    this->ui->glOrPViewer->load53(plotProp.value<DscrSpecialPlot>());
                    this->ui->glOrPViewer->update();
                } else if(musicProp.isValid()) {
                    this->myMusicPlayer.load(musicProp.value<DscrSpecialMusic>());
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
    if(watched == this->ui->chatBrowser->viewport()) {
        this->eventFilterChatBrowser(this->ui->chatBrowser, event);
    } else if(watched == this->ui->chatBrowser2->viewport()) {
        this->eventFilterChatBrowser(this->ui->chatBrowser2, event);
    } else if(watched == this->ui->inspector->viewport()) {
        this->eventFilterChatBrowser(this->ui->inspector, event);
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
            case QEvent::MouseButtonPress: {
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
                    if(this->canSend) {
                        qDebug() << "Send" << this->signalsToSend;
                        if(this->core->dscrClient.sendDscrTransmission(this->signalsToSend)) {
                            this->ui->messageEditor->clear();
                            this->ui->signalViz->clear();
                        } else {
                            qDebug() << "Send failed";
                        }
                    } else {
                        qDebug() << "canSend is false";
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
    Fe56SymbolizerConfig config = { false };

    Fe56RSymbolized symbolized = fe56_mwis_symbolize(&config, this->core->dictionary.fe56Dictionary, reinterpret_cast<const uint8_t *>(textUtf8.constData()), textUtf8.size());
    Fe56RVec_SymbolizerToken &tokens = symbolized.tokens;
    Fe56RVec_SymbolizerTrace &traces = symbolized.traces;

    // qDebug() << "translate time" << stopwatch.durationElapsed();
    // stopwatch.start();

    this->canSend = symbolized.tokens.size > 0 && !symbolized.has_error;
    this->signalsToSend.clear();
    for(uintptr_t i = 0; i < tokens.size; i++) {
        auto token = tokens.ptr[i];
        signalsToSend.append(token.id);
    }

    if(this->canSend) {
        this->messageEditorAttachments = DscrSpecialSequence::findAll(signalsToSend);
    } else {
        this->messageEditorAttachments.clear();
    }
    this->ui->inspector->clear();
    QTextCursor cur(ui->inspector->document());
    QTextBlockFormat messageBlockFormat;
    for(qsizetype i = 0; i < this->messageEditorAttachments.size(); i++) {
        if(std::holds_alternative<DscrSpecialPlot>(this->messageEditorAttachments[i].attachment)) {
            QTextCharFormat linkFormat;
            linkFormat.setProperty(UserTextFormatProperty::OrbPlot, QVariant::fromValue(std::get<DscrSpecialPlot>(this->messageEditorAttachments[i].attachment)));

            linkFormat.setForeground(QColor(247, 2, 167));
            linkFormat.setFontUnderline(true);

            cur.insertBlock(messageBlockFormat);
            cur.insertText(this->core->dictionary.translateSimple({-53, -163}), linkFormat); // PLOT SEE
        } else if(std::holds_alternative<DscrSpecialMusic>(this->messageEditorAttachments[i].attachment)) {
            QTextCharFormat linkFormat;
            linkFormat.setProperty(UserTextFormatProperty::Music, QVariant::fromValue(std::get<DscrSpecialMusic>(this->messageEditorAttachments[i].attachment)));

            linkFormat.setForeground(QColor(247, 2, 167));
            linkFormat.setFontUnderline(true);

            cur.insertBlock(messageBlockFormat);
            cur.insertText(this->core->dictionary.translateSimple({-577, -332}), linkFormat); // music hear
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
            fmt.setProperty(UserTextFormatProperty::SignalIdqint64, trace.kind.token.id);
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

void MainWindow::pushToChatBrowser(const DscrTransmissionDbLinked &trns, QTextBrowser *browser) {
    // If the vertical scroll bar is at the bottom, later update the scroll to follow the chat
    QScrollBar *vBar = browser->verticalScrollBar();
    int vBarOldPosition = vBar->value();
    bool vBarOldAtBottom = vBarOldPosition == vBar->maximum();

    // Compute the position of the margin, to align chat text and callsign
    // This method only works with monospaced fonts, and even so may be off by a few pixels
    int avgCharWidth = browser->fontMetrics().averageCharWidth();
    int sequenceWidth = avgCharWidth * (3 + 2);

    // Declare the header and message blocks
    QTextBlockFormat headerBlockFormat;
    headerBlockFormat.setTopMargin(6);
    headerBlockFormat.setBottomMargin(0);
    headerBlockFormat.setProperty(UserTextFormatProperty::MessageIdqint64, trns.msgId);

    QTextBlockFormat messageBlockFormat;
    messageBlockFormat.setTopMargin(0);
    messageBlockFormat.setLeftMargin(sequenceWidth);
    messageBlockFormat.setProperty(UserTextFormatProperty::MessageIdqint64, trns.msgId);

    // Declare individual text formats to style different parts of the message
    QTextCharFormat sequenceFormat;
    QBrush brush(QColor(41, 199, 227), Qt::SolidPattern);
    sequenceFormat.setForeground(brush);
    sequenceFormat.setProperty(UserTextFormatProperty::TimeQDateTime, trns.time.toLocalTime());

    QTextCharFormat callsignFormat;
    QBrush brush2(QColor(196, 147, 0), Qt::SolidPattern);
    // QBrush brush2(DscrCallsign::calcCanonicalColour(trns.msg.from), Qt::SolidPattern);
    callsignFormat.setForeground(brush2);
    callsignFormat.setFontWeight(QFont::Bold);
    callsignFormat.setProperty(UserTextFormatProperty::Callsign, trns.msg.from);

    QTextCharFormat messageFormat;
    QBrush brush3(QColor(202, 69, 209), Qt::SolidPattern);
    // QBrush brush3(DscrCallsign::calcCanonicalColour(trns.msg.from), Qt::SolidPattern);
    // messageFormat.setForeground(brush3);

    QTextCursor cur(browser->document());
    // Surround the whole edit in an edit block. This appears to eliminate a superlinear time penalty
    // that scales with the number of insertText calls in the block.
    cur.beginEditBlock();
    cur.movePosition(QTextCursor::End);

    cur.insertBlock(headerBlockFormat);
    cur.insertText(trns.msg.sequenceNum.has_value() ? QString::number(*trns.msg.sequenceNum).rightJustified(3, '0') : "???", sequenceFormat);
    cur.insertText("  ");
    cur.insertText(QString::number(trns.msg.from, 8).rightJustified(4, '0'), callsignFormat);

    for(qsizetype i = 0; i < trns.specSequences.size(); i++) {
        if(std::holds_alternative<DscrSpecialPlot>(trns.specSequences[i].attachment)) {
            QTextCharFormat linkFormat;
            linkFormat.setProperty(UserTextFormatProperty::OrbPlot, QVariant::fromValue(std::get<DscrSpecialPlot>(trns.specSequences[i].attachment)));

            linkFormat.setForeground(QColor(247, 2, 167));
            linkFormat.setFontUnderline(true);

            cur.insertBlock(messageBlockFormat);
            cur.insertText(this->core->dictionary.translateSimple({-53, -163}), linkFormat); // PLOT SEE
        } else if(std::holds_alternative<DscrSpecialMusic>(trns.specSequences[i].attachment)) {
            QTextCharFormat linkFormat;
            linkFormat.setProperty(UserTextFormatProperty::Music, QVariant::fromValue(std::get<DscrSpecialMusic>(trns.specSequences[i].attachment)));

            linkFormat.setForeground(QColor(247, 2, 167));
            linkFormat.setFontUnderline(true);

            cur.insertBlock(messageBlockFormat);
            cur.insertText(this->core->dictionary.translateSimple({-577, -332}), linkFormat); // music hear
        }

    }

    cur.insertBlock(messageBlockFormat);
    // TODO make configurable
    Fe56DesymbolizerConfig config = { true };
    Fe56RDesymbolized desym = fe56_reformatter_desymbolize(&config, this->core->dictionary.fe56Dictionary, trns.msg.symbols.constData(), trns.msg.symbols.size());
    QByteArrayView desymUtf8(desym.text.ptr, desym.text.size);
    for(uintptr_t i = 0; i < desym.traces.size; i++) {
        Fe56DesymbolizerTrace *trace = &desym.traces.ptr[i];
        switch(trace->kind.tag) {
            case Known:
                messageFormat.setProperty(UserTextFormatProperty::SignalIdqint64, trace->kind.known.id);
                cur.insertText(QString::fromUtf8(desymUtf8.sliced(trace->span.start, trace->span.end - trace->span.start)), messageFormat);
                messageFormat.clearProperty(UserTextFormatProperty::SignalIdqint64);
                break;
            case Unknown:
                messageFormat.setProperty(UserTextFormatProperty::SignalIdqint64, trace->kind.unknown.id);
                messageFormat.setForeground(QBrush(QColor(13, 184, 56), Qt::SolidPattern));
                messageFormat.setUnderlineStyle(QTextCharFormat::WaveUnderline);
                cur.insertText(QString::fromUtf8(desymUtf8.sliced(trace->span.start, trace->span.end - trace->span.start)), messageFormat);
                messageFormat.clearForeground();
                messageFormat.setUnderlineStyle(QTextCharFormat::NoUnderline);
                messageFormat.clearProperty(UserTextFormatProperty::SignalIdqint64);
                break;
            case WhitespaceOrEmptySep:
                // should work with empty strings
                cur.insertText(QString::fromUtf8(desymUtf8.sliced(trace->span.start, trace->span.end - trace->span.start)), messageFormat);
                break;
        }
    }
    fe56_rdesymbolized_free(desym);
    cur.endEditBlock();

    if(vBarOldAtBottom) {
        vBar->setValue(vBar->maximum());
    }
}

void MainWindow::deleteFromChatBrowser(qint64 msgId, QTextBrowser *browser) {
    bool foundMsgId = false;
    int startPos = -1;
    int endPos = -1;
    for(auto block = browser->document()->lastBlock(); block.isValid(); block = block.previous()) {
        QVariant msgIdProp = block.blockFormat().property(UserTextFormatProperty::MessageIdqint64);
        if(msgIdProp.isValid()) {
            qint64 blockMsgId = msgIdProp.toLongLong();
            if(!foundMsgId && blockMsgId == msgId) {
                foundMsgId = true;
                startPos = block.position() - 1;
                endPos = block.position() + block.length() - 1;
            } else if(foundMsgId && blockMsgId == msgId) {
                startPos = block.position() - 1;
            } else if(foundMsgId && blockMsgId != msgId) {
                break;
            } else if(blockMsgId < msgId) {
                break;
            }
        }
    }
    if(!foundMsgId) {
        return;
    }
    QTextCursor cur(browser->document());
    cur.beginEditBlock();
    cur.setPosition(startPos);
    cur.setPosition(endPos, QTextCursor::KeepAnchor);
    cur.removeSelectedText();
    cur.endEditBlock();
}

void MainWindow::onDscrClientCallSignsChanged(const QDateTime &time, const QVector<qint64> &callSigns) {
    Q_UNUSED(time)
    QStringList users;
    for(qint64 callSign : callSigns) {
        users << QString::number(callSign, 8).rightJustified(4, '0');
    }
    users.sort();
    this->usersModel.setStringList(users);
}
