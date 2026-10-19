/**
 * @file IdentityRepo.cpp
 * @brief 身份相关数据访问实现
 */
#include "repo/IdentityRepo.h"

#include "util/Uuid.h"

namespace repo
{

namespace
{

const char* kPrincipalColumns =
    "principal_id, identifier, display_name, password_hash, status,"
    " (locked_until IS NOT NULL AND locked_until > now())";

PrincipalRow ReadPrincipal(const db::Result& result)
{
    PrincipalRow row;
    row.principal_id = result.Value(0, 0);
    row.identifier = result.Value(0, 1);
    row.display_name = result.Value(0, 2);
    row.password_hash = result.Value(0, 3);
    row.status = result.Value(0, 4);
    row.is_locked = result.Value(0, 5) == "t";
    return row;
}

}  // namespace

std::optional<PrincipalRow> IdentityRepo::FindByIdentifier(const std::string& identifier)
{
    const db::Result result =
        conn_.Query(std::string("SELECT ") + kPrincipalColumns + " FROM principals WHERE identifier = $1", {identifier});
    if (result.RowCount() == 0)
    {
        return std::nullopt;
    }
    return ReadPrincipal(result);
}

std::optional<PrincipalRow> IdentityRepo::FindById(const std::string& principal_id)
{
    const db::Result result =
        conn_.Query(std::string("SELECT ") + kPrincipalColumns + " FROM principals WHERE principal_id = $1",
                    {principal_id});
    if (result.RowCount() == 0)
    {
        return std::nullopt;
    }
    return ReadPrincipal(result);
}

std::vector<MembershipRow> IdentityRepo::Memberships(const std::string& principal_id)
{
    const db::Result result = conn_.Query(
        "SELECT m.tenant_id, t.tenant_type, m.role FROM memberships m"
        " JOIN tenants t ON t.tenant_id = m.tenant_id"
        " WHERE m.principal_id = $1 ORDER BY m.created_at",
        {principal_id});
    std::vector<MembershipRow> rows;
    for (int i = 0; i < result.RowCount(); ++i)
    {
        MembershipRow row;
        row.tenant_id = result.Value(i, 0);
        row.tenant_type = result.Value(i, 1);
        row.role = result.Value(i, 2);
        rows.push_back(std::move(row));
    }
    return rows;
}

void IdentityRepo::RecordFailedLogin(const std::string& principal_id)
{
    // 15 分钟窗口内累计；达到 10 次加锁 15 分钟并清零计数，避免解锁后立即再次锁定
    conn_.Execute(
        "UPDATE principals SET"
        "  locked_until = CASE WHEN (CASE WHEN last_failed_at > now() - interval '15 minutes'"
        "                               THEN failed_attempts + 1 ELSE 1 END) >= 10"
        "                      THEN now() + interval '15 minutes' ELSE locked_until END,"
        "  failed_attempts = CASE WHEN (CASE WHEN last_failed_at > now() - interval '15 minutes'"
        "                                  THEN failed_attempts + 1 ELSE 1 END) >= 10"
        "                         THEN 0"
        "                         WHEN last_failed_at > now() - interval '15 minutes'"
        "                         THEN failed_attempts + 1 ELSE 1 END,"
        "  last_failed_at = now()"
        " WHERE principal_id = $1",
        {principal_id});
}

void IdentityRepo::ClearFailures(const std::string& principal_id)
{
    conn_.Execute(
        "UPDATE principals SET failed_attempts = 0, last_failed_at = NULL, locked_until = NULL WHERE principal_id = $1",
        {principal_id});
}

std::string IdentityRepo::CreatePrincipal(const std::string& identifier, const std::string& display_name,
                                          const std::string& password_hash)
{
    const std::string principal_id = util::GenerateUuid();
    conn_.Execute(
        "INSERT INTO principals (principal_id, identifier, display_name, password_hash) VALUES ($1, $2, $3, $4)",
        {principal_id, identifier, display_name, password_hash});
    return principal_id;
}

void IdentityRepo::AddMembership(const std::string& principal_id, const std::string& tenant_id, const std::string& role)
{
    conn_.Execute(
        "INSERT INTO memberships (principal_id, tenant_id, role) VALUES ($1, $2, $3)"
        " ON CONFLICT (principal_id, tenant_id) DO UPDATE SET role = EXCLUDED.role",
        {principal_id, tenant_id, role});
}

void IdentityRepo::SetPassword(const std::string& principal_id, const std::string& password_hash)
{
    conn_.Begin();
    try
    {
        conn_.Execute("UPDATE principals SET password_hash = $1, failed_attempts = 0, locked_until = NULL"
                      " WHERE principal_id = $2",
                      {password_hash, principal_id});
        conn_.Execute("UPDATE auth_sessions SET revoked_at = now() WHERE principal_id = $1 AND revoked_at IS NULL",
                      {principal_id});
        conn_.Commit();
    }
    catch (...)
    {
        conn_.Rollback();
        throw;
    }
}

std::string IdentityRepo::PlatformTenantId()
{
    const db::Result result = conn_.Query("SELECT tenant_id FROM tenants WHERE tenant_type = 'platform'");
    return result.RowCount() > 0 ? result.Value(0, 0) : "";
}

bool IdentityRepo::TenantExists(const std::string& tenant_id)
{
    const db::Result result = conn_.Query("SELECT 1 FROM tenants WHERE tenant_id = $1", {tenant_id});
    return result.RowCount() > 0;
}

void IdentityRepo::CreateSession(const std::string& session_id, const std::string& principal_id,
                                 const std::string& token_hash)
{
    conn_.Execute(
        "INSERT INTO auth_sessions (session_id, principal_id, token_hash, idle_expires_at, absolute_expires_at)"
        " VALUES ($1, $2, $3, now() + interval '7 days', now() + interval '30 days')",
        {session_id, principal_id, token_hash});
}

std::optional<SessionRow> IdentityRepo::FindActiveSession(const std::string& token_hash)
{
    const db::Result result = conn_.Query(
        "SELECT session_id, principal_id FROM auth_sessions"
        " WHERE token_hash = $1 AND revoked_at IS NULL"
        "   AND now() < idle_expires_at AND now() < absolute_expires_at",
        {token_hash});
    if (result.RowCount() == 0)
    {
        return std::nullopt;
    }
    SessionRow row;
    row.session_id = result.Value(0, 0);
    row.principal_id = result.Value(0, 1);
    return row;
}

void IdentityRepo::TouchSession(const std::string& session_id)
{
    conn_.Execute("UPDATE auth_sessions SET last_seen_at = now(), idle_expires_at = now() + interval '7 days'"
                  " WHERE session_id = $1",
                  {session_id});
}

void IdentityRepo::RevokeSession(const std::string& session_id)
{
    conn_.Execute("UPDATE auth_sessions SET revoked_at = now() WHERE session_id = $1 AND revoked_at IS NULL",
                  {session_id});
}

void IdentityRepo::RevokeAllSessions(const std::string& principal_id)
{
    conn_.Execute("UPDATE auth_sessions SET revoked_at = now() WHERE principal_id = $1 AND revoked_at IS NULL",
                  {principal_id});
}

}  // namespace repo
