/**
 * @file Health.h
 * @brief 健康检查：数据库连通状态与响应构造
 *
 * 健康语义见 docs/architecture/ARCHITECTURE.md：
 * status=ok|degraded；database=ok|unavailable|unconfigured。
 */
#pragma once

#include <string>

namespace core
{

/// 检查 PostgreSQL 连通性：ok / unavailable / unconfigured
std::string DatabaseStatus();

/// 构造健康检查 JSON 响应体
std::string HealthJson(const std::string& database_status);

/// 健康检查 HTTP 状态码：200（ok）或 503（其余）
int HealthStatusCode(const std::string& database_status);

}  // namespace core
