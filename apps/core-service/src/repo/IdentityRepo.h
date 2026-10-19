/**
 * @file IdentityRepo.h
 * @brief 身份相关数据访问：主体、成员关系、认证会话与登录锁定
 *
 * 语义边界（ADR-07）：会话空闲 7 天、绝对 30 天；15 分钟内 10 次
 * 失败锁定 15 分钟；登录轮换（新建会话），登出/改密全部撤销。
 */
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "db/Db.h"

namespace repo
{

/// 主体行（is_locked 由数据库按当前时间计算）
struct PrincipalRow
{
    std::string principal_id;
    std::string identifier;
    std::string display_name;
    std::string password_hash;
    std::string status;
    bool is_locked = false;
};

/// 成员关系行（含租户类型）
struct MembershipRow
{
    std::string tenant_id;
    std::string tenant_type;
    std::string role;
};

/// 认证会话行
struct SessionRow
{
    std::string session_id;
    std::string principal_id;
};

class IdentityRepo
{
public:
    explicit IdentityRepo(db::Connection& conn) : conn_(conn) {}

    std::optional<PrincipalRow> FindByIdentifier(const std::string& identifier);

    /// 按主体 ID 查找（会话校验用）
    std::optional<PrincipalRow> FindById(const std::string& principal_id);

    std::vector<MembershipRow> Memberships(const std::string& principal_id);

    /// 记录一次登录失败：15 分钟窗口累计，第 10 次失败锁定 15 分钟并清零计数
    void RecordFailedLogin(const std::string& principal_id);

    /// 登录成功后清零失败计数与锁定
    void ClearFailures(const std::string& principal_id);

    /// 手工建号（core-admin）：创建主体，返回 principal_id
    std::string CreatePrincipal(const std::string& identifier, const std::string& display_name,
                                const std::string& password_hash);

    /// 添加成员关系
    void AddMembership(const std::string& principal_id, const std::string& tenant_id, const std::string& role);

    /// 重置口令并撤销全部会话
    void SetPassword(const std::string& principal_id, const std::string& password_hash);

    /// 平台租户 ID（迁移 0001 固定值）
    std::string PlatformTenantId();

    /// 租户是否存在
    bool TenantExists(const std::string& tenant_id);

    // ---- 认证会话 ----

    void CreateSession(const std::string& session_id, const std::string& principal_id, const std::string& token_hash);

    /// 查找未撤销且未过期的会话（按 token_hash）
    std::optional<SessionRow> FindActiveSession(const std::string& token_hash);

    /// 活动续期：last_seen_at=now，idle_expires_at=now+7 天
    void TouchSession(const std::string& session_id);

    void RevokeSession(const std::string& session_id);

    void RevokeAllSessions(const std::string& principal_id);

private:
    db::Connection& conn_;
};

}  // namespace repo
