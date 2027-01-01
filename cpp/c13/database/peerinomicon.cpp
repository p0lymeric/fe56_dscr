#include "database/peerinomicon.h"

Peerinomicon::Peerinomicon(QObject *parent) : QObject{parent} {
}

Peerinomicon::~Peerinomicon() {
}

bool Peerinomicon::init(Database *pDb, Settings *pSettings) {
    this->db = pDb;
    this->settings = pSettings;

    SqliteConnWrapper &conn = this->db->getConn();

    if(this->prepUpsert = conn.prepare(R"(
        INSERT INTO user_peers(callsign, archived, nickname, notes)
        VALUES(:callsign, 0, :nickname, :notes)
        ON CONFLICT(callsign)
        DO UPDATE SET
            nickname=excluded.nickname,
            notes=excluded.notes
    )"); this->prepUpsert == nullptr) {
        return false;
    }

    if(!conn.exec(R"(
        SELECT callsign, archived, nickname, notes
        FROM user_peers
        ORDER BY callsign ASC
    )", {}, [this, &conn](sqlite3_stmt *stmt) -> bool {
        qint64 callsign = sqlite3_column_int64(stmt, 0);
        bool archived = sqlite3_column_int(stmt, 1);
        const QString nickname = conn.column_qstring(stmt, 2);
        const QString notes = conn.column_qstring(stmt, 3);

        // Add to flat list
        callsignToEntriesFlat[callsign] = entriesFlat.size();
        entriesFlat.append(Peer {
            true,
            callsign,
            archived,
            nickname,
            notes,
            false
        });

        return true;
    })) {
        return false;
    }

    return true;
}

qsizetype Peerinomicon::getFlatSize() const {
    return this->entriesFlat.size();
}

const Peer &Peerinomicon::getFlat(qsizetype flatIdx) const {
    return this->entriesFlat[flatIdx];
}

const std::optional<Peer> Peerinomicon::get(qint64 callsign) const {
    if(auto it = this->callsignToEntriesFlat.constFind(callsign); it != this->callsignToEntriesFlat.cend()) {
        return this->entriesFlat[it.value()];
    }
    return std::nullopt;
}

bool Peerinomicon::rename(qint64 callsign, const QString &nickname) {
    // Lookup
    auto it = this->callsignToEntriesFlat.constFind(callsign);
    if(it == this->callsignToEntriesFlat.cend()) {
        return false;
    }
    qsizetype flatIdx = it.value();
    Peer &peer = this->entriesFlat[flatIdx];
    if(nickname == peer.nickname) {
        // no-op
        emit this->dataChanged(flatIdx, flatIdx);
        return true;
    }

    // SQL
    // TODO specialize this so we don't redudantly pass notes back into the database
    this->upsert(callsign, nickname, peer.notes);

    // Flat
    peer.resident = true;
    peer.nickname = nickname;

    // Residents
    this->nonResidentCallsigns.remove(callsign);

    emit this->dataChanged(flatIdx, flatIdx);

    return true;
}

bool Peerinomicon::clearOnline() {
    for(auto callsign : this->onlineCallsigns) {
        auto it = this->callsignToEntriesFlat.constFind(callsign);
        if(it != this->callsignToEntriesFlat.cend()) {
            qsizetype flatIdx = *it;
            Peer &peer = this->entriesFlat[flatIdx];
            peer.online = false;
            if(peer.resident) {
                emit this->dataChanged(flatIdx, flatIdx);
            } else {
                // Exchange with the last entry to avoid shuffling an entire vector
                if(flatIdx != this->entriesFlat.size() - 1) {
                    this->entriesFlat[flatIdx] = this->entriesFlat.back();
                    this->callsignToEntriesFlat[this->entriesFlat[flatIdx].callsign] = flatIdx;
                    emit this->dataChanged(flatIdx, flatIdx);
                }
                emit this->beginRemoveRows(this->entriesFlat.size() - 1, this->entriesFlat.size() - 1);
                this->callsignToEntriesFlat.remove(callsign);
                this->nonResidentCallsigns.remove(callsign);
                this->entriesFlat.pop_back();
                emit this->endRemoveRows();

            }
        } else {
            return false;
        }
    }

    this->onlineCallsigns.clear();

    return true;
}

bool Peerinomicon::markOnline(qint64 callsign) {
    auto it = this->callsignToEntriesFlat.constFind(callsign);

    if(it != this->callsignToEntriesFlat.cend()) {
        Peer &peer = this->entriesFlat[*it];
        peer.online = true;
        emit this->dataChanged(*it, *it);
    } else {
        qsizetype flatIdx = this->entriesFlat.size();
        this->callsignToEntriesFlat[callsign] = flatIdx;
        emit this->beginInsertRows(flatIdx, flatIdx);
        this->entriesFlat.append(Peer {
            false,
            callsign,
            false,
            "",
            "",
            true
        });
        this->nonResidentCallsigns.insert(callsign);
        emit this->endInsertRows();
    }
    this->onlineCallsigns.insert(callsign);

    return true;
}

bool Peerinomicon::upsert(qint64 callsign, const QString &nickname, const QString &notes) {
    return this->db->getConn().exec(this->prepUpsert, {
        { ":callsign", callsign },
        { ":nickname", nickname },
        { ":notes", notes },
    });
}
