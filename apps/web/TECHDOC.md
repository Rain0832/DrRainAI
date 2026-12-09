# Web 技术规范

## 职责与边界

Web 是 React + TypeScript + Vite 单页应用，负责登录、会话与消息交互、SSE 展示和用户可见错误。所有数据请求只访问 Gateway 的公开 HTTP/SSE 合同。浏览器不承担授权决策，不访问 Core/Agent，也不保存模型密钥或业务服务凭据。

公开 API 与事件形状以 [`contracts/openapi/openapi.yaml`](../../contracts/openapi/openapi.yaml)、[`contracts/events/sse-events.md`](../../contracts/events/sse-events.md) 和 [`contracts/json-schema/run-event.schema.json`](../../contracts/json-schema/run-event.schema.json) 为准。

## 源码布局

| 路径 | 职责 |
|---|---|
| `src/App.tsx`、`src/main.tsx` | 登录态与顶层页面装配 |
| `src/api.ts`、`src/types.ts`、`src/health.ts` | Gateway API、共享前端类型与健康信息 |
| `src/sse.ts` | SSE 分帧、事件校验与流消费 |
| `src/components/` | 登录、会话列表及聊天交互 |
| `src/styles.css` | 页面样式 |
| `src/*.test.ts(x)` | Vitest 单元与组件流程测试 |

维持现有 Vite、React 和 TypeScript 结构；共享业务状态仍由现有页面/组件管理，不另建状态框架。

## 交互与安全不变量

- 会话 Cookie 由浏览器按 Gateway 响应管理；写请求使用 Gateway 要求的 CSRF token 与 Origin。不得把会话令牌复制到 localStorage、URL 或日志。
- SSE 只接受合同定义的事件；未知事件、非法分帧或缺少终态不得显示成功。增量文本属于未完成内容，只有完成终态后刷新 Core 持久化历史。
- 取消、失败和网络中断须给出明确状态；不得将失败占位显示为有效医疗答复。
- 医疗安全提示在登录和已登录页面均持续可见，固定文案遵循 [`docs/security/MEDICAL_SAFETY.md`](../../docs/security/MEDICAL_SAFETY.md)。提示需可读、可访问，不得因聊天滚动而消失。
- 聊天输入、事件和历史仅按当前会话展示；不得把前端状态当作服务端授权依据。

## 配置与验证

开发代理和运行方式见 [`docs/operations/LOCAL_DEVELOPMENT.md`](../../docs/operations/LOCAL_DEVELOPMENT.md)。

```sh
cd apps/web
npm run typecheck
npm test
npm run build
npm run e2e
```

用户可见流程变更须补对应组件测试、更新 [`docs/testing/TEST_STRATEGY.md`](../../docs/testing/TEST_STRATEGY.md) 覆盖矩阵，并在适用时更新 [`docs/testing/MANUAL_ACCEPTANCE.md`](../../docs/testing/MANUAL_ACCEPTANCE.md)。
