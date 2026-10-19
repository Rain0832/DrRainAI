/**
 * @file AuthService.cpp
 * @brief 认证实现
 */
#include "auth/AuthService.h"

#include "auth/Password.h"
#include "util/Random.h"
#include "util/Sha256.h"
#include "util/Uuid.h"

namespace auth
{

namespace
{

/// 等时假校验使用的固定哈希（口令校验失败路径耗时对齐，降低枚举差异）
const std::string& DummyHash()
{
    static const std::string kDummy = HashPassword("drrain-dummy-password");
    return kDummy;
}

/// 会话令牌：128 位随机（16 字节 -> 32 位十六进制）
std::string NewToken()
{
    return util::RandomHex(16);
}

}  // namespace

std::string AuthService::HashToken(const std::string& token)
{
    return util::Sha256Hex(token);
}

LoginOutcome AuthService::Login(const std::string& identifier, const std::string& password)
{
    LoginOutcome outcome;
    const std::optional<repo::PrincipalRow> principal = identity_.FindByIdentifier(identifier);
    if (!principal.has_value())
    {
        // 等时假校验：与真实失败路径保持相近耗时
        VerifyPassword(password, DummyHash());
        outcome.status = LoginOutcome::Status::kInvalidCredentials;
        return outcome;
    }
    if (principal->is_locked || principal->status != "active")
    {
        // 锁定与禁用均不进行口令校验；禁用对外表现为凭据错误
        if (principal->status != "active")
        {
            VerifyPassword(password, DummyHash());
            outcome.status = LoginOutcome::Status::kInvalidCredentials;
            return outcome;
        }
        outcome.status = LoginOutcome::Status::kLocked;
        return outcome;
    }
    if (!VerifyPassword(password, principal->password_hash))
    {
        identity_.RecordFailedLogin(principal->principal_id);
        outcome.status = LoginOutcome::Status::kInvalidCredentials;
        return outcome;
    }

    identity_.ClearFailures(principal->principal_id);
    outcome.status = LoginOutcome::Status::kOk;
    outcome.principal = *principal;
    outcome.memberships = identity_.Memberships(principal->principal_id);
    outcome.session_token = NewToken();
    outcome.csrf_token = NewToken();
    identity_.CreateSession(util::GenerateUuid(), principal->principal_id, HashToken(outcome.session_token));
    return outcome;
}

std::optional<SessionContext> AuthService::Verify(const std::string& session_token)
{
    if (session_token.empty())
    {
        return std::nullopt;
    }
    const std::optional<repo::SessionRow> session = identity_.FindActiveSession(HashToken(session_token));
    if (!session.has_value())
    {
        return std::nullopt;
    }
    const std::optional<repo::PrincipalRow> principal = identity_.FindById(session->principal_id);
    if (!principal.has_value() || principal->status != "active")
    {
        return std::nullopt;
    }
    identity_.TouchSession(session->session_id);
    SessionContext context;
    context.session_id = session->session_id;
    context.principal = *principal;
    context.memberships = identity_.Memberships(principal->principal_id);
    return context;
}

void AuthService::Logout(const std::string& session_token)
{
    if (session_token.empty())
    {
        return;
    }
    const std::optional<repo::SessionRow> session = identity_.FindActiveSession(HashToken(session_token));
    if (session.has_value())
    {
        identity_.RevokeSession(session->session_id);
    }
}

}  // namespace auth
