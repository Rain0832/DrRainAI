/**
 * @file Db.h
 * @brief PostgreSQL 访问层：连接、参数化查询与事务
 *
 * 规则（ADR-03）：
 * - 仅 Core 访问关系库；所有语句使用参数绑定；
 * - 单语句超时 5s（statement_timeout），连接超时 5s；
 * - 查询错误抛 DbError，携带 SQLSTATE，不携带数据值。
 */
#pragma once

#include <libpq-fe.h>

#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace db
{

/// 数据库错误：仅含 SQLSTATE 与安全描述，不包含参数值
class DbError : public std::runtime_error
{
public:
    DbError(const std::string& sqlstate, const std::string& message)
        : std::runtime_error(message), sqlstate_(sqlstate) {}

    const std::string& sqlstate() const { return sqlstate_; }

private:
    std::string sqlstate_;
};

/// 查询参数：全部按文本传送；nullopt 表示 SQL NULL
using Params = std::vector<std::optional<std::string>>;

/// 查询结果（持有并释放 PGresult）
class Result
{
public:
    explicit Result(PGresult* raw);
    Result(Result&& other) noexcept;
    Result& operator=(Result&& other) noexcept;
    Result(const Result&) = delete;
    Result& operator=(const Result&) = delete;
    ~Result();

    int RowCount() const;

    using Params = db::Params;

    bool IsNull(int row, int col) const;
    std::string Value(int row, int col) const;

private:
    PGresult* raw_ = nullptr;
};

/// 单连接（不池化）：每请求一条连接，线程内独占使用
class Connection
{
public:
    /// 连接失败抛 DbError
    explicit Connection(const std::string& url);
    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;
    ~Connection();

    /// 执行查询（期望返回行集）
    Result Query(const std::string& sql, const Params& params = {});

    /// 执行语句（INSERT/UPDATE/DELETE），返回受影响行数
    int Execute(const std::string& sql, const Params& params = {});

    void Begin();
    void Commit();
    void Rollback();

private:
    void CheckResult(PGresult* result, bool expect_rows) const;

    PGconn* conn_ = nullptr;
};

/// SQL 片段：将 timestamptz 列格式化为 RFC 3339 UTC 文本
inline std::string IsoUtcExpr(const std::string& column)
{
    return "to_char(" + column + " at time zone 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS.MS\"Z\"')";
}

}  // namespace db
