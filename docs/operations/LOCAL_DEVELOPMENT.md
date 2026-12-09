# 本地开发

按组件以原生进程运行，不要求 Docker/Compose（ADR-04）。启动顺序：PostgreSQL → Core → Agent Runtime → Gateway → Web。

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
