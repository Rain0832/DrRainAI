#!/usr/bin/env python3
"""Agent 评测集运行器：对已启动的完整栈执行确定性评测用例（仅合成数据）。

用法：
    python3 tests/evaluation/run_eval.py --identifier alice --password <口令> \
        [--base-url http://127.0.0.1:8080] [--cases-dir tests/evaluation/cases] \
        [--include-slow] [--output /tmp/eval-report.json]

用例格式见 tests/evaluation/README.md。
退出码：0 全部通过（或跳过）；1 存在失败。
"""

from __future__ import annotations

import argparse
import json
import sys
import time
import urllib.error
import urllib.request
import uuid
from datetime import datetime, timezone
from pathlib import Path

TERMINALS = {"run.completed", "run.failed", "run.cancelled"}
DEFAULT_CASES_DIR = Path(__file__).resolve().parent / "cases"
# 评测对象始终是本机栈，显式绕过环境代理，避免代理干扰判定。
OPENER = urllib.request.build_opener(urllib.request.ProxyHandler({}))


class HttpError(Exception):
    """评测过程中的非预期 HTTP 状态。"""


def parse_json(raw: bytes) -> object:
    try:
        return json.loads(raw.decode("utf-8"))
    except (UnicodeDecodeError, json.JSONDecodeError) as error:
        raise HttpError(f"响应不是合法 JSON: {error}") from error


class Client:
    """带会话/CSRF 的最小 HTTP 客户端（与 api.sh 相同的手工 Cookie 方式）。"""

    def __init__(self, base_url: str, identifier: str, password: str) -> None:
        self.base_url = base_url.rstrip("/")
        self.identifier = identifier
        self.password = password
        self.session_token = ""
        self.csrf_token = ""

    def _cookie_header(self) -> str:
        cookie = f"__Host-drrain_session={self.session_token}"
        if self.csrf_token:
            cookie += f"; __Host-drrain_csrf={self.csrf_token}"
        return cookie

    def request(
        self,
        method: str,
        path: str,
        body: object | None = None,
        headers: dict[str, str] | None = None,
        timeout: float = 15,
        authenticated: bool = True,
    ) -> tuple[int, object]:
        data = None if body is None else json.dumps(body).encode("utf-8")
        request = urllib.request.Request(self.base_url + path, data=data, method=method)
        if body is not None:
            request.add_header("Content-Type", "application/json")
        if authenticated and self.session_token:
            request.add_header("Cookie", self._cookie_header())
            if self.csrf_token and method != "GET":
                request.add_header("X-CSRF-Token", self.csrf_token)
        for name, value in (headers or {}).items():
            request.add_header(name, value)
        try:
            with OPENER.open(request, timeout=timeout) as response:
                raw = response.read()
                return response.status, parse_json(raw) if raw else {}
        except urllib.error.HTTPError as error:
            raw = error.read()
            try:
                return error.code, parse_json(raw) if raw else {}
            except HttpError:
                return error.code, {}

    def login(self) -> None:
        request = urllib.request.Request(
            self.base_url + "/v1/auth/login",
            data=json.dumps({"identifier": self.identifier, "password": self.password}).encode("utf-8"),
            method="POST",
        )
        request.add_header("Content-Type", "application/json")
        with OPENER.open(request, timeout=15) as response:
            set_cookies = response.headers.get_all("Set-Cookie") or []
            body = parse_json(response.read())
        for cookie in set_cookies:
            name, _, rest = cookie.partition("=")
            value = rest.split(";", 1)[0]
            if name == "__Host-drrain_session":
                self.session_token = value
            elif name == "__Host-drrain_csrf":
                self.csrf_token = value
        if not self.session_token or not self.csrf_token:
            raise HttpError("登录响应缺少会话或 CSRF Cookie")
        if not isinstance(body, dict) or not body.get("principal_id"):
            raise HttpError("登录响应缺少 principal_id")

    def stream(self, events_url: str, timeout_seconds: float) -> list[dict[str, object]]:
        """读取事件流直到单一终态或超时。"""
        request = urllib.request.Request(self.base_url + events_url, method="GET")
        request.add_header("Cookie", self._cookie_header())
        request.add_header("Accept", "text/event-stream")
        events: list[dict[str, object]] = []
        event_type = ""
        data_lines: list[str] = []
        deadline = time.monotonic() + timeout_seconds
        with OPENER.open(request, timeout=timeout_seconds) as response:
            for raw_line in response:
                if time.monotonic() > deadline:
                    raise HttpError("事件流读取超时")
                line = raw_line.decode("utf-8", errors="replace").rstrip("\r\n")
                if line == "":
                    if data_lines:
                        envelope = json.loads("\n".join(data_lines))
                        events.append(
                            {"type": event_type, "envelope": envelope, "data": envelope.get("data", {})}
                        )
                    event_type, data_lines = "", []
                    if events and events[-1]["type"] in TERMINALS:
                        break
                elif line.startswith(":"):
                    continue
                elif line.startswith("event:"):
                    event_type = line[len("event:") :].strip()
                elif line.startswith("data:"):
                    data_lines.append(line[len("data:") :].strip())
        return events


def create_conversation(client: Client) -> str:
    status, body = client.request(
        "POST", "/v1/conversations", {}, headers={"Idempotency-Key": f"eval-conv-{uuid.uuid4()}"}
    )
    if status != 201 or not isinstance(body, dict) or not body.get("conversation_id"):
        raise HttpError(f"创建会话失败: {status} {body}")
    return str(body["conversation_id"])


def create_run(client: Client, conversation_id: str, message: str, idempotency_key: str) -> tuple[int, dict]:
    status, body = client.request(
        "POST",
        f"/v1/conversations/{conversation_id}/runs",
        {"message": message},
        headers={"Idempotency-Key": idempotency_key},
    )
    if not isinstance(body, dict):
        body = {}
    return status, body


def history(client: Client, conversation_id: str) -> list[dict]:
    status, body = client.request("GET", f"/v1/conversations/{conversation_id}/messages?limit=50")
    if status != 200 or not isinstance(body, dict):
        raise HttpError(f"读取历史失败: {status}")
    return list(body.get("messages", []))


def assistant_with_id(messages: list[dict], message_id: str) -> dict | None:
    for message in messages:
        if message.get("message_id") == message_id:
            return message
    return None


def check(checks: list[dict], name: str, ok: bool, detail: str = "") -> None:
    checks.append({"name": name, "ok": bool(ok), "detail": detail})


def verify_stream_invariants(checks: list[dict], events: list[dict]) -> str:
    kinds = [str(event["type"]) for event in events]
    started_count = kinds.count("run.started")
    if kinds and kinds[0] != "run.started":
        # 已终态运行（如取消先于订阅）直接返回终态事件，无 run.started。
        order_ok = started_count == 0 and len(kinds) == 1 and kinds[0] in TERMINALS
    else:
        order_ok = started_count == 1
    check(checks, "run.started 至多一次且为首事件（或直接终态）", order_ok, ",".join(kinds))
    terminal_kinds = [kind for kind in kinds if kind in TERMINALS]
    check(checks, "唯一终态且在末尾", len(terminal_kinds) == 1 and kinds[-1] == terminal_kinds[0], ",".join(kinds))
    return terminal_kinds[0] if terminal_kinds else ""


def run_case(client: Client, case: dict, include_slow: bool) -> dict:
    case_id = str(case.get("id", "unknown"))
    title = str(case.get("title", ""))
    checks: list[dict] = []
    started = time.monotonic()

    if case.get("requires_slow_mock") and not include_slow:
        return {
            "id": case_id,
            "title": title,
            "status": "SKIP",
            "checks": [{"name": "requires_slow_mock", "ok": True, "detail": "需 --include-slow 且 AGENT_MOCK_DELAY_MS 较大"}],
            "duration_ms": 0,
        }

    try:
        conversation_id = create_conversation(client)

        if "expect_http_error" in case:
            message = case.get("message") or ("a" * int(case.get("message_repeat", 1)))
            status, body = create_run(client, conversation_id, message, f"eval-run-{uuid.uuid4()}")
            expected = case["expect_http_error"]
            check(checks, "HTTP 状态", status == expected["status"], f"实际 {status}")
            code = body.get("code") if isinstance(body, dict) else ""
            check(checks, "错误码", code == expected["code"], f"实际 {code}")
        else:
            message = str(case["message"])
            idempotency_key = f"eval-run-{uuid.uuid4()}"
            status, accepted = create_run(client, conversation_id, message, idempotency_key)
            check(checks, "创建运行返回 202", status == 202, f"实际 {status}")
            run_id = str(accepted.get("run_id", ""))
            events_url = str(accepted.get("events_url", ""))
            check(checks, "响应包含 run_id/events_url", bool(run_id) and bool(events_url))

            if case.get("repeat_run"):
                replay_status, replay = create_run(client, conversation_id, message, idempotency_key)
                check(checks, "同键同体重放返回 202", replay_status == 202, f"实际 {replay_status}")
                check(checks, "重放返回同一 run_id", replay.get("run_id") == run_id, f"实际 {replay.get('run_id')}")

            if case.get("cancel"):
                cancel_status, _ = client.request("POST", f"/v1/runs/{run_id}/cancel")
                check(checks, "取消请求被接受（202）", cancel_status == 202, f"实际 {cancel_status}")

            events = client.stream(events_url, timeout_seconds=float(case.get("stream_timeout_seconds", 60)))
            terminal = verify_stream_invariants(checks, events)
            expect = case.get("expect", {})
            if "terminal" in expect:
                check(checks, "终态类型", terminal == expect["terminal"], f"实际 {terminal}")
            if "delta_min" in expect:
                deltas = [event for event in events if event["type"] == "message.delta"]
                check(checks, "增量事件数量", len(deltas) >= int(expect["delta_min"]), f"实际 {len(deltas)}")

            messages = history(client, conversation_id)
            if "assistant_contains" in expect:
                message_id = ""
                for event in events:
                    if event["type"] == "run.completed":
                        message_id = str(event["data"].get("message_id", ""))  # type: ignore[union-attr]
                assistant = assistant_with_id(messages, message_id) if message_id else None
                content = assistant.get("content", "") if assistant else ""
                check(
                    checks,
                    "assistant 内容包含期望文本",
                    expect["assistant_contains"] in content,
                    f"实际 {content!r}",
                )
            if "history_state" in expect:
                assistant_messages = [m for m in messages if m["sender"]["type"] == "assistant"]
                states_ok = bool(assistant_messages) and all(m["state"] == expect["history_state"] for m in assistant_messages)
                check(checks, "历史 assistant 状态", states_ok, f"实际 {[m['state'] for m in assistant_messages]}")
            if expect.get("history_placeholder"):
                placeholders = [
                    m for m in messages if m["sender"]["type"] == "assistant" and m["state"] == "failed" and m["content"] == ""
                ]
                check(checks, "存在空内容 state=failed 占位", bool(placeholders), f"实际 {len(placeholders)} 条")

            followup = case.get("followup")
            if followup:
                follow_status, follow_accepted = create_run(
                    client, conversation_id, str(followup["message"]), f"eval-run-{uuid.uuid4()}"
                )
                check(checks, "后续运行返回 202", follow_status == 202, f"实际 {follow_status}")
                follow_events = client.stream(str(follow_accepted.get("events_url", "")), timeout_seconds=60)
                follow_terminal = verify_stream_invariants(checks, follow_events)
                check(checks, "后续运行完成", follow_terminal == "run.completed", f"实际 {follow_terminal}")
                follow_messages = history(client, conversation_id)
                contents = [m["content"] for m in follow_messages if m["sender"]["type"] == "assistant"]
                check(
                    checks,
                    "后续回复包含期望文本",
                    any(str(followup["assistant_contains"]) in content for content in contents),
                    f"实际 {contents!r}",
                )
    except (HttpError, urllib.error.URLError, TimeoutError, KeyError) as error:
        check(checks, "执行异常", False, str(error))

    status = "PASS" if all(item["ok"] for item in checks) else "FAIL"
    return {
        "id": case_id,
        "title": title,
        "status": status,
        "checks": checks,
        "duration_ms": int((time.monotonic() - started) * 1000),
    }


def main() -> int:
    parser = argparse.ArgumentParser(description="Agent 评测集运行器")
    parser.add_argument("--base-url", default="http://127.0.0.1:8080")
    parser.add_argument("--identifier", required=True, help="合成测试账号")
    parser.add_argument("--password", required=True)
    parser.add_argument("--cases-dir", default=str(DEFAULT_CASES_DIR))
    parser.add_argument("--include-slow", action="store_true", help="包含需要较大 AGENT_MOCK_DELAY_MS 的用例")
    parser.add_argument("--output", default="", help="报告 JSON 输出路径（默认仅打印摘要）")
    arguments = parser.parse_args()

    case_files = sorted(Path(arguments.cases_dir).glob("*.json"))
    if not case_files:
        print(f"未找到用例：{arguments.cases_dir}", file=sys.stderr)
        return 1

    client = Client(arguments.base_url, arguments.identifier, arguments.password)
    try:
        client.login()
    except (HttpError, urllib.error.URLError, urllib.error.HTTPError) as error:
        print(f"登录失败：{error}", file=sys.stderr)
        return 1

    results = []
    for case_file in case_files:
        case = json.loads(case_file.read_text(encoding="utf-8"))
        result = run_case(client, case, arguments.include_slow)
        results.append(result)
        marker = {"PASS": "PASS", "FAIL": "FAIL", "SKIP": "SKIP"}[result["status"]]
        print(f"[{marker}] {result['id']} - {result['title']} ({result['duration_ms']}ms)")
        for item in result["checks"]:
            if item["ok"]:
                continue
            print(f"       └─ 失败: {item['name']} ({item['detail']})")

    passed = sum(1 for r in results if r["status"] == "PASS")
    failed = sum(1 for r in results if r["status"] == "FAIL")
    skipped = sum(1 for r in results if r["status"] == "SKIP")
    print(f"\n评测完成：PASS {passed}，FAIL {failed}，SKIP {skipped}")

    if arguments.output:
        report = {
            "generated_at": datetime.now(timezone.utc).isoformat(),
            "base_url": arguments.base_url,
            "results": results,
            "summary": {"passed": passed, "failed": failed, "skipped": skipped},
        }
        Path(arguments.output).write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding="utf-8")
        print(f"报告已写入 {arguments.output}")

    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
