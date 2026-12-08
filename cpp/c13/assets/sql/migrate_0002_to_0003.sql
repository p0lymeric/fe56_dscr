PRAGMA application_id = 0x0C13FE56;
PRAGMA user_version = 3;

DROP TABLE meta_completion_flags;

-- Meta state
CREATE TABLE meta_completion_flags( -- Flags for post-migration and one-time tasks
    key TEXT NOT NULL PRIMARY KEY,
    revision INTEGER NOT NULL
) STRICT, WITHOUT ROWID;

-- User data
CREATE TABLE user_peers( -- Notes on a particular callsign
    callsign INTEGER PRIMARY KEY,
    archived INTEGER NOT NULL, -- Soft deletion with recovery
    nickname TEXT NOT NULL,
    notes TEXT NOT NULL
) STRICT;

CREATE TABLE user_documents( -- Saved signal or note documents
    id INTEGER PRIMARY KEY,
    archived INTEGER NOT NULL, -- Soft deletion with recovery
    mtime_posix_ms INTEGER NOT NULL,
    displayname TEXT NOT NULL,
    document TEXT NOT NULL,
    CHECK(json_valid(document) AND json_type(document) = 'object')
) STRICT;
