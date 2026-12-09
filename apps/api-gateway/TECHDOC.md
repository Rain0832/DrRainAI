# Gateway 技术规范

## 职责与边界

Gateway 是唯一对浏览器开放的 HTTP 入口，负责公开 API、请求 ID、登录限流、Cookie/CSRF/Origin 校验、Core 与 Agent 调用编排，以及 SSE 转发和终态翻译。领域状态、租户及资源授权由 Core 决定；模型调用只由 Agent 执行。Gateway 不访问 PostgreSQL，也不自行判定会话或运行的所有权。

对外 HTTP 与错误形状以 [`contracts/openapi/openapi.yaml`](../../contracts/openapi/openapi.yaml) 和 [`contracts/ERROR_CODES.md`](../../contracts/ERROR_CODES.md) 为准；进程间行为以 [`docs/architecture/INTERNAL_API.md`](../../docs/architecture/INTERNAL_API.md) 为准。

## 源码布局

| 路径 | 职责 |
|---|---|
| `main.go`、`app.go` | 配置加载、公开路由、运行编排和 Core 终态持久化调用 |
| `auth.go`、`conversations.go` | 登录、Cookie、CSRF 及会话/消息/运行 API |
| `middleware.go`、`limiter.go`、`problem.go` | 请求 ID、请求校验、限流与 Problem 响应 |
| `upstream.go`、`health.go` | Core/Agent 内部 HTTP 调用与健康检查 |
| `sse.go` | Agent SSE 解析、校验、转发、取消和公开终态合成 |
| `*_test.go` | Gateway 单元测试；跨服务行为见 `tests/integration/` |

维持现有 Go 模块和扁平源码布局；需要拆分目录时先更新本规范。

## 关键流程与不变量

- 每个受保护资源请求都携带浏览器会话 Cookie 到 Core；Gateway 只转换为 `X-Session-Token`，不得记录令牌。
- 浏览器写请求必须通过 CSRF 双提交与允许的 Origin 校验；公开请求体按现有大小限制读取。
- 新建运行先由 Core 完成身份、所有权校验并持久化用户消息与运行，再由 Gateway 注册 Agent。
- 事件流在转发 Agent 内容前先调用 Core `authorize`。Agent 的 `run.result` 是内部协议，不得直接转发。
- 成功终态必须先由 Core 持久化 assistant 消息；只有取得 `message_id` 后才发 `run.completed`。持久化失败只能发失败终态。
- 失败、超时、取消和客户端断连使用稳定错误码；终态提交及取消语义遵循内部接口与 SSE 合同，不把部分输出伪装成完整答复。
- 等待 Agent 响应头或首个完整事件超时，以及 Agent 拒绝事件流时，先将运行置为失败终态；响应头和首事件使用 30 秒预算。客户端在响应头前断开时，将运行置为取消终态。
- 未认证、无权和资源不存在时遵循合同规定的错误表现；不得在 Gateway 补做授权或泄露资源存在性。

## 配置与验证

配置项及默认值见 [`docs/operations/CONFIGURATION.md`](../../docs/operations/CONFIGURATION.md)。默认仅监听回环地址；上游地址和允许的 Origin 由受控环境配置。Gateway 不持有模型供应商密钥。

```sh
cd apps/api-gateway
go vet ./...
go test ./...
```

跨服务验收使用 `bash tests/integration/api.sh`；变更事件或终态流程时同时运行合同检查与相关集成、浏览器测试，并更新 [`docs/testing/TEST_STRATEGY.md`](../../docs/testing/TEST_STRATEGY.md) 的覆盖记录。
