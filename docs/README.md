# 项目文档

`docs/` 是仓库内的版本化文档源，包含面向用户的 Wiki 草稿与仅供产品/工程团队使用的设计资料。它不是自动发布的公共 Wiki。

## 面向用户的 Wiki 草稿

- [Wiki 首页](wiki/Home.md)
- [用户指南](wiki/USER_GUIDE.md)：登录、提问、会话历史、医疗安全与隐私注意事项。

GitHub Wiki 是独立于本代码仓库的页面空间。本仓库的 `docs/wiki/` 是唯一版本化来源，不自动同步；只有所有者明确授权发布后，才将审核过的内容同步至 Wiki。公开发布前须按实际部署检查功能可用性、地区、联络方式和隐私政策。工程规范、未确认设计和内部地址不属于用户 Wiki。

## 按任务阅读

| 任务 | 首选入口 |
|---|---|
| 了解产品范围与流程 | [产品规格](product/PRODUCT_SPEC.md)、[MVP 范围](product/MVP_SCOPE.md)、[用户流程](product/USER_WORKFLOWS.md) |
| 理解架构与内部接口 | [架构与组件边界](architecture/README.md)、[内部接口](architecture/INTERNAL_API.md) |
| 查决策背景 | [ADR 当前基线与索引](decisions/README.md) |
| 查看阶段实施状态与差距 | [实施基线](workflow/IMPLEMENTATION_BASELINE.md) |
| 改数据模型或迁移 | [数据模型](data/DATA_MODEL.md)、[ADR-03](decisions/ADR-03-data-storage-and-migrations.md) |
| 改身份、授权或医疗数据 | [身份与访问控制 ADR](decisions/ADR-07-identity-auth-and-access-control.md)、[医疗安全](security/MEDICAL_SAFETY.md)、[隐私与保留](security/PRIVACY_AND_RETENTION.md) |
| 改 Agent 行为 | [Agent 运行时](agent/AGENT_RUNTIME.md)、[工具策略](agent/TOOL_POLICY.md)、[评估](agent/EVALUATION.md) |
| 开发、验证或运维 | [本地开发](operations/LOCAL_DEVELOPMENT.md)、[测试策略](testing/TEST_STRATEGY.md)、[配置](operations/CONFIGURATION.md)、[部署边界](operations/DEPLOYMENT.md) |

## 权威来源与 AI 上下文

- 对外 API、SSE 事件、错误码和数据结构：以根目录 [`contracts/`](../contracts/README.md) 为准。
- 决策缘由：以 [`decisions/`](decisions/README.md) 中的 ADR 为准；当前架构和接口形状以架构文档与合同为准。
- 功能是否实现：检查对应源码、测试和 CI 结果；产品规格与 ADR 是意图和约束，不代表实现或验收已完成。
- AI 编码任务：先读根目录 [`AGENTS.md`](../AGENTS.md) 和受影响模块的 `TECHDOC.md`，再按本页任务表选读相关资料；不要把整个 `docs/` 当作每次任务都必须加载的提示词。

## 内部资料目录

| 目录 | 内容 |
|---|---|
| `product/` | 产品规格、MVP 范围、用户流程 |
| `architecture/` | 组件职责、依赖方向、内部接口 |
| `decisions/` | 选择背景、取舍和复审条件（ADR） |
| `data/` | 逻辑数据模型 |
| `security/` | 威胁、医疗安全、隐私边界 |
| `agent/` | 运行时、工具策略、评估原则 |
| `operations/` | 配置、限制、本地开发、部署、可观测性 |
| `testing/` | 测试策略与人工验收 |
| `workflow/` | 仓库协作流程与实施基线 |
| `migration/` | 旧项目的只读参考映射 |
| `diagrams/` | 架构与流程图源文件 |

这些资料仍对应明确的产品、架构、安全、实施或运维主题；本次未发现已被新决策取代、适合归档的内容。新增、替代或归档文档时，请同步更新本索引和反向链接。
