# 错误码注册表（v1.0.0）

- 修改错误码须同步本表、`contracts/openapi/openapi.yaml` 与 `contracts/json-schema/run-event.schema.json`。

错误码是 REST `application/problem+json` 的 `code` 与 SSE `error.code` 的唯一权威清单。两套集合互不混用（`INTERNAL` 两者皆可）。错误信息不得包含堆栈、供应商原始错误或患者数据。

## REST 错误

| `code` | HTTP | 触发条件 |
|---|---|---|
| `AUTH_REQUIRED` | 401 | 未携带有效会话或会话已过期/被撤销 |
| `AUTH_INVALID_CREDENTIALS` | 401 | 登录凭据错误；不区分账号是否存在 |
| `AUTH_LOCKED` | 423 | 账号处于锁定期（15 分钟内 10 次失败 → 锁 15 分钟） |
| `FORBIDDEN` | 403 | 已认证但无权限；含 CSRF/Origin 校验失败与跨租户访问 |
| `NOT_FOUND` | 404 | 资源不存在或无权得知其存在 |
| `INVALID_REQUEST` | 400 | 格式、参数或请求体校验失败 |
| `RATE_LIMITED` | 429 | 触发限流 |
| `IDEMPOTENCY_CONFLICT` | 409 | 同 `Idempotency-Key` 不同请求体或重复处理中 |
| `RUN_NOT_FOUND` | 404 | 运行不存在或无权访问 |
| `RUN_ALREADY_TERMINAL` | 409 | 对已处于终态的运行请求取消 |
| `INTERNAL` | 500 | 未预期的内部错误 |

## 运行错误（SSE `error.code`）

| `code` | 触发条件 |
|---|---|
| `UPSTREAM_TIMEOUT` | 上游（Core/Agent/模型）超时 |
| `MODEL_ERROR` | 模型供应商返回错误 |
| `MODEL_TIMEOUT` | 模型调用超过首 token/单次调用超时 |
| `TOOL_REJECTED` | 工具调用未通过允许或授权检查 |
| `BUDGET_EXCEEDED` | 超出单次运行的迭代/调用预算 |
| `CANCELLED` | 取消生效 |
| `PERSISTENCE_FAILED` | 结果持久化失败 |
| `INTERNAL` | 未预期的内部错误 |

## 通用规则

- `retryable` 由服务按错误实例判定；客户端不得自动重试非幂等写请求。
- 失败或取消的运行不产生成功终态；失败占位消息策略见 `contracts/events/sse-events.md`（策略 A）。
- SSE 与 REST 的错误语义以本表为准；HTTP 状态码仅作粗略分类，程序判断应使用 `code`。
