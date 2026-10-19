#!/usr/bin/env bash
set -euo pipefail

BASE_URL="${1:-http://127.0.0.1:8080}"
HEALTH_FILE="$(mktemp)"
ATTEMPTS=30

for _ in $(seq 1 "$ATTEMPTS"); do
  if curl -fsS "$BASE_URL/healthz" -o "$HEALTH_FILE"; then
    break
  fi
  sleep 1
done

if [ ! -s "$HEALTH_FILE" ]; then
  echo "gateway /healthz 无响应: $BASE_URL" >&2
  exit 1
fi

cat "$HEALTH_FILE"
echo

python3 - "$HEALTH_FILE" <<'PY'
import json
import sys

with open(sys.argv[1], encoding="utf-8") as fh:
    payload = json.load(fh)

expected = {"service": "gateway", "status": "ok", "core": "ok", "agent": "ok"}
if payload != expected:
    print(f"健康检查结果不符合预期: {payload}", file=sys.stderr)
    sys.exit(1)
print("连通冒烟通过: Gateway -> Core（含 PostgreSQL）与 Gateway -> Agent")
PY
