#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

usage() {
  cat <<'EOF'
用法：
  bash tools/dev.sh migrate  # 仅初始化空的本地开发数据库
  bash tools/dev.sh up       # 启动全栈；按 Ctrl-C 停止

必需环境变量：
  CORE_DATABASE_URL  Core 使用的 PostgreSQL 连接串

migrate 还要求显式设置 DRRAIN_DEV_ALLOW_MIGRATIONS=1。
EOF
}

psql_command() {
  if [ -n "${DEV_PG_CONTAINER:-}" ]; then
    command -v docker >/dev/null || { echo "缺少 docker 客户端" >&2; exit 1; }
    : "${DEV_PG_DB:?使用 DEV_PG_CONTAINER 时请设置 DEV_PG_DB}"
    docker exec -i "$DEV_PG_CONTAINER" psql -U "${DEV_PG_USER:-postgres}" -d "$DEV_PG_DB" -X "$@"
  else
    command psql "$CORE_DATABASE_URL" -X "$@"
  fi
}

command="${1:-up}"
case "$command" in
  -h|--help|help)
    usage
    exit 0
    ;;
  migrate)
    : "${CORE_DATABASE_URL:?请设置 CORE_DATABASE_URL，且仅指向本地开发数据库}"
    if [ "${DRRAIN_DEV_ALLOW_MIGRATIONS:-0}" != "1" ]; then
      echo "拒绝迁移：仅在确认目标为空的本地开发库后设置 DRRAIN_DEV_ALLOW_MIGRATIONS=1" >&2
      exit 2
    fi
    if [ -z "${DEV_PG_CONTAINER:-}" ]; then
      command -v psql >/dev/null || { echo "缺少 psql；请安装 PostgreSQL 客户端" >&2; exit 1; }
    fi
    server_addr="$(psql_command -A -t -v ON_ERROR_STOP=1 \
      -c "SELECT coalesce(inet_server_addr()::text, 'local-socket')")"
    case "$server_addr" in
      127.0.0.1|::1|local-socket) ;;
      *) echo "拒绝迁移：数据库必须通过本机回环地址或 Unix socket 访问" >&2; exit 2 ;;
    esac
    table_count="$(psql_command -A -t -v ON_ERROR_STOP=1 \
      -c "SELECT count(*) FROM pg_catalog.pg_tables WHERE schemaname = 'public'")"
    if [ "$table_count" != "0" ]; then
      echo "拒绝迁移：public schema 非空；此入口只初始化空数据库" >&2
      exit 2
    fi
    psql_command -v ON_ERROR_STOP=1 < apps/core-service/migrations/0001_init.sql
    psql_command -v ON_ERROR_STOP=1 < apps/core-service/migrations/0002_schema_migrations.sql
    echo "本地开发数据库初始化完成"
    exit 0
    ;;
  up)
    ;;
  *)
    usage >&2
    exit 2
    ;;
esac

: "${CORE_DATABASE_URL:?请设置 CORE_DATABASE_URL，且仅指向本地开发数据库}"

for tool in cmake go python3 node npm openssl curl; do
  command -v "$tool" >/dev/null || { echo "缺少必需工具：$tool" >&2; exit 1; }
done
if [ ! -x apps/web/node_modules/.bin/vite ]; then
  echo "缺少 Web 依赖；请先运行：cd apps/web && npm ci" >&2
  exit 1
fi

CORE_LISTEN="${CORE_LISTEN:-127.0.0.1:8081}"
AGENT_LISTEN="${AGENT_LISTEN:-127.0.0.1:8082}"
WEB_HOST="${WEB_HOST:-127.0.0.1}"
WEB_PORT="${WEB_PORT:-5173}"
case "$WEB_PORT" in
  *[!0-9]*|"") echo "WEB_PORT 必须为数字" >&2; exit 2 ;;
esac
DEV_ORIGIN="https://127.0.0.1:${WEB_PORT}"
ALLOWED_ORIGINS="${GATEWAY_ALLOWED_ORIGINS:-}"
if [ -n "$ALLOWED_ORIGINS" ]; then
  ALLOWED_ORIGINS="${ALLOWED_ORIGINS},${DEV_ORIGIN}"
else
  ALLOWED_ORIGINS="$DEV_ORIGIN"
fi

TMP_DIR="$(mktemp -d "${TMPDIR:-/tmp}/drrain-dev.XXXXXX")"
CORE_PID=""
AGENT_PID=""
GATEWAY_PID=""
WEB_PID=""

cleanup() {
  set +e
  for pid in "$WEB_PID" "$GATEWAY_PID" "$AGENT_PID" "$CORE_PID"; do
    if [ -n "$pid" ]; then kill "$pid" 2>/dev/null; fi
  done
  wait 2>/dev/null
  rm -f "$TMP_DIR/dev.crt" "$TMP_DIR/dev.key" "$TMP_DIR/gateway" \
    "$TMP_DIR/core.log" "$TMP_DIR/agent.log" "$TMP_DIR/gateway.log" "$TMP_DIR/web.log"
  rmdir "$TMP_DIR" 2>/dev/null
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

echo "构建 Core 与 Gateway…"
cmake -S apps/core-service -B apps/core-service/build
cmake --build apps/core-service/build
go -C apps/api-gateway build -o "$TMP_DIR/gateway" .

openssl req -x509 -newkey rsa:2048 -nodes -keyout "$TMP_DIR/dev.key" \
  -out "$TMP_DIR/dev.crt" -days 1 -subj "/CN=127.0.0.1" >/dev/null 2>&1

echo "启动 Core、Agent、Gateway 与 Web…"
CORE_DATABASE_URL="$CORE_DATABASE_URL" CORE_LISTEN="$CORE_LISTEN" \
  apps/core-service/build/core-service >"$TMP_DIR/core.log" 2>&1 &
CORE_PID=$!
PYTHONPATH=apps/agent-runtime/src AGENT_LISTEN="$AGENT_LISTEN" \
  AGENT_PROVIDER="${AGENT_PROVIDER:-mock}" \
  python3 -m drrain_agent >"$TMP_DIR/agent.log" 2>&1 &
AGENT_PID=$!
GATEWAY_LISTEN="127.0.0.1:8080" \
  GATEWAY_CORE_URL="http://${CORE_LISTEN}" GATEWAY_AGENT_URL="http://${AGENT_LISTEN}" \
  GATEWAY_ALLOWED_ORIGINS="$ALLOWED_ORIGINS" \
  "$TMP_DIR/gateway" >"$TMP_DIR/gateway.log" 2>&1 &
GATEWAY_PID=$!
(
  cd apps/web
  E2E_TLS_CERT="$TMP_DIR/dev.crt" E2E_TLS_KEY="$TMP_DIR/dev.key" \
    ./node_modules/.bin/vite --host "$WEB_HOST" --port "$WEB_PORT" --strictPort
) >"$TMP_DIR/web.log" 2>&1 &
WEB_PID=$!

wait_for() {
  local url="$1"
  local name="$2"
  for _ in $(seq 1 30); do
    if curl -kfsS "$url" >/dev/null 2>&1; then
      return 0
    fi
    sleep 1
  done
  echo "$name 未就绪；服务日志：" >&2
  for log in "$TMP_DIR/core.log" "$TMP_DIR/agent.log" "$TMP_DIR/gateway.log" "$TMP_DIR/web.log"; do
    echo "--- $log" >&2
    tail -n 30 "$log" >&2
  done
  return 1
}

wait_for "http://${CORE_LISTEN}/healthz" "Core"
wait_for "http://${AGENT_LISTEN}/healthz" "Agent"
wait_for "http://127.0.0.1:8080/healthz" "Gateway"
wait_for "${DEV_ORIGIN}/" "Web"

echo "DrRainAI 已就绪：https://127.0.0.1:${WEB_PORT}"
echo "使用合成账号；首次建号示例见 docs/operations/LOCAL_DEVELOPMENT.md。"
echo "开发服务器运行中，按 Ctrl-C 停止全部进程。"
if wait "$WEB_PID"; then
  exit 0
else
  result=$?
  cat "$TMP_DIR/web.log" >&2
  exit "$result"
fi
