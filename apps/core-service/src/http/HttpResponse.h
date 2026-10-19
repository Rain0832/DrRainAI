/**
 * @file HttpResponse.h
 * @brief HTTP 响应构造与序列化
 *
 * 连接策略：一律 Connection: close（骨架阶段的简单实现，
 * Gateway 使用 keep-alive 客户端，不受影响）。
 */
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "json/Json.h"

namespace http
{

class HttpResponse
{
public:
    void SetStatus(int code) { status_ = code; }
    int status() const { return status_; }

    void SetHeader(const std::string& name, const std::string& value);
    std::string Header(const std::string& name) const;

    /// 设置 JSON 响应体（application/json; charset=utf-8）
    void SetJsonBody(const json::Value& value);

    /// 设置自定义类型响应体
    void SetBody(const std::string& content_type, const std::string& body);

    /// 序列化为完整 HTTP 响应报文
    std::string Serialize() const;

private:
    int status_ = 200;
    std::vector<std::pair<std::string, std::string>> headers_;
    std::string body_;
    std::string content_type_ = "application/json; charset=utf-8";
};

/// HTTP 状态码原因短语
const char* ReasonPhrase(int status);

}  // namespace http
