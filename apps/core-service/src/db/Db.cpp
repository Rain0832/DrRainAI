/**
 * @file Db.cpp
 * @brief PostgreSQL 访问层实现
 */
#include "db/Db.h"

namespace db
{

namespace
{

std::string SqlStateOf(PGresult* result)
{
    const char* sqlstate = PQresultErrorField(result, PG_DIAG_SQLSTATE);
    return sqlstate != nullptr ? sqlstate : "00000";
}

/// 构造参数数组（文本类型）；与 Params 生命周期一致
struct ParamArrays
{
    explicit ParamArrays(const Result::Params& params)
    {
        values.reserve(params.size());
        lengths.reserve(params.size());
        has_null.reserve(params.size());
        formats.reserve(params.size());
        data.reserve(params.size());
        for (const auto& param : params)
        {
            if (param.has_value())
            {
                data.push_back(*param);
                values.push_back(data.back().c_str());
                has_null.push_back(0);
            }
            else
            {
                values.push_back(nullptr);
                has_null.push_back(1);
            }
            lengths.push_back(0);
            formats.push_back(0);
        }
    }

    std::vector<std::string> data;
    std::vector<const char*> values;
    std::vector<int> lengths;
    std::vector<int> formats;
    std::vector<int> has_null;
};

}  // namespace

Result::Result(PGresult* raw) : raw_(raw) {}

Result::Result(Result&& other) noexcept : raw_(other.raw_)
{
    other.raw_ = nullptr;
}

Result& Result::operator=(Result&& other) noexcept
{
    if (this != &other)
    {
        if (raw_ != nullptr)
        {
            PQclear(raw_);
        }
        raw_ = other.raw_;
        other.raw_ = nullptr;
    }
    return *this;
}

Result::~Result()
{
    if (raw_ != nullptr)
    {
        PQclear(raw_);
    }
}

int Result::RowCount() const
{
    return raw_ != nullptr ? PQntuples(raw_) : 0;
}

bool Result::IsNull(int row, int col) const
{
    return PQgetisnull(raw_, row, col) == 1;
}

std::string Result::Value(int row, int col) const
{
    if (IsNull(row, col))
    {
        return "";
    }
    return std::string(PQgetvalue(raw_, row, col), static_cast<size_t>(PQgetlength(raw_, row, col)));
}

Connection::Connection(const std::string& url)
{
    // connect_timeout 与 statement_timeout 分别对应 5s 连接与单语句超时
    const char* keywords[] = {"dbname", "connect_timeout", "options", "application_name", nullptr};
    const char* values[] = {url.c_str(), "5", "-c statement_timeout=5000", "drrain-core", nullptr};
    conn_ = PQconnectdbParams(keywords, values, 1);
    if (PQstatus(conn_) != CONNECTION_OK)
    {
        const std::string message = "连接 PostgreSQL 失败";
        PQfinish(conn_);
        conn_ = nullptr;
        throw DbError("08001", message);
    }
}

Connection::~Connection()
{
    if (conn_ != nullptr)
    {
        PQfinish(conn_);
    }
}

void Connection::CheckResult(PGresult* result, bool expect_rows) const
{
    if (result == nullptr)
    {
        throw DbError("00000", "数据库返回空结果");
    }
    const ExecStatusType status = PQresultStatus(result);
    const bool ok = expect_rows ? (status == PGRES_TUPLES_OK) : (status == PGRES_COMMAND_OK);
    if (!ok)
    {
        const std::string sqlstate = SqlStateOf(result);
        PQclear(result);
        throw DbError(sqlstate, "数据库操作失败 (SQLSTATE=" + sqlstate + ")");
    }
}

Result Connection::Query(const std::string& sql, const Params& params)
{
    ParamArrays arrays(params);
    PGresult* result = PQexecParams(conn_, sql.c_str(), static_cast<int>(params.size()), nullptr, arrays.values.data(),
                                    arrays.lengths.data(), arrays.formats.data(), 0);
    CheckResult(result, true);
    return Result(result);
}

int Connection::Execute(const std::string& sql, const Params& params)
{
    ParamArrays arrays(params);
    PGresult* result = PQexecParams(conn_, sql.c_str(), static_cast<int>(params.size()), nullptr, arrays.values.data(),
                                    arrays.lengths.data(), arrays.formats.data(), 0);
    CheckResult(result, false);
    const int affected = std::atoi(PQcmdTuples(result));
    PQclear(result);
    return affected;
}

void Connection::Begin()
{
    PGresult* result = PQexec(conn_, "BEGIN");
    CheckResult(result, false);
    PQclear(result);
}

void Connection::Commit()
{
    PGresult* result = PQexec(conn_, "COMMIT");
    CheckResult(result, false);
    PQclear(result);
}

void Connection::Rollback()
{
    PGresult* result = PQexec(conn_, "ROLLBACK");
    if (result != nullptr)
    {
        PQclear(result);
    }
}

}  // namespace db
