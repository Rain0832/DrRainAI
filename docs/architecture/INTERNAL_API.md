# 内部接口（v1）

面向本仓库进程间通信；**不属于对外合同**。对外唯一来源为 `contracts/`（含 `contracts/openapi/openapi.yaml`）。全部内部接口仅绑定回环地址（`127.0.0.1`），禁止直接暴露。

## 通用

- 调用方自行组装只读请求；所有写操作的授权与所有权校验在 Core 完成；模型输出与工具请求不是授权依据。
- `X-Request-ID` 由 Gateway 校验/生成并透传；Core/Agent 原样回显。
- 错误统一 `application/problem+json`（`type`/`title`/`status`/`code`/`request_id`/`detail?`），`code` 与 `contracts/ERROR_CODES.md` 一致。
- 会话令牌仅经 `X-Session-Token` 头在 Gateway → Core 间传递（取自 `__Host-drrain_session` Cookie）；Core 是校验权威。内部接口不得记录正文、令牌与凭据。

## Gateway → Core（`/internal/v1/*`）

| 方法 路径 | 请求 | 成功响应 | 失败 |
|---|---|---|---|
| `POST /internal/v1/auth/login` | `{identifier, password}` | `200 {principal, session_token, csrf_token}` | `400`、`401 AUTH_INVALID_CREDENTIALS`、`423 AUTH_LOCKED` |
| `POST /internal/v1/auth/logout` | 会话头 | `204` | `401 AUTH_REQUIRED` |
| `GET /internal/v1/auth/me` | 会话头 | `200 Principal` | `401` |
| `GET /internal/v1/conversations?limit&cursor` | 会话头 | `200 ConversationList` | `400`、`401` |
| `POST /internal/v1/conversations` | 会话头 + `Idempotency-Key` | `201 Conversation` | `400`、`401`、`403`、`409 IDEMPOTENCY_CONFLICT` |
| `GET /internal/v1/conversations/{id}/messages?limit&cursor` | 会话头 | `200 MessageList` | `400`、`401`、`404 NOT_FOUND` |
| `POST /internal/v1/conversations/{id}/runs` | 会话头 + `Idempotency-Key` + `{message}` | `202 {run_id, events_url, status:"accepted", agent_request}` | `400`、`401`、`404`、`409` |
| `GET /internal/v1/runs/{id}/authorize` | 会话头 | `200 {status, request_id, error_code?, message_id?}` | `401`、`404 RUN_NOT_FOUND` |
| `POST /internal/v1/runs/{id}/cancel` | 会话头 | `202` | `401`、`404 RUN_NOT_FOUND`、`409 RUN_ALREADY_TERMINAL` |
| `POST /internal/v1/runs/{id}/finalize` | `{outcome, content?, error_code?}` | `200 {status, message_id?}` | `400`、`404 RUN_NOT_FOUND` |

- `Principal`/`Conversation`/`Message`/`ConversationList`/`MessageList` 的 JSON 形状与 `contracts/openapi/openapi.yaml` 一致。
- 创建运行的幂等：作用域=用户+会话端点、保留 24h；同键同体重放返回同一 `run_id` 与同一 `agent_request`；同键不同体或处理中重复返回 `409`。未携带键不保证幂等。
- `agent_request` 是 Gateway 转交 Agent 的载荷（`run_id`、`conversation_id`、`principal_id`、`trigger_message_id`、`request_id`、`messages[{role, content}]`），不返回给 Web。
- `finalize` 语义：`completed` 时 `content` 必填（≤20000 字符），Core 持久化 assistant 消息并返回 `message_id`；`failed`/`cancelled` 落空内容 `state=failed` 占位消息（策略 A，部分输出不入库）；每次运行至多一次终态切换，重复调用幂等并返回当前状态。
- `cancel` 语义：Core 立即置 `cancelled` 终态并落占位（≤5s 生效）；Gateway 另行尽力通知 Agent 停止生成。
- `authorize` 语义：校验会话对该运行的所有权；返回运行状态与原始 `request_id`，终态时附 `error_code`（failed）或已持久化消息的 `message_id`（completed），供 Gateway 直接合成终态事件（不再连接 Agent）。

## Gateway → Agent（`/internal/v1/*`）

| 方法 路径 | 请求 | 响应 |
|---|---|---|
| `POST /internal/v1/runs` | `agent_request` 原样 | `202 {run_id, status:"accepted"}`；重复 `run_id` 幂等成功；非法 `400` |
| `GET /internal/v1/runs/{id}/events` | — | `200 text/event-stream`；未知运行 `404 RUN_NOT_FOUND` |
| `POST /internal/v1/runs/{id}/cancel` | `{reason}` | `202`；未知运行 `404` |
| `GET /healthz` | — | `200 {service:"agent", status:"ok"}` |

## Agent 事件（Agent → Gateway）

- `run.started`、`message.delta`（及未来的 `tool.*`）与 `contracts/events/sse-events.md` 同形；Gateway 校验封装字段后转发。
- 内部终态事件（**不转发**）：`run.result`，`data` 为下列之一：
  - `{status:"completed", content}`
  - `{status:"failed", error:{code, message, retryable}}`
  - `{status:"cancelled", reason}`
- 触发与重放：首个订阅者连接时触发 kickoff；不支持重放（`Last-Event-ID` 忽略）；终态事件缓存供晚到订阅者单发；无订阅者且连接断开时尽力取消。

## Gateway 终态翻译（对 Web 可见）

- `run.result completed` → Gateway 调 Core `finalize(completed, content)`（超时 10s）→ 成功发 `run.completed {message_id}`；Core 失败或被拒发 `run.failed {PERSISTENCE_FAILED}`。
- `run.result failed` → Core `finalize(failed, error_code)` → 发 `run.failed {error}`。
- `run.result cancelled` → Core `finalize(cancelled)` → 发 `run.cancelled {reason}`。
- Agent 启动失败 → Core `finalize(failed, INTERNAL)` → 对 Web 返回 `500 INTERNAL` 并同时落占位消息。
