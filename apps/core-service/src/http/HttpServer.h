/**
 * @file HttpServer.h
 * @brief 极简 HTTP/1.1 服务器：一连接一线程，Connection: close
 *
 * 骨架阶段的实现边界：
 * - 不支持 keep-alive、chunked、管道化；
 * - 收到完整请求后交给 Router 分发，未命中时调用 fallback 处理器；
 * - 处理器抛出的异常由服务器兜底为 500，避免进程退出。
 */
#pragma once

#include <functional>
#include <string>

#include "http/HttpRequest.h"
#include "http/HttpResponse.h"
#include "http/Router.h"

namespace http
{

class HttpServer
{
public:
    explicit HttpServer(const Router& router) : router_(router) {}

    /// 未命中路由时的处理器（通常返回 404 problem JSON）
    void SetFallback(HttpHandler handler) { fallback_ = std::move(handler); }

    /// 启动监听并阻塞运行；地址格式 host:port
    void Run(const std::string& listen_addr);

private:
    void HandleConnection(int client_fd);

    const Router& router_;
    HttpHandler fallback_;
};

}  // namespace http
