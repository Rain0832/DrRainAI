# 测试与观测体系

本文件长期维护：随实现增量增删条目，保持与代码一致。运行命令见 `docs/operations/LOCAL_DEVELOPMENT.md`；人工验收步骤见 `docs/testing/MANUAL_ACCEPTANCE.md`。

## 目标与原则

- 消除双盲：每条自动化断言必须对应用户可见行为或对外合同。测试通过 ⇔ 覆盖范围内功能可用；测试失败 ⇔ 覆盖范围内功能不可用。禁止只断言内部实现细节、与用户结果脱节的测试。
- 分层递进：单元 → 合同 → 集成（真实进程 HTTP）→ 评测（用户可见结果）→ 浏览器 E2E（真实页面操作）→ 人工验收。下层失败必须阻断上层继续验证，不得用上层通过掩盖下层失败。
- 失败即阻断：CI 任一层失败不合并。
- 仅合成数据：全部测试用例、账号、消息均为合成内容。

## 层次与覆盖

| 层次 | 位置与命令 | 覆盖 |
| --- | --- | --- |
| 单元 | 各服务测试目录（命令见 `LOCAL_DEVELOPMENT.md`） | Gateway 24 项（CSRF/Origin、Cookie 与限流、请求 ID、创建运行编排与回滚、SSE 转发/终态翻译/合成、首事件超时、响应头超时、上游拒绝、响应头前后断连取消）；Core CTest 5 项（JSON、路由、口令哈希、健康）；Agent 13 项（注册幂等、事件顺序与终态、取消、SSE 编码）；Web Vitest 15 项（问题响应/健康解析、SSE 分帧、App 用户流程、医疗提示与消息分页） |
| 合同 | `tools/check_contracts.py` | 合同文件语法、必需文件、错误码登记一致性 |
| 集成 | `tests/integration/smoke.sh`、`tests/integration/api.sh` | 连通冒烟；未登录拒绝、登录与 Cookie、CSRF/Origin、会话与运行幂等重放与冲突、SSE 事件顺序与单一终态、完成后持久化与历史重载、跨用户及跨租户拒绝、取消终态与策略 A 占位、消息分页（默认最新页、游标向前翻更早、非法游标 400） |
| 评测 | `tests/evaluation/run_eval.py`（用例清单见 `tests/evaluation/README.md`） | 用户可见结果级：基础完成回合、第二轮上下文接线、幂等重放同一 run_id、超长输入拒绝、取消终态与占位 |
| 浏览器 E2E | `apps/web`（`npm run e2e`；整链编排 `bash tests/e2e/run_e2e.sh`） | 真实浏览器操作：未登录仅登录表单、错误密码提示、320px 窄屏可访问与无横向溢出、登录→新建会话→发送→流式回复→刷新后历史仍在、长会话分页（默认最新页并加载更早）；取消用例由 `E2E_TEST_CANCEL=1` 且慢速模拟提供方门控 |
| 人工验收 | `docs/testing/MANUAL_ACCEPTANCE.md` | 探索性与视觉确认场景 A1–A15 |

## 能力追溯矩阵

| 用户可见能力 | 自动化覆盖 | 人工步骤 |
| --- | --- | --- |
| 服务健康与就绪 | Gateway 健康单测、`smoke.sh` | A1 |
| 登录、会话保持、退出 | Gateway 登录单测、`api.sh`、`App.test.tsx`、Playwright 全流程 | A2、A4 |
| 登录失败提示且不进入应用 | `api.sh`（401/错误码）、Playwright 错误密码用例 | A3 |
| 医疗安全提示在登录和应用中持续可见 | `App.test.tsx`（未登录与已登录状态） | A13 |
| CSRF 与 Origin 拒绝 | Gateway 单测、`api.sh` | 随 `api.sh` 验证 |
| 新建会话并出现在列表 | `api.sh`、`App.test.tsx`、Playwright | A5 |
| 发送消息并流式看到回复 | `api.sh`、评测 01/02、`App.test.tsx`、Playwright | A6、A7 |
| 回复完成后持久化、刷新可重载历史 | `api.sh`、评测 01、Playwright 刷新用例 | A8 |
| 长会话消息分页（默认最新页、加载更早） | `api.sh` 分页段、`App.test.tsx` 分页用例、Playwright 长会话用例 | A12 |
| 运行创建幂等重放 | `api.sh`、评测 03 | 随 `api.sh` 验证 |
| 超长输入被拒且界面可恢复 | 评测 04 | A9 |
| 取消运行并落空内容占位 | `api.sh`、评测 05、Playwright 取消用例 | A10 |
| 上游故障时的失败提示 | Gateway 终态合成单测 | A11 |
| 跨用户与跨租户数据隔离 | `api.sh`（404；租户测试使用隔离 E2E 数据库） | A14 |
| 窄屏布局、可见焦点与控件可访问名称 | Playwright 320px 用例 | A15 |

## 盲区（明确未覆盖）

- 真实模型输出质量与时延（模拟提供方不产生真实模型行为）。
- 视觉样式、响应式布局与可访问性。
- 非 Chromium 浏览器兼容。
- 并发与压力、长时稳定性、数据库故障切换。
- 移动端与触摸交互。
- `BUDGET_EXCEEDED` 触发：当前 Agent 每次运行仅调用一次 Provider，模型调用预算无法耗尽；待支持多轮/重试调用后再补实现与验收。

新增功能时必须同步：对应层自动化用例 + 本矩阵行 + 人工手册条目（如涉用户可见行为）。

## CI 分工

- `ci.yml`：单元测试与合同校验（四服务）。
- `integration.yml`：迁移、建号、`smoke.sh`、`api.sh` 验收、Agent 评测集（`run_eval.py`）；`e2e` 作业运行 `tests/e2e/run_e2e.sh`（Playwright 真实浏览器，失败归档报告与截图）。
