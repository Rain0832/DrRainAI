# 本地开发

按组件以原生进程运行，不要求 Docker/Compose（ADR-04）。启动顺序：PostgreSQL → Core → Agent Runtime → Gateway → Web。

## 一键本地开发

准备本机 PostgreSQL 数据库并配置 `CORE_DATABASE_URL`。首次初始化仅对空的本地开发库执行：

```sh
DRRAIN_DEV_ALLOW_MIGRATIONS=1 CORE_DATABASE_URL=postgresql://localhost/drrain_dev bash tools/dev.sh migrate
```

`migrate` 会检查数据库经回环地址或 Unix socket 访问且 `public` schema 为空；检测到已有表即拒绝执行。该命令不会创建数据库。数据库用户名、认证方式按本机 PostgreSQL 配置提供，不要把口令写入源码或命令历史。若只安装了 Docker，可将 `DEV_PG_CONTAINER` 和 `DEV_PG_DB` 指向本地 PostgreSQL 容器；`CORE_DATABASE_URL` 仍须指向同一数据库供应用连接。

确保 Web 依赖已安装后，在同一 Shell 中运行：

```sh
CORE_DATABASE_URL=postgresql://localhost/drrain_dev bash tools/dev.sh up
```

默认使用 Mock 提供方，启动 Core、Agent、Gateway 与 HTTPS Web 开发服务器；访问 `https://127.0.0.1:5173`，按浏览器提示信任本机临时证书。开发服务器以前台方式运行，按 Ctrl-C 会停止本次启动的进程并清理临时证书。已有 PostgreSQL 可直接使用，不要求 Docker；`CORE_DATABASE_URL` 必须由开发者显式提供。使用豆包时须另行在本机受控环境设置 `AGENT_PROVIDER=doubao`、`DOUBAO_API_KEY` 和 `DOUBAO_MODEL`。

## 常用命令

- Gateway（Go 1.22+）：`cd apps/api-gateway && go vet ./... && go test ./...`
- Core（C++20，需 libpq-dev、libargon2-dev）：`cmake -S apps/core-service -B apps/core-service/build && cmake --build apps/core-service/build && ctest --test-dir apps/core-service/build`
- Agent（Python 3.11+，仅标准库）：`PYTHONPATH=apps/agent-runtime/src python3 -m unittest discover -s apps/agent-runtime/tests`
- Web（Node 18+）：`cd apps/web && npm install && npm run typecheck && npm test && npm run build`
- 合同校验：`pip install pyyaml && python3 tools/check_contracts.py`
- 连通冒烟（需 PostgreSQL 与三个服务已启动）：`bash tests/integration/smoke.sh`
- HTTP 验收（授权/幂等/SSE/历史/跨用户与跨租户/取消）：见下节；跨租户 SQL fixture 仅由 `run_e2e.sh` 在隔离测试库中启用。
- 浏览器端到端（Playwright，需先安装 `cd apps/web && npm install && npx playwright install chromium`）：`bash tests/e2e/run_e2e.sh`（一键编排，自动生成临时证书并以 https 提供 Web；`E2E_EVAL=1` 时附带评测集，见下）。
- Agent 评测集（需完整栈已启动）：`python3 tests/evaluation/run_eval.py --identifier alice --password <口令> [--include-slow]`（用例与字段见 `tests/evaluation/README.md`）。
- 人工验收手册：`docs/testing/MANUAL_ACCEPTANCE.md`。

注意：合同要求 `__Host-` 前缀 Secure Cookie，浏览器不会在 http 源上保存登录态；因此在浏览器中人工验证登录与后续流程时必须使用 https（`run_e2e.sh` 已自动处理；手工方式见 `MANUAL_ACCEPTANCE.md`）。curl/脚本方式（`api.sh`、评测集）无此限制。

## 本地全链路（手工建号 + 验收脚本）

1. 准备 PostgreSQL（可用临时 Docker 容器，勿动既有数据库实例）并依序应用迁移：
   `psql "$CORE_DATABASE_URL" -v ON_ERROR_STOP=1 -f apps/core-service/migrations/0001_init.sql`
   `psql "$CORE_DATABASE_URL" -v ON_ERROR_STOP=1 -f apps/core-service/migrations/0002_schema_migrations.sql`
2. 构建并创建合成测试账号（口令从标准输入读取）：
   `echo "$PASSWORD" | CORE_DATABASE_URL=... apps/core-service/build/core-admin create-user --identifier alice --display-name "Alice 合成"`
3. 依次启动 Core（`CORE_DATABASE_URL`）、Agent（`AGENT_PROVIDER=mock`；取消路径测试需较大 `AGENT_MOCK_DELAY_MS`）、Gateway。
4. 运行验收：
   `E2E_IDENTIFIER=alice E2E_PASSWORD=... E2E_IDENTIFIER_B=bob E2E_PASSWORD_B=... E2E_TEST_CANCEL=1 bash tests/integration/api.sh`

环境变量见 `CONFIGURATION.md`；验收脚本细节见 `tests/README.md`。数据库迁移文件位于 `apps/core-service/migrations/`（`NNNN_名称.sql`），执行器实施时选定（ADR-03）。服务实际启动顺序和健康检查须以实现为准。无供应商凭据时使用模拟模型/工具进行测试。

不得将真实健康信息用于本地开发。环境变量示例只能包含占位值；真实密钥不得提交。
