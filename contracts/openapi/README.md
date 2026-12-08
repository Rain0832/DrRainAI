# OpenAPI

- `openapi.yaml`：外部接口合同 v1.0.1（v1.0.1 变更：消息历史分页方向——默认返回最新一页，`next_cursor` 向前翻更早）。
- `evidence_api.yaml`：Core ↔ Agent 授权证据接口模板 v1.0.0；Phase 2 启用，MVP 不实现。
- 错误码：`../ERROR_CODES.md`；超时与限制：`../../docs/operations/TIMEOUTS_AND_LIMITS.md`。

不兼容变更需新主版本；修改合同须同步 `docs/decisions/`、JSON Schema 与相关文档。
