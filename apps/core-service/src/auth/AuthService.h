/**
 * @file AuthService.h
 * @brief 认证：登录、会话校验与登出（ADR-07）
 *
 * - 口令校验 Argon2id；账号不存在时执行等时假校验，不区分账号存在性；
 * - 锁定期间返回 AUTH_LOCKED（HTTP 423）；错误一律 401；
 * - 会话令牌 128 位随机（32 位十六进制），数据库仅存 SHA-256 哈希；
 * - 登录轮换：每次登录创建新会话；登出撤销当前会话。
 */
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "db/Db.h"
#include "repo/IdentityRepo.h"

namespace auth
{

struct LoginOutcome
{
    enum class Status
    {
        kOk,
        kInvalidCredentials,
        kLocked
    };

    Status status = Status::kInvalidCredentials;
    repo::PrincipalRow principal;
    std::vector<repo::MembershipRow> memberships;
    std::string session_token;  ///< 原始令牌：仅本次返回，不落库
    std::string csrf_token;     ///< CSRF 双提交令牌（不落库，随会话 Cookie 下发）
};

struct SessionContext
{
    std::string session_id;
    repo::PrincipalRow principal;
    std::vector<repo::MembershipRow> memberships;
};

class AuthService
{
public:
    explicit AuthService(db::Connection& conn) : conn_(conn), identity_(conn) {}

    LoginOutcome Login(const std::string& identifier, const std::string& password);

    /// 校验会话令牌；成功时续期（空闲 7 天）并返回主体上下文
    std::optional<SessionContext> Verify(const std::string& session_token);

    /// 登出：撤销令牌对应会话（令牌无效时静默处理）
    void Logout(const std::string& session_token);

    /// 令牌哈希（SHA-256 十六进制）
    static std::string HashToken(const std::string& token);

private:
    db::Connection& conn_;
    repo::IdentityRepo identity_;
};

}  // namespace auth
