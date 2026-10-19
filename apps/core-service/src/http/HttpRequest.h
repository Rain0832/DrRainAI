/**
 * @file HttpRequest.h
 * @brief HTTP/1.1 请求解析
 *
 * 仅支持 Core 实际需要的子集：固定长度体（Content-Length），不支持
 * chunked 与管道化。头字段名统一小写存储，便于大小写不敏感查找。
 */
#pragma once

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace http
{

class HttpRequest
{
public:
    /**
     * @brief 解析原始请求字节（须已包含完整请求体）
     * @param raw 原始报文
     * @param error 失败时写入诊断信息
     * @return 是否解析成功
     */
    bool Parse(const std::string& raw, std::string* error);

    const std::string& method() const { return method_; }
    const std::string& target() const { return target_; }
    const std::string& body() const { return body_; }

    /// 路径（百分号解码，不含查询串）
    std::string path() const;

    /// 查询参数（百分号与 '+' 解码；不存在时返回空串）
    std::string QueryParam(const std::string& name) const;

    /// 请求头（名称大小写不敏感；不存在时返回空串）
    std::string Header(const std::string& name) const;

private:
    std::string method_;
    std::string target_;
    std::string body_;
    std::vector<std::pair<std::string, std::string>> headers_;
};

/// 百分号解码（'+' 视为空格时用于查询串）；非法转义保留原文
std::string UrlDecode(const std::string& text, bool plus_as_space);

}  // namespace http
