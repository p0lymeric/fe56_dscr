PRAGMA main.application_id = 0x0C13FE56;
PRAGMA main.user_version = 4;

-- Per connection pragmas
-- PRAGMA foreign_keys = ON;

-- User data
CREATE TABLE main.user_peers( -- Notes on a particular callsign
    callsign INTEGER PRIMARY KEY,
    archived INTEGER NOT NULL, -- Soft deletion with recovery
    nickname TEXT NOT NULL,
    notes TEXT NOT NULL
) STRICT;

CREATE TABLE main.user_dictionary( -- The translation dictionary
    signal INTEGER PRIMARY KEY,
    archived INTEGER NOT NULL, -- Soft deletion with recovery
    descr TEXT NOT NULL,
    fmt_before INTEGER NOT NULL,
    fmt_after INTEGER NOT NULL,
    fmt_break_on_double INTEGER NOT NULL
) STRICT;

CREATE TABLE main.user_translations( -- A historical ID to word association in the dictionary
    signal INTEGER NOT NULL,
    revision INTEGER NOT NULL,
    mtime_posix_ms INTEGER NOT NULL, -- Use to display modification time
    word TEXT NOT NULL,
    PRIMARY KEY(signal, revision),
    FOREIGN KEY(signal) REFERENCES user_dictionary(signal) ON DELETE RESTRICT
) STRICT, WITHOUT ROWID;

CREATE TABLE main.user_documents( -- Saved signal or note documents
    id INTEGER PRIMARY KEY,
    archived INTEGER NOT NULL, -- Soft deletion with recovery
    mtime_posix_ms INTEGER NOT NULL,
    displayname TEXT NOT NULL,
    document TEXT NOT NULL,
    CHECK(json_valid(document) AND json_type(document) = 'object')
) STRICT;

CREATE TABLE main.user_settings( -- Key-value store for trivial app settings
    key TEXT NOT NULL PRIMARY KEY,
    val ANY
) STRICT;
