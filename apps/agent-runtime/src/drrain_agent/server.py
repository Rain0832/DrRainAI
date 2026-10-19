"""Agent HTTP 服务：健康检查与内部接口（仅绑定回环地址）。

内部接口（docs/architecture/INTERNAL_API.md）：
- POST /internal/v1/runs                 登记运行（幂等）
- GET  /internal/v1/runs/{id}/events     SSE 事件流（心跳 15s）
- POST /internal/v1/runs/{id}/cancel     取消运行
"""

import json
import queue
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from typing import Any

from .app import AgentApp, format_sse
from .config import AgentConfig
from .providers import create_provider

HEARTBEAT_SECONDS = 15
MAX_BODY_BYTES = 128 * 1024


class AgentServer(ThreadingHTTPServer):
    daemon_threads = True

    def __init__(self, address: tuple[str, int], app: AgentApp) -> None:
        super().__init__(address, ApiHandler)
        self.app = app


class ApiHandler(BaseHTTPRequestHandler):
    server: AgentServer
    timeout = 10

    def do_GET(self) -> None:  # noqa: N802
        if self.path == "/healthz":
            self._send_json(200, {"service": "agent", "status": "ok"})
            return
        run_id = _run_id_for(self.path, "/internal/v1/runs/", "/events")
        if run_id is not None:
            self._stream_events(run_id)
            return
        self._send_json(404, {"code": "NOT_FOUND"})

    def do_POST(self) -> None:  # noqa: N802
        if self.path == "/internal/v1/runs":
            self._create_run()
            return
        run_id = _run_id_for(self.path, "/internal/v1/runs/", "/cancel")
        if run_id is not None:
            if self.server.app.cancel(run_id, "client"):
                self._send_json(202, {"run_id": run_id, "status": "cancel_requested"})
            else:
                self._send_json(404, {"code": "RUN_NOT_FOUND"})
            return
        self._send_json(404, {"code": "NOT_FOUND"})

    def log_message(self, format: str, *args: object) -> None:
        # 内部接口不记录访问日志，避免正文与标识进入日志
        pass

    def _create_run(self) -> None:
        body = self._read_body()
        if body is None:
            return
        try:
            payload = json.loads(body.decode("utf-8"))
        except (UnicodeDecodeError, json.JSONDecodeError):
            self._send_json(400, {"code": "INVALID_REQUEST", "detail": "请求体必须是 JSON"})
            return
        try:
            run = self.server.app.create_run(payload)
        except ValueError as error:
            self._send_json(400, {"code": "INVALID_REQUEST", "detail": str(error)})
            return
        self._send_json(202, {"run_id": run.run_id, "status": "accepted"})

    def _stream_events(self, run_id: str) -> None:
        subscriber, terminal = self.server.app.subscribe(run_id)
        if subscriber is None and terminal is None:
            self._send_json(404, {"code": "RUN_NOT_FOUND"})
            return
        self.send_response(200)
        self.send_header("Content-Type", "text/event-stream; charset=utf-8")
        self.send_header("Cache-Control", "no-cache")
        self.send_header("Connection", "close")
        self.end_headers()
        try:
            if terminal is not None:
                # 运行已终态：单发终态事件后关闭（不重放增量）
                self.wfile.write(format_sse(terminal).encode("utf-8"))
                self.wfile.flush()
                return
            while True:
                try:
                    event = subscriber.get(timeout=HEARTBEAT_SECONDS)
                except queue.Empty:
                    self.wfile.write(b": ping\n\n")
                    self.wfile.flush()
                    continue
                if event is None:
                    break
                self.wfile.write(format_sse(event).encode("utf-8"))
                self.wfile.flush()
        except (BrokenPipeError, ConnectionResetError, OSError):
            pass
        finally:
            if subscriber is not None:
                self.server.app.detach(run_id, subscriber)

    def _read_body(self) -> bytes | None:
        length_text = self.headers.get("Content-Length", "")
        if not length_text.isdigit():
            self._send_json(400, {"code": "INVALID_REQUEST", "detail": "缺少 Content-Length"})
            return None
        length = int(length_text)
        if length < 0 or length > MAX_BODY_BYTES:
            self._send_json(400, {"code": "INVALID_REQUEST", "detail": "请求体过大"})
            return None
        return self.rfile.read(length)

    def _send_json(self, status: int, payload: dict[str, Any]) -> None:
        body = json.dumps(payload, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)


def _run_id_for(path: str, prefix: str, suffix: str) -> str | None:
    """从内部接口路径提取 run_id；不匹配返回 None。"""
    if not path.startswith(prefix) or not path.endswith(suffix):
        return None
    run_id = path[len(prefix) : -len(suffix)]
    return run_id if run_id and "/" not in run_id else None


def create_server(config: AgentConfig, app: AgentApp) -> AgentServer:
    return AgentServer((config.host, config.port), app)


def create_app(config: AgentConfig) -> AgentApp:
    """按配置装配应用（provider 由配置决定；依赖缺失在此显式失败）。"""
    provider = create_provider(config)
    return AgentApp(lambda: provider)


def run(config: AgentConfig) -> None:
    create_server(config, create_app(config)).serve_forever()
