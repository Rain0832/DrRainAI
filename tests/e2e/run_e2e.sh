#!/usr/bin/env bash
# 本地/CI 一键端到端：PostgreSQL + Core + Agent + Gateway + 验收脚本 + 浏览器 E2E。
# 浏览器测试由 Playwright 自管 Web 开发服务器（vite，端口 5173）。
#
# 依赖：cmake/g++、go、python3、node/npm（已安装 apps/web 依赖与 Playwright Chromium）、openssl、docker（仅本地模式）、psql（仅外部数据库模式）。
#
# 环境变量：
#   E2E_DATABASE_URL   提供则跳过 docker，直接使用外部数据库（CI 服务容器），并用 psql 迁移
#   E2E_SKIP_MIGRATION 为 1 时跳过迁移（外部数据库已迁移时使用）
#   E2E_MOCK_DELAY_MS  Agent 模拟回复时延，默认 1500（取消类用例需要较大时延）
#   E2E_TEST_CANCEL    为 1（默认）时启用浏览器取消用例
#   E2E_EVAL           为 1 时在浏览器测试前运行 Agent 评测集（含慢用例）
#   E2E_SKIP_API       为 1 时跳过 smoke.sh 与 api.sh
set -euo pipefail
# 本脚本全部访问本机端口；禁用代理环境变量，避免外部代理（如 127.0.0.1:7890）干扰
# Playwright 端口探测与浏览器访问（会把任何 URL 判定为“已占用”或代理到错误服务）。
unset http_proxy https_proxy HTTP_PROXY HTTPS_PROXY
cd "$(dirname "$0")/../.."

GATEWAY_PORT=8080
CORE_PORT=8081
AGENT_PORT=8082
MOCK_DELAY_MS="${E2E_MOCK_DELAY_MS:-1500}"
E2E_TEST_CANCEL="${E2E_TEST_CANCEL:-1}"
E2E_EVAL="${E2E_EVAL:-0}"
E2E_SKIP_API="${E2E_SKIP_API:-0}"
E2E_SKIP_MIGRATION="${E2E_SKIP_MIGRATION:-0}"

PG=drrain-e2e-pg
PG_PORT=5433
DB=drrain_e2e
DOCKER_MODE=1
if [ -n "${E2E_DATABASE_URL:-}" ]; then
  DOCKER_MODE=0
  DATABASE_URL="$E2E_DATABASE_URL"
else
  DATABASE_URL="postgresql://postgres:postgres@127.0.0.1:${PG_PORT}/${DB}"
fi
E2E_PG_CONTAINER=""
if [ "$DOCKER_MODE" = "1" ]; then E2E_PG_CONTAINER="$PG"; fi

ALICE_PW="$(openssl rand -hex 16)"
BOB_PW="$(openssl rand -hex 16)"

# 浏览器测试使用的 Web 端口与 TLS：动态选取空闲端口，并以 https 提供服务。
# 合同要求 __Host- 前缀 Secure Cookie，浏览器不会在 http 源上存储此类 Cookie。
E2E_WEB_PORT="${E2E_WEB_PORT:-$(python3 -c "import socket; s=socket.socket(); s.bind(('127.0.0.1', 0)); print(s.getsockname()[1]); s.close()")}"
E2E_WEB_PROTOCOL=https
E2E_TLS_CERT=/tmp/drrain-e2e-tls.crt
E2E_TLS_KEY=/tmp/drrain-e2e-tls.key
openssl req -x509 -newkey rsa:2048 -nodes -keyout "$E2E_TLS_KEY" -out "$E2E_TLS_CERT" \
  -days 1 -subj "/CN=127.0.0.1" >/dev/null 2>&1
export E2E_WEB_PORT E2E_WEB_PROTOCOL E2E_TLS_CERT E2E_TLS_KEY

CORE_PID=""
AGENT_PID=""
GW_PID=""

cleanup() {
  set +e
  [ -n "$CORE_PID" ] && kill "$CORE_PID" 2>/dev/null
  [ -n "$AGENT_PID" ] && kill "$AGENT_PID" 2>/dev/null
  [ -n "$GW_PID" ] && kill "$GW_PID" 2>/dev/null
  wait 2>/dev/null
  if [ "$DOCKER_MODE" = "1" ]; then
    docker rm -f "$PG" >/dev/null 2>&1
  fi
}

on_exit() {
  code=$?
  if [ "$code" -ne 0 ]; then
    echo "=== E2E 失败，输出服务日志尾部 ==="
    for log in /tmp/e2e-core.log /tmp/e2e-agent.log /tmp/e2e-gateway.log; do
      [ -f "$log" ] && { echo "--- $log"; tail -n 30 "$log"; }
    done
  fi
  cleanup
  exit "$code"
}
trap on_exit EXIT

echo "== 1/7 准备 PostgreSQL 并应用迁移 =="
if [ "$DOCKER_MODE" = "1" ]; then
  docker rm -f "$PG" >/dev/null 2>&1 || true
  docker run -d --name "$PG" -e POSTGRES_PASSWORD=postgres -e POSTGRES_DB="$DB" -p "${PG_PORT}:5432" postgres:16 >/dev/null
  ready=0
  for _ in $(seq 1 60); do
    if docker exec "$PG" psql -U postgres -d "$DB" -c 'select 1' >/dev/null 2>&1; then ready=1; break; fi
    sleep 1
  done
  [ "$ready" = "1" ] || { echo "PostgreSQL 未就绪"; exit 1; }
  if [ "$E2E_SKIP_MIGRATION" != "1" ]; then
    docker exec -i "$PG" psql -v ON_ERROR_STOP=1 -q -U postgres -d "$DB" < apps/core-service/migrations/0001_init.sql
    docker exec -i "$PG" psql -v ON_ERROR_STOP=1 -q -U postgres -d "$DB" < apps/core-service/migrations/0002_schema_migrations.sql
  fi
else
  ready=0
  for _ in $(seq 1 30); do
    if psql "$DATABASE_URL" -c 'select 1' >/dev/null 2>&1; then ready=1; break; fi
    sleep 1
  done
  [ "$ready" = "1" ] || { echo "外部 PostgreSQL 未就绪：$DATABASE_URL"; exit 1; }
  if [ "$E2E_SKIP_MIGRATION" != "1" ]; then
    psql "$DATABASE_URL" -v ON_ERROR_STOP=1 -q -f apps/core-service/migrations/0001_init.sql
    psql "$DATABASE_URL" -v ON_ERROR_STOP=1 -q -f apps/core-service/migrations/0002_schema_migrations.sql
  fi
fi

echo "== 2/7 构建 Core 与 Gateway =="
cmake -S apps/core-service -B apps/core-service/build >/dev/null
cmake --build apps/core-service/build -j"$(nproc)" >/dev/null
go -C apps/api-gateway build -o /tmp/drrain-gateway .

echo "== 3/7 创建合成测试账号 =="
export CORE_DATABASE_URL="$DATABASE_URL"
echo "$ALICE_PW" | apps/core-service/build/core-admin create-user --identifier alice --display-name "Alice 合成"
echo "$BOB_PW" | apps/core-service/build/core-admin create-user --identifier bob --display-name "Bob 合成"

echo "== 4/7 启动 Core / Agent / Gateway =="
CORE_LISTEN="127.0.0.1:${CORE_PORT}" apps/core-service/build/core-service >/tmp/e2e-core.log 2>&1 &
CORE_PID=$!
PYTHONPATH=apps/agent-runtime/src AGENT_LISTEN="127.0.0.1:${AGENT_PORT}" AGENT_PROVIDER=mock \
  AGENT_MOCK_DELAY_MS="$MOCK_DELAY_MS" python3 -m drrain_agent >/tmp/e2e-agent.log 2>&1 &
AGENT_PID=$!
GATEWAY_LISTEN="127.0.0.1:${GATEWAY_PORT}" GATEWAY_CORE_URL="http://127.0.0.1:${CORE_PORT}" \
  GATEWAY_AGENT_URL="http://127.0.0.1:${AGENT_PORT}" \
  GATEWAY_ALLOWED_ORIGINS="https://127.0.0.1:${E2E_WEB_PORT},http://127.0.0.1:${E2E_WEB_PORT},https://localhost:${E2E_WEB_PORT},http://localhost:${E2E_WEB_PORT}" \
  /tmp/drrain-gateway >/tmp/e2e-gateway.log 2>&1 &
GW_PID=$!

echo "== 5/7 等待健康检查 =="
ready=0
for _ in $(seq 1 30); do
  if curl -fsS "http://127.0.0.1:${GATEWAY_PORT}/healthz" 2>/dev/null | grep -q '"status":"ok"'; then ready=1; break; fi
  sleep 1
done
if [ "$ready" != "1" ]; then
  echo "网关健康检查未通过"
  exit 1
fi

if [ "$E2E_SKIP_API" != "1" ]; then
  echo "== 6/7 连通冒烟 + 接口验收 =="
  bash tests/integration/smoke.sh "http://127.0.0.1:${GATEWAY_PORT}"
  E2E_IDENTIFIER=alice E2E_PASSWORD="$ALICE_PW" \
    E2E_IDENTIFIER_B=bob E2E_PASSWORD_B="$BOB_PW" \
    E2E_TENANT_TEST=1 E2E_PG_CONTAINER="$E2E_PG_CONTAINER" E2E_PG_DB="$DB" \
    E2E_TEST_CANCEL="$E2E_TEST_CANCEL" \
    bash tests/integration/api.sh "http://127.0.0.1:${GATEWAY_PORT}"
else
  echo "== 6/7 跳过接口验收（E2E_SKIP_API=1）=="
fi

if [ "$E2E_EVAL" = "1" ]; then
  echo "== 6.5/7 运行 Agent 评测集 =="
  eval_slow=""
  if [ "$MOCK_DELAY_MS" -ge 1000 ]; then eval_slow="--include-slow"; fi
  python3 tests/evaluation/run_eval.py --identifier alice --password "$ALICE_PW" \
    --base-url "http://127.0.0.1:${GATEWAY_PORT}" $eval_slow
fi

echo "== 7/7 浏览器端到端（Playwright，含用户可见行为断言）=="
(
  cd apps/web
  E2E_IDENTIFIER=alice E2E_PASSWORD="$ALICE_PW" E2E_TEST_CANCEL="$E2E_TEST_CANCEL" npx playwright test
)

echo "端到端（接口 + 浏览器）全部通过"
