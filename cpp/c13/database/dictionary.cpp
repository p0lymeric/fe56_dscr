#include "database/dictionary.h"

Dictionary::Dictionary(QObject *parent) : QObject{parent} {
    this->fe56Dictionary = fe56_dictionary_new();
}

Dictionary::~Dictionary() {
    fe56_dictionary_free(this->fe56Dictionary);
}

bool Dictionary::init(Database *pDb, Settings *pSettings) {
    this->db = pDb;
    this->settings = pSettings;

    if(this->prepUpsertDictionary = this->db->prepareStatement(R"(
        INSERT INTO user_dictionary(signal, archived, descr, fmt_before, fmt_after, fmt_break_on_double)
        VALUES(:signal, 0, :descr, :fmt_before, :fmt_after, :fmt_break_on_double)
        ON CONFLICT(signal)
        DO UPDATE SET
            archived=0,
            descr=:descr,
            fmt_before=:fmt_before,
            fmt_after=:fmt_after,
            fmt_break_on_double=:fmt_break_on_double
    )"); this->prepUpsertDictionary == nullptr) {
        return false;
    }
    if(this->prepInsertIfDifferentTranslation = this->db->prepareStatement(R"(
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

    SqliteConnWrapper &conn = this->db->getConn();

    // LEFT JOIN to include dictionary entries without translations
    if(!conn.exec(R"(
        SELECT d.signal, t.word, d.fmt_before, d.fmt_after, d.fmt_break_on_double, d.descr, t.revision, t.mtime_posix_ms
        FROM user_dictionary AS d
        LEFT JOIN user_translations AS t
        ON d.signal=t.signal
        AND t.revision=(
            SELECT MAX(revision)
            FROM user_translations
            WHERE signal=d.signal
        )
        WHERE d.archived=0
        ORDER BY d.signal DESC
    )", {}, [this, &conn](sqlite3_stmt *stmt) -> bool {
        qint64 id = sqlite3_column_int64(stmt, 0);
        const QString word = conn.column_qstring(stmt, 1);
        int fmtBefore = sqlite3_column_int(stmt, 2);
        int fmtAfter = sqlite3_column_int(stmt, 3);
        int breakOnDouble = sqlite3_column_int(stmt, 4);
        const QString desc = conn.column_qstring(stmt, 5);
        // Take advantage of the fact that a nonexistent translation will be revision 0
        qint64 revision = sqlite3_column_int64(stmt, 6);
        qint64 mtimePosixMs = sqlite3_column_int64(stmt, 7);

        // Add to Fe56 dictionary
        if(revision > 0) {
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

qsizetype Dictionary::getNumDefinitionsNonArchived() const {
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

        // TODO this will fail if the destination is archived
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
    // TODO reorder position in flat map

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
    return true;
}

bool Dictionary::add(qint64 signal) {
    // Lookup
    auto it = this->signalToEntriesFlat.constFind(signal);
    if(it != this->signalToEntriesFlat.cend()) {
        return false;
    }

    Definition def = Definition {
        signal,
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
    qsizetype flatIdx = this->entriesFlat.size();
    this->signalToEntriesFlat[signal] = flatIdx;
    emit this->beginInsertRows(flatIdx, flatIdx);
    this->entriesFlat.append(def);
    emit this->endInsertRows();
    // TODO insort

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

bool Dictionary::reannotate(qint64 signal, const QString &descr, int fmtBefore, int fmtAfter, bool breakOnDouble) {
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
        SET descr=:descr, fmt_before=:fmt_before, fmt_after=:fmt_after, fmt_break_on_double=:fmt_break_on_double
        WHERE signal=:signal
    )", {
        {":signal", signal},
        {":descr", descr},
        {":fmt_before", fmtBefore},
        {":fmt_after", fmtAfter},
        {":fmt_break_on_double", breakOnDouble ? 1 : 0},
    })) {
        return false;
    }

    // Flat
    def.desc = descr;
    def.formatBefore = static_cast<Spacing>(fmtBefore);
    def.formatAfter = static_cast<Spacing>(fmtAfter);
    def.breakOnDouble = breakOnDouble;

    // Fe56
    fe56_dictionary_remove(this->fe56Dictionary, signal);
    const QByteArray wordUtf8 = def.word.toUtf8();
    Fe56Formatting formatting {
        static_cast<Fe56SpacingKind>(def.formatBefore),
        static_cast<Fe56SpacingKind>(def.formatAfter),
        def.breakOnDouble,
    };
    fe56_dictionary_add(this->fe56Dictionary, signal, reinterpret_cast<const uint8_t*>(wordUtf8.data()), wordUtf8.size(), formatting);

    // emit this->dataChanged(flatIdx, flatIdx);
    return true;
}

QString Dictionary::translateSimple(qint64 signal) {
    return this->translateSimple(QSpan<const qint64>(&signal, 1));
}

QString Dictionary::translateSimple(QSpan<const qint64> signalz) {
    // TODO native implementation
    // TODO make configurable
    Fe56DesymbolizerConfig config = { true };
    Fe56RDesymbolized desym = fe56_simple_desymbolize(&config, this->fe56Dictionary, signalz.data(), signalz.size());
    QByteArrayView desymUtf8(desym.text.ptr, desym.text.size);
    QString string = QString::fromUtf8(desymUtf8);
    fe56_rdesymbolized_free(desym);
    return string;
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
