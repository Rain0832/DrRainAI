# 超时与限制（v1.0.0）

- 实现以本表为默认值；数值变更须同步 `contracts/` 与本文。

## 超时

| 链路 | 阶段 | 超时 |
|---|---|---|
| Web → Gateway | 普通请求（非 SSE） | 15s |
| Gateway → Core | 建连 | 2s |
| Gateway → Core | 普通请求 | 5s |
| Gateway → Core | 持久化写 | 10s |
| Gateway → Agent | 建连 | 2s |
| Gateway → Agent | SSE 响应头及首个完整事件 | 合计 30s |
| Gateway → Agent | 事件间隔 | 60s |
| Gateway → Agent | 单次运行总时长 | 300s |
| Agent → 模型 | 首 token | 30s |
| Agent → 模型 | 单次调用 | 120s |
| Core → PostgreSQL | 单语句 | 5s |
| 取消 | 取消请求到运行停止 | ≤5s |

## 预算与限制

| 项 | 值 |
|---|---|
| 单次运行模型调用上限 | 8 次 |
| AI 上下文 | 最近 20 条消息或 8000 token，先到为准 |
| 单条消息长度 | 20000 字符 |
| 分页 `limit` | 默认 50，上限 200 |
| 登录限流 | 每 IP 与每登录标识各 10 次/分钟（固定窗口，超限 429 `RATE_LIMITED`） |
| SSE 心跳 | `: ping` 注释帧，每 15s |

## 规则

- 超时必须产生明确终态（`run.failed` 或 REST 错误码），不得无限等待。
- 超时与预算终止原因使用 `contracts/ERROR_CODES.md` 中的稳定错误码。
- 取消为尽力而为；生效窗口上限见上表。
