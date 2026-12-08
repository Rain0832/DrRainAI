-- 迁移版本记录：0001 已应用后执行本文件。
BEGIN;

CREATE TABLE schema_migrations (
    version integer PRIMARY KEY,
    name    text NOT NULL
);

INSERT INTO schema_migrations (version, name)
VALUES
    (1, '0001_init'),
    (2, '0002_schema_migrations');

COMMIT;
