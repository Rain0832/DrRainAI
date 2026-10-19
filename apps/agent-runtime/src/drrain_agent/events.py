"""SSE 事件构造：字段结构以 contracts/json-schema/run-event.schema.json 为准。"""

import datetime
import uuid
from typing import Any

KIND_STARTED = "run.started"
KIND_DELTA = "message.delta"
KIND_COMPLETED = "run.completed"
KIND_FAILED = "run.failed"
KIND_CANCELLED = "run.cancelled"

# 内部终态事件（仅 Agent -> Gateway，不经公开合同转发）：
# 携带最终内容或错误，由 Gateway 调用 Core 持久化后翻译为公开终态事件。
KIND_RESULT = "run.result"

TERMINAL_KINDS = frozenset({KIND_RESULT})


def utc_now_text() -> str:
    """RFC 3339 UTC 毫秒时间戳。"""
    now = datetime.datetime.now(datetime.timezone.utc)
    return now.strftime("%Y-%m-%dT%H:%M:%S.") + f"{now.microsecond // 1000:03d}Z"


def build_event(run_id: str, request_id: str, kind: str, data: dict[str, Any]) -> dict[str, Any]:
    """构造事件封装（event_id 运行内唯一）。"""
    return {
        "event_id": uuid.uuid4().hex,
        "run_id": run_id,
        "request_id": request_id,
        "occurred_at": utc_now_text(),
        "type": kind,
        "data": data,
    }
