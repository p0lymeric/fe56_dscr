#pragma once

// #include "database/dictionary.h"

#include <QCompleter>

class MessageCompleter : public QCompleter {
    Q_OBJECT

public:
    explicit MessageCompleter(QObject *parent = nullptr);

    // void init(Dictionary *pDictionary);

private:
    // Dictionary *dictionary = nullptr;
};
