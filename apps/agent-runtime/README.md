# Agent Runtime

Python Agent Runtime 负责受限模型运行；证据检索和工具编排不属于当前 MVP。

模块边界与验证要求见 [TECHDOC.md](TECHDOC.md)。

已实现：`GET /healthz`、内部运行接口（`POST /internal/v1/runs`、`GET /internal/v1/runs/{id}/events` SSE、`POST /internal/v1/runs/{id}/cancel`）；Provider 抽象含 `mock`（确定性流式）与 `doubao`（OpenAI 兼容流式）；事件与终态规则见 `docs/architecture/INTERNAL_API.md`。

运行：`PYTHONPATH=src python3 -m drrain_agent`；测试：`PYTHONPATH=src python3 -m unittest discover -s tests`。配置见 `docs/operations/CONFIGURATION.md`。
