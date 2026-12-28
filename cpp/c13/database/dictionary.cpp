#include "database/dictionary.h"

#include "json.hpp"

#include <QDebug>
#include <QFile>
#include <QSaveFile>

Dictionary::Dictionary(QObject *parent) : QObject{parent} {
    this->fe56Dictionary = fe56_dictionary_new();
}

Dictionary::~Dictionary() {
    fe56_dictionary_free(this->fe56Dictionary);
}

bool Dictionary::init(Database *pDb, Settings *pSettings) {
    this->db = pDb;
    this->settings = pSettings;

    SqliteConnWrapper &conn = this->db->getConn();

    if(this->prepUpsertDictionary = conn.prepare(R"(
        INSERT INTO user_dictionary(signal, archived, descr, fmt_before, fmt_after, fmt_break_on_double)
        VALUES(:signal, 0, :descr, :fmt_before, :fmt_after, :fmt_break_on_double)
        ON CONFLICT(signal)
        DO UPDATE SET
            descr=:descr,
            fmt_before=:fmt_before,
            fmt_after=:fmt_after,
            fmt_break_on_double=:fmt_break_on_double
    )"); this->prepUpsertDictionary == nullptr) {
        return false;
    }
    if(this->prepInsertIfDifferentTranslation = conn.prepare(R"(
        INSERT INTO user_translations(signal, revision, mtime_posix_ms, word)
        SELECT :signal, COALESCE(MAX(revision), 0) + 1, :mtime, :word
        FROM user_translations
        WHERE signal=:signal
        HAVING(
            SELECT word
            FROM user_translations
            WHERE signal=:signal
            ORDER BY revision DESC
            LIMIT 1
        ) IS NOT :word
    )"); this->prepInsertIfDifferentTranslation == nullptr) {
        return false;
    }

    // LEFT JOIN to include dictionary entries without translations
    if(!conn.exec(R"(
        SELECT d.signal, d.archived, t.word, d.fmt_before, d.fmt_after, d.fmt_break_on_double, d.descr, t.revision, t.mtime_posix_ms
        FROM user_dictionary AS d
        LEFT JOIN user_translations AS t
        ON d.signal=t.signal
        AND t.revision=(
            SELECT MAX(revision)
            FROM user_translations
            WHERE signal=d.signal
        )
        ORDER BY d.signal DESC
    )", {}, [this, &conn](sqlite3_stmt *stmt) -> bool {
        qint64 id = sqlite3_column_int64(stmt, 0);
        bool archived = sqlite3_column_int(stmt, 1);
        const QString word = conn.column_qstring(stmt, 2);
        int fmtBefore = sqlite3_column_int(stmt, 3);
        int fmtAfter = sqlite3_column_int(stmt, 4);
        int breakOnDouble = sqlite3_column_int(stmt, 5);
        const QString desc = conn.column_qstring(stmt, 6);
        // Take advantage of the fact that a nonexistent translation will be revision 0
        qint64 revision = sqlite3_column_int64(stmt, 7);
        qint64 mtimePosixMs = sqlite3_column_int64(stmt, 8);

        // Add to Fe56 dictionary
        if(revision > 0 && !archived) {
            const QByteArray wordUtf8 = word.toUtf8();
            Fe56Formatting formatting {
                static_cast<Fe56SpacingKind>(fmtBefore),
                static_cast<Fe56SpacingKind>(fmtAfter),
                breakOnDouble != 0,
            };
            fe56_dictionary_add(this->fe56Dictionary, id, reinterpret_cast<const uint8_t*>(wordUtf8.data()), wordUtf8.size(), formatting);
        }

        // Add to flat list
        signalToEntriesFlat[id] = entriesFlat.size();
        entriesFlat.append(Definition {
            id,
            archived,
            desc,
            static_cast<Spacing>(fmtBefore),
            static_cast<Spacing>(fmtAfter),
            static_cast<bool>(breakOnDouble),
            revision,
            QDateTime::fromMSecsSinceEpoch(mtimePosixMs),
            word
        });

        return true;
    })) {
        return false;
    }

    // Read global formatting rules from settings
    fe56_dictionary_set_global_format(this->fe56Dictionary, Fe56Formatting {
        static_cast<Fe56SpacingKind>(pSettings->getInt64("dictionary.beforeUserDefaultMode", Fe56SpacingKind::Space)),
        static_cast<Fe56SpacingKind>(pSettings->getInt64("dictionary.afterUserDefaultMode", Fe56SpacingKind::Newline)),
        false,
    });

    return true;
}

qsizetype Dictionary::getNumDefinitions() const {
    return this->entriesFlat.size();
}

const Definition &Dictionary::getDefinitionFlat(qsizetype flatIdx) const {
    return this->entriesFlat[flatIdx];
}
const std::optional<Definition> Dictionary::getDefinition(qint64 signal) const {
    if(auto it = this->signalToEntriesFlat.constFind(signal); it != this->signalToEntriesFlat.cend()) {
        return this->entriesFlat[it.value()];
    }
    return std::nullopt;
}

bool Dictionary::relink(qint64 signal, qint64 signalTo) {
    // Lookup
    auto it = this->signalToEntriesFlat.constFind(signal);
    if(it == this->signalToEntriesFlat.cend()) {
        return false;
    }
    qsizetype flatIdx = it.value();
    Definition &def = this->entriesFlat[flatIdx];
    if(signal == signalTo) {
        // no-op
        emit this->dataChanged(flatIdx, flatIdx);
        return true;
    }
    // Not allowed to overwrite an existing signal
    if(this->signalToEntriesFlat.contains(signalTo)) {
        return false;
    }

    // SQL
    if(!this->db->scopedTransaction([&](Database &db) {
        SqliteConnWrapper &conn = db.getConn();

        if(!conn.exec(R"(
            INSERT INTO user_dictionary(signal, archived, descr, fmt_before, fmt_after, fmt_break_on_double)
            SELECT :to, archived, descr, fmt_before, fmt_after, fmt_break_on_double
            FROM user_dictionary
            WHERE signal=:from
        )", {
            {":from", signal},
            {":to", signalTo},
        })) {
            return false;
        }

        if(!conn.exec(R"(
            UPDATE user_translations
            SET signal=:to
            WHERE signal=:from
        )", {
            {":from", signal},
            {":to", signalTo},
        })) {
            return false;
        }

        if(!conn.exec(R"(
            DELETE FROM user_dictionary
            WHERE signal=:from
        )", {
            {":from", signal},
        })) {
            return false;
        }

        return true;
    })) {
        return false;
    }

    // Relinks aren't versioned but we want to squash consecutive edits on the same entry only
    if(this->timeSinceLastEdit.isValid() && this->lastEditedSignal == signal) {
        this->lastEditedSignal = signalTo;
    } else {
        this->timeSinceLastEdit.invalidate();
    }

    // Flat
    def.signal = signalTo;
    this->signalToEntriesFlat.remove(signal);
    this->signalToEntriesFlat.insert(signalTo, flatIdx);

    // Fe56
    fe56_dictionary_remove(this->fe56Dictionary, signal);
    const QByteArray wordUtf8 = def.word.toUtf8();
    Fe56Formatting formatting {
        static_cast<Fe56SpacingKind>(def.formatBefore),
        static_cast<Fe56SpacingKind>(def.formatAfter),
        def.breakOnDouble,
    };
    fe56_dictionary_add(this->fe56Dictionary, signalTo, reinterpret_cast<const uint8_t*>(wordUtf8.data()), wordUtf8.size(), formatting);

    emit this->dataChanged(flatIdx, flatIdx);
    emit this->relinked(signal, signalTo);
    return true;
}

bool Dictionary::rename(qint64 signal, const QString &word) {
    // Lookup
    auto it = this->signalToEntriesFlat.constFind(signal);
    if(it == this->signalToEntriesFlat.cend()) {
        return false;
    }
    qsizetype flatIdx = it.value();
    Definition &def = this->entriesFlat[flatIdx];
    if(word == def.word) {
        // no-op
        emit this->dataChanged(flatIdx, flatIdx);
        return true;
    }

    // Debounce
    // TODO pop the top revision if it has been renamed to be identical to the second top revision within REVISION_DEBOUNCE_TIME_MS
    const qint64 REVISION_DEBOUNCE_TIME_MS = 30000; // 30 sec
    bool keepExistingRevision = this->timeSinceLastEdit.isValid() && this->lastEditedSignal == signal && this->timeSinceLastEdit.elapsed() <= REVISION_DEBOUNCE_TIME_MS;
    qint64 newRevision = def.revision;
    QDateTime newTime = QDateTime::currentDateTime();
    if(newRevision == 0 || !keepExistingRevision) {
        newRevision++;
    }
    this->timeSinceLastEdit.start();
    this->lastEditedSignal = signal;

    // SQL
    SqliteConnWrapper &conn = this->db->getConn();
    if(!conn.exec(R"(
        INSERT INTO user_translations(signal, revision, mtime_posix_ms, word)
        VALUES(:signal, :revision, :mtime, :word)
        ON CONFLICT(signal, revision)
        DO UPDATE SET
            mtime_posix_ms=:mtime,
            word=:word
    )", {
        {":signal", signal},
        {":revision", newRevision},
        {":mtime", newTime.toMSecsSinceEpoch()},
        {":word", word},
    })) {
        return false;
    }

    // Flat
    def.revision = newRevision;
    def.mtime = newTime;
    def.word = word;

    // Fe56
    fe56_dictionary_remove(this->fe56Dictionary, signal);
    const QByteArray wordUtf8 = word.toUtf8();
    Fe56Formatting formatting {
        static_cast<Fe56SpacingKind>(def.formatBefore),
        static_cast<Fe56SpacingKind>(def.formatAfter),
        def.breakOnDouble,
    };
    fe56_dictionary_add(this->fe56Dictionary, signal, reinterpret_cast<const uint8_t*>(wordUtf8.data()), wordUtf8.size(), formatting);

    emit this->dataChanged(flatIdx, flatIdx);
    emit this->renamed(signal, word);
    return true;
}

bool Dictionary::add(qint64 signal) {
    // Lookup
    auto it = this->signalToEntriesFlat.constFind(signal);
    if(it != this->signalToEntriesFlat.cend() && !this->entriesFlat[*it].archived) {
        return false;
    }

    Definition def = Definition {
        signal,
        false,
        "??? ADD NOTES HERE ???",
        static_cast<Spacing>(this->settings->getInt64("dictionary.beforeUserDefaultMode", static_cast<qint64>(Spacing::Space))),
        static_cast<Spacing>(this->settings->getInt64("dictionary.afterUserDefaultMode", static_cast<qint64>(Spacing::Newline))),
        false,
        0,
        QDateTime::fromMSecsSinceEpoch(0),
        ""
    };

    // SQL
    if(!this->db->scopedTransaction([&](Database &db) {
        SqliteConnWrapper &conn = db.getConn();
        // Try to get an existing signal
        bool signalExists = false;
        if(!conn.exec(R"(
            UPDATE user_dictionary
            SET archived=0
            WHERE signal=:signal AND archived=1
            RETURNING descr, fmt_before, fmt_after, fmt_break_on_double
        )", {
            {":signal", signal},
        }, [&](sqlite3_stmt *stmt) -> bool {
            def.desc = conn.column_qstring(stmt, 0);
            def.formatBefore = static_cast<Spacing>(sqlite3_column_int(stmt, 1));
            def.formatAfter = static_cast<Spacing>(sqlite3_column_int(stmt, 2));
            def.breakOnDouble = sqlite3_column_int(stmt, 3);
            signalExists = true;
            return false;
        })) {
            return false;
        }

        if(signalExists) {
            if(!conn.exec(R"(
                SELECT revision, mtime_posix_ms, word
                FROM user_translations
                WHERE signal=:signal
                ORDER BY revision DESC
                LIMIT 1
            )", {
                {":signal", signal},
            }, [&](sqlite3_stmt *stmt) -> bool {
                def.revision = sqlite3_column_int64(stmt, 0);
                def.mtime = QDateTime::fromMSecsSinceEpoch(sqlite3_column_int64(stmt, 1));
                def.word = SqliteConnWrapper::column_qstring(stmt, 2);
                return false;
            })) {
                return false;
            }
        } else {
            // Insert a new signal
            if(!conn.exec(R"(
                INSERT INTO user_dictionary(signal, archived, descr, fmt_before, fmt_after, fmt_break_on_double)
                VALUES(:signal, 0, :descr, :fmt_before, :fmt_after, :fmt_break_on_double)
            )", {
                {":signal", signal},
                {":descr", def.desc},
                {":fmt_before", static_cast<int>(def.formatBefore)},
                {":fmt_after", static_cast<int>(def.formatAfter)},
                {":fmt_break_on_double", def.breakOnDouble ? 1 : 0},
            })) {
                // abort due to SQL error
                return false;
            }
        }

        return true;
    })) {
        // return from function due to abort in lambda
        return false;
    }

    // Debounce
    if(this->timeSinceLastEdit.isValid()) {
        this->timeSinceLastEdit.invalidate();
    }

    // Flat
    if(it != this->signalToEntriesFlat.cend()) {
        // TODO clean up
        this->entriesFlat[*it] = def;
        emit this->dataChanged(*it, *it);
    } else {
        qsizetype flatIdx = this->entriesFlat.size();
        this->signalToEntriesFlat[signal] = flatIdx;
        emit this->beginInsertRows(flatIdx, flatIdx);
        this->entriesFlat.append(def);
        emit this->endInsertRows();
    }

    // Fe56
    if(def.revision > 0) {
        const QByteArray wordUtf8 = def.word.toUtf8();
        Fe56Formatting formatting {
            static_cast<Fe56SpacingKind>(def.formatBefore),
            static_cast<Fe56SpacingKind>(def.formatAfter),
            def.breakOnDouble,
        };
        fe56_dictionary_add(this->fe56Dictionary, signal, reinterpret_cast<const uint8_t*>(wordUtf8.data()), wordUtf8.size(), formatting);
    }

    return true;
}

bool Dictionary::reannotate(qint64 signal, bool archived, const QString &descr, int fmtBefore, int fmtAfter, bool breakOnDouble) {
    // Lookup
    auto it = this->signalToEntriesFlat.constFind(signal);
    if(it == this->signalToEntriesFlat.cend()) {
        return false;
    }
    qsizetype flatIdx = it.value();
    Definition &def = this->entriesFlat[flatIdx];

    // Debounce
    // We want to squash consecutive edits on the same entry only
    if(this->timeSinceLastEdit.isValid() && this->lastEditedSignal == signal) {
    } else {
        this->timeSinceLastEdit.invalidate();
    }

    // SQL
    SqliteConnWrapper &conn = this->db->getConn();
    if(!conn.exec(R"(
        UPDATE user_dictionary
        SET archived=:archived, descr=:descr, fmt_before=:fmt_before, fmt_after=:fmt_after, fmt_break_on_double=:fmt_break_on_double
        WHERE signal=:signal
    )", {
        {":signal", signal},
        {":archived", archived},
        {":descr", descr},
        {":fmt_before", fmtBefore},
        {":fmt_after", fmtAfter},
        {":fmt_break_on_double", breakOnDouble ? 1 : 0},
    })) {
        return false;
    }

    // Flat
    def.archived = archived;
    def.desc = descr;
    def.formatBefore = static_cast<Spacing>(fmtBefore);
    def.formatAfter = static_cast<Spacing>(fmtAfter);
    def.breakOnDouble = breakOnDouble;

    // Fe56
    fe56_dictionary_remove(this->fe56Dictionary, signal);
    if(def.revision > 0 && !def.archived) {
        const QByteArray wordUtf8 = def.word.toUtf8();
        Fe56Formatting formatting {
            static_cast<Fe56SpacingKind>(def.formatBefore),
            static_cast<Fe56SpacingKind>(def.formatAfter),
            def.breakOnDouble,
        };
        fe56_dictionary_add(this->fe56Dictionary, signal, reinterpret_cast<const uint8_t*>(wordUtf8.data()), wordUtf8.size(), formatting);
    }

    emit this->dataChanged(flatIdx, flatIdx);
    return true;
}

bool Dictionary::remove(qint64 signal) {
    // Lookup
    auto it = this->signalToEntriesFlat.constFind(signal);
    if(it == this->signalToEntriesFlat.cend()) {
        return false;
    }

    // SQL
    if(!this->db->scopedTransaction([&](Database &db) {
        SqliteConnWrapper &conn = db.getConn();
        if(!conn.exec(R"(
            DELETE FROM user_translations
            WHERE signal=:signal
        )", {
            {":signal", signal},
        })) {
            return false;
        }

        if(!conn.exec(R"(
            DELETE FROM user_dictionary
            WHERE signal=:signal
        )", {
            {":signal", signal},
        })) {
            return false;
        }

        return true;
    })) {
        // return from function due to abort in lambda
        return false;
    }

    // Debounce
    // Invalidate if we delete the signal currently measured
    if(this->timeSinceLastEdit.isValid() && this->lastEditedSignal == signal) {
        this->timeSinceLastEdit.invalidate();
    }

    // Fe56
    // FIXME should emit separate signal for retranslation
    fe56_dictionary_remove(this->fe56Dictionary, signal);

    // Flat
    // Exchange with the last entry to avoid shuffling an entire vector
    qsizetype flatIdx = *it;
    if(flatIdx != this->entriesFlat.size() - 1) {
        this->entriesFlat[flatIdx] = this->entriesFlat.back();
        this->signalToEntriesFlat[this->entriesFlat[flatIdx].signal] = flatIdx;
        emit this->dataChanged(flatIdx, flatIdx);
    }
    emit this->beginRemoveRows(this->entriesFlat.size() - 1, this->entriesFlat.size() - 1);
    this->signalToEntriesFlat.remove(signal);
    this->entriesFlat.pop_back();
    emit this->endRemoveRows();

    return true;
}

QString Dictionary::translateReformatter(qint64 signal) {
    return this->translateReformatter(QSpan<const qint64>(&signal, 1));
}

QString Dictionary::translateReformatter(QSpan<const qint64> signalz) {
    // TODO make configurable
    Fe56DesymbolizerConfig config = { true };
    Fe56RDesymbolized desym = fe56_reformatter_desymbolize(&config, this->fe56Dictionary, reinterpret_cast<const int64_t *>(signalz.data()), signalz.size());
    QByteArrayView desymUtf8(desym.text.ptr, desym.text.size);
    QString string = QString::fromUtf8(desymUtf8);
    fe56_rdesymbolized_free(desym);
    return string;
}

QString Dictionary::translateSimple(qint64 signal) {
    return this->translateSimple(QSpan<const qint64>(&signal, 1));
}

QString Dictionary::translateSimple(QSpan<const qint64> signalz) {
    // TODO make configurable
    Fe56DesymbolizerConfig config = { true };
    Fe56RDesymbolized desym = fe56_simple_desymbolize(&config, this->fe56Dictionary, reinterpret_cast<const int64_t *>(signalz.data()), signalz.size());
    QByteArrayView desymUtf8(desym.text.ptr, desym.text.size);
    QString string = QString::fromUtf8(desymUtf8);
    fe56_rdesymbolized_free(desym);
    return string;
}

// TODO this currently doesn't update the shadow models inside this class
void Dictionary::importJsonDictionary(const QString &fileName) {
    QFile dict(fileName);
    if(dict.open(QIODevice::ReadOnly)) {
        // TODO customize import time
        // QDateTime importTime = dict.fileTime(QFileDevice::FileModificationTime);
        QDateTime importTime = QDateTime::currentDateTime();

        const nlohmann::json json = nlohmann::json::parse(dict.readAll(), nullptr, false);
        if(json.is_discarded() || !json.is_object()) {
            qWarning() << "Failed to parse file contents as a JSON object.";
            return;
        }

        std::optional<qint64> beforeUserDefaultMode;
        if(auto beforeUserDefaultModeIt = json.find("beforeUserDefaultMode");
            beforeUserDefaultModeIt != json.end() && beforeUserDefaultModeIt->is_number_integer()
        ) {
            beforeUserDefaultMode = *beforeUserDefaultModeIt;
        } else {
            qWarning() << "Failed to traverse beforeUserDefaultMode.";
        }

        std::optional<qint64> afterUserDefaultMode;
        if(auto afterUserDefaultModeIt = json.find("afterUserDefaultMode");
            afterUserDefaultModeIt != json.end() && afterUserDefaultModeIt->is_number_integer()
        ) {
            afterUserDefaultMode = *afterUserDefaultModeIt;
        } else {
            qWarning() << "Failed to traverse afterUserDefaultMode.";
        }

        QHash<qint64, const nlohmann::json *> descMap;
        if(auto dD = json.find("descDict");
            dD != json.end() && dD->is_object()
        ) {
            if(auto dDK = dD->find("keys");
                dDK != dD->end() && dDK->is_array()
            ) {
                if(auto dDV = dD->find("values");
                    dDV != dD->end() && dDV->is_array()
                ) {
                    if(dDK->size() != dDV->size()) {
                        qWarning() << "descDict[\"keys\"] and descDict[\"values\"] sizes are different.";
                    }
                    for(nlohmann::json::size_type i = 0; i < std::min(dDK->size(), dDV->size()); i++) {
                        auto &dDKi = dDK->at(i);
                        auto &dDVi = dDV->at(i);
                        if(dDKi.is_number_integer() && dDVi.is_object()) {
                            descMap[dDKi] = &dDVi;
                        } else {
                            qWarning() << "Failed to typecheck descDict[\"keys\"] or descDict[\"values\"] entry" << i;
                        }
                    }
                } else {
                    qWarning() << "Failed to traverse descDict[\"values\"].";
                }
            } else {
                qWarning() << "Failed to traverse descDict[\"keys\"].";
            }
        } else {
            qWarning() << "Failed to traverse descDict.";
        }

        if(!this->db->scopedTransaction([&](Database &/*db*/) {
            if(beforeUserDefaultMode.has_value()) {
                if(!this->settings->upsert("dictionary.beforeUserDefaultMode", *beforeUserDefaultMode)) {
                    return false;
                }
            }
            if(afterUserDefaultMode.has_value()) {
                if(!this->settings->upsert("dictionary.afterUserDefaultMode", *afterUserDefaultMode)) {
                    return false;
                }
            }

            if(auto wD = json.find("wordDict");
                wD != json.end() && wD->is_object()
            ) {
                if(auto wDK = wD->find("keys");
                    wDK != wD->end() && wDK->is_array()
                ) {
                    if(auto wDV = wD->find("values");
                        wDV != wD->end() && wDV->is_array()
                    ) {
                        if(wDK->size() != wDV->size()) {
                            qWarning() << "wordDict[\"keys\"] and wordDict[\"values\"] sizes are different.";
                        }
                        for(nlohmann::json::size_type i = 0; i < std::min(wDK->size(), wDV->size()); i++) {
                            auto &wDKi = wDK->at(i);
                            auto &wDVi = wDV->at(i);
                            if(wDKi.is_number_integer() && wDVi.is_string()) {
                                qint64 id = wDKi.get<qint64>();
                                QString word = QString::fromUtf8(wDVi.get<std::string_view>());
                                auto *dDKi = descMap.value(id);
                                if(dDKi == nullptr) {
                                    if(!this->upsertDictionary(
                                        id,
                                        "??? ADD NOTES HERE ???",
                                        beforeUserDefaultMode.value_or(static_cast<qint64>(Spacing::Space)),
                                        afterUserDefaultMode.value_or(static_cast<qint64>(Spacing::Newline)),
                                        false
                                    )) {
                                        return false;
                                    }
                                } else {
                                    auto desc = dDKi->find("desc");
                                    auto formatMode = dDKi->find("formatMode");
                                    auto formatModeAfter = dDKi->find("formatModeAfter");
                                    auto breakOnDouble = dDKi->find("breakOnDouble");
                                    if(!this->upsertDictionary(
                                        id,
                                        QString::fromUtf8(desc != dDKi->end() && desc->is_string() ? desc->get<std::string_view>() : "??? ADD NOTES HERE ???"),
                                        formatMode != dDKi->end() && formatMode->is_number_integer() ? formatMode->get<qint64>() : beforeUserDefaultMode.value_or(static_cast<qint64>(Spacing::Space)),
                                        formatModeAfter != dDKi->end() && formatModeAfter->is_number_integer() ? formatModeAfter->get<qint64>() : afterUserDefaultMode.value_or(static_cast<qint64>(Spacing::Newline)),
                                        breakOnDouble != dDKi->end() && breakOnDouble->is_boolean() ? breakOnDouble->get<bool>() : false
                                    )) {
                                        return false;
                                    }
                                }
                                // TODO maybe don't insert @%1_UNDEF translations
                                if(!this->insertTranslationIfDifferent(id, importTime, word)) {
                                    return false;
                                }
                            } else {
                                qWarning() << "Failed to typecheck wordDict[\"keys\"] or wordDict[\"values\"] entry" << i;
                            }
                        }
                    } else {
                        qWarning() << "Failed to traverse wordDict[\"values\"].";
                    }
                } else {
                    qWarning() << "Failed to traverse wordDict[\"keys\"].";
                }
            } else {
                qWarning() << "Failed to traverse wordDict.";
            }
            return true;
        })) {
            qWarning() << "Failed to import dictionary.";
        }
    } else {
        qWarning() << "Failed to open file.";
    }
}

void Dictionary::exportJsonDictionary(const QString &fileName) {
    // TODO bool overwrite
    // overwrite = false: verify schema and merge
    // overwrite = true: make new file
    // overwrite = plue: don't verify schema and merge
    SqliteConnWrapper &conn = this->db->getConn();
    nlohmann::ordered_json json = {
        {
            "wordDict", {
                { "keys", nlohmann::ordered_json::array() },
                { "values", nlohmann::ordered_json::array() }
            }
        },
        {
            "descDict", {
                { "keys", nlohmann::ordered_json::array() },
                { "values", nlohmann::ordered_json::array() }
            }
        },
        { "id", 1 },
        { "beforeUserDefaultMode", static_cast<qint64>(Spacing::Space) },
        { "afterUserDefaultMode", static_cast<qint64>(Spacing::Newline) },
    };

    json["beforeUserDefaultMode"] = this->settings->getInt64("dictionary.beforeUserDefaultMode", static_cast<qint64>(Spacing::Space));
    json["afterUserDefaultMode"] = this->settings->getInt64("dictionary.afterUserDefaultMode", static_cast<qint64>(Spacing::Newline));

    auto &wDK = json["wordDict"]["keys"];
    auto &wDV = json["wordDict"]["values"];
    auto &dDK = json["descDict"]["keys"];
    auto &dDV = json["descDict"]["values"];
    // LEFT JOIN to include dictionary entries without translations
    if(!conn.exec(R"(
        SELECT d.signal, t.word, d.fmt_before, d.fmt_after, d.fmt_break_on_double, d.descr, t.revision
        FROM user_dictionary AS d
        LEFT JOIN user_translations AS t
        ON d.signal=t.signal
        AND t.revision=(
            SELECT MAX(revision)
            FROM user_translations
            WHERE signal=d.signal
        )
        ORDER BY d.signal DESC
    )", {}, [&](sqlite3_stmt *stmt) -> bool {
        qint64 id = sqlite3_column_int64(stmt, 0);
        const QString word = conn.column_qstring(stmt, 1);
        int fmtBefore = sqlite3_column_int(stmt, 2);
        int fmtAfter = sqlite3_column_int(stmt, 3);
        int breakOnDouble = sqlite3_column_int(stmt, 4);
        const QString desc = conn.column_qstring(stmt, 5);
        // Take advantage of the fact that a nonexistent translation will be revision 0
        qint64 revision = sqlite3_column_int64(stmt, 6);

        wDK.push_back(id);
        wDV.push_back(revision == 0 ? QString("@%1_UNDEF").arg(id).toStdString() : word.toStdString());
        dDK.push_back(id);
        dDV.push_back({
            { "desc", desc.toStdString() },
            { "formatMode", fmtBefore },
            { "formatModeAfter", fmtAfter },
            { "breakOnDouble", bool(breakOnDouble) },
        });

        return true;
    })) {
        qWarning() << "Failed to retrieve dictionary from database.";
        return;
    }

    QSaveFile dict(fileName);
    if(dict.open(QIODevice::WriteOnly)) {
        std::string text = json.dump(4);
        dict.write(text.data(), text.size());
        if(!dict.commit()) {
            qWarning() << "Failed to write file.";
        }
    } else {
        qWarning() << "Failed to open file.";
    }
}

bool Dictionary::upsertDictionary(qint64 signal, const QString &descr, int fmtBefore, int fmtAfter, bool breakOnDouble) {
    return this->db->getConn().exec(this->prepUpsertDictionary, {
        { ":signal", signal },
        { ":descr", descr },
        { ":fmt_before", fmtBefore },
        { ":fmt_after", fmtAfter },
        { ":fmt_break_on_double", breakOnDouble ? 1 : 0 },
    });
}

bool Dictionary::insertTranslationIfDifferent(qint64 signal, const QDateTime &time, const QString &word) {
    return this->db->getConn().exec(this->prepInsertIfDifferentTranslation, {
        { ":signal", signal },
        { ":mtime", time.toMSecsSinceEpoch() },
        { ":word", word },
    });
}
