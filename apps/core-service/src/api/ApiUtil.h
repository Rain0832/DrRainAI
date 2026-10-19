/**
 * @file ApiUtil.h
 * @brief API 响应构造函数：problem JSON 与 JSON 响应
 *
 * 错误码与语义以 contracts/ERROR_CODES.md 为准；REQUEST_ID_HEADER
 * 由 Gateway 校验/生成，Core 侧原样回显。
 */
#pragma once

#include <string>

#include "http/HttpRequest.h"
#include "http/HttpResponse.h"
#include "json/Json.h"

namespace api
{

constexpr const char* kRequestIdHeader = "X-Request-ID";

/// 取请求中的 X-Request-ID（可能为空）
std::string RequestIdOf(const http::HttpRequest& request);

/// 构造 application/problem+json 响应
http::HttpResponse Problem(int status, const std::string& code, const std::string& detail, const std::string& request_id);

/// 构造 application/json 响应（回显 X-Request-ID 头）
http::HttpResponse Json(int status, const json::Value& body, const std::string& request_id);

/// 构造 404 NOT_FOUND 响应（不泄露资源存在性）
http::HttpResponse NotFound(const std::string& request_id);

/// 构造 400 INVALID_REQUEST 响应
http::HttpResponse InvalidRequest(const std::string& detail, const std::string& request_id);

/// 构造 401 AUTH_REQUIRED 响应
http::HttpResponse AuthRequired(const std::string& request_id);

/// 构造 403 FORBIDDEN 响应
http::HttpResponse Forbidden(const std::string& detail, const std::string& request_id);

/// 构造 500 INTERNAL 响应
http::HttpResponse Internal(const std::string& request_id);

}  // namespace api
