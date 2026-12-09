# API Gateway

Go API Gateway 负责外部 HTTP 接入、会话 Cookie 与 CSRF/Origin 校验、登录限流、上游编排（Core + Agent）与 SSE 转发/终态翻译。

模块边界与验证要求见 [TECHDOC.md](TECHDOC.md)。

已实现：`/v1` 全部公开端点（登录/登出/当前用户、会话列表与创建、消息历史、创建运行、事件流、取消）与 `/healthz`；编排与终态规则见 `docs/architecture/INTERNAL_API.md`，超时与限流见 `docs/operations/TIMEOUTS_AND_LIMITS.md`。

运行：`go run .`；检查：`go vet ./... && go test ./...`。配置见 `docs/operations/CONFIGURATION.md`。
