# Core Service 技术规范

## 职责与边界

Core 是 DrRainAI 的领域与持久化权威，负责身份认证、租户成员关系、会话和运行状态、资源所有权校验及审计。只有 Core 可以访问 PostgreSQL；Gateway 通过回环地址调用 Core 内部 HTTP 接口。Core 不执行模型、不提供公开网络入口，也不代理 SSE。

所有权检查必须在读取或变更资源前由 Core 完成；无权访问与资源不存在使用相同的外部表现。数据库查询使用参数绑定，日志不得包含口令、令牌、消息正文或患者信息。

## 目录与接口

| 路径 | 职责 | 主要接口 |
|---|---|---|
| `src/api/` | 内部 API 路由、请求校验与序列化 | `api::RegisterRoutes` |
| `src/auth/` | Argon2id 口令、登录失败锁定、会话验证与撤销 | `auth::AuthService::{Login, Verify, Logout}`、`auth::{HashPassword, VerifyPassword}` |
| `src/config/` | 受控环境配置读取与校验 | `config::Load` |
| `src/db/` | PostgreSQL 参数化查询、结果与事务 | `db::Connection::{Query, Execute, Begin, Commit, Rollback}` |
| `src/repo/` | 身份、会话/消息、运行、幂等与审计数据访问 | `repo::IdentityRepo`、`repo::ChatRepo`、`repo::RunRepo` |
| `src/http/`、`src/json/` | 内部 HTTP 服务器、路由及 JSON 基础类型 | 仅供 Core 内部使用 |
| `src/util/` | UUID、随机数、SHA-256 等基础实现 | 仅供 Core 内部使用 |
| `migrations/` | 按 `NNNN_名称.sql` 编号的 PostgreSQL 迁移 | 依序执行；版本记录见 `schema_migrations` |
| `tests/` | CTest 单元测试 | 每个 `test_*.cpp` 对应一个测试目标 |

资源授权与数据库写操作应在同一 Core 服务路径中完成。事务由数据访问调用方显式控制；失败时回滚，不返回成功形状的占位结果。

## 数据与安全约束

- 使用 PostgreSQL；schema 以 `migrations/` 为唯一物理定义，迁移只前进，已应用文件不得修改。
- 登录按 ADR-07 使用 Argon2id、等时无效账号校验和失败锁定；认证会话仅保存随机令牌哈希。
- Agent 不得连接数据库；医疗证据只允许由 Core 在授权后提供，且仅限已发布内容。
- 会话访问同时校验主体参与关系与资源 `tenant_id` 对应的有效 Membership；运行访问同时校验创建者与其所属会话租户成员关系。无权访问与资源不存在使用相同外部表现。
- 内部服务默认绑定 `127.0.0.1`。缺少必需数据库配置时启动失败，不使用默认凭据。
- 测试数据必须为合成数据。

## 构建与验证

```sh
cmake -S apps/core-service -B apps/core-service/build
cmake --build apps/core-service/build
ctest --test-dir apps/core-service/build --output-on-failure
```

Core 使用 C++20。PostgreSQL 迁移由本地开发与 CI 按序执行；配置和运行方式见 `docs/operations/LOCAL_DEVELOPMENT.md` 与 `docs/operations/CONFIGURATION.md`，内部 HTTP 形状见 `docs/architecture/INTERNAL_API.md`。
