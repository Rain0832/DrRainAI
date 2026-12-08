# 项目文档

## 面向用户的 Wiki 内容

- [DrRainAI 使用指南](product/USER_GUIDE.md)：介绍登录、提问、历史记录、医疗安全与隐私注意事项，可作为公开 Wiki 的用户手册候选。

其余内容是项目内部的产品基线、架构、决策、合同、测试与运营参考，不应直接作为用户手册发布；公开前须由所有者检查部署差异和隐私政策。

| 目录 | 内容 |
|---|---|
| `product/` | 产品规格、MVP 范围、用户流程 |
| `architecture/` | 架构（含组件边界表）与技术栈 |
| `decisions/` | ADR（01-08） |
| `data/` | 数据模型 |
| `security/` | 威胁模型、隐私与保留、医疗安全 |
| `agent/` | Agent 运行时、工具策略、评估 |
| `operations/` | 配置、超时与限制、部署、本地开发、可观测性 |
| `testing/` | 测试与观测体系、人工验收手册 |
| `workflow/` | 协作流程 |
| `migration/` | 旧项目只读参考 |
| `diagrams/` | Mermaid 图源 |

接口合同与事件格式见仓库根 `contracts/`；协作规则见 `AGENTS.md` 与 `CONTRIBUTING.md`。
