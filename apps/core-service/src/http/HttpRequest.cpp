/**
 * @file HttpRequest.cpp
 * @brief HTTP/1.1 请求解析实现
 */
#include "http/HttpRequest.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace http
{

namespace
{

constexpr size_t kMaxHeaderBytes = 16 * 1024;
constexpr size_t kMaxBodyBytes = 128 * 1024;

std::string ToLower(const std::string& text)
{
    std::string out = text;
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

std::string Trim(const std::string& text)
{
    const size_t begin = text.find_first_not_of(" \t");
    if (begin == std::string::npos)
    {
        return "";
    }
    const size_t end = text.find_last_not_of(" \t");
    return text.substr(begin, end - begin + 1);
}

bool ParseHexDigit(char c, int* out)
{
    if (c >= '0' && c <= '9')
    {
        *out = c - '0';
        return true;
    }
    if (c >= 'a' && c <= 'f')
    {
        *out = c - 'a' + 10;
        return true;
    }
    if (c >= 'A' && c <= 'F')
    {
        *out = c - 'A' + 10;
        return true;
    }
    return false;
}

}  // namespace

std::string UrlDecode(const std::string& text, bool plus_as_space)
{
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i)
    {
        const char c = text[i];
        if (c == '%' && i + 2 < text.size())
        {
            int high = 0;
            int low = 0;
            if (ParseHexDigit(text[i + 1], &high) && ParseHexDigit(text[i + 2], &low))
            {
                out.push_back(static_cast<char>((high << 4) | low));
                i += 2;
                continue;
            }
        }
        if (c == '+' && plus_as_space)
        {
            out.push_back(' ');
            continue;
        }
        out.push_back(c);
    }
    return out;
}

bool HttpRequest::Parse(const std::string& raw, std::string* error)
{
    const size_t header_end = raw.find("\r\n\r\n");
    if (header_end == std::string::npos)
    {
        *error = "请求头未完整结束";
        return false;
    }
    if (header_end > kMaxHeaderBytes)
    {
        *error = "请求头超长";
        return false;
    }

    const std::string head = raw.substr(0, header_end);
    const size_t first_line_end = head.find("\r\n");
    const std::string request_line = head.substr(0, first_line_end);

    // 请求行：METHOD SP TARGET SP HTTP/x.y
    const size_t first_space = request_line.find(' ');
    const size_t second_space = first_space == std::string::npos ? std::string::npos : request_line.find(' ', first_space + 1);
    if (first_space == std::string::npos || second_space == std::string::npos)
    {
        *error = "请求行格式错误";
        return false;
    }
    method_ = request_line.substr(0, first_space);
    target_ = request_line.substr(first_space + 1, second_space - first_space - 1);
    const std::string version = request_line.substr(second_space + 1);
    if (version != "HTTP/1.1" && version != "HTTP/1.0")
    {
        *error = "不支持的 HTTP 版本";
        return false;
    }
    if (method_.empty() || target_.empty())
    {
        *error = "请求行格式错误";
        return false;
    }

    // 头部字段
    size_t pos = first_line_end == std::string::npos ? head.size() : first_line_end + 2;
    while (pos < head.size())
    {
        const size_t line_end = head.find("\r\n", pos);
        const std::string line = line_end == std::string::npos ? head.substr(pos) : head.substr(pos, line_end - pos);
        pos = line_end == std::string::npos ? head.size() : line_end + 2;
        if (line.empty())
        {
            continue;
        }
        const size_t colon = line.find(':');
        if (colon == std::string::npos)
        {
            *error = "头部字段缺少冒号";
            return false;
        }
        headers_.emplace_back(ToLower(Trim(line.substr(0, colon))), Trim(line.substr(colon + 1)));
    }

    if (!Header("transfer-encoding").empty())
    {
        *error = "不支持 chunked 传输";
        return false;
    }

    // 请求体：按 Content-Length 截取
    const std::string content_length = Header("content-length");
    size_t body_length = 0;
    if (!content_length.empty())
    {
        char* end = nullptr;
        const long parsed = std::strtol(content_length.c_str(), &end, 10);
        if (end == nullptr || *end != '\0' || parsed < 0)
        {
            *error = "Content-Length 非法";
            return false;
        }
        body_length = static_cast<size_t>(parsed);
        if (body_length > kMaxBodyBytes)
        {
            *error = "请求体超长";
            return false;
        }
    }
    const size_t body_start = header_end + 4;
    if (raw.size() < body_start + body_length)
    {
        *error = "请求体不完整";
        return false;
    }
    body_ = raw.substr(body_start, body_length);
    return true;
}

std::string HttpRequest::path() const
{
    const size_t query = target_.find('?');
    const std::string raw_path = query == std::string::npos ? target_ : target_.substr(0, query);
    return UrlDecode(raw_path, false);
}

std::string HttpRequest::QueryParam(const std::string& name) const
{
    const size_t query = target_.find('?');
    if (query == std::string::npos)
    {
        return "";
    }
    const std::string raw_query = target_.substr(query + 1);
    size_t pos = 0;
    while (pos <= raw_query.size())
    {
        const size_t amp = raw_query.find('&', pos);
        const std::string pair = amp == std::string::npos ? raw_query.substr(pos) : raw_query.substr(pos, amp - pos);
        const size_t equal = pair.find('=');
        const std::string key = UrlDecode(equal == std::string::npos ? pair : pair.substr(0, equal), true);
        if (key == name)
        {
            return UrlDecode(equal == std::string::npos ? "" : pair.substr(equal + 1), true);
        }
        if (amp == std::string::npos)
        {
            break;
        }
        pos = amp + 1;
    }
    return "";
}

std::string HttpRequest::Header(const std::string& name) const
{
    const std::string lower = ToLower(name);
    for (const auto& [key, value] : headers_)
    {
        if (key == lower)
        {
            return value;
        }
    }
    return "";
}

}  // namespace http
