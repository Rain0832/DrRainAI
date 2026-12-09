# Agent Runtime 技术规范

## 职责与边界

Agent Runtime 执行受限模型调用并向 Gateway 提供内部 SSE。运行状态仅用于协调生成和事件订阅；Core 是身份、授权、运行持久化与业务数据的权威。Agent 不连接 PostgreSQL、不独立授权、不持有用户会话凭据。MVP 不启用工具或证据检索。

内部协议以 [`docs/architecture/INTERNAL_API.md`](../../docs/architecture/INTERNAL_API.md) 为准；公开事件以 [`contracts/events/sse-events.md`](../../contracts/events/sse-events.md) 和 [`contracts/json-schema/run-event.schema.json`](../../contracts/json-schema/run-event.schema.json) 为准。内部 `run.result` 仅交给 Gateway，不属于公开 SSE 事件。

## 源码布局

| 路径 | 职责 |
|---|---|
| `src/drrain_agent/server.py`、`__main__.py` | 回环 HTTP 服务、内部路由与进程入口 |
| `src/drrain_agent/app.py` | 运行状态、订阅、取消、上下文限制与生成协调 |
| `src/drrain_agent/providers.py` | `ProviderProtocol`、确定性 Mock 与可选豆包 Provider |
| `src/drrain_agent/events.py` | 事件封装和时间戳 |
| `src/drrain_agent/config.py` | 环境配置读取与供应商必需项校验 |
| `tests/` | 标准库 `unittest` 单元与 HTTP 测试 |

维持现有 Python 包布局和标准库优先原则；增加依赖或新运行能力前先更新本规范及相关合同。

## 运行与安全不变量

- Provider 通过 `ProviderProtocol.stream(messages)` 按序产出文本增量；供应商错误转换为稳定、脱敏的运行错误。
- Mock 是默认 Provider；豆包仅在显式选择且 API Key、模型 ID 均由受控环境提供时启动。缺少必需配置必须失败，不得回退或记录密钥。
- 单次运行最多接收 20 条上下文消息；按 8000 token 估算裁剪上下文，单条消息不得超过 20000 字符。运行/模型超时和预算遵循 [`docs/operations/TIMEOUTS_AND_LIMITS.md`](../../docs/operations/TIMEOUTS_AND_LIMITS.md)。
- 每次运行至多一个终态；先发送 `run.started`，再发送有序增量，最后由内部 `run.result` 交付 Gateway。Agent 不得直接声称持久化成功。
- 断连和取消尽力停止生成；终态可供晚到订阅者单发，但不重放增量，不依赖 `Last-Event-ID`。
- 当前每次运行仅调用一次 Provider，符合最多 8 次模型调用的限制；`BUDGET_EXCEEDED` 在此路径上不可达。
- 不得为测试而引入无产品需求的调用循环；若新增多轮调用，须实现可测预算终止并同步合同/测试。
- 日志不得记录消息正文、凭据或供应商原始错误；测试仅使用合成内容与 Mock。

## 配置与验证

配置名与默认值见 [`docs/operations/CONFIGURATION.md`](../../docs/operations/CONFIGURATION.md)。

```sh
PYTHONPATH=apps/agent-runtime/src python3 -m unittest discover -s apps/agent-runtime/tests
```

新增或调整运行事件时，运行 `python3 tools/check_contracts.py`，并覆盖事件顺序、唯一终态、取消/超时和错误脱敏；跨服务行为由集成测试验证。
