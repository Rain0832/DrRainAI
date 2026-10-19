/**
 * @file ApiUtil.cpp
 * @brief API 响应构造函数实现
 */
#include "api/ApiUtil.h"

namespace api
{

namespace
{

/// 错误码 -> 稳定英文短标题（安全，不含敏感信息）
std::string TitleFor(const std::string& code)
{
    if (code == "AUTH_REQUIRED")
    {
        return "Authentication required";
    }
    if (code == "AUTH_INVALID_CREDENTIALS")
    {
        return "Invalid credentials";
    }
    if (code == "AUTH_LOCKED")
    {
        return "Account locked";
    }
    if (code == "FORBIDDEN")
    {
        return "Forbidden";
    }
    if (code == "NOT_FOUND")
    {
        return "Not found";
    }
    if (code == "INVALID_REQUEST")
    {
        return "Invalid request";
    }
    if (code == "RATE_LIMITED")
    {
        return "Rate limited";
    }
    if (code == "IDEMPOTENCY_CONFLICT")
    {
        return "Idempotency conflict";
    }
    if (code == "RUN_NOT_FOUND")
    {
        return "Run not found";
    }
    if (code == "RUN_ALREADY_TERMINAL")
    {
        return "Run already terminal";
    }
    return "Internal server error";
}

}  // namespace

std::string RequestIdOf(const http::HttpRequest& request)
{
    return request.Header(kRequestIdHeader);
}

http::HttpResponse Problem(int status, const std::string& code, const std::string& detail, const std::string& request_id)
{
    json::Object body;
    body["type"] = json::Value("about:blank");
    body["title"] = json::Value(TitleFor(code));
    body["status"] = json::Value(status);
    body["code"] = json::Value(code);
    if (!detail.empty())
    {
        body["detail"] = json::Value(detail);
    }
    body["request_id"] = json::Value(request_id);

    http::HttpResponse response;
    response.SetStatus(status);
    if (!request_id.empty())
    {
        response.SetHeader(kRequestIdHeader, request_id);
    }
    response.SetBody("application/problem+json; charset=utf-8", json::Value(std::move(body)).dump());
    return response;
}

http::HttpResponse Json(int status, const json::Value& body, const std::string& request_id)
{
    http::HttpResponse response;
    response.SetStatus(status);
    if (!request_id.empty())
    {
        response.SetHeader(kRequestIdHeader, request_id);
    }
    response.SetJsonBody(body);
    return response;
}

http::HttpResponse NotFound(const std::string& request_id)
{
    return Problem(404, "NOT_FOUND", "", request_id);
}

http::HttpResponse InvalidRequest(const std::string& detail, const std::string& request_id)
{
    return Problem(400, "INVALID_REQUEST", detail, request_id);
}

http::HttpResponse AuthRequired(const std::string& request_id)
{
    return Problem(401, "AUTH_REQUIRED", "", request_id);
}

http::HttpResponse Forbidden(const std::string& detail, const std::string& request_id)
{
    return Problem(403, "FORBIDDEN", detail, request_id);
}

http::HttpResponse Internal(const std::string& request_id)
{
    return Problem(500, "INTERNAL", "", request_id);
}

}  // namespace api
