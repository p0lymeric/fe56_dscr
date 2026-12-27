#pragma once

#include "database/database.h"
#include "database/settings.h"

#include "fe56.h"

#include <optional>
#include <QObject>
#include <QDateTime>
#include <QElapsedTimer>
#include <QSpan>

enum class Spacing {
    None = 0,
    Space = 1,
    Newline = 2,
    TwoNewline = 3,
};

struct Definition {
    qint64 signal;
    bool archived;
    QString desc;
    Spacing formatBefore;
    Spacing formatAfter;
    bool breakOnDouble;
    qint64 revision;
    QDateTime mtime;
    QString word;
};

class Dictionary : public QObject {
    Q_OBJECT
public:
    explicit Dictionary(QObject *parent = nullptr);
    ~Dictionary() override;

    bool init(Database *pDb, Settings *pSettings);

    qsizetype getNumDefinitions() const;
    const Definition &getDefinitionFlat(qsizetype flatIdx) const;
    const std::optional<Definition> getDefinition(qint64 signal) const;

    bool relink(qint64 signal, qint64 signalTo);
    bool rename(qint64 signal, const QString &word);
    bool add(qint64 signal);
    bool reannotate(qint64 signal, bool archived, const QString &descr, int fmtBefore, int fmtAfter, bool breakOnDouble);
    bool remove(qint64 signal);

    QString translateReformatter(qint64 signal);
    QString translateReformatter(QSpan<const qint64> signalz);

    QString translateSimple(qint64 signal);
    QString translateSimple(QSpan<const qint64> signalz);

    void importJsonDictionary(const QString &fileName);
    void exportJsonDictionary(const QString &fileName);

    // FIXME privatize (need to provide Symbolizer and Desymbolizer)
    Fe56ShadowDictionary *fe56Dictionary;

signals:
    // For DictionaryTableModel/ChatModel
    void dataChanged(qsizetype flatIdxStart, qsizetype flatIdxEndIncl);
    // For DictionaryTableModel
    void beginInsertRows(qsizetype flatIdxStart, qsizetype flatIdxEndIncl);
    void endInsertRows();
    void beginRemoveRows(qsizetype flatIdxStart, qsizetype flatIdxEndIncl);
    void endRemoveRows();
    // For DictionaryLongEditor
    void relinked(qint64 signal, qint64 signalTo);
    void renamed(qint64 signal, const QString &word);

private:
    bool upsertDictionary(qint64 signal, const QString &descr, int fmtBefore, int fmtAfter, bool breakOnDouble);
    bool insertTranslationIfDifferent(qint64 signal, const QDateTime &time, const QString &word);

    Database *db;
    Settings *settings;

    qint64 lastEditedSignal;
    QElapsedTimer timeSinceLastEdit;

    QVector<Definition> entriesFlat;
    QHash<qint64, qsizetype> signalToEntriesFlat;

    PreparedSqliteStmt prepUpsertDictionary;
    PreparedSqliteStmt prepInsertIfDifferentTranslation;
};
