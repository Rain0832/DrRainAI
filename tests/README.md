# 测试目录约定

仅当目录含有实际测试文件时纳入版本控制，不创建空占位文件。

- `integration/`：真实进程间集成测试（需 PostgreSQL 与三个服务已启动；用法见 `docs/operations/LOCAL_DEVELOPMENT.md`）。
  - `smoke.sh`：连通冒烟（Gateway→Core→PostgreSQL 与 Gateway→Agent）。
  - `api.sh`：HTTP 验收（未登录拒绝、登录与 Cookie、CSRF/Origin、会话与运行幂等、SSE 事件顺序与终态、历史持久化、跨用户拒绝、取消占位）。必填 `E2E_IDENTIFIER`/`E2E_PASSWORD`；可选 `E2E_IDENTIFIER_B`/`E2E_PASSWORD_B`（跨用户）、`E2E_TEST_CANCEL=1`（取消路径，需较大 `AGENT_MOCK_DELAY_MS`）。
- `evaluation/`：Agent 评测集（`run_eval.py` + `cases/*.json`），对完整栈断言用户可见结果；字段与用例清单见该目录 `README.md`。
- `e2e/`：浏览器端到端编排脚本 `run_e2e.sh`（临时 PostgreSQL + 四服务 + 验收脚本 + Playwright；自动生成临时证书并以 https 提供 Web——合同要求 Secure Cookie；`E2E_DATABASE_URL` 可替换为外部数据库供 CI 使用）。Playwright 用例位于 `apps/web/e2e/`。

所有样例必须为合成数据。
