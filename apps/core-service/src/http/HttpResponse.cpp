/**
 * @file HttpResponse.cpp
 * @brief HTTP 响应构造与序列化实现
 */
#include "http/HttpResponse.h"

#include <algorithm>
#include <cctype>

namespace http
{

namespace
{

std::string ToLower(const std::string& text)
{
    std::string out = text;
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

}  // namespace

void HttpResponse::SetHeader(const std::string& name, const std::string& value)
{
    for (auto& [key, existing] : headers_)
    {
        if (ToLower(key) == ToLower(name))
        {
            existing = value;
            return;
        }
    }
    headers_.emplace_back(name, value);
}

std::string HttpResponse::Header(const std::string& name) const
{
    const std::string lower = ToLower(name);
    for (const auto& [key, value] : headers_)
    {
        if (ToLower(key) == lower)
        {
            return value;
        }
    }
    return "";
}

void HttpResponse::SetJsonBody(const json::Value& value)
{
    content_type_ = "application/json; charset=utf-8";
    body_ = value.dump();
}

void HttpResponse::SetBody(const std::string& content_type, const std::string& body)
{
    content_type_ = content_type;
    body_ = body;
}

std::string HttpResponse::Serialize() const
{
    std::string out = "HTTP/1.1 " + std::to_string(status_) + " " + ReasonPhrase(status_) + "\r\n";
    out += "Content-Type: " + content_type_ + "\r\n";
    out += "Content-Length: " + std::to_string(body_.size()) + "\r\n";
    out += "Connection: close\r\n";
    for (const auto& [name, value] : headers_)
    {
        out += name + ": " + value + "\r\n";
    }
    out += "\r\n";
    out += body_;
    return out;
}

const char* ReasonPhrase(int status)
{
    switch (status)
    {
    case 200:
        return "OK";
    case 201:
        return "Created";
    case 202:
        return "Accepted";
    case 204:
        return "No Content";
    case 400:
        return "Bad Request";
    case 401:
        return "Unauthorized";
    case 403:
        return "Forbidden";
    case 404:
        return "Not Found";
    case 405:
        return "Method Not Allowed";
    case 409:
        return "Conflict";
    case 423:
        return "Locked";
    case 429:
        return "Too Many Requests";
    case 500:
        return "Internal Server Error";
    case 503:
        return "Service Unavailable";
    default:
        return "Unknown";
    }
}

}  // namespace http
