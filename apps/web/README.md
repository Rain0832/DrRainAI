# Web

React + TypeScript 前端应用入口，负责用户交互并通过 Gateway 访问平台。

模块边界与验证要求见 [TECHDOC.md](TECHDOC.md)。

功能：登录/登出、会话列表与新建会话、消息历史、提交问题并流式接收 AI 回复（SSE）、取消运行；未登录时仅显示登录表单。

运行：`npm install && npm run dev`（开发代理 `/healthz`、`/v1` → Gateway）；检查：`npm run typecheck && npm test && npm run build`。
