# 配置

## 环境变量

| 变量 | 组件 | 默认 | 说明 |
| --- | --- | --- | --- |
| `GATEWAY_LISTEN` | Gateway | `127.0.0.1:8080` | 监听地址 |
| `GATEWAY_CORE_URL` | Gateway | `http://127.0.0.1:8081` | Core 上游地址 |
| `GATEWAY_AGENT_URL` | Gateway | `http://127.0.0.1:8082` | Agent 上游地址 |
| `GATEWAY_ALLOWED_ORIGINS` | Gateway | `http://localhost:5173,http://127.0.0.1:5173` | 浏览器 Origin 白名单（逗号分隔） |
| `CORE_LISTEN` | Core | `127.0.0.1:8081` | 监听地址 |
| `CORE_DATABASE_URL` | Core | 空（unconfigured） | PostgreSQL 连接串；敏感 |
| `AGENT_LISTEN` | Agent | `127.0.0.1:8082` | 监听地址 |
| `AGENT_PROVIDER` | Agent | `mock` | 模型提供方：`mock` 或 `doubao` |
| `AGENT_MOCK_DELAY_MS` | Agent | `20` | mock 提供方分块延迟（毫秒） |
| `DOUBAO_API_KEY` | Agent | 空 | 豆包 API Key；`AGENT_PROVIDER=doubao` 时必填；敏感 |
| `DOUBAO_BASE_URL` | Agent | `https://ark.cn-beijing.volces.com/api/v3` | OpenAI 兼容接口基址 |
| `DOUBAO_MODEL` | Agent | 空 | 模型/推理接入点 ID；`AGENT_PROVIDER=doubao` 时必填 |
| `DOUBAO_REASONING_EFFORT` | Agent | 空 | `minimal`、`low`、`medium`、`high`；空为不发送 |

## 规则

- 通过受控环境或密钥管理服务注入秘密；不得置于源码、样例、日志或客户端 bundle。
- 超时、预算与限制的默认值见 `TIMEOUTS_AND_LIMITS.md`；实现必须与其一致，变更须同步合同。
- 对地址、端口、超时、请求大小、速率、Agent 迭代/模型/工具预算设置类型化校验；缺少必要配置时显式启动失败。
- 新增配置项必须已实现并有验证，才可记入本文件。
- `.env.example` 仅允许无效占位值，并不得由真实 `.env` 复制生成。
- 生产、测试和开发凭据必须隔离；轮换和撤销流程待设计。
