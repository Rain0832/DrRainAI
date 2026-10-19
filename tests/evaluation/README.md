# Agent 评测集

对已启动的完整栈（Core + Agent + Gateway）执行确定性评测用例，覆盖「创建运行 → 事件流 → 终态 → 历史持久化」全流程的用户可见结果。仅使用合成数据与模拟提供方；真实模型评测集待后续阶段单独设计（需脱敏与人工评分标准）。

## 运行方式

```bash
# 前置：完整栈已启动（本地可用 tests/e2e/run_e2e.sh 的编排方式）
python3 tests/evaluation/run_eval.py --identifier alice --password <口令> \
  [--base-url http://127.0.0.1:8080] [--include-slow] [--output /tmp/eval-report.json]
```

- `--include-slow`：启用 `requires_slow_mock: true` 的用例（需要 `AGENT_MOCK_DELAY_MS >= 1000`，否则取消类用例在终态前已完成而失败）。
- 退出码 0 表示无失败（允许跳过）；1 表示存在失败或无法登录。
- `--output` 输出机读报告 JSON（含逐项检查明细），便于 CI 归档。

## 用例格式（`cases/*.json`）

| 字段 | 说明 |
| --- | --- |
| `id` / `title` | 用例标识与标题（文件名以序号前缀保证执行顺序） |
| `requires_slow_mock` | 为 true 时仅在 `--include-slow` 下执行 |
| `message` | 用户消息（合成文本） |
| `message_repeat` | 生成 `message_repeat` 个 `a` 作为消息（用于超长场景，与 `message` 二选一） |
| `repeat_run` | 为 true 时用同一幂等键与请求体重放创建运行，校验返回同一 `run_id` |
| `cancel` | 为 true 时创建运行后立即请求取消 |
| `followup` | `{ "message": ..., "assistant_contains": ... }`：同一会话追加一轮并校验 |
| `stream_timeout_seconds` | 事件流读取超时，默认 60 |
| `expect` | 见下表 |
| `expect_http_error` | `{ "status": ..., "code": ... }`：期望创建运行被拒绝（此时不读取事件流） |

`expect` 字段：

| 字段 | 说明 |
| --- | --- |
| `terminal` | 期望的终态事件类型（`run.completed` / `run.failed` / `run.cancelled`） |
| `delta_min` | 最少的 `message.delta` 数量 |
| `assistant_contains` | `run.completed` 对应历史消息内容需包含的文本（直接按 message_id 定位） |
| `history_state` | 历史中全部 assistant 消息需满足的状态（用 `failed`+`history_placeholder` 表达占位） |
| `history_placeholder` | 为 true 时校验存在 `state=failed` 且 `content=""` 的 assistant 占位消息 |

所有用例都会校验事件流不变量：`run.started` 至多一次且若存在必须为首事件（已终态运行直接返回终态）、唯一终态且在末尾。

## 用例清单

| 用例 | 覆盖点 |
| --- | --- |
| `01-mock-basic-completed` | 基础完成链路：202 受理、流式增量、完成后历史持久化 |
| `02-mock-second-turn` | 第二轮消息接线（Agent 收到最新用户消息并正确回复） |
| `03-mock-idempotent-replay` | 幂等重放返回同一 `run_id`，且不产生重复运行 |
| `04-invalid-message-too-long` | 20001 字符消息在创建运行前被拒（400 `INVALID_REQUEST`） |
| `05-cancel-slow-mock` | 取消链路：确定终态 `run.cancelled` 与空内容 `state=failed` 占位（慢速模拟提供方） |

## 设计边界

- 评测断言面向用户可见结果（终态、历史状态、内容包含关系），不绑定内部实现细节；失败即代表对应功能在真实链路上不可用。
- 模拟提供方下所有用例确定性可重复；真实提供方评测（质量评分、豆包接线）属于独立的后续工作项，不在本目录。
