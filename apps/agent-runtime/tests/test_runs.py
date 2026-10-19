"""运行编排测试：事件顺序、取消、幂等与上下文预算。"""

import queue
import time
import unittest

from drrain_agent.app import AgentApp, trim_messages
from drrain_agent.providers import MockProvider, ProviderError


class FailingProvider:
    def stream(self, messages):  # noqa: ANN001, ANN201
        raise ProviderError("MODEL_TIMEOUT", "模型服务超时", True)
        yield ""  # pragma: no cover - 生成器语义


def build_payload(**overrides: object) -> dict:
    payload = {
        "run_id": "run-1",
        "conversation_id": "conv-1",
        "principal_id": "principal-1",
        "trigger_message_id": "msg-trigger-1",
        "request_id": "req-1",
        "messages": [{"role": "user", "content": "你好"}],
    }
    payload.update(overrides)
    return payload


def drain_until_terminal(app: AgentApp, run_id: str, timeout: float = 5.0) -> list[dict]:
    """订阅并收集直至终态（覆盖两路径：队列流或终态单发）。"""
    subscriber, terminal = app.subscribe(run_id)
    if subscriber is None and terminal is not None:
        return [terminal]
    events: list[dict] = []
    deadline = time.monotonic() + timeout
    while True:
        try:
            item = subscriber.get(timeout=max(deadline - time.monotonic(), 0.01))
        except queue.Empty:
            raise AssertionError("等待终态事件超时")
        if item is None:
            return events
        events.append(item)


class RunFlowTest(unittest.TestCase):
    def build_app(self, provider=None) -> AgentApp:  # noqa: ANN001
        factory = (lambda: provider) if provider is not None else (lambda: MockProvider(chunk_delay_ms=0))
        return AgentApp(factory)

    def test_completed_event_order_and_result_content(self) -> None:
        app = self.build_app()
        app.create_run(build_payload())
        events = drain_until_terminal(app, "run-1")

        kinds = [event["type"] for event in events]
        self.assertEqual(kinds[0], "run.started")
        self.assertEqual(kinds[-1], "run.result")
        self.assertEqual(kinds.count("run.result"), 1)
        self.assertIn("message.delta", kinds)

        deltas = "".join(event["data"]["text"] for event in events if event["type"] == "message.delta")
        self.assertTrue(deltas.startswith("这是模拟回复：你好"))
        terminal = events[-1]
        self.assertEqual(terminal["data"]["status"], "completed")
        self.assertEqual(terminal["data"]["content"], deltas)
        self.assertEqual(terminal["run_id"], "run-1")
        self.assertEqual(terminal["request_id"], "req-1")

    def test_cancel_before_kickoff_yields_single_terminal(self) -> None:
        app = self.build_app()
        app.create_run(build_payload(run_id="run-cancel"))
        self.assertTrue(app.cancel("run-cancel", "client"))
        events = drain_until_terminal(app, "run-cancel")
        kinds = [event["type"] for event in events]
        self.assertEqual(kinds[-1], "run.result")
        self.assertEqual(events[-1]["data"]["status"], "cancelled")
        self.assertEqual(events[-1]["data"]["reason"], "client")
        self.assertNotIn("message.delta", kinds)

    def test_late_subscriber_receives_terminal_only(self) -> None:
        app = self.build_app()
        app.create_run(build_payload(run_id="run-late"))
        drain_until_terminal(app, "run-late")
        subscriber, terminal = app.subscribe("run-late")
        self.assertIsNone(subscriber)
        self.assertIsNotNone(terminal)
        self.assertEqual(terminal["type"], "run.result")
        self.assertEqual(terminal["data"]["status"], "completed")

    def test_provider_failure_reports_failed_result(self) -> None:
        app = self.build_app(provider=FailingProvider())
        app.create_run(build_payload(run_id="run-fail"))
        events = drain_until_terminal(app, "run-fail")
        kinds = [event["type"] for event in events]
        self.assertEqual(kinds[0], "run.started")
        self.assertEqual(kinds[-1], "run.result")
        terminal = events[-1]
        self.assertEqual(terminal["data"]["status"], "failed")
        self.assertEqual(terminal["data"]["error"]["code"], "MODEL_TIMEOUT")
        self.assertTrue(terminal["data"]["error"]["retryable"])

    def test_duplicate_run_id_is_idempotent(self) -> None:
        app = self.build_app()
        first = app.create_run(build_payload(run_id="run-dup"))
        second = app.create_run(build_payload(run_id="run-dup", messages=[{"role": "user", "content": "x"}]))
        self.assertIs(first, second)

    def test_invalid_payload_rejected(self) -> None:
        app = self.build_app()
        with self.assertRaises(ValueError):
            app.create_run({"run_id": "run-x"})
        with self.assertRaises(ValueError):
            app.create_run(build_payload(messages=[{"role": "system", "content": "x"}]))

    def test_trim_messages_respects_budget_and_keeps_last(self) -> None:
        messages = [{"role": "user", "content": "汉" * 1000} for _ in range(20)]
        messages.append({"role": "user", "content": "最后一条"})
        trimmed = trim_messages(messages)
        self.assertEqual(trimmed[-1]["content"], "最后一条")
        self.assertLess(len(trimmed), len(messages))
        total = sum(len(message["content"]) for message in trimmed)
        self.assertLessEqual(total, 9000)


if __name__ == "__main__":
    unittest.main()
