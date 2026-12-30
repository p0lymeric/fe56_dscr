#pragma once

#include "models/messagecompleter.h"

#include <QTextEdit>

class MessageTextEdit : public QTextEdit {
    Q_OBJECT

public:
    explicit MessageTextEdit(QWidget *parent = nullptr);
    ~MessageTextEdit();

    void setCompleter(MessageCompleter *c);
    MessageCompleter *completer() const;

protected:
    void keyPressEvent(QKeyEvent *e) override;
    void focusInEvent(QFocusEvent *e) override;

private slots:
    void insertCompletion(const QString &completion);

private:
    QString textUnderCursor() const;

    MessageCompleter *c = nullptr;
};
