# 技术栈

已批准（ADR-02、ADR-03、ADR-05）；实现依赖尚未添加，仓库当前无代码。

| 层 | 选型 | 说明 |
|---|---|---|
| 前端 | React + TypeScript + Vite | 交互式 Web 与 SSE 展示 |
| Gateway | Go | 网络入口、限流/超时、SSE 代理与取消传播 |
| 业务 Core | C++ | 领域与持久化权威；后续承载推理/图像等计算密集模块；不承担流式网络 |
| Agent Runtime | Python，单 Agent | ProviderAdapter 接口，首发豆包（火山方舟，OpenAI 兼容）；多供应商 P1 |
| 主数据库 | PostgreSQL | MVP 只用关系/文本能力，不预设 pgvector |
| API/事件 | HTTP/JSON、OpenAPI、JSON Schema、SSE | 合同见 `contracts/`，版本规则见各文件头部 |
| 本地开发 | 原生进程 | 不要求容器 |

初期不引入 Redis、RabbitMQ、独立向量库、Kafka、Kubernetes 或 gRPC；新增组件或语言必须经 ADR。
