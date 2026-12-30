#pragma once

#include "database/dictionary.h"

#include <QSyntaxHighlighter>

class MessageSyntaxHighlighter : public QSyntaxHighlighter {
    Q_OBJECT

public:
    explicit MessageSyntaxHighlighter(QObject *parent = nullptr);

    void init(Dictionary *pDictionary);

private:
    Dictionary *dictionary;
};
