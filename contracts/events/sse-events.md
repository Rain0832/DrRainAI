# SSE 事件合同（v1.0.0）

- 适用端点：`GET /v1/runs/{run_id}/events`（见 `contracts/openapi/openapi.yaml`）。
- 错误码：`contracts/ERROR_CODES.md`；超时与限制：`docs/operations/TIMEOUTS_AND_LIMITS.md`。
- 字段结构以 `contracts/json-schema/run-event.schema.json` 为机器可校验的唯一来源；本文件描述语义。

事件均为 UTF-8 JSON，SSE `event` 名与 JSON `type` 一致。`request_id`、`run_id` 用于关联；不得在事件中放入凭据或不必要的健康信息。

每帧格式为 `id: <event_id>`、`event: <type>`、`data: <JSON>`，以空行结束。心跳为每 15s 的 `: ping` 注释帧，客户端忽略。API 路径采用 `/v1`；不兼容字段、必填字段或事件语义变更需新主版本。向现有事件添加可选字段仅在消费者忽略未知可选字段并通过合同测试后视为兼容。未知事件不得解释为成功；客户端应将其作为协议错误处理，不得显示成功终态。

### 事件

| `event` / `type` | 负载 | 规则 |
|---|---|---|
| `run.started` | `status` | 每次运行至多一个，先于输出 |
| `message.delta` | `text` | 有序增量；部分文本不是完整结果 |
| `tool.started` | `tool_name` | 仅在工具获批、允许且授权后发出；不含秘密参数 |
| `tool.completed` | `tool_name`、安全摘要 | 成功工具结束 |
| `tool.failed` | `tool_name`、安全 `error` | 工具失败；不暴露内部敏感细节 |
| `run.completed` | 最终 `message_id` | 仅 Core 确认持久化后发出 |
| `run.failed` | `error` | 无法成功完成；`retryable` 由服务判定 |
| `run.cancelled` | `reason` | 取消已生效或运行已停止 |

`error` 使用 `ERROR_CODES.md` 中的稳定机器码、安全短消息与 `retryable`。REST 错误为 `application/problem+json`，含 `type/title/status/code/detail/request_id`；不返回堆栈或供应商原始错误。

### 可靠性语义

- Core 先校验身份与资源所有权并持久化用户消息与运行，再启动 Agent。
- 运行成功时先持久化 assistant 结果，再发送 `run.completed`。持久化失败发送 `run.failed`（`PERSISTENCE_FAILED`）。
- 失败或取消后，Core 持久化空内容、`state=failed` 的 assistant 占位消息；部分输出不写入历史（策略 A）。
- 客户端断连触发尽力取消；总超时、模型/工具超时与取消生效窗口按 `docs/operations/TIMEOUTS_AND_LIMITS.md`。
- Agent/工具错误不得被伪装为成功；仅对幂等且可重试操作按预算重试。
- 请求重试使用 `Idempotency-Key`：作用域=用户+端点，保留 24h，同键同体重放返回首次结果（同 `run_id`），同键不同体或处理中重复返回 409 `IDEMPOTENCY_CONFLICT`；未携带键不保证幂等。
- 重放不支持：`Last-Event-ID` 被忽略；断点恢复与恰好一次语义不存在，不得依赖。
- 每次运行恰好一个终态；输出顺序为 started → 增量/工具事件 → 单一终态（completed、failed 或 cancelled）。
