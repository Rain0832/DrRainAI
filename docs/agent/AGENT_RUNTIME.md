# Agent 运行时



**已批准（ADR-05）：**Python 单 Agent 有界执行。Agent 不持有业务真相，不直接连接 Core 数据库，也不因模型请求自动获得权限。

### 状态与终止

状态：`accepted → validating → running → finalizing → completed | failed | cancelled`；工具调用是 `running` 的受控子状态。每次运行最多一个终态。Core 确认 assistant 消息持久化后才允许 `completed`。

### 资源与取消

- 最大迭代数、总运行超时、单模型调用超时及输出上限按 [超时与限制](../operations/TIMEOUTS_AND_LIMITS.md) 默认值；预算终止原因使用稳定错误码。
- 模型访问经单一 ProviderAdapter 接口（首发豆包/火山方舟）；接口为 OpenAI 兼容：`POST /api/v3/chat/completions`，Bearer 鉴权，`model` 为版本化 ID（如 `doubao-seed-2-1-pro-260628`），支持 `reasoning_effort`（minimal/low/medium/high，默认 high）。
- 若供应商提供可测量用量，应记录模型调用次数/令牌或成本估计及预算终止原因；不得假称精确成本。
- 超预算、超时、客户端取消、工具拒绝/失败均进入明确终态；取消传播尽力而为。
- `run_id`、`request_id` 和 trace 标识贯穿 Gateway、Core、Agent；不得用患者文本充当标识。

### 工具、重试和错误

- 默认不启用工具。每个工具须有 allowlist、版本化输入/输出 schema、调用方权限检查、最小权限、超时和安全审计。
- 模型给出的工具参数是非可信输入；先验证 schema，再由可信服务判权。
- 仅对明确可重试且幂等的调用重试，并受次数/时间预算约束；有副作用调用须幂等键或人工确认。
- 对外使用稳定错误码及脱敏信息；内部堆栈和供应商原始错误不得透传。
- 模型/工具失败或持久化失败不得发成功事件。失败或取消按策略 A 由 Core 持久化空内容 `state=failed` 占位消息；部分输出不入库，错误码见 `contracts/ERROR_CODES.md`。
