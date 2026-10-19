/**
 * @file Routes.h
 * @brief Core 内部接口路由注册
 *
 * 内部接口契约见 docs/architecture/INTERNAL_API.md：Cookie、CSRF 与
 * Origin 校验由 Gateway 完成；Core 以 X-Session-Token 头校验会话。
 */
#pragma once

#include "config/Config.h"
#include "http/Router.h"

namespace api
{

/// 注册全部内部路由（仅绑定回环地址，不对外暴露）
void RegisterRoutes(http::Router* router, const config::Config& config);

}  // namespace api
