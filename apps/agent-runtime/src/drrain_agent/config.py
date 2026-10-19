"""Agent 运行时配置：从环境变量加载。"""

import os
from dataclasses import dataclass


@dataclass(frozen=True)
class AgentConfig:
    """进程级配置；provider 缺依赖时显式启动失败。"""

    host: str = "127.0.0.1"
    port: int = 8082
    provider: str = "mock"
    mock_chunk_delay_ms: int = 20
    doubao_api_key: str = ""
    doubao_base_url: str = "https://ark.cn-beijing.volces.com/api/v3"
    doubao_model: str = ""
    doubao_reasoning_effort: str = ""

    @staticmethod
    def from_env(env: dict[str, str] | None = None) -> "AgentConfig":
        values = os.environ if env is None else env
        listen = values.get("AGENT_LISTEN", "127.0.0.1:8082")
        host, _, port_text = listen.rpartition(":")
        if not host or not port_text.isdigit():
            raise ValueError(f"AGENT_LISTEN 非法: {listen}")
        provider = values.get("AGENT_PROVIDER", "mock")
        if provider not in ("mock", "doubao"):
            raise ValueError(f"AGENT_PROVIDER 非法: {provider}")
        config = AgentConfig(
            host=host,
            port=int(port_text),
            provider=provider,
            mock_chunk_delay_ms=int(values.get("AGENT_MOCK_DELAY_MS", "20")),
            doubao_api_key=values.get("DOUBAO_API_KEY", ""),
            doubao_base_url=values.get("DOUBAO_BASE_URL", "https://ark.cn-beijing.volces.com/api/v3").rstrip("/"),
            doubao_model=values.get("DOUBAO_MODEL", ""),
            doubao_reasoning_effort=values.get("DOUBAO_REASONING_EFFORT", ""),
        )
        if config.provider == "doubao":
            if not config.doubao_api_key:
                raise ValueError("DOUBAO_API_KEY 未配置")
            if not config.doubao_model:
                raise ValueError("DOUBAO_MODEL 未配置")
        if config.doubao_reasoning_effort and config.doubao_reasoning_effort not in (
            "minimal",
            "low",
            "medium",
            "high",
        ):
            raise ValueError(f"DOUBAO_REASONING_EFFORT 非法: {config.doubao_reasoning_effort}")
        return config
