/**
 * @file test_health.cpp
 * @brief Health 模块单元测试：健康 JSON 与状态码
 */
#include "Health.h"
#include "TestSupport.h"

int main()
{
    CHECK(core::HealthStatusCode("ok") == 200);
    CHECK(core::HealthJson("ok").find("\"status\":\"ok\"") != std::string::npos);
    CHECK(core::HealthJson("ok").find("\"database\":\"ok\"") != std::string::npos);

    CHECK(core::HealthStatusCode("unavailable") == 503);
    CHECK(core::HealthJson("unavailable").find("\"status\":\"degraded\"") != std::string::npos);

    CHECK(core::HealthStatusCode("unconfigured") == 503);
    CHECK(core::HealthJson("unconfigured").find("\"database\":\"unconfigured\"") != std::string::npos);

    return test::Summary("Health 单元测试");
}
