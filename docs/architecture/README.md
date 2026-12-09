# 架构与组件边界

本目录说明系统职责、依赖方向、内部通信和技术选择。面向用户的说明见 [`docs/wiki/`](../wiki/Home.md)，决策缘由见 [`docs/decisions/`](../decisions/README.md)。

| 主题 | 文档 | 作为事实来源的内容 |
|---|---|---|
| 系统架构与技术栈 | [ARCHITECTURE.md](ARCHITECTURE.md) | 组件职责、依赖方向、选型和运行边界 |
| 进程间协议 | [INTERNAL_API.md](INTERNAL_API.md) | Gateway、Core、Agent 的内部接口 |

模块实现边界见 [Gateway 技术规范](../../apps/api-gateway/TECHDOC.md)、[Agent 技术规范](../../apps/agent-runtime/TECHDOC.md)、[Web 技术规范](../../apps/web/TECHDOC.md) 和 [Core 技术规范](../../apps/core-service/TECHDOC.md)。

对外 HTTP API、错误码和 SSE 事件以仓库根目录 [`contracts/`](../../contracts/README.md) 为准；架构文档不替代机器可校验合同。
