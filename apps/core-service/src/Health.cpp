/**
 * @file Health.cpp
 * @brief 健康检查：数据库连通状态与响应构造
 */
#include "Health.h"

#include <libpq-fe.h>

#include <cstdlib>

namespace core
{

std::string DatabaseStatus()
{
    // 未配置连接串时返回 unconfigured；连接失败返回 unavailable
    const char* url = std::getenv("CORE_DATABASE_URL");
    if (url == nullptr || *url == '\0')
    {
        return "unconfigured";
    }

    const char* keywords[] = {"dbname", "connect_timeout", nullptr};
    const char* values[] = {url, "5", nullptr};
    PGconn* conn = PQconnectdbParams(keywords, values, 1);
    if (PQstatus(conn) != CONNECTION_OK)
    {
        PQfinish(conn);
        return "unavailable";
    }

    PGresult* result = PQexec(conn, "SELECT 1");
    const bool ok = result != nullptr && PQresultStatus(result) == PGRES_TUPLES_OK;
    PQclear(result);
    PQfinish(conn);
    return ok ? "ok" : "unavailable";
}

std::string HealthJson(const std::string& database_status)
{
    const std::string status = (database_status == "ok") ? "ok" : "degraded";
    return "{\"service\":\"core\",\"status\":\"" + status + "\",\"database\":\"" + database_status + "\"}";
}

int HealthStatusCode(const std::string& database_status)
{
    return (database_status == "ok") ? 200 : 503;
}

}  // namespace core
