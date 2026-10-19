# 人工验收手册

用于人工确认「页面/接口实际可用」，与自动化体系配合：每条场景以用户可见结果为准，并给出对应自动化证据（见 `docs/testing/TEST_STRATEGY.md`）。仅使用合成账号与合成消息。

## 前置

方式一（一键，推荐）：`bash tests/e2e/run_e2e.sh` 会临时启动 PostgreSQL（端口 5433）、Core、Agent（模拟提供方）、Gateway，并自动完成自动化验证；人工场景可参照其编排手工打开 Web 复现（脚本以临时证书启用 https，浏览器需忽略证书警告）。

方式二（手工，逐步）：按 `docs/operations/LOCAL_DEVELOPMENT.md`「本地全链路」一节启动四个进程与 Web（`cd apps/web && npm run dev`）。注意：合同要求 `__Host-` 前缀 Secure Cookie，浏览器在 http 源上不会保存登录态，因此需启用 https：
`openssl req -x509 -newkey rsa:2048 -nodes -keyout /tmp/dev-tls.key -out /tmp/dev-tls.crt -days 1 -subj "/CN=127.0.0.1"`，然后 `E2E_TLS_CERT=/tmp/dev-tls.crt E2E_TLS_KEY=/tmp/dev-tls.key npm run dev`，访问 `https://127.0.0.1:<vite 端口>`（浏览器忽略证书警告），并把该来源加入 Gateway 的 `GATEWAY_ALLOWED_ORIGINS`。合成账号由 `core-admin` 创建。

浏览器窗口保持开发者工具打开（网络面板可见 `/v1` 请求，用于确认无静默失败）。

## 场景

| 编号 | 场景 | 步骤 | 预期（用户可见） | 自动化证据 |
| --- | --- | --- | --- | --- |
| A1 | 健康检查 | 打开 `http://127.0.0.1:8080/healthz` | JSON 中 `status` 为 `healthy`，各上游 `ok` | `smoke.sh`；Gateway 健康单测 |
| A2 | 登录成功 | 登录页输入合成账号与口令，点击登录 | 进入主界面，右上显示名称与「退出登录」；网络面板登录响应 200 且下发两个 Cookie | `api.sh`；Playwright 全流程 |
| A3 | 登录失败提示 | 输入正确账号与错误口令 | 页面显示错误提示（如「标识或口令不正确」），不进入主界面 | `api.sh`（401）；Playwright 错误密码用例 |
| A4 | 退出登录 | 点击「退出登录」 | 回到登录页；刷新后仍是登录页（会话已失效） | Gateway 登出单测；`api.sh` |
| A5 | 新建会话 | 点击「新建会话」 | 左侧列表出现新会话并处于选中态，消息区为空 | `api.sh`；Playwright 全流程 |
| A6 | 发送并流式回复 | 输入合成消息（如「你好」），按 Enter | 自己消息立即出现；随后助手气泡逐步出现增量文本 | `api.sh`；评测 01/02；Playwright 全流程 |
| A7 | 完成后状态恢复 | 等待回复结束 | 回复文本为「这是模拟回复：<消息前 50 字>」；发送键恢复可用；网络面板可见 `run.completed` 事件 | 评测 01；Playwright 全流程 |
| A8 | 刷新后历史仍在 | 按 F5 刷新，点击左侧该会话 | 历史包含用户消息与完整助手回复，无重复、无占位 | `api.sh`；Playwright 刷新用例 |
| A9 | 超长输入被拒 | 构造 20001 字符文本粘贴发送 | 出现输入过长错误提示，界面可继续操作并重发正常消息 | 评测 04 |
| A10 | 取消生成 | 在模拟提供方时延 ≥1000ms 下发送后立即点「取消」 | 提示「本次回复已取消。」，历史出现空内容占位「（本次回复未成功，内容未保留）」，可继续发送 | `api.sh`；评测 05；Playwright 取消用例 |
| A11 | 上游故障提示 | 发送中途停止 Agent 进程，再发一条消息 | 出现失败提示或失败占位；恢复 Agent 后可正常发送 | Gateway 终态合成单测 |

## 判定规则

- 任一步骤与预期不符即验收失败；同时保留网络面板与终端日志（`/tmp/e2e-*.log`）作为证据。
- 自动化全绿不替代本手册：本手册用于确认视觉与交互体验；自动化用于确认行为与合同。
