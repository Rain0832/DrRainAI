# 数据模型

关系数据由 Core 拥有；PostgreSQL（ADR-03）。Agent 禁止直连。物理 schema 以 `apps/core-service/migrations/`（`NNNN_名称.sql`）为准；医疗记录与证据实体的 Phase 2 规则见 ADR-08。

| 实体 | 关键字段 | 关系/约束 |
|---|---|---|
| Tenant | `tenant_id`、类型（`platform` / `hospital`）、名称 | 医院即租户；平台租户唯一 |
| Principal | `principal_id`、显示名、状态 | 全局自然人；不存明文凭据 |
| Membership | `principal_id`、`tenant_id`、角色 | 角色：patient/doctor/hospital_admin/platform_admin；限定于租户 |
| AuthSession | `session_id`（仅存哈希）、`principal_id`、创建/空闲/绝对过期、撤销标记 | 空闲 7 天、绝对 30 天；登录轮换；登出/改密全撤销；Core 独占 |
| Conversation | `conversation_id`、`tenant_id`、创建/最近消息时间 | 患者 1:1 会话为平台级；参与者仅可访问所在会话 |
| Participant | `conversation_id`、类型（principal/assistant）、`principal_id` | AI 为显式参与者；MVP 为 1:1 AI 会话 |
| Message | `message_id`、`conversation_id`、发送者、`addressed_to`、内容、`state`、时间、`run_id` | `state`：completed/failed；失败或取消 → 空内容 `state=failed` 占位（策略 A） |
| Run | `run_id`、`conversation_id`、触发 `message_id`、`request_id`、状态、供应商/用量元数据、终止错误码 | 至多一个终态；正文不写入日志 |
| IdempotencyKey | `principal_id`、端点、键、请求哈希、首次结果、过期时间 | 保留 24h；同键同体重放返回首次结果；异体或处理中重复 409 |
| AuditRecord | 事件 ID、主体、动作、对象类型/ID、结果、时间、`tenant_id` | 仅必要元数据，不复制消息正文 |

- 医疗记录、审核与审计强制 `tenant_id=所属医院`；跨租户访问一律拒绝且不泄露存在性（ADR-07）。
- 软删除、保留期限、导出、内容加密、删除级联与审计防篡改仍待评审；未定前不得宣称满足删除请求。
