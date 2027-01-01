#pragma once

#include "maincore.h"
#include "models/dictionarytablemodel.h"
#include "models/dictionarytablefilterproxymodel.h"
#include "models/peertablemodel.h"
#include "models/peertablefilterproxymodel.h"
#include "protocol/dscrtypes.h"
#include "widgets/glorpviewer.h"
#include "widgets/mamusicplayer.h"
#include "widgets/serverconnectdialog.h"

#include <QLabel>
#include <QMainWindow>
#include <QTextBrowser>

namespace Ui {
class MainWindow;
}

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(MainCore *core, QWidget *parent = nullptr);
    ~MainWindow();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void onMessageEditorTextChanged();
    void onDscrClientCallSignsChanged(const QDateTime &time, const QVector<qint64> &callSigns);

private:
    bool eventFilterChatBrowser(QTextBrowser *browser, QEvent *event);
    bool selectDictionaryEntry(qint64 id);
    bool insertSymbolInMessageEditor(qint64 id);

    int findOrCreateChatroomTab(EncKeySelect const &encKeySelect);
    int createNewChatroomTab(EncKeySelect const &encKeySelect);
    void deleteChatroomTab(EncKeySelect const &encKeySelect);

    Ui::MainWindow *ui;
    MainCore *core;
    PeerTableModel peerTableModel;
    PeerTableFilterProxyModel peerModel;
    DictionaryTableModel dictionaryTableModel;
    DictionaryTableFilterProxyModel dictionaryModel;
    QLabel instantMouseoverToolTip;
    GlOrPViewer instantGlorp;
    MaMusicPlayer myMusicPlayer{32};
    MaMusicPlayer leitmotifPlayer{32};
    ServerConnectDialog serverConnectDialog;
    // TODO loose message editor state
    QVector<qint64> signalsToSend;
    bool signalsToSendValid = false;
    QVector<DscrSpecialSequence> messageEditorAttachments;
};
