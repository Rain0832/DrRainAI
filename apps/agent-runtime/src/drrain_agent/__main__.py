"""Agent 服务入口。"""

import sys

from .config import AgentConfig
from .server import run


def main() -> None:
    try:
        config = AgentConfig.from_env()
    except ValueError as error:
        print(f"agent-runtime 启动失败: {error}", file=sys.stderr)
        raise SystemExit(1) from error
    print(f"agent-runtime listening on {config.host}:{config.port}", file=sys.stderr)
    run(config)


if __name__ == "__main__":
    main()
