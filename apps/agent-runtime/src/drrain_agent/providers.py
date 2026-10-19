"""ProviderAdapter：模型访问统一接口与首发实现（mock / 豆包）。"""

import json
import socket
import time
import urllib.error
import urllib.request
from typing import Iterator, Protocol

from .config import AgentConfig

MAX_MESSAGE_CHARS = 20000

# Agent -> 模型：首 token 30s、单次调用 120s（TIMEOUTS_AND_LIMITS）
FIRST_TOKEN_TIMEOUT_SECONDS = 30
MODEL_CALL_TIMEOUT_SECONDS = 120


class ProviderProtocol(Protocol):
    """模型访问统一接口：按序产出增量文本；错误以 ProviderError 抛出。"""

    def stream(self, messages: list[dict[str, str]]) -> Iterator[str]: ...


class ProviderError(Exception):
    """模型访问错误；code 取 contracts/ERROR_CODES.md 运行层错误码。"""

    def __init__(self, code: str, message: str, retryable: bool) -> None:
        super().__init__(message)
        self.code = code
        self.message = message
        self.retryable = retryable


class MockProvider:
    """确定性流式回复：便于本地与集成测试断言。"""

    def __init__(self, chunk_delay_ms: int = 20, chunk_chars: int = 12) -> None:
        self._delay = max(chunk_delay_ms, 0) / 1000.0
        self._chunk_chars = chunk_chars

    def stream(self, messages: list[dict[str, str]]) -> Iterator[str]:
        last_user = ""
        for message in reversed(messages):
            if message.get("role") == "user":
                last_user = message.get("content", "")
                break
        reply = "这是模拟回复：" + last_user[:50]
        for index in range(0, len(reply), self._chunk_chars):
            if self._delay:
                time.sleep(self._delay)
            yield reply[index : index + self._chunk_chars]


class DoubaoProvider:
    """豆包/火山方舟 OpenAI 兼容流式接入（POST /api/v3/chat/completions）。"""

    def __init__(self, config: AgentConfig) -> None:
        self._config = config

    def stream(self, messages: list[dict[str, str]]) -> Iterator[str]:
        body: dict[str, object] = {
            "model": self._config.doubao_model,
            "messages": messages,
            "stream": True,
        }
        if self._config.doubao_reasoning_effort:
            body["reasoning_effort"] = self._config.doubao_reasoning_effort
        request = urllib.request.Request(
            self._config.doubao_base_url + "/chat/completions",
            data=json.dumps(body).encode("utf-8"),
            headers={
                "Content-Type": "application/json",
                "Authorization": f"Bearer {self._config.doubao_api_key}",
            },
            method="POST",
        )
        deadline = time.monotonic() + MODEL_CALL_TIMEOUT_SECONDS
        try:
            with urllib.request.urlopen(request, timeout=FIRST_TOKEN_TIMEOUT_SECONDS) as response:
                for raw_line in response:
                    if time.monotonic() > deadline:
                        raise ProviderError("MODEL_TIMEOUT", "模型调用超时", True)
                    line = raw_line.decode("utf-8", errors="replace").strip()
                    if not line.startswith("data:"):
                        continue
                    payload = line[5:].strip()
                    if payload == "[DONE]":
                        break
                    text = _extract_delta(payload)
                    if text:
                        yield text
        except urllib.error.HTTPError as error:
            # 仅透出状态类别，不暴露供应商原始错误体
            retryable = error.code == 429 or error.code >= 500
            raise ProviderError("MODEL_ERROR", f"模型服务返回 {error.code}", retryable) from error
        except ProviderError:
            raise
        except (urllib.error.URLError, socket.timeout, TimeoutError) as error:
            raise ProviderError("MODEL_TIMEOUT", "模型服务超时", True) from error
        except (json.JSONDecodeError, KeyError, IndexError) as error:
            raise ProviderError("MODEL_ERROR", "模型响应格式异常", False) from error


def _extract_delta(payload: str) -> str:
    """从流式分块中提取增量文本；忽略推理链增量。"""
    chunk = json.loads(payload)
    choices = chunk.get("choices") or []
    if not choices:
        return ""
    delta = choices[0].get("delta") or {}
    return delta.get("content") or ""


def create_provider(config: AgentConfig) -> MockProvider | DoubaoProvider:
    if config.provider == "doubao":
        return DoubaoProvider(config)
    return MockProvider(chunk_delay_ms=config.mock_chunk_delay_ms)
