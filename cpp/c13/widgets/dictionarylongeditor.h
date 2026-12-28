#pragma once

#include "database/dictionary.h"

#include <optional>
#include <QWidget>

namespace Ui {
class DictionaryLongEditor;
}

class DictionaryLongEditor : public QWidget {
    Q_OBJECT

public:
    explicit DictionaryLongEditor(QWidget *parent = nullptr);
    ~DictionaryLongEditor();

    void init(Dictionary *pDictionary);

    void load(const Definition &rDef);
    void revert();
    void clear();

private slots:
    void onArchiveButtonClicked(bool checked = false);
    void onDeleteButtonClicked(bool checked = false);
    void onRevertButtonClicked(bool checked = false);
    void onSaveButtonClicked(bool checked = false);
    void onDictionaryRelinked(qint64 signal, qint64 signalTo);
    void onDictionaryRenamed(qint64 signal, const QString &word);

private:
    Ui::DictionaryLongEditor *ui;
    std::optional<Definition> def;

    Dictionary *dictionary = nullptr;
};
