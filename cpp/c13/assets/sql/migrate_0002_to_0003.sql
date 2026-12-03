PRAGMA application_id = 0x0C13FE56;
PRAGMA user_version = 3;

DELETE FROM meta_completion_flags
WHERE key='transmissionProcessor.regenerateMemoTransmissions';
