/**
 * @file main.cpp
 * @brief Core 服务入口：加载配置、注册路由、启动 HTTP 服务
 */
#include <exception>
#include <iostream>

#include "Health.h"
#include "api/ApiUtil.h"
#include "api/Routes.h"
#include "config/Config.h"
#include "http/HttpServer.h"
#include "http/Router.h"

namespace
{

/// GET /healthz：数据库连通状态
http::HttpResponse HandleHealth(const http::HttpRequest& request, const http::RouteParams&)
{
    const std::string database_status = core::DatabaseStatus();
    http::HttpResponse response;
    response.SetStatus(core::HealthStatusCode(database_status));
    response.SetBody("application/json; charset=utf-8", core::HealthJson(database_status));
    (void)request;
    return response;
}

/// 未命中路由：返回 PROBLEM 404
http::HttpResponse HandleNotFound(const http::HttpRequest& request, const http::RouteParams&)
{
    return api::NotFound(api::RequestIdOf(request));
}

}  // namespace

int main()
{
    try
    {
        const config::Config config = config::Load();

        http::Router router;
        router.Add("GET", "/healthz", HandleHealth);
        api::RegisterRoutes(&router, config);

        http::HttpServer server(router);
        server.SetFallback(HandleNotFound);
        std::cerr << "core-service listening on " << config.listen << std::endl;
        server.Run(config.listen);
    }
    catch (const std::exception& error)
    {
        // 启动失败必须显式退出，禁止默认回退（ADR-07）
        std::cerr << "core-service 启动失败: " << error.what() << std::endl;
        return 1;
    }
    return 0;
}
