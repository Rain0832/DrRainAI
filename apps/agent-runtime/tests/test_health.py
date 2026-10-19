"""Agent 健康检查与内部接口测试。"""

import json
import threading
import unittest
import urllib.error
import urllib.request

from drrain_agent.app import AgentApp
from drrain_agent.config import AgentConfig
from drrain_agent.providers import MockProvider
from drrain_agent.server import AgentServer


def build_server(delay_ms: int = 0) -> AgentServer:
    config = AgentConfig(mock_chunk_delay_ms=delay_ms)
    app = AgentApp(lambda: MockProvider(chunk_delay_ms=delay_ms))
    return AgentServer(("127.0.0.1", 0), app)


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


class HealthTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.server = build_server()
        cls.thread = threading.Thread(target=cls.server.serve_forever, daemon=True)
        cls.thread.start()
        host, port = cls.server.server_address
        cls.base_url = f"http://{host}:{port}"

    @classmethod
    def tearDownClass(cls) -> None:
        cls.server.shutdown()
        cls.server.server_close()

    def test_health_ok(self) -> None:
        with urllib.request.urlopen(f"{self.base_url}/healthz") as resp:
            self.assertEqual(resp.status, 200)
            payload = json.loads(resp.read().decode("utf-8"))
        self.assertEqual(payload, {"service": "agent", "status": "ok"})

    def test_unknown_path_returns_404(self) -> None:
        with self.assertRaises(urllib.error.HTTPError) as ctx:
            urllib.request.urlopen(f"{self.base_url}/missing")
        self.assertEqual(ctx.exception.code, 404)


class InternalApiTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.server = build_server()
        cls.thread = threading.Thread(target=cls.server.serve_forever, daemon=True)
        cls.thread.start()
        host, port = cls.server.server_address
        cls.base_url = f"http://{host}:{port}"

    @classmethod
    def tearDownClass(cls) -> None:
        cls.server.shutdown()
        cls.server.server_close()

    def test_create_run_and_stream_events(self) -> None:
        body = json.dumps(build_payload(run_id="run-http-1")).encode("utf-8")
        request = urllib.request.Request(
            f"{self.base_url}/internal/v1/runs", data=body, headers={"Content-Type": "application/json"}, method="POST"
        )
        with urllib.request.urlopen(request) as resp:
            self.assertEqual(resp.status, 202)
            accepted = json.loads(resp.read().decode("utf-8"))
        self.assertEqual(accepted["status"], "accepted")

        # SSE 流读到连接关闭（终态后服务端关闭）
        with urllib.request.urlopen(f"{self.base_url}/internal/v1/runs/run-http-1/events") as resp:
            self.assertEqual(resp.status, 200)
            raw = resp.read().decode("utf-8")
        self.assertIn("event: run.started", raw)
        self.assertIn("event: message.delta", raw)
        self.assertIn("event: run.result", raw)
        self.assertLess(raw.index("event: run.started"), raw.index("event: run.result"))

    def test_create_run_invalid_payload_returns_400(self) -> None:
        body = json.dumps({"run_id": "run-bad"}).encode("utf-8")
        request = urllib.request.Request(
            f"{self.base_url}/internal/v1/runs", data=body, headers={"Content-Type": "application/json"}, method="POST"
        )
        with self.assertRaises(urllib.error.HTTPError) as ctx:
            urllib.request.urlopen(request)
        self.assertEqual(ctx.exception.code, 400)

    def test_cancel_unknown_run_returns_404(self) -> None:
        request = urllib.request.Request(
            f"{self.base_url}/internal/v1/runs/run-missing/cancel", data=b"{}", method="POST"
        )
        with self.assertRaises(urllib.error.HTTPError) as ctx:
            urllib.request.urlopen(request)
        self.assertEqual(ctx.exception.code, 404)

    def test_events_unknown_run_returns_404(self) -> None:
        with self.assertRaises(urllib.error.HTTPError) as ctx:
            urllib.request.urlopen(f"{self.base_url}/internal/v1/runs/run-missing/events")
        self.assertEqual(ctx.exception.code, 404)


if __name__ == "__main__":
    unittest.main()
