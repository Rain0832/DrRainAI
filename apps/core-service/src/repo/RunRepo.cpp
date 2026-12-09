/**
 * @file RunRepo.cpp
 * @brief 运行、幂等键与审计数据访问实现
 */
#include "repo/RunRepo.h"

namespace repo
{

namespace
{

const char* kRunColumns =
    "r.run_id, r.conversation_id, r.principal_id, coalesce(r.request_id, ''), r.status, (r.error_code IS NOT NULL),"
    " coalesce(r.error_code, ''),"
    " to_char(r.created_at at time zone 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS.MS\"Z\"')";

RunRow ReadRun(const db::Result& result, int row)
{
    RunRow run;
    run.run_id = result.Value(row, 0);
    run.conversation_id = result.Value(row, 1);
    run.principal_id = result.Value(row, 2);
    run.request_id = result.Value(row, 3);
    run.status = result.Value(row, 4);
    run.has_error_code = result.Value(row, 5) == "t";
    run.error_code = result.Value(row, 6);
    run.created_at = result.Value(row, 7);
    return run;
}

}  // namespace

void RunRepo::Create(const std::string& run_id, const std::string& conversation_id,
                     const std::string& trigger_message_id, const std::string& principal_id,
                     const std::string& request_id)
{
    conn_.Execute(
        "INSERT INTO runs (run_id, conversation_id, trigger_message_id, principal_id, request_id, status)"
        " VALUES ($1, $2, $3, $4, $5, 'accepted')",
        {run_id, conversation_id, trigger_message_id, principal_id, request_id});
}

void RunRepo::MarkRunning(const std::string& run_id)
{
    conn_.Execute("UPDATE runs SET status = 'running', started_at = now() WHERE run_id = $1 AND status = 'accepted'",
                  {run_id});
}

bool RunRepo::SetTerminal(const std::string& run_id, const std::string& status,
                          const std::optional<std::string>& error_code)
{
    const int affected = conn_.Execute(
        "UPDATE runs SET status = $2, error_code = $3, finished_at = now()"
        " WHERE run_id = $1 AND status NOT IN ('completed', 'failed', 'cancelled')",
        {run_id, status, error_code.has_value() ? *error_code : std::optional<std::string>()});
    return affected > 0;
}

std::optional<RunRow> RunRepo::Find(const std::string& run_id)
{
    const db::Result result = conn_.Query(std::string("SELECT ") + kRunColumns + " FROM runs r WHERE r.run_id = $1",
                                          {run_id});
    if (result.RowCount() == 0)
    {
        return std::nullopt;
    }
    return ReadRun(result, 0);
}

std::optional<RunRow> RunRepo::FindForPrincipal(const std::string& run_id, const std::string& principal_id)
{
    const db::Result result = conn_.Query(
        std::string("SELECT ") + kRunColumns +
            " FROM runs r JOIN conversations c ON c.conversation_id = r.conversation_id"
            " WHERE r.run_id = $1 AND r.principal_id = $2"
            " AND EXISTS (SELECT 1 FROM memberships m WHERE m.principal_id = $2 AND m.tenant_id = c.tenant_id)",
        {run_id, principal_id});
    if (result.RowCount() == 0)
    {
        return std::nullopt;
    }
    return ReadRun(result, 0);
}

std::optional<IdemRow> RunRepo::FindIdem(const std::string& principal_id, const std::string& endpoint,
                                         const std::string& key)
{
    const db::Result result = conn_.Query(
        "SELECT status, request_hash, coalesce(response_status, 0), coalesce(response_body, '')"
        " FROM idempotency_keys WHERE principal_id = $1 AND endpoint = $2 AND idem_key = $3",
        {principal_id, endpoint, key});
    if (result.RowCount() == 0)
    {
        return std::nullopt;
    }
    IdemRow row;
    row.status = result.Value(0, 0);
    row.request_hash = result.Value(0, 1);
    row.response_status = std::atoi(result.Value(0, 2).c_str());
    row.response_body = result.Value(0, 3);
    return row;
}

bool RunRepo::InsertIdemInProgress(const std::string& principal_id, const std::string& endpoint,
                                   const std::string& key, const std::string& request_hash)
{
    try
    {
        conn_.Execute(
            "INSERT INTO idempotency_keys (idempotency_key_id, principal_id, endpoint, idem_key, request_hash,"
            " status, expires_at)"
            " VALUES (gen_random_uuid(), $1, $2, $3, $4, 'in_progress', now() + interval '24 hours')",
            {principal_id, endpoint, key, request_hash});
        return true;
    }
    catch (const db::DbError& error)
    {
        // 23505 = unique_violation：并发重复键
        if (error.sqlstate() == "23505")
        {
            return false;
        }
        throw;
    }
}

void RunRepo::CompleteIdem(const std::string& principal_id, const std::string& endpoint, const std::string& key,
                           int response_status, const std::string& response_body)
{
    conn_.Execute(
        "UPDATE idempotency_keys SET status = 'completed', response_status = $4, response_body = $5"
        " WHERE principal_id = $1 AND endpoint = $2 AND idem_key = $3",
        {principal_id, endpoint, key, std::to_string(response_status), response_body});
}

void RunRepo::DeleteIdem(const std::string& principal_id, const std::string& endpoint, const std::string& key)
{
    conn_.Execute("DELETE FROM idempotency_keys WHERE principal_id = $1 AND endpoint = $2 AND idem_key = $3",
                  {principal_id, endpoint, key});
}

void RunRepo::CleanupExpiredIdem()
{
    conn_.Execute("DELETE FROM idempotency_keys WHERE expires_at < now()");
}

void RunRepo::InsertAudit(const std::string& audit_id, const std::optional<std::string>& principal_id,
                          const std::string& action, const std::string& object_type, const std::string& object_id,
                          const std::string& result, const std::optional<std::string>& tenant_id)
{
    conn_.Execute(
        "INSERT INTO audit_records (audit_id, principal_id, action, object_type, object_id, result, tenant_id)"
        " VALUES ($1, $2, $3, $4, $5, $6, $7)",
        {audit_id,
         principal_id.has_value() ? *principal_id : std::optional<std::string>(),
         action,
         object_type,
         object_id,
         result,
         tenant_id.has_value() ? *tenant_id : std::optional<std::string>()});
}

}  // namespace repo
