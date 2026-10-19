"""Agent 应用编排：运行注册表、生成流程与 SSE 订阅。

语义要点（contracts/events/sse-events.md、docs/agent/AGENT_RUNTIME.md）：
- 状态：accepted → running → finalizing → completed | failed | cancelled，至多一个终态；
- 不支持重放：首个订阅者连接时触发 kickoff，避免增量在订阅前丢失；
- 断连触发尽力取消；终态事件缓存，供晚到订阅者单发（不重放增量）；
- 终态以内部事件 run.result 交给 Gateway；assistant 结果由 Gateway 经
  Core 持久化并由 Gateway 翻译为公开的 run.completed/run.failed/run.cancelled。
"""

import json
import queue
import threading
from dataclasses import dataclass, field
from typing import Any, Callable

from .events import (
    KIND_DELTA,
    KIND_RESULT,
    KIND_STARTED,
    build_event,
)
from .providers import MAX_MESSAGE_CHARS, ProviderError, ProviderProtocol

TERMINAL_STATUSES = frozenset({"completed", "failed", "cancelled"})
MAX_CONTEXT_MESSAGES = 20
MAX_CONTEXT_TOKENS = 8000
_QUEUE_SENTINEL = None


@dataclass
class RunState:
    """单个运行的内存状态（真相在 Core；此处仅执行与事件扇出）。"""

    run_id: str
    conversation_id: str
    principal_id: str
    trigger_message_id: str
    request_id: str
    messages: list[dict[str, str]]
    status: str = "accepted"
    started: bool = False
    cancel_requested: bool = False
    cancel_reason: str = ""
    terminal_event: dict[str, Any] | None = None
    subscribers: list["queue.Queue[dict[str, Any] | None]"] = field(default_factory=list)
    lock: threading.Lock = field(default_factory=threading.Lock)


def estimate_tokens(text: str) -> float:
    """粗略 token 估计：CJK 按 1，ASCII 按 0.25（用于 8000 token 上下文预算）。"""
    total = 0.0
    for char in text:
        total += 1.0 if ord(char) > 0x2E80 else 0.25
    return total


def trim_messages(messages: list[dict[str, str]]) -> list[dict[str, str]]:
    """按 8000 token 预算丢弃最旧消息（保留至少最后一条）。"""
    trimmed = list(messages)
    total = sum(estimate_tokens(message.get("content", "")) for message in trimmed)
    while len(trimmed) > 1 and total > MAX_CONTEXT_TOKENS:
        removed = trimmed.pop(0)
        total -= estimate_tokens(removed.get("content", ""))
    return trimmed


class AgentApp:
    """请求处理入口：创建运行、SSE 订阅与取消。"""

    def __init__(self, provider_factory: Callable[[], ProviderProtocol]) -> None:
        self._provider_factory = provider_factory
        self._runs: dict[str, RunState] = {}
        self._runs_lock = threading.Lock()

    # ---- 请求入口 ----

    def create_run(self, payload: dict[str, Any]) -> RunState:
        """校验并登记运行；重复 run_id 视为幂等成功。"""
        state = _validate_payload(payload)
        with self._runs_lock:
            existing = self._runs.get(state.run_id)
            if existing is not None:
                return existing
            self._runs[state.run_id] = state
        return state

    def get(self, run_id: str) -> RunState | None:
        with self._runs_lock:
            return self._runs.get(run_id)

    def subscribe(self, run_id: str) -> tuple["queue.Queue[dict[str, Any] | None] | None", dict[str, Any] | None]:
        """订阅事件；返回 (队列, 终态事件)。已终态时队列为 None（单发终态后关闭）。"""
        run = self.get(run_id)
        if run is None:
            return None, None
        with run.lock:
            if run.terminal_event is not None:
                return None, run.terminal_event
            subscriber: "queue.Queue[dict[str, Any] | None]" = queue.Queue()
            run.subscribers.append(subscriber)
            should_start = not run.started
            if should_start:
                run.started = True
        if should_start:
            threading.Thread(target=self._generate, args=(run,), daemon=True).start()
        return subscriber, None

    def detach(self, run_id: str, subscriber: "queue.Queue[dict[str, Any] | None]") -> None:
        """取消订阅；无订阅者且运行中时触发断连取消（尽力而为）。"""
        run = self.get(run_id)
        if run is None:
            return
        with run.lock:
            if subscriber in run.subscribers:
                run.subscribers.remove(subscriber)
            if not run.subscribers and run.status not in TERMINAL_STATUSES and not run.cancel_requested:
                run.cancel_requested = True
                run.cancel_reason = "client_disconnected"

    def cancel(self, run_id: str, reason: str) -> bool:
        """请求取消；未开始则在生成线程中立即收尾。"""
        run = self.get(run_id)
        if run is None:
            return False
        with run.lock:
            if run.status in TERMINAL_STATUSES:
                return True
            run.cancel_requested = True
            run.cancel_reason = reason or "client"
            should_start = not run.started
            if should_start:
                run.started = True
        if should_start:
            threading.Thread(target=self._generate, args=(run,), daemon=True).start()
        return True

    # ---- 生成流程 ----

    def _generate(self, run: RunState) -> None:
        with run.lock:
            if run.status in TERMINAL_STATUSES:
                return
            run.status = "running"
        self._emit(run, KIND_STARTED, {"status": "running"})
        if run.cancel_requested:
            self._finish_cancelled(run)
            return

        buffer: list[str] = []
        try:
            provider = self._provider_factory()
            for delta in provider.stream(trim_messages(run.messages)):
                if run.cancel_requested:
                    self._finish_cancelled(run)
                    return
                if not delta:
                    continue
                buffer.append(delta)
                self._emit(run, KIND_DELTA, {"text": delta})
        except ProviderError as error:
            self._finish_terminal(
                run,
                "failed",
                KIND_RESULT,
                {"status": "failed", "error": {"code": error.code, "message": error.message, "retryable": error.retryable}},
            )
            return
        except Exception:  # noqa: BLE001 - 兜底为内部错误，不泄漏堆栈
            self._finish_terminal(
                run,
                "failed",
                KIND_RESULT,
                {"status": "failed", "error": {"code": "INTERNAL", "message": "Agent 内部错误", "retryable": False}},
            )
            return

        if run.cancel_requested:
            self._finish_cancelled(run)
            return

        with run.lock:
            run.status = "finalizing"
        content = "".join(buffer)[:MAX_MESSAGE_CHARS]
        self._finish_terminal(run, "completed", KIND_RESULT, {"status": "completed", "content": content})

    def _finish_cancelled(self, run: RunState) -> None:
        self._finish_terminal(run, "cancelled", KIND_RESULT, {"status": "cancelled", "reason": run.cancel_reason or "client"})

    def _finish_terminal(self, run: RunState, status: str, kind: str, data: dict[str, Any]) -> None:
        with run.lock:
            if run.status in TERMINAL_STATUSES:
                return
            run.status = status
            event = build_event(run.run_id, run.request_id, kind, data)
            run.terminal_event = event
            subscribers = list(run.subscribers)
            run.subscribers.clear()
        for subscriber in subscribers:
            subscriber.put(event)
            subscriber.put(_QUEUE_SENTINEL)

    def _emit(self, run: RunState, kind: str, data: dict[str, Any]) -> None:
        event = build_event(run.run_id, run.request_id, kind, data)
        with run.lock:
            subscribers = list(run.subscribers)
        for subscriber in subscribers:
            subscriber.put(event)


def _validate_payload(payload: dict[str, Any]) -> RunState:
    """校验 Core 提交的运行负载；非法输入抛 ValueError。"""
    if not isinstance(payload, dict):
        raise ValueError("负载必须是 JSON 对象")
    required = ("run_id", "conversation_id", "principal_id", "trigger_message_id")
    for name in required:
        value = payload.get(name)
        if not isinstance(value, str) or not value:
            raise ValueError(f"{name} 缺失或非法")
    request_id = payload.get("request_id", "")
    if not isinstance(request_id, str):
        raise ValueError("request_id 非法")
    messages = payload.get("messages")
    if not isinstance(messages, list) or len(messages) > MAX_CONTEXT_MESSAGES:
        raise ValueError("messages 必须是长度不超过 20 的数组")
    checked: list[dict[str, str]] = []
    for item in messages:
        if not isinstance(item, dict):
            raise ValueError("messages 元素必须是对象")
        role = item.get("role")
        content = item.get("content")
        if role not in ("user", "assistant") or not isinstance(content, str):
            raise ValueError("messages 元素必须是 {role, content}")
        if len(content) > MAX_MESSAGE_CHARS:
            raise ValueError("单条消息超过 20000 字符")
        checked.append({"role": role, "content": content})
    return RunState(
        run_id=payload["run_id"],
        conversation_id=payload["conversation_id"],
        principal_id=payload["principal_id"],
        trigger_message_id=payload["trigger_message_id"],
        request_id=request_id,
        messages=checked,
    )


def format_sse(event: dict[str, Any]) -> str:
    """事件帧：id/event/data，以空行结束。"""
    data = json.dumps(event, ensure_ascii=False, separators=(",", ":"))
    return f"id: {event['event_id']}\nevent: {event['type']}\ndata: {data}\n\n"
