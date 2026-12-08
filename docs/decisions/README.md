# 架构决策记录

ADR 记录重要选择的背景、备选方案、取舍、风险和复审条件。它们说明“为什么这样决定”，不是接口或实现的最新规范；当前合同以 `contracts/` 为准，当前组件职责以 `docs/architecture/` 为准。

## 当前基线速览

| 主题 | 当前决定 | 记录 |
|---|---|---|
| 仓库与旧项目 | 独立实施；旧项目只作经审查的选择性参考 | [ADR-01](ADR-01-repository-and-migration.md) |
| 组件与技术栈 | Web、Go Gateway、C++ Core、Python 单 Agent；边界见架构文档 | [ADR-02](ADR-02-service-boundaries-and-stack.md) |
| 数据库与迁移 | PostgreSQL；版本化、只前进的迁移 | [ADR-03](ADR-03-data-storage-and-migrations.md) |
| 开发与部署 | 本地按原生进程运行；生产部署方案另行评审 | [ADR-04](ADR-04-local-development-and-deployment.md) |
| Agent 与模型 | 有界单 Agent、工具默认关闭、首发豆包适配 | [ADR-05](ADR-05-agent-runtime-and-model-provider.md) |
| API 与会话 | HTTP/JSON、OpenAPI、JSON Schema、SSE；Conversation/Participant/Message | [ADR-06](ADR-06-api-contracts-and-conversation-model.md) |
| 身份与授权 | 不透明会话、租户隔离；授权由 Core 执行 | [ADR-07](ADR-07-identity-auth-and-access-control.md) |
| 医疗证据 | 仅 Core 授权后的 Published 证据；Phase 2 实施 | [ADR-08](ADR-08-medical-data-and-evidence.md) |

## 决策记录

保留逐篇记录是为了让单项决策可被引用、复审和追加历史；不要把它们压成一篇难以局部更新的长文。若决策被替代，保留原 ADR 并标记其状态，再新增记录说明替代关系。

| ADR | 主题 | 状态 |
|---|---|---|
| [01](ADR-01-repository-and-migration.md) | 独立仓库与旧项目迁移 | 已批准 |
| [02](ADR-02-service-boundaries-and-stack.md) | 服务边界与技术栈 | 已批准 |
| [03](ADR-03-data-storage-and-migrations.md) | 数据存储与迁移 | 已批准 |
| [04](ADR-04-local-development-and-deployment.md) | 本地开发与部署 | 已批准 |
| [05](ADR-05-agent-runtime-and-model-provider.md) | Agent 运行时与模型供应商 | 已批准 |
| [06](ADR-06-api-contracts-and-conversation-model.md) | 接口合同与会话模型 | 已批准 |
| [07](ADR-07-identity-auth-and-access-control.md) | 身份、认证与访问控制 | 已批准 |
| [08](ADR-08-medical-data-and-evidence.md) | 医疗数据与授权证据 | 已批准（实现推迟至 Phase 2） |
