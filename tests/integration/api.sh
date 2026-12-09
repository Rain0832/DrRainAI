#!/usr/bin/env bash
set -euo pipefail

# 内部验收脚本：覆盖 MVP_SCOPE 验收 1-6 中可在 HTTP 层验证的路径。
# 前置：PostgreSQL + Core + Agent + Gateway 已启动；测试账号由所有者用 core-admin 手工创建（仅合成数据）。
#
# 必填环境变量：E2E_IDENTIFIER、E2E_PASSWORD（账号 A）。
# 可选：E2E_IDENTIFIER_B、E2E_PASSWORD_B（账号 B，用于跨用户拒绝测试）；
#       E2E_TENANT_TEST=1（仅限隔离测试库，验证跨租户拒绝；需要数据库访问）；
#       E2E_TEST_CANCEL=1（需 AGENT_MOCK_DELAY_MS 较大，验证取消终态）。
#
# 用法：E2E_IDENTIFIER=alice E2E_PASSWORD=... bash tests/integration/api.sh [BASE_URL]

BASE_URL="${1:-${BASE_URL:-http://127.0.0.1:8080}}"
E2E_IDENTIFIER="${E2E_IDENTIFIER:?需提供 E2E_IDENTIFIER（合成测试账号）}"
E2E_PASSWORD="${E2E_PASSWORD:?需提供 E2E_PASSWORD}"
E2E_IDENTIFIER_B="${E2E_IDENTIFIER_B:-}"
E2E_PASSWORD_B="${E2E_PASSWORD_B:-}"
E2E_TENANT_TEST="${E2E_TENANT_TEST:-0}"
E2E_TEST_CANCEL="${E2E_TEST_CANCEL:-0}"

WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

pass() { echo "PASS: $1"; }
fail() { echo "FAIL: $1" >&2; exit 1; }

# http METHOD PATH [curl 额外参数...]：输出状态码并写入 $WORK/body
http() {
  local method="$1" path="$2"
  shift 2
  curl -sS -o "$WORK/body" -w '%{http_code}' -X "$method" --max-time 30 "$@" "$BASE_URL$path"
}

db_psql() {
  if [ -n "${E2E_PG_CONTAINER:-}" ]; then
    docker exec -i "$E2E_PG_CONTAINER" psql -U postgres -d "${E2E_PG_DB:?}" -q -v ON_ERROR_STOP=1 "$@"
  else
    psql "${CORE_DATABASE_URL:?}" -q -v ON_ERROR_STOP=1 "$@"
  fi
}

# cookie_value HEADERS NAME：从响应头中取 Set-Cookie 的值
cookie_value() {
  awk -v name="$2" '
    BEGIN { IGNORECASE = 1 }
    $1 == "set-cookie:" && index($2, name "=") == 1 {
      split($2, parts, "=")
      split(parts[2], value, ";")
      print value[1]
      exit
    }
  ' "$1"
}

body_code() { python3 -c 'import json,sys; print(json.load(sys.stdin).get("code",""))' < "$WORK/body"; }
body_field() { python3 -c "import json,sys; print(json.load(sys.stdin).get('$1',''))" < "$WORK/body"; }
uuid() { python3 -c 'import uuid; print(uuid.uuid4())'; }

assert_eq() {
  [ "$1" = "$2" ] || fail "$3（期望 $2，实际 $1）"
}

# --- 0. 健康检查 ---------------------------------------------------------
status="$(http GET /healthz)"
assert_eq "$status" "200" "Gateway /healthz"
pass "服务连通（$BASE_URL）"

# --- 1. 未登录请求被拒 ---------------------------------------------------
status="$(http GET /v1/conversations)"
assert_eq "$status" "401" "未登录访问会话列表被拒"
assert_eq "$(body_code)" "AUTH_REQUIRED" "未登录错误码"
pass "验收 1a：未登录请求被拒（AUTH_REQUIRED）"

# --- 错误密码与登录 ------------------------------------------------------
status="$(http POST /v1/auth/login -H 'Content-Type: application/json' \
  -d "{\"identifier\":\"$E2E_IDENTIFIER\",\"password\":\"wrong-$E2E_PASSWORD\"}")"
assert_eq "$status" "401" "错误密码登录被拒"
assert_eq "$(body_code)" "AUTH_INVALID_CREDENTIALS" "错误密码错误码"

curl -sS -D "$WORK/login-a.headers" -o "$WORK/body" -X POST \
  -H 'Content-Type: application/json' \
  -d "{\"identifier\":\"$E2E_IDENTIFIER\",\"password\":\"$E2E_PASSWORD\"}" \
  "$BASE_URL/v1/auth/login"
SESSION_A="$(cookie_value "$WORK/login-a.headers" "__Host-drrain_session")"
CSRF_A="$(cookie_value "$WORK/login-a.headers" "__Host-drrain_csrf")"
[ -n "$SESSION_A" ] || fail "登录响应缺少会话 Cookie"
[ -n "$CSRF_A" ] || fail "登录响应缺少 CSRF Cookie"
PRINCIPAL_A="$(body_field principal_id)"
[ -n "$PRINCIPAL_A" ] || fail "登录响应缺少 principal_id"
pass "验收 1b：账号可登录并下发会话与 CSRF Cookie"

COOKIE_A="__Host-drrain_session=$SESSION_A; __Host-drrain_csrf=$CSRF_A"
AUTH_A=(-H "Cookie: $COOKIE_A")
WRITE_A=(-H "Cookie: $COOKIE_A" -H "X-CSRF-Token: $CSRF_A" -H 'Content-Type: application/json')

status="$(http GET /v1/auth/me "${AUTH_A[@]}")"
assert_eq "$status" "200" "当前用户"
assert_eq "$(body_field principal_id)" "$PRINCIPAL_A" "当前用户 principal_id"
pass "会话可读取当前主体"

# --- CSRF / Origin 拒绝 --------------------------------------------------
status="$(http POST /v1/conversations "${AUTH_A[@]}" -H 'Content-Type: application/json' -d '{}')"
assert_eq "$status" "403" "缺 CSRF 头的写请求被拒"
assert_eq "$(body_code)" "FORBIDDEN" "缺 CSRF 错误码"
pass "写请求 CSRF 双提交生效"

status="$(http POST /v1/conversations "${WRITE_A[@]}" -H 'Origin: http://evil.example' -d '{}')"
assert_eq "$status" "403" "非白名单 Origin 被拒"
pass "Origin 白名单生效"

# --- 2. 创建会话（幂等）与列表 --------------------------------------------
CONV_KEY="e2e-conv-$(uuid)"
status="$(http POST /v1/conversations "${WRITE_A[@]}" -H "Idempotency-Key: $CONV_KEY" -d '{}')"
assert_eq "$status" "201" "创建会话"
CONVERSATION_ID="$(body_field conversation_id)"
[ -n "$CONVERSATION_ID" ] || fail "创建会话响应缺少 conversation_id"

status="$(http POST /v1/conversations "${WRITE_A[@]}" -H "Idempotency-Key: $CONV_KEY" -d '{}')"
assert_eq "$status" "201" "同键同体重放"
assert_eq "$(body_field conversation_id)" "$CONVERSATION_ID" "重放返回同一会话"
pass "创建会话幂等重放返回同一 conversation_id"

status="$(http GET '/v1/conversations?limit=50' "${AUTH_A[@]}")"
assert_eq "$status" "200" "会话列表"
python3 -c '
import json, sys
payload = json.load(open("'"$WORK"'/body", encoding="utf-8"))
ids = [c["conversation_id"] for c in payload["conversations"]]
sys.exit(0 if "'"$CONVERSATION_ID"'" in ids else 1)
' || fail "会话列表未包含新建会话"
pass "会话列表包含新建会话"

# --- 3. 创建运行 + SSE 事件顺序 + 完成终态 ---------------------------------
RUN_KEY="e2e-run-$(uuid)"
status="$(http POST "/v1/conversations/$CONVERSATION_ID/runs" "${WRITE_A[@]}" \
  -H "Idempotency-Key: $RUN_KEY" -d '{"message":"你好，请做一次合成测试回复"}')"
assert_eq "$status" "202" "创建运行"
RUN_ID="$(body_field run_id)"
EVENTS_URL="$(body_field events_url)"
[ -n "$RUN_ID" ] || fail "创建运行响应缺少 run_id"
[ -n "$EVENTS_URL" ] || fail "创建运行响应缺少 events_url"

status="$(http POST "/v1/conversations/$CONVERSATION_ID/runs" "${WRITE_A[@]}" \
  -H "Idempotency-Key: $RUN_KEY" -d '{"message":"你好，请做一次合成测试回复"}')"
assert_eq "$status" "202" "运行同键同体重放"
assert_eq "$(body_field run_id)" "$RUN_ID" "运行重放返回同一 run_id"

curl -sS -N --max-time 60 -o "$WORK/sse.out" \
  -H "Cookie: __Host-drrain_session=$SESSION_A" -H 'Accept: text/event-stream' \
  "$BASE_URL$EVENTS_URL"

python3 - "$WORK/sse.out" <<'PY' || fail "SSE 事件序列不符合合同"
import json, sys

events = []
for block in open(sys.argv[1], encoding="utf-8").read().split("\n\n"):
    block = block.strip()
    if not block or block.startswith(":"):
        continue
    kind, data = "", None
    for line in block.splitlines():
        if line.startswith("event: "):
            kind = line[len("event: "):]
        elif line.startswith("data: "):
            data = json.loads(line[len("data: "):])
    if data is None:
        print(f"帧缺少 data: {block!r}", file=sys.stderr)
        sys.exit(1)
    if kind != data.get("type"):
        print(f"event 名与 type 不一致: {kind} != {data.get('type')}", file=sys.stderr)
        sys.exit(1)
    events.append(data)

kinds = [e["type"] for e in events]
terminal = [k for k in kinds if k in ("run.completed", "run.failed", "run.cancelled")]
if len(terminal) != 1 or kinds[-1] != terminal[0]:
    print(f"终态事件不唯一或不在末尾: {kinds}", file=sys.stderr)
    sys.exit(1)
if kinds[0] != "run.started":
    print(f"首个事件不是 run.started: {kinds}", file=sys.stderr)
    sys.exit(1)
if kinds.count("run.started") != 1:
    print(f"run.started 多于一次: {kinds}", file=sys.stderr)
    sys.exit(1)
if terminal[0] != "run.completed":
    print(f"预期 run.completed，实际 {terminal[0]}", file=sys.stderr)
    sys.exit(1)
if not events[-1]["data"].get("message_id"):
    print("run.completed 缺少 message_id", file=sys.stderr)
    sys.exit(1)
if not any(k == "message.delta" for k in kinds):
    print("缺少 message.delta 增量事件", file=sys.stderr)
    sys.exit(1)
print(events[-1]["data"]["message_id"], file=open(sys.argv[1] + ".message_id", "w", encoding="utf-8"))
PY
MESSAGE_ID="$(cat "$WORK/sse.out.message_id")"
pass "验收 2：运行事件顺序符合 SSE 合同（started → 增量 → 单一终态）"

status="$(http GET "/v1/conversations/$CONVERSATION_ID/messages?limit=50" "${AUTH_A[@]}")"
assert_eq "$status" "200" "消息历史"
python3 - "$WORK/body" "$MESSAGE_ID" <<'PY' || fail "历史消息与 run.completed 不一致"
import json, sys

payload = json.load(open(sys.argv[1], encoding="utf-8"))
message_id = sys.argv[2]
messages = payload["messages"]
assistant = [m for m in messages if m["message_id"] == message_id]
if len(assistant) != 1:
    print("历史中未找到 run.completed 的 assistant 消息", file=sys.stderr)
    sys.exit(1)
if assistant[0]["state"] != "completed" or assistant[0]["content"] == "":
    print(f"assistant 消息状态异常: {assistant[0]}", file=sys.stderr)
    sys.exit(1)
if not any(m["sender"]["type"] == "principal" for m in messages):
    print("历史缺少用户消息", file=sys.stderr)
    sys.exit(1)
PY
pass "验收 3：成功终态前 assistant 结果已持久化且可重新载入（策略 A 之外）"

# --- 4. 幂等冲突 ----------------------------------------------------------
status="$(http POST "/v1/conversations/$CONVERSATION_ID/runs" "${WRITE_A[@]}" \
  -H "Idempotency-Key: $RUN_KEY" -d '{"message":"不同内容"}')"
assert_eq "$status" "409" "同键不同体冲突"
assert_eq "$(body_code)" "IDEMPOTENCY_CONFLICT" "幂等冲突错误码"
pass "验收 2b：同键不同体返回 409 IDEMPOTENCY_CONFLICT"

# --- 5. 跨用户拒绝（可选） -------------------------------------------------
if [ -n "$E2E_IDENTIFIER_B" ] && [ -n "$E2E_PASSWORD_B" ]; then
  curl -sS -D "$WORK/login-b.headers" -o "$WORK/body" -X POST \
    -H 'Content-Type: application/json' \
    -d "{\"identifier\":\"$E2E_IDENTIFIER_B\",\"password\":\"$E2E_PASSWORD_B\"}" \
    "$BASE_URL/v1/auth/login"
  SESSION_B="$(cookie_value "$WORK/login-b.headers" "__Host-drrain_session")"
  CSRF_B="$(cookie_value "$WORK/login-b.headers" "__Host-drrain_csrf")"
  PRINCIPAL_B="$(body_field principal_id)"
  [ -n "$SESSION_B" ] || fail "账号 B 登录失败"
  [ -n "$CSRF_B" ] || fail "账号 B 登录响应缺少 CSRF Cookie"
  [ -n "$PRINCIPAL_B" ] || fail "账号 B 登录响应缺少 principal_id"
  status="$(http GET "/v1/conversations/$CONVERSATION_ID/messages" -H "Cookie: __Host-drrain_session=$SESSION_B")"
  assert_eq "$status" "404" "用户 B 读取用户 A 的会话被拒"
  pass "验收 1c：未授权用户不能读取他人会话（404）"
else
  echo "SKIP: 未提供 E2E_IDENTIFIER_B/E2E_PASSWORD_B，跳过跨用户拒绝测试（验收 1c）"
fi

# --- 5b. 跨租户资源拒绝（仅隔离测试库） ----------------------------------
if [ "$E2E_TENANT_TEST" = "1" ]; then
  [ -n "${CORE_DATABASE_URL:-}" ] || [ -n "${E2E_PG_CONTAINER:-}" ] || fail "跨租户测试需要隔离数据库访问"
  [ -n "${E2E_IDENTIFIER_B:-}" ] && [ -n "${E2E_PASSWORD_B:-}" ] || fail "跨租户测试需要账号 B"
  TENANT_A_ID="$(uuid)"
  TENANT_B_ID="$(uuid)"
  PARTICIPANT_B_ID="$(uuid)"

  db_psql -v tenant_a="$TENANT_A_ID" -v tenant_b="$TENANT_B_ID" \
    -v principal_a="$PRINCIPAL_A" -v principal_b="$PRINCIPAL_B" <<'SQL'
BEGIN;
INSERT INTO tenants (tenant_id, tenant_type, name)
VALUES (:'tenant_a', 'hospital', 'E2E 合成医院 A'), (:'tenant_b', 'hospital', 'E2E 合成医院 B');
INSERT INTO memberships (principal_id, tenant_id, role)
VALUES (:'principal_a', :'tenant_a', 'doctor'), (:'principal_b', :'tenant_b', 'doctor');
COMMIT;
SQL

  updated="$(db_psql -At -v conversation_id="$CONVERSATION_ID" -v tenant_a="$TENANT_A_ID" <<'SQL'
UPDATE conversations SET tenant_id = :'tenant_a'
WHERE conversation_id = :'conversation_id'
RETURNING conversation_id;
SQL
)"
  [ "$updated" = "$CONVERSATION_ID" ] || fail "跨租户测试会话未能归属租户 A"
  db_psql -v participant_id="$PARTICIPANT_B_ID" -v conversation_id="$CONVERSATION_ID" \
    -v principal_b="$PRINCIPAL_B" <<'SQL'
INSERT INTO participants (participant_id, conversation_id, participant_type, principal_id)
VALUES (:'participant_id', :'conversation_id', 'principal', :'principal_b');
SQL
  updated="$(db_psql -At -v run_id="$RUN_ID" -v principal_b="$PRINCIPAL_B" <<'SQL'
UPDATE runs SET principal_id = :'principal_b'
WHERE run_id = :'run_id'
RETURNING run_id;
SQL
)"
  [ "$updated" = "$RUN_ID" ] || fail "跨租户测试运行未能构造"

  COOKIE_B="__Host-drrain_session=$SESSION_B; __Host-drrain_csrf=$CSRF_B"
  AUTH_B=(-H "Cookie: $COOKIE_B")
  WRITE_B=(-H "Cookie: $COOKIE_B" -H "X-CSRF-Token: $CSRF_B" -H 'Content-Type: application/json')

  status="$(http GET "/v1/conversations/$CONVERSATION_ID/messages" "${AUTH_A[@]}")"
  assert_eq "$status" "200" "租户 A 成员仍可读取本租户会话"
  status="$(http GET '/v1/conversations?limit=50' "${AUTH_B[@]}")"
  assert_eq "$status" "200" "租户 B 会话列表"
  python3 - "$WORK/body" "$CONVERSATION_ID" <<'PY' || fail "会话列表泄露了其他租户资源"
import json, sys

payload = json.load(open(sys.argv[1], encoding="utf-8"))
if any(item["conversation_id"] == sys.argv[2] for item in payload["conversations"]):
    sys.exit(1)
PY
  status="$(http GET "/v1/conversations/$CONVERSATION_ID/messages" "${AUTH_B[@]}")"
  assert_eq "$status" "404" "租户 B 成员读取租户 A 会话被拒"
  assert_eq "$(body_code)" "NOT_FOUND" "跨租户会话错误码"
  status="$(http POST "/v1/conversations/$CONVERSATION_ID/runs" "${WRITE_B[@]}" \
    -H "Idempotency-Key: e2e-cross-tenant-$(uuid)" -d '{"message":"合成跨租户测试"}')"
  assert_eq "$status" "404" "租户 B 成员不能在租户 A 会话创建运行"
  assert_eq "$(body_code)" "NOT_FOUND" "跨租户创建运行错误码"
  status="$(http GET "/v1/runs/$RUN_ID/events" "${AUTH_B[@]}")"
  assert_eq "$status" "404" "租户 B 成员读取租户 A 运行被拒"
  assert_eq "$(body_code)" "RUN_NOT_FOUND" "跨租户运行错误码"
  status="$(http POST "/v1/runs/$RUN_ID/cancel" "${WRITE_B[@]}" -d '')"
  assert_eq "$status" "404" "租户 B 成员不能取消租户 A 运行"
  pass "验收 1d：会话、运行的跨租户访问均拒绝且不泄露资源"
fi

# --- 6. 取消终态（可选） ---------------------------------------------------
if [ "$E2E_TEST_CANCEL" = "1" ]; then
  status="$(http POST "/v1/conversations/$CONVERSATION_ID/runs" "${WRITE_A[@]}" \
    -H "Idempotency-Key: e2e-cancel-$(uuid)" -d '{"message":"这条消息会被取消"}')"
  assert_eq "$status" "202" "创建待取消运行"
  CANCEL_RUN="$(body_field run_id)"
  CANCEL_EVENTS="$(body_field events_url)"
  status="$(http POST "/v1/runs/$CANCEL_RUN/cancel" "${WRITE_A[@]}" -d '')"
  case "$status" in
    202) ;;
    409) fail "取消时运行已终态：请提高 AGENT_MOCK_DELAY_MS 后重试" ;;
    *) fail "取消请求返回 $status" ;;
  esac
  curl -sS -N --max-time 60 -o "$WORK/sse-cancel.out" \
    -H "Cookie: __Host-drrain_session=$SESSION_A" -H 'Accept: text/event-stream' \
    "$BASE_URL$CANCEL_EVENTS"
  grep -q '^event: run.cancelled$' "$WORK/sse-cancel.out" || fail "取消后未收到 run.cancelled 终态"
  status="$(http GET "/v1/conversations/$CONVERSATION_ID/messages?limit=50" "${AUTH_A[@]}")"
  python3 - "$WORK/body" <<'PY' || fail "取消后未发现策略 A 占位消息"
import json, sys

messages = json.load(open(sys.argv[1], encoding="utf-8"))["messages"]
placeholder = [m for m in messages if m["sender"]["type"] == "assistant" and m["state"] == "failed"]
if not placeholder:
    print("未找到 state=failed 的 assistant 占位消息", file=sys.stderr)
    sys.exit(1)
if any(m["content"] != "" for m in placeholder):
    print("占位消息内容应为空", file=sys.stderr)
    sys.exit(1)
PY
  pass "验收 4/5：取消有确定终态（run.cancelled），失败占位以空内容 state=failed 落库"
else
  echo "SKIP: E2E_TEST_CANCEL!=1，跳过取消与占位消息测试（验收 4/5 的取消路径）"
fi

# --- 7. 消息分页（契约 v1.0.1：默认最新页；游标向前翻更早） ------------------
status="$(http POST /v1/conversations "${WRITE_A[@]}" -H "Idempotency-Key: e2e-page-conv-$(uuid)" -d '{}')"
assert_eq "$status" "201" "创建分页测试会话"
PAGE_CONVERSATION="$(body_field conversation_id)"
[ -n "$PAGE_CONVERSATION" ] || fail "分页测试会话缺少 conversation_id"

for i in 1 2 3 4 5; do
  status="$(http POST "/v1/conversations/$PAGE_CONVERSATION/runs" "${WRITE_A[@]}" \
    -H "Idempotency-Key: e2e-page-run-$i-$(uuid)" -d "{\"message\":\"分页合成消息 $i\"}")"
  assert_eq "$status" "202" "创建分页测试运行 $i"
done

# 等待消息集合稳定（未订阅时不应产生模型回复，但避免异步竞态）
prev_count="-1"
count="0"
for _ in 1 2 3 4 5 6 7 8 9 10; do
  status="$(http GET "/v1/conversations/$PAGE_CONVERSATION/messages?limit=200" "${AUTH_A[@]}")"
  assert_eq "$status" "200" "分页测试全量读取"
  cp "$WORK/body" "$WORK/page-all.json"
  count="$(python3 -c 'import json; print(len(json.load(open("'"$WORK"'/page-all.json", encoding="utf-8"))["messages"]))')"
  [ "$count" = "$prev_count" ] && break
  prev_count="$count"
  sleep 1
done
[ "$count" -ge 5 ] || fail "分页测试消息数不足（$count）"

# 分页枚举期间集合可能变化：要求前后全量快照一致，否则重试，保证检查自洽
attempt=0
while :; do
  attempt=$((attempt + 1))
  status="$(http GET "/v1/conversations/$PAGE_CONVERSATION/messages?limit=200" "${AUTH_A[@]}")"
  assert_eq "$status" "200" "分页测试全量读取（前）"
  cp "$WORK/body" "$WORK/page-all-before.json"

  page=0
  cursor=""
  : > "$WORK/page-files.txt"
  while :; do
    page=$((page + 1))
    if [ -z "$cursor" ]; then
      status="$(http GET "/v1/conversations/$PAGE_CONVERSATION/messages?limit=3" "${AUTH_A[@]}")"
    else
      status="$(http GET "/v1/conversations/$PAGE_CONVERSATION/messages?limit=3&cursor=$cursor" "${AUTH_A[@]}")"
    fi
    assert_eq "$status" "200" "分页读取第 $page 页"
    cp "$WORK/body" "$WORK/page-$page.json"
    echo "$WORK/page-$page.json" >> "$WORK/page-files.txt"
    cursor="$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1], encoding="utf-8")).get("next_cursor", ""))' "$WORK/page-$page.json")"
    if [ -z "$cursor" ]; then
      break
    fi
    [ "$page" -lt 20 ] || fail "分页未收敛（超过 20 页）"
  done

  status="$(http GET "/v1/conversations/$PAGE_CONVERSATION/messages?limit=200" "${AUTH_A[@]}")"
  assert_eq "$status" "200" "分页测试全量读取（后）"
  cp "$WORK/body" "$WORK/page-all.json"
  if cmp -s "$WORK/page-all-before.json" "$WORK/page-all.json"; then
    break
  fi
  [ "$attempt" -lt 10 ] || fail "分页期间消息集合持续变化，无法获得稳定快照"
  sleep 2
done

python3 - "$WORK/page-all.json" "$WORK/page-files.txt" <<'PY' || fail "消息分页不符合契约 v1.0.1"
import json, sys

all_messages = json.load(open(sys.argv[1], encoding="utf-8"))["messages"]
page_files = [line.strip() for line in open(sys.argv[2], encoding="utf-8") if line.strip()]
pages = [json.load(open(path, encoding="utf-8"))["messages"] for path in page_files]

if len(pages) < 2:
    print(f"期望至少 2 页，实际 {len(pages)}", file=sys.stderr)
    sys.exit(1)
all_ids = [m["message_id"] for m in all_messages]
# 分页按「最新页在前」依次取回，需反转为时间正序后与全量比较。
flat_ids = [m["message_id"] for page in reversed(pages) for m in page]
if flat_ids != all_ids:
    print(f"分页拼接与全量不一致：全量 {len(all_ids)} 条（{len(pages)} 页）", file=sys.stderr)
    for i, (left, right) in enumerate(zip(all_ids, flat_ids)):
        if left != right:
            print(f"首个差异位于第 {i + 1} 条：全量 {left}，分页 {right}", file=sys.stderr)
            break
    if len(flat_ids) != len(all_ids):
        print(f"条数不同：全量 {len(all_ids)}，分页 {len(flat_ids)}", file=sys.stderr)
    sys.exit(1)
if pages[0][-1]["message_id"] != all_messages[-1]["message_id"]:
    print("首页未以最新消息结尾（默认应为最新一页）", file=sys.stderr)
    sys.exit(1)
last_page_ids = [m["message_id"] for m in pages[-1]]
if all_messages[0]["message_id"] not in last_page_ids:
    print("末页未包含最早消息", file=sys.stderr)
    sys.exit(1)
for page_number, page_messages in enumerate(pages[:-1], start=1):
    if len(page_messages) != 3:
        print(f"第 {page_number} 页条数应为 3，实际 {len(page_messages)}", file=sys.stderr)
        sys.exit(1)
PY
pass "验收 7：消息分页默认最新页、向前翻更早、无重复遗漏"

status="$(http GET "/v1/conversations/$PAGE_CONVERSATION/messages?cursor=not-a-uuid" "${AUTH_A[@]}")"
assert_eq "$status" "400" "非法 cursor 被拒"
assert_eq "$(body_code)" "INVALID_REQUEST" "非法 cursor 错误码"
pass "验收 7b：非法分页游标返回 400 INVALID_REQUEST"

echo
echo "全部通过的验收项与单元测试合并覆盖见 docs/testing/TEST_STRATEGY.md（验收 6 的持久化故障注入在单测覆盖）。"
