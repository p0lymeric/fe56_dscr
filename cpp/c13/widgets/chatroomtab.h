#pragma once

#include "database/dictionary.h"
#include "database/transmissionprocessor.h"
#include "models/chatmodel.h"
#include "protocol/dscrtypes.h"

#include <QWidget>
#include <QTextBrowser>
#include <QBoxLayout>

class ChatroomTab : public QWidget {
    Q_OBJECT

public:
    explicit ChatroomTab(QWidget *parent = nullptr);
    ~ChatroomTab();

    void init(TransmissionProcessor *pTp, Dictionary *pDictionary, const EncKeySelect &rEncKeySelect);
    QTextBrowser *getChatBrowser();
    EncKeySelect const &getEncKeySelect() const;

    QString getTabName();
    QString getTabNameQTabWidgetEscaped();
    QString getTabNameQMainWindowEscaped();

private:
    void pushToChatBrowser(const DscrTransmissionDbLinked &trns);
    void deleteFromChatBrowser(qint64 msgId, bool scanForwardHint);

    TransmissionProcessor *tp;
    Dictionary *dictionary;
    EncKeySelect encKeySelect;

    QVBoxLayout rootLayout;

    QTextBrowser chatBrowser;
    ChatModel chatModel;
};
