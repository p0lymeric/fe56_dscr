#include "widgets/messagetextedit.h"
#include "models/messagecompleter.h"

#include <QAbstractItemView>
#include <QKeyEvent>
#include <QScrollBar>

// https://doc.qt.io/qt-6/qtwidgets-tools-customcompleter-example.html

MessageTextEdit::MessageTextEdit(QWidget *parent) : QTextEdit(parent) {
}

MessageTextEdit::~MessageTextEdit() {
}

void MessageTextEdit::setCompleter(MessageCompleter *completer) {
    if(c) {
        c->disconnect(this);
    }

    c = completer;

    if(!c) {
        return;
    }

    c->setWidget(this);
    c->setCompletionMode(QCompleter::PopupCompletion);
    c->setCaseSensitivity(Qt::CaseInsensitive);
    QObject::connect(c, QOverload<const QString &>::of(&QCompleter::activated), this, &MessageTextEdit::insertCompletion);
}

MessageCompleter *MessageTextEdit::completer() const {
    return this->c;
}

void MessageTextEdit::insertCompletion(const QString &completion) {
    if(c->widget() != this) {
        return;
    }
    QTextCursor tc = textCursor();
    int extra = completion.length() - c->completionPrefix().length();
    tc.movePosition(QTextCursor::Left);
    tc.movePosition(QTextCursor::EndOfWord);
    tc.insertText(completion.right(extra));
    setTextCursor(tc);
}

QString MessageTextEdit::textUnderCursor() const {
    QTextCursor tc = textCursor();
    tc.select(QTextCursor::WordUnderCursor);
    return tc.selectedText();
}

void MessageTextEdit::focusInEvent(QFocusEvent *e) {
    if(c) {
        c->setWidget(this);
    }
    QTextEdit::focusInEvent(e);
}

void MessageTextEdit::keyPressEvent(QKeyEvent *e) {
    if(c && c->popup()->isVisible()) {
        // The following keys are forwarded by the completer to the widget
        switch(e->key()) {
            case Qt::Key_Enter:
            case Qt::Key_Return:
            case Qt::Key_Escape:
            case Qt::Key_Tab:
            case Qt::Key_Backtab:
                // let the completer do default behavior
                e->ignore();
                return;
            default:
                break;
       }
    }

    // CTRL+E
    const bool isShortcut = (e->modifiers().testFlag(Qt::ControlModifier) && e->key() == Qt::Key_E);
    if(!c || !isShortcut) {
        // do not process the shortcut when we have a completer
        QTextEdit::keyPressEvent(e);
    }

    const bool ctrlOrShift = e->modifiers().testFlag(Qt::ControlModifier) || e->modifiers().testFlag(Qt::ShiftModifier);
    if(!c || (ctrlOrShift && e->text().isEmpty())) {
        return;
    }

    // end of word
    static QString eow("~!@#$%^&*()_+{}|:\"<>?,./;'[]\\-=");
    const bool hasModifier = (e->modifiers() != Qt::NoModifier) && !ctrlOrShift;
    QString completionPrefix = textUnderCursor();

    if(!isShortcut && (hasModifier || e->text().isEmpty()|| completionPrefix.length() < 3 || eow.contains(e->text().right(1)))) {
        c->popup()->hide();
        return;
    }

    if(completionPrefix != c->completionPrefix()) {
        c->setCompletionPrefix(completionPrefix);
        c->popup()->setCurrentIndex(c->completionModel()->index(0, 0));
    }
    QRect cr = cursorRect();
    // FIXME we size according to column of the bound model
    cr.setWidth(c->popup()->sizeHintForColumn(1) + c->popup()->verticalScrollBar()->sizeHint().width());
    // popup it up!
    c->complete(cr);
}
