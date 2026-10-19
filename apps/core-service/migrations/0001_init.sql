-- 0001_init.sql
-- DrRainAI Core 初始表结构：docs/data/DATA_MODEL.md（ADR-03 / ADR-07）
--
-- 执行方式（开发与 CI）：
--   psql "$CORE_DATABASE_URL" -v ON_ERROR_STOP=1 -f apps/core-service/migrations/0001_init.sql
--
-- 说明：
-- - 平台租户 ID 固定为 00000000-0000-4000-8000-000000000001，供患者平台级会话使用；
-- - 迁移执行器尚未定稿（ADR-03），本文件保持可由 psql 直接重放校验；
-- - 约束与注释随合同 v1.0.0；策略 A（失败占位消息）由应用层保证。

BEGIN;

-- 租户：医院即租户；平台租户唯一
CREATE TABLE tenants (
    tenant_id   uuid PRIMARY KEY,
    tenant_type text NOT NULL CHECK (tenant_type IN ('platform', 'hospital')),
    name        text NOT NULL,
    created_at  timestamptz NOT NULL DEFAULT now()
);
CREATE UNIQUE INDEX tenants_platform_unique ON tenants (tenant_type) WHERE tenant_type = 'platform';

-- 主体：全局自然人；不存明文凭据
CREATE TABLE principals (
    principal_id    uuid PRIMARY KEY,
    identifier      text NOT NULL UNIQUE,
    display_name    text NOT NULL,
    password_hash   text NOT NULL,
    status          text NOT NULL DEFAULT 'active' CHECK (status IN ('active', 'disabled')),
    failed_attempts int NOT NULL DEFAULT 0,
    last_failed_at  timestamptz,
    locked_until    timestamptz,
    created_at      timestamptz NOT NULL DEFAULT now()
);

-- 成员关系：角色限定于租户
CREATE TABLE memberships (
    principal_id uuid NOT NULL REFERENCES principals (principal_id) ON DELETE CASCADE,
    tenant_id    uuid NOT NULL REFERENCES tenants (tenant_id),
    role         text NOT NULL CHECK (role IN ('patient', 'doctor', 'hospital_admin', 'platform_admin')),
    created_at   timestamptz NOT NULL DEFAULT now(),
    PRIMARY KEY (principal_id, tenant_id)
);

-- 认证会话：仅存令牌哈希；空闲 7 天 / 绝对 30 天；登出或改密全撤销
CREATE TABLE auth_sessions (
    session_id          uuid PRIMARY KEY,
    principal_id        uuid NOT NULL REFERENCES principals (principal_id) ON DELETE CASCADE,
    token_hash          text NOT NULL UNIQUE,
    created_at          timestamptz NOT NULL DEFAULT now(),
    last_seen_at        timestamptz NOT NULL DEFAULT now(),
    idle_expires_at     timestamptz NOT NULL,
    absolute_expires_at timestamptz NOT NULL,
    revoked_at          timestamptz
);
CREATE INDEX auth_sessions_principal_idx ON auth_sessions (principal_id);

-- 会话（房间）：患者 1:1 会话为平台级
CREATE TABLE conversations (
    conversation_id uuid PRIMARY KEY,
    tenant_id       uuid NOT NULL REFERENCES tenants (tenant_id),
    created_by      uuid NOT NULL REFERENCES principals (principal_id),
    created_at      timestamptz NOT NULL DEFAULT now(),
    last_message_at timestamptz
);
CREATE INDEX conversations_recent_idx ON conversations (last_message_at DESC NULLS LAST, conversation_id DESC);

-- 参与者：AI 为显式参与者（type=assistant 时无 principal_id）
CREATE TABLE participants (
    participant_id   uuid PRIMARY KEY,
    conversation_id  uuid NOT NULL REFERENCES conversations (conversation_id) ON DELETE CASCADE,
    participant_type text NOT NULL CHECK (participant_type IN ('principal', 'assistant')),
    principal_id     uuid REFERENCES principals (principal_id),
    created_at       timestamptz NOT NULL DEFAULT now(),
    CHECK ((participant_type = 'principal') = (principal_id IS NOT NULL))
);
CREATE INDEX participants_principal_idx ON participants (principal_id);
CREATE INDEX participants_conversation_idx ON participants (conversation_id);
CREATE UNIQUE INDEX participants_single_assistant ON participants (conversation_id) WHERE participant_type = 'assistant';

-- 消息：state=completed|failed；失败/取消占位消息内容为空串（策略 A）
CREATE TABLE messages (
    message_id            uuid PRIMARY KEY,
    conversation_id       uuid NOT NULL REFERENCES conversations (conversation_id) ON DELETE CASCADE,
    sender_type           text NOT NULL CHECK (sender_type IN ('principal', 'assistant')),
    sender_principal_id   uuid REFERENCES principals (principal_id),
    addressed_type        text NOT NULL CHECK (addressed_type IN ('principal', 'assistant')),
    addressed_principal_id uuid REFERENCES principals (principal_id),
    content               text NOT NULL DEFAULT '',
    state                 text NOT NULL CHECK (state IN ('completed', 'failed')),
    run_id                uuid,
    created_at            timestamptz NOT NULL DEFAULT now(),
    CHECK ((sender_type = 'principal') = (sender_principal_id IS NOT NULL)),
    CHECK ((addressed_type = 'principal') = (addressed_principal_id IS NOT NULL))
);
CREATE INDEX messages_conversation_idx ON messages (conversation_id, created_at, message_id);
-- 每次运行至多一条 assistant 终态消息（幂等写入冲突兜底）
CREATE UNIQUE INDEX messages_run_unique ON messages (run_id) WHERE run_id IS NOT NULL;

-- 运行：至多一个终态；正文不写入日志
CREATE TABLE runs (
    run_id             uuid PRIMARY KEY,
    conversation_id    uuid NOT NULL REFERENCES conversations (conversation_id),
    trigger_message_id uuid NOT NULL REFERENCES messages (message_id),
    principal_id       uuid NOT NULL REFERENCES principals (principal_id),
    request_id         text NOT NULL DEFAULT '',
    status             text NOT NULL CHECK (status IN ('accepted', 'running', 'completed', 'failed', 'cancelled')),
    provider           text,
    usage              jsonb,
    error_code         text,
    created_at         timestamptz NOT NULL DEFAULT now(),
    started_at         timestamptz,
    finished_at        timestamptz
);
CREATE INDEX runs_conversation_idx ON runs (conversation_id, created_at);

-- 幂等键：作用域=用户+端点；保留 24h
CREATE TABLE idempotency_keys (
    idempotency_key_id uuid PRIMARY KEY,
    principal_id       uuid NOT NULL REFERENCES principals (principal_id) ON DELETE CASCADE,
    endpoint           text NOT NULL,
    idem_key           text NOT NULL,
    request_hash       text NOT NULL,
    status             text NOT NULL CHECK (status IN ('in_progress', 'completed')),
    response_status    int,
    response_body      text,
    created_at         timestamptz NOT NULL DEFAULT now(),
    expires_at         timestamptz NOT NULL,
    UNIQUE (principal_id, endpoint, idem_key)
);
CREATE INDEX idempotency_expiry_idx ON idempotency_keys (expires_at);

-- 审计记录：仅必要元数据，不复制消息正文
CREATE TABLE audit_records (
    audit_id     uuid PRIMARY KEY,
    principal_id uuid,
    action       text NOT NULL,
    object_type  text NOT NULL,
    object_id    text,
    result       text NOT NULL,
    tenant_id    uuid,
    created_at   timestamptz NOT NULL DEFAULT now()
);

-- 平台租户（固定 ID，供患者平台级会话与手工建号使用）
INSERT INTO tenants (tenant_id, tenant_type, name)
VALUES ('00000000-0000-4000-8000-000000000001', 'platform', 'platform');

COMMIT;
