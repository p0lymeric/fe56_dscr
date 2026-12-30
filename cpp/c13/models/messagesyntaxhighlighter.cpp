#include "models/messagesyntaxhighlighter.h"

MessageSyntaxHighlighter::MessageSyntaxHighlighter(QObject *parent) : QSyntaxHighlighter(parent) {
    this->dictionary = nullptr;
}

void MessageSyntaxHighlighter::init(Dictionary *pDictionary) {
    this->dictionary = pDictionary;
}
