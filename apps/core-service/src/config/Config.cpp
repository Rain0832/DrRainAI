/**
 * @file Config.cpp
 * @brief Core 服务配置加载实现
 */
#include "config/Config.h"

#include <cstdlib>
#include <stdexcept>

namespace config
{

namespace
{

std::string EnvOr(const char* name, const std::string& fallback)
{
    const char* value = std::getenv(name);
    return (value != nullptr && *value != '\0') ? std::string(value) : fallback;
}

}  // namespace

Config Load()
{
    Config config;
    config.listen = EnvOr("CORE_LISTEN", config.listen);
    config.database_url = EnvOr("CORE_DATABASE_URL", "");

    if (config.database_url.empty())
    {
        throw std::runtime_error("缺少必需配置 CORE_DATABASE_URL");
    }
    return config;
}

}  // namespace config
