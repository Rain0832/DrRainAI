/**
 * @file Router.h
 * @brief 简单路径路由：支持 {param} 路径段
 *
 * 匹配失败时返回 404 语义（含方法不匹配），与错误码注册表保持
 * 最小集合一致；路由表在启动时注册，运行期只读。
 */
#pragma once

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "http/HttpRequest.h"
#include "http/HttpResponse.h"

namespace http
{

/// 路径参数：名称 -> 解码后的值
using RouteParams = std::map<std::string, std::string>;

using HttpHandler = std::function<HttpResponse(const HttpRequest& request, const RouteParams& params)>;

class Router
{
public:
    /**
     * @brief 注册路由
     * @param method HTTP 方法（大写，如 GET / POST）
     * @param pattern 路径模板，如 /v1/conversations/{conversation_id}/runs
     * @param handler 处理器
     */
    void Add(const std::string& method, const std::string& pattern, HttpHandler handler);

    /**
     * @brief 分发请求
     * @return 命中处理器与参数时返回 true；否则返回 false（由调用方返回 404）
     */
    bool Dispatch(const HttpRequest& request, HttpHandler* handler, RouteParams* params) const;

private:
    struct Route
    {
        std::string method;
        std::vector<std::string> segments;
        HttpHandler handler;
    };

    static std::vector<std::string> SplitPath(const std::string& path);
    static bool MatchSegments(const Route& route, const std::vector<std::string>& segments, RouteParams* params);

    std::vector<Route> routes_;
};

}  // namespace http
