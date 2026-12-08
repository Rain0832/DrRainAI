/**
 * @file Routes.cpp
 * @brief Core 内部接口实现：认证、会话、消息、运行与终态持久化
 *
 * 关键流程（docs/architecture/ARCHITECTURE.md、docs/diagrams/chat-sequence.mmd）：
 * - 创建运行：持久化用户消息与运行（含幂等键）并返回 agent_request，
 *   由 Gateway 调用 Agent；Agent 启动失败由 Gateway 回调 /finalize
 *   置失败终态并落占位消息（策略 A）；
 * - /finalize 幂等：至多一次终态切换，消息写入冲突兜底；
 * - 内部接口仅本地回环可达，finalize 不校验用户会话。
 */
#include "api/Routes.h"

#include <cstdlib>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

#include "api/ApiUtil.h"
#include "api/Serialize.h"
#include "auth/AuthService.h"
#include "db/Db.h"
#include "http/HttpResponse.h"
#include "repo/ChatRepo.h"
#include "repo/RunRepo.h"
#include "util/Sha256.h"
#include "util/Uuid.h"

namespace api
{

namespace
{

constexpr const char* kSessionHeader = "X-Session-Token";
constexpr const char* kIdempotencyHeader = "Idempotency-Key";
constexpr size_t kMaxIdempotencyKeyLength = 128;
constexpr size_t kMaxMessageChars = 20000;
constexpr size_t kMaxErrorCodeLength = 64;
constexpr int kDefaultLimit = 50;
constexpr int kMaxLimit = 200;
constexpr int kContextMessageLimit = 20;

/// 进程级依赖：数据库连接串
struct Deps
{
    std::string database_url;
};

/// UTF-8 码点计数（合同按字符数限制）
size_t CountChars(const std::string& text)
{
    size_t count = 0;
    for (const unsigned char byte : text)
    {
        if ((byte & 0xC0) != 0x80)
        {
            ++count;
        }
    }
    return count;
}

/// 幂等请求指纹：方法 + 路径 + 请求体
std::string RequestHash(const http::HttpRequest& request)
{
    return util::Sha256Hex(request.method() + " " + request.path() + "\n" + request.body());
}

/// 解析 limit 查询参数（默认 50，上限 200）
bool ParseLimit(const http::HttpRequest& request, int* limit)
{
    const std::string raw = request.QueryParam("limit");
    if (raw.empty())
    {
        *limit = kDefaultLimit;
        return true;
    }
    for (const char c : raw)
    {
        if (c < '0' || c > '9')
        {
            return false;
        }
    }
    const long value = std::strtol(raw.c_str(), nullptr, 10);
    if (value < 1 || value > kMaxLimit)
    {
        return false;
    }
    *limit = static_cast<int>(value);
    return true;
}

/// 幂等键：缺失返回空串；超长返回 nullopt（400）
std::optional<std::string> IdempotencyKeyOf(const http::HttpRequest& request)
{
    const std::string key = request.Header(kIdempotencyHeader);
    if (key.size() > kMaxIdempotencyKeyLength)
    {
        return std::nullopt;
    }
    return key;
}

std::optional<auth::SessionContext> Authenticate(db::Connection& conn, const http::HttpRequest& request)
{
    auth::AuthService service(conn);
    return service.Verify(request.Header(kSessionHeader));
}

/// 记录审计（元数据；不含正文与凭据）
void Audit(db::Connection& conn, const std::optional<std::string>& principal_id, const std::string& action,
           const std::string& object_type, const std::string& object_id, const std::string& result)
{
    repo::RunRepo runs(conn);
    runs.InsertAudit(util::GenerateUuid(), principal_id, action, object_type, object_id, result, std::nullopt);
}

// ---------------------------------------------------------------------------
// 认证
// ---------------------------------------------------------------------------

http::HttpResponse HandleLogin(const Deps& deps, const http::HttpRequest& request, const http::RouteParams&)
{
    const std::string request_id = RequestIdOf(request);
    const json::Value body = json::Value::Parse(request.body(), nullptr);
    if (!body.isObject())
    {
        return InvalidRequest("请求体必须是 JSON 对象", request_id);
    }
    const std::string identifier = body["identifier"].asString();
    const std::string password = body["password"].asString();
    if (identifier.empty() || identifier.size() > 320 || password.empty() || password.size() > 128)
    {
        return InvalidRequest("identifier 或 password 缺失或超长", request_id);
    }

    db::Connection conn(deps.database_url);
    auth::AuthService service(conn);
    const auth::LoginOutcome outcome = service.Login(identifier, password);
    if (outcome.status == auth::LoginOutcome::Status::kLocked)
    {
        Audit(conn, outcome.principal.principal_id, "auth.login", "principal", outcome.principal.principal_id, "locked");
        return Problem(423, "AUTH_LOCKED", "", request_id);
    }
    if (outcome.status != auth::LoginOutcome::Status::kOk)
    {
        Audit(conn, std::nullopt, "auth.login", "principal", "", "failure");
        return Problem(401, "AUTH_INVALID_CREDENTIALS", "", request_id);
    }

    Audit(conn, outcome.principal.principal_id, "auth.login", "principal", outcome.principal.principal_id, "success");
    json::Object envelope;
    envelope["principal"] = PrincipalJson(outcome.principal, outcome.memberships);
    envelope["session_token"] = json::Value(outcome.session_token);
    envelope["csrf_token"] = json::Value(outcome.csrf_token);
    return Json(200, json::Value(std::move(envelope)), request_id);
}

http::HttpResponse HandleLogout(const Deps& deps, const http::HttpRequest& request, const http::RouteParams&)
{
    const std::string request_id = RequestIdOf(request);
    db::Connection conn(deps.database_url);
    const std::optional<auth::SessionContext> session = Authenticate(conn, request);
    if (!session.has_value())
    {
        return AuthRequired(request_id);
    }
    auth::AuthService service(conn);
    service.Logout(request.Header(kSessionHeader));
    Audit(conn, session->principal.principal_id, "auth.logout", "session", session->session_id, "success");

    http::HttpResponse response;
    response.SetStatus(204);
    if (!request_id.empty())
    {
        response.SetHeader(kRequestIdHeader, request_id);
    }
    return response;
}

http::HttpResponse HandleMe(const Deps& deps, const http::HttpRequest& request, const http::RouteParams&)
{
    const std::string request_id = RequestIdOf(request);
    db::Connection conn(deps.database_url);
    const std::optional<auth::SessionContext> session = Authenticate(conn, request);
    if (!session.has_value())
    {
        return AuthRequired(request_id);
    }
    return Json(200, PrincipalJson(session->principal, session->memberships), request_id);
}

// ---------------------------------------------------------------------------
// 会话
// ---------------------------------------------------------------------------

/// 选择会话归属租户：优先平台租户（患者平台级），否则首个成员关系
std::optional<std::string> ChooseTenant(const std::vector<repo::MembershipRow>& memberships)
{
    for (const repo::MembershipRow& membership : memberships)
    {
        if (membership.tenant_type == "platform")
        {
            return membership.tenant_id;
        }
    }
    if (!memberships.empty())
    {
        return memberships.front().tenant_id;
    }
    return std::nullopt;
}

http::HttpResponse HandleListConversations(const Deps& deps, const http::HttpRequest& request, const http::RouteParams&)
{
    const std::string request_id = RequestIdOf(request);
    int limit = kDefaultLimit;
    if (!ParseLimit(request, &limit))
    {
        return InvalidRequest("limit 必须是 1..200 的整数", request_id);
    }
    const std::string cursor_raw = request.QueryParam("cursor");
    std::optional<std::string> cursor;
    if (!cursor_raw.empty())
    {
        if (!util::IsUuid(cursor_raw))
        {
            return InvalidRequest("cursor 非法", request_id);
        }
        cursor = cursor_raw;
    }

    db::Connection conn(deps.database_url);
    const std::optional<auth::SessionContext> session = Authenticate(conn, request);
    if (!session.has_value())
    {
        return AuthRequired(request_id);
    }

    repo::ChatRepo chats(conn);
    bool has_more = false;
    const std::vector<repo::ConversationRow> rows =
        chats.ListForPrincipal(session->principal.principal_id, limit, cursor, &has_more);

    json::Array items;
    for (const repo::ConversationRow& row : rows)
    {
        items.push_back(ConversationJson(row, chats.Participants(row.conversation_id)));
    }
    json::Object body;
    body["conversations"] = json::Value(std::move(items));
    if (has_more && !rows.empty())
    {
        body["next_cursor"] = json::Value(rows.back().conversation_id);
    }
    return Json(200, json::Value(std::move(body)), request_id);
}

http::HttpResponse HandleCreateConversation(const Deps& deps, const http::HttpRequest& request,
                                            const http::RouteParams&)
{
    const std::string request_id = RequestIdOf(request);
    const std::optional<std::string> key = IdempotencyKeyOf(request);
    if (!key.has_value())
    {
        return InvalidRequest("Idempotency-Key 超长", request_id);
    }

    db::Connection conn(deps.database_url);
    const std::optional<auth::SessionContext> session = Authenticate(conn, request);
    if (!session.has_value())
    {
        return AuthRequired(request_id);
    }
    const std::optional<std::string> tenant_id = ChooseTenant(session->memberships);
    if (!tenant_id.has_value())
    {
        return Forbidden("无可用租户", request_id);
    }

    repo::RunRepo runs(conn);
    if (!key->empty())
    {
        const std::optional<repo::IdemRow> existing = runs.FindIdem(session->principal.principal_id, "conversations", *key);
        if (existing.has_value())
        {
            if (existing->status != "completed" || existing->request_hash != RequestHash(request))
            {
                return Problem(409, "IDEMPOTENCY_CONFLICT", "", request_id);
            }
            return Json(existing->response_status, json::Value::Parse(existing->response_body, nullptr), request_id);
        }
        if (!runs.InsertIdemInProgress(session->principal.principal_id, "conversations", *key, RequestHash(request)))
        {
            return Problem(409, "IDEMPOTENCY_CONFLICT", "", request_id);
        }
    }

    const std::string conversation_id = util::GenerateUuid();
    try
    {
        conn.Begin();
        repo::ChatRepo chats(conn);
        chats.CreateConversation(conversation_id, *tenant_id, session->principal.principal_id);
        conn.Commit();
    }
    catch (...)
    {
        conn.Rollback();
        if (!key->empty())
        {
            runs.DeleteIdem(session->principal.principal_id, "conversations", *key);
        }
        throw;
    }

    repo::ChatRepo chats(conn);
    const std::optional<repo::ConversationRow> row =
        chats.FindForPrincipal(conversation_id, session->principal.principal_id);
    const json::Value body = ConversationJson(*row, chats.Participants(conversation_id));
    if (!key->empty())
    {
        runs.CompleteIdem(session->principal.principal_id, "conversations", *key, 201, body.dump());
    }
    Audit(conn, session->principal.principal_id, "conversation.create", "conversation", conversation_id, "success");
    return Json(201, body, request_id);
}

http::HttpResponse HandleListMessages(const Deps& deps, const http::HttpRequest& request, const http::RouteParams& params)
{
    const std::string request_id = RequestIdOf(request);
    int limit = kDefaultLimit;
    if (!ParseLimit(request, &limit))
    {
        return InvalidRequest("limit 必须是 1..200 的整数", request_id);
    }
    const std::string cursor_raw = request.QueryParam("cursor");
    std::optional<std::string> cursor;
    if (!cursor_raw.empty())
    {
        if (!util::IsUuid(cursor_raw))
        {
            return InvalidRequest("cursor 非法", request_id);
        }
        cursor = cursor_raw;
    }
    const std::string conversation_id = params.at("conversation_id");

    db::Connection conn(deps.database_url);
    const std::optional<auth::SessionContext> session = Authenticate(conn, request);
    if (!session.has_value())
    {
        return AuthRequired(request_id);
    }

    repo::ChatRepo chats(conn);
    if (!chats.FindForPrincipal(conversation_id, session->principal.principal_id).has_value())
    {
        return NotFound(request_id);
    }

    bool has_more = false;
    const std::vector<repo::MessageRow> rows = chats.ListMessages(conversation_id, limit, cursor, &has_more);
    json::Array items;
    for (const repo::MessageRow& row : rows)
    {
        items.push_back(MessageJson(row));
    }
    json::Object body;
    body["messages"] = json::Value(std::move(items));
    if (has_more && !rows.empty())
    {
        // 契约 v1.0.1：next_cursor 取页内最旧消息，用于向前翻更早。
        body["next_cursor"] = json::Value(rows.front().message_id);
    }
    return Json(200, json::Value(std::move(body)), request_id);
}

// ---------------------------------------------------------------------------
// 运行
// ---------------------------------------------------------------------------

http::HttpResponse HandleCreateRun(const Deps& deps, const http::HttpRequest& request, const http::RouteParams& params)
{
    const std::string request_id = RequestIdOf(request);
    const std::optional<std::string> key = IdempotencyKeyOf(request);
    if (!key.has_value())
    {
        return InvalidRequest("Idempotency-Key 超长", request_id);
    }

    const json::Value body = json::Value::Parse(request.body(), nullptr);
    if (!body.isObject())
    {
        return InvalidRequest("请求体必须是 JSON 对象", request_id);
    }
    const std::string message = body["message"].asString();
    if (message.empty() || CountChars(message) > kMaxMessageChars)
    {
        return InvalidRequest("message 缺失或超过 20000 字符", request_id);
    }
    const std::string conversation_id = params.at("conversation_id");

    db::Connection conn(deps.database_url);
    const std::optional<auth::SessionContext> session = Authenticate(conn, request);
    if (!session.has_value())
    {
        return AuthRequired(request_id);
    }

    repo::ChatRepo chats(conn);
    if (!chats.FindForPrincipal(conversation_id, session->principal.principal_id).has_value())
    {
        return NotFound(request_id);
    }

    repo::RunRepo runs(conn);
    const std::string endpoint = "runs:" + conversation_id;
    if (!key->empty())
    {
        const std::optional<repo::IdemRow> existing = runs.FindIdem(session->principal.principal_id, endpoint, *key);
        if (existing.has_value())
        {
            if (existing->status != "completed" || existing->request_hash != RequestHash(request))
            {
                return Problem(409, "IDEMPOTENCY_CONFLICT", "", request_id);
            }
            return Json(existing->response_status, json::Value::Parse(existing->response_body, nullptr), request_id);
        }
        if (!runs.InsertIdemInProgress(session->principal.principal_id, endpoint, *key, RequestHash(request)))
        {
            return Problem(409, "IDEMPOTENCY_CONFLICT", "", request_id);
        }
    }

    const std::string run_id = util::GenerateUuid();
    const std::string trigger_message_id = util::GenerateUuid();
    try
    {
        conn.Begin();
        chats.CreateUserMessage(trigger_message_id, conversation_id, session->principal.principal_id, message);
        runs.Create(run_id, conversation_id, trigger_message_id, session->principal.principal_id, request_id);
        conn.Commit();
    }
    catch (...)
    {
        conn.Rollback();
        if (!key->empty())
        {
            runs.DeleteIdem(session->principal.principal_id, endpoint, *key);
        }
        throw;
    }

    // 组装 Agent 上下文：最近 20 条已完成消息（含刚写入的用户消息），
    // 由 Gateway 原样转交给 Agent（内部协议见 docs/architecture/INTERNAL_API.md）
    const std::vector<repo::MessageRow> context = chats.RecentMessages(conversation_id, kContextMessageLimit);
    json::Array messages;
    for (const repo::MessageRow& row : context)
    {
        if (row.state != "completed" || row.content.empty())
        {
            continue;
        }
        json::Object item;
        item["role"] = json::Value(row.sender_type == "assistant" ? "assistant" : "user");
        item["content"] = json::Value(row.content);
        messages.push_back(json::Value(std::move(item)));
    }
    json::Object agent_request;
    agent_request["run_id"] = json::Value(run_id);
    agent_request["conversation_id"] = json::Value(conversation_id);
    agent_request["principal_id"] = json::Value(session->principal.principal_id);
    agent_request["trigger_message_id"] = json::Value(trigger_message_id);
    agent_request["request_id"] = json::Value(request_id);
    agent_request["messages"] = json::Value(std::move(messages));

    json::Object accepted;
    accepted["run_id"] = json::Value(run_id);
    accepted["events_url"] = json::Value("/v1/runs/" + run_id + "/events");
    accepted["status"] = json::Value("accepted");
    accepted["agent_request"] = json::Value(std::move(agent_request));
    const json::Value accepted_body = json::Value(std::move(accepted));
    if (!key->empty())
    {
        runs.CompleteIdem(session->principal.principal_id, endpoint, *key, 202, accepted_body.dump());
    }
    Audit(conn, session->principal.principal_id, "run.create", "run", run_id, "success");
    return Json(202, accepted_body, request_id);
}

http::HttpResponse HandleAuthorizeRun(const Deps& deps, const http::HttpRequest& request, const http::RouteParams& params)
{
    const std::string request_id = RequestIdOf(request);
    db::Connection conn(deps.database_url);
    const std::optional<auth::SessionContext> session = Authenticate(conn, request);
    if (!session.has_value())
    {
        return AuthRequired(request_id);
    }
    repo::RunRepo runs(conn);
    const std::optional<repo::RunRow> run = runs.FindForPrincipal(params.at("run_id"), session->principal.principal_id);
    if (!run.has_value())
    {
        return Problem(404, "RUN_NOT_FOUND", "", request_id);
    }
    // 供 Gateway 合成终态事件：状态、原始请求 ID、错误码与已完成消息 ID
    json::Object body;
    body["status"] = json::Value(run->status);
    body["request_id"] = json::Value(run->request_id);
    if (run->has_error_code)
    {
        body["error_code"] = json::Value(run->error_code);
    }
    if (run->status == "completed")
    {
        repo::ChatRepo chats(conn);
        const std::optional<std::string> message_id = chats.AssistantMessageIdForRun(run->run_id);
        if (message_id.has_value())
        {
            body["message_id"] = json::Value(*message_id);
        }
    }
    return Json(200, json::Value(std::move(body)), request_id);
}

http::HttpResponse HandleCancelRun(const Deps& deps, const http::HttpRequest& request, const http::RouteParams& params)
{
    const std::string request_id = RequestIdOf(request);
    db::Connection conn(deps.database_url);
    const std::optional<auth::SessionContext> session = Authenticate(conn, request);
    if (!session.has_value())
    {
        return AuthRequired(request_id);
    }

    const std::string run_id = params.at("run_id");
    repo::RunRepo runs(conn);
    const std::optional<repo::RunRow> run = runs.FindForPrincipal(run_id, session->principal.principal_id);
    if (!run.has_value())
    {
        return Problem(404, "RUN_NOT_FOUND", "", request_id);
    }
    if (run->status == "completed" || run->status == "failed" || run->status == "cancelled")
    {
        return Problem(409, "RUN_ALREADY_TERMINAL", "", request_id);
    }

    // Core 立即置取消终态并落占位（≤5s 生效）；Gateway 同时通知 Agent 停止生成
    if (runs.SetTerminal(run_id, "cancelled", std::nullopt))
    {
        repo::ChatRepo chats(conn);
        chats.CreateAssistantPlaceholder(util::GenerateUuid(), run->conversation_id, run_id, run->principal_id);
        Audit(conn, session->principal.principal_id, "run.cancelled", "run", run_id, "success");
    }

    http::HttpResponse response;
    response.SetStatus(202);
    if (!request_id.empty())
    {
        response.SetHeader(kRequestIdHeader, request_id);
    }
    return response;
}

http::HttpResponse HandleFinalizeRun(const Deps& deps, const http::HttpRequest& request,
                                     const http::RouteParams& params)
{
    const std::string request_id = RequestIdOf(request);
    const json::Value body = json::Value::Parse(request.body(), nullptr);
    if (!body.isObject())
    {
        return InvalidRequest("请求体必须是 JSON 对象", request_id);
    }
    const std::string outcome = body["outcome"].asString();
    if (outcome != "completed" && outcome != "failed" && outcome != "cancelled")
    {
        return InvalidRequest("outcome 必须是 completed/failed/cancelled", request_id);
    }
    const std::string content = body["content"].asString();
    std::string error_code = body["error_code"].asString();
    if (error_code.size() > kMaxErrorCodeLength)
    {
        error_code.clear();
    }

    const std::string run_id = params.at("run_id");
    db::Connection conn(deps.database_url);
    repo::RunRepo runs(conn);
    const std::optional<repo::RunRow> run = runs.Find(run_id);
    if (!run.has_value())
    {
        return Problem(404, "RUN_NOT_FOUND", "", request_id);
    }

    // 完成但内容为空或超限：按失败处理，避免空白 assistant 消息
    std::string target = outcome;
    std::optional<std::string> terminal_code;
    if (outcome == "completed" && (content.empty() || CountChars(content) > kMaxMessageChars))
    {
        target = "failed";
        terminal_code = "INTERNAL";
    }
    else if (outcome == "failed" && !error_code.empty())
    {
        terminal_code = error_code;
    }

    const bool transitioned = runs.SetTerminal(run_id, target, terminal_code);

    // 终态消息幂等写入：仅在当前状态与目标一致且尚未写入时执行
    repo::ChatRepo chats(conn);
    const std::optional<repo::RunRow> current = runs.Find(run_id);
    if (current.has_value() && current->status == target && !chats.HasAssistantMessageForRun(run_id))
    {
        if (target == "completed")
        {
            chats.CreateAssistantMessage(util::GenerateUuid(), run->conversation_id, run_id, run->principal_id, content);
        }
        else
        {
            chats.CreateAssistantPlaceholder(util::GenerateUuid(), run->conversation_id, run_id, run->principal_id);
        }
    }
    if (transitioned)
    {
        Audit(conn, run->principal_id, "run." + target, "run", run_id, target == "completed" ? "success" : "failure");
    }

    json::Object response_body;
    response_body["status"] = json::Value(current.has_value() ? current->status : target);
    const std::optional<std::string> message_id = chats.AssistantMessageIdForRun(run_id);
    if (message_id.has_value())
    {
        response_body["message_id"] = json::Value(*message_id);
    }
    return Json(200, json::Value(std::move(response_body)), request_id);
}

// ---------------------------------------------------------------------------
// 注册
// ---------------------------------------------------------------------------

/// 统一异常兜底：DbError 仅记录 SQLSTATE，避免参数值进入日志
http::HttpHandler Bind(const Deps& deps,
                       http::HttpResponse (*handler)(const Deps&, const http::HttpRequest&, const http::RouteParams&))
{
    return [deps, handler](const http::HttpRequest& request, const http::RouteParams& params) {
        const std::string request_id = RequestIdOf(request);
        try
        {
            return handler(deps, request, params);
        }
        catch (const db::DbError& error)
        {
            std::cerr << "core-service db error sqlstate=" << error.sqlstate() << std::endl;
            return Internal(request_id);
        }
        catch (const std::exception&)
        {
            std::cerr << "core-service internal error" << std::endl;
            return Internal(request_id);
        }
    };
}

}  // namespace

void RegisterRoutes(http::Router* router, const config::Config& config)
{
    const Deps deps{config.database_url};
    router->Add("POST", "/internal/v1/auth/login", Bind(deps, HandleLogin));
    router->Add("POST", "/internal/v1/auth/logout", Bind(deps, HandleLogout));
    router->Add("GET", "/internal/v1/auth/me", Bind(deps, HandleMe));
    router->Add("GET", "/internal/v1/conversations", Bind(deps, HandleListConversations));
    router->Add("POST", "/internal/v1/conversations", Bind(deps, HandleCreateConversation));
    router->Add("GET", "/internal/v1/conversations/{conversation_id}/messages", Bind(deps, HandleListMessages));
    router->Add("POST", "/internal/v1/conversations/{conversation_id}/runs", Bind(deps, HandleCreateRun));
    router->Add("GET", "/internal/v1/runs/{run_id}/authorize", Bind(deps, HandleAuthorizeRun));
    router->Add("POST", "/internal/v1/runs/{run_id}/cancel", Bind(deps, HandleCancelRun));
    router->Add("POST", "/internal/v1/runs/{run_id}/finalize", Bind(deps, HandleFinalizeRun));
}

}  // namespace api
