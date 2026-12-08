# 架构

### 状态

逻辑架构已随 ADR-02 批准，仓库处于分阶段实施中。本文记录目标职责与边界；具体实现和验证状态以代码、CI 与测试记录为准。不引入 Kubernetes、消息总线、服务网格、独立向量库或容器要求。

### 技术栈

| 层 | 选型 | 职责 |
|---|---|---|
| 前端 | React + TypeScript + Vite | 交互、会话视图与 SSE 展示 |
| Gateway | Go | 网络入口、限流/超时、Cookie/CSRF 接入、SSE 代理与取消传播 |
| Core | C++20 | 领域、身份与授权、业务持久化；不承担公开网络入口与 SSE |
| Agent Runtime | Python 单 Agent | 有界运行与模型适配；不连接业务数据库 |
| 数据库 | PostgreSQL | 由 Core 独占访问的持久化存储 |
| 服务协议 | HTTP/JSON、OpenAPI、JSON Schema、SSE | 对外合同与事件以 `contracts/` 为准 |

各技术选择的背景、备选方案和取舍见 [ADR 索引](../decisions/README.md)。

### 组件

| 组件 | 职责 | 不拥有 |
|---|---|---|
| Web（React/TypeScript/Vite） | 交互、会话视图、SSE 展示 | 授权决策、密钥、业务真相 |
| Gateway（Go） | 外部 HTTP 入口、请求 ID、限流/超时、认证入口（Cookie/CSRF）、SSE 代理与取消传播 | 核心领域状态、模型策略 |
| Core（C++） | 领域规则、身份/租户/所有权权威校验、会话/消息/运行持久化边界、医疗记录与审计；后续承载计算密集模块 | 模型执行、公开网络入口、SSE/高并发网络 |
| Agent Runtime（Python） | 有界运行、模型适配（ProviderAdapter）、Phase 2 检索/工具编排 | Core 数据库直连、独立授权 |
| PostgreSQL | Core 管理的持久数据 | Agent 的直接写入 |

模型供应商：豆包（火山方舟）；OpenAI 兼容接口（已核验）；多供应商为 P1。

### 组件边界

| 组件 | 公共接口 | 允许依赖 | 配置要求 | 测试要求 |
|---|---|---|---|---|
| Web | Gateway 的 HTTP/JSON 与 SSE（`contracts/openapi/openapi.yaml`） | UI 库、共享合同 | Gateway 地址；不含服务端密钥 | 单元、交互、合同、浏览器 E2E |
| Gateway | 浏览器 HTTP/SSE；Core/Agent 内部 HTTP | Go 标准库优先、经批准客户端 | 监听/上游地址、限流/超时、密钥引用 | 单元、合同、集成、断连/超时 |
| Core | Gateway 内部 HTTP/JSON；Phase 2：Authorized Evidence API | C++ 标准库、经批准数据库驱动 | 数据库连接、服务监听、密钥引用 | 领域单元、数据库集成、授权与跨租户拒绝 |
| Agent | Gateway 运行/流协议；Phase 2 证据检索 | Python 标准库、评审通过的模型 SDK | 供应商凭据引用、超时/预算配置 | 状态机、工具合同、仿真模型 |

配置名与启动命令按实现工具确定，不在文档虚构；密钥经受控环境注入。依赖方向：Web 只依赖公开 Gateway 合同；Core 是业务与持久化权威；Agent 不直连业务数据库；共享合同只定义交换格式，不承载跨组件业务逻辑。

### 聊天事务与流

Core 先完成身份与资源授权并持久化用户消息与运行（幂等键去重），Gateway 再调用 Agent 并转发规范化事件。成功结果先由 Core 持久化再发 `completed`；失败/取消按策略 A 持久化空内容 `state=failed` 占位消息。重放不支持（`Last-Event-ID` 忽略）。语义见 [SSE 合同](../../contracts/events/sse-events.md)，超时见 [超时与限制](../operations/TIMEOUTS_AND_LIMITS.md)，错误码见 [错误码](../../contracts/ERROR_CODES.md)；进程间协议见 [内部接口](INTERNAL_API.md)。

### 图示

规范图源位于 `docs/diagrams/`：[系统上下文](../diagrams/system-context.mmd)、[容器](../diagrams/container-architecture.mmd)、[聊天时序](../diagrams/chat-sequence.mmd)、[Agent 状态机](../diagrams/agent-state-machine.mmd)、[本地部署](../diagrams/local-deployment.mmd)。
