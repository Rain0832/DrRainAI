/**
 * @file RunRepo.h
 * @brief 运行、幂等键与审计数据访问
 *
 * 运行至多一个终态（SetTerminal 通过状态条件保证）；幂等键作用域=
 * 用户+端点、保留 24h；审计仅记录必要元数据。
 */
#pragma once

#include <optional>
#include <string>

#include "db/Db.h"

namespace repo
{

struct RunRow
{
    std::string run_id;
    std::string conversation_id;
    std::string principal_id;
    std::string request_id;
    std::string status;
    bool has_error_code = false;
    std::string error_code;
    std::string created_at;
};

struct IdemRow
{
    std::string status;
    std::string request_hash;
    int response_status = 0;
    std::string response_body;
};

class RunRepo
{
public:
    explicit RunRepo(db::Connection& conn) : conn_(conn) {}

    void Create(const std::string& run_id, const std::string& conversation_id, const std::string& trigger_message_id,
                const std::string& principal_id, const std::string& request_id);

    /// accepted -> running（Agent 启动成功后调用）
    void MarkRunning(const std::string& run_id);

    /// 置为终态；已处于终态时返回 false（不覆盖首终态）
    bool SetTerminal(const std::string& run_id, const std::string& status, const std::optional<std::string>& error_code);

    std::optional<RunRow> Find(const std::string& run_id);

    /// 按运行创建者及资源租户成员关系查找（用于取消与 SSE 授权）
    std::optional<RunRow> FindForPrincipal(const std::string& run_id, const std::string& principal_id);

    // ---- 幂等键 ----

    std::optional<IdemRow> FindIdem(const std::string& principal_id, const std::string& endpoint,
                                    const std::string& key);

    /// 写入处理中标记；键已存在（并发）时返回 false
    bool InsertIdemInProgress(const std::string& principal_id, const std::string& endpoint, const std::string& key,
                              const std::string& request_hash);

    void CompleteIdem(const std::string& principal_id, const std::string& endpoint, const std::string& key,
                      int response_status, const std::string& response_body);

    /// 删除幂等键（处理失败且未产生结果时允许客户端重试）
    void DeleteIdem(const std::string& principal_id, const std::string& endpoint, const std::string& key);

    /// 清理过期幂等键（24h）
    void CleanupExpiredIdem();

    // ---- 审计 ----

    void InsertAudit(const std::string& audit_id, const std::optional<std::string>& principal_id,
                     const std::string& action, const std::string& object_type, const std::string& object_id,
                     const std::string& result, const std::optional<std::string>& tenant_id);

private:
    db::Connection& conn_;
};

}  // namespace repo
