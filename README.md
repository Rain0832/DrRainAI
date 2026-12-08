# DrRainAI

DrRainAI 是一个处于实施阶段的智能医疗信息辅助项目。MVP 包含认证、AI 会话、流式答复和历史记录等范围；具体实现与验收状态以源码、测试和 CI 结果为准。本项目不是医疗服务，也不代表临床能力已经验证。

助手的目标是提供信息支持，不提供确诊或替代专业临床判断。医疗安全边界见 [医疗安全](docs/security/MEDICAL_SAFETY.md)；数据保留与许可证待所有者评审。

用户文档草稿：[DrRainAI Wiki](docs/wiki/Home.md)。

开发者请从[文档索引](docs/README.md)按任务选择资料；对外接口的唯一规范是 [`contracts/`](contracts/README.md)。仓库规则见 [AGENTS.md](AGENTS.md)，ADR 背景与当前决策摘要见[决策目录](docs/decisions/README.md)。

## 状态

- 阶段：实施阶段（决策已批准）
- 实现：MVP 持续开发中；不据此声明功能完整、临床有效或适用于生产
- 许可证：待所有者决定
