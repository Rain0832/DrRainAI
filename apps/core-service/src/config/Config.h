/**
 * @file Config.h
 * @brief Core 服务配置：从环境变量加载
 *
 * 环境变量见 docs/operations/CONFIGURATION.md；缺少必需项时显式启动失败，
 * 禁止默认凭据回退（ADR-07）。
 */
#pragma once

#include <string>

namespace config
{

struct Config
{
    /// CORE_LISTEN，默认 127.0.0.1:8081
    std::string listen = "127.0.0.1:8081";

    /// CORE_DATABASE_URL（必需），PostgreSQL 连接串
    std::string database_url;
};

/// 加载配置；缺少必需项时抛出 std::runtime_error
Config Load();

}  // namespace config
