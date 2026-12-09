/**
 * @file ChatRepo.cpp
 * @brief 会话与消息数据访问实现
 */
#include "repo/ChatRepo.h"

#include "util/Uuid.h"

namespace repo
{

namespace
{

/// 会话查询的公共列片段（须配合 FROM conversations c，时间统一 ISO 8601 UTC）
const char* kConversationColumns =
    "c.conversation_id, c.tenant_id, to_char(c.created_at at time zone 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS.MS\"Z\"'),"
    " (c.last_message_at IS NOT NULL),"
    " coalesce(to_char(c.last_message_at at time zone 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS.MS\"Z\"'), '')";

/// 消息查询的公共列片段（标注别名以支持外层子查询排序）
const char* kMessageColumns =
    "message_id, conversation_id, sender_type,"
    " (sender_principal_id IS NOT NULL) AS has_sender_principal,"
    " coalesce(sender_principal_id::text, '') AS sender_principal_id,"
    " addressed_type,"
    " (addressed_principal_id IS NOT NULL) AS has_addressed_principal,"
    " coalesce(addressed_principal_id::text, '') AS addressed_principal_id,"
    " content, state,"
    " (run_id IS NOT NULL) AS has_run_id,"
    " coalesce(run_id::text, '') AS run_id,"
    " to_char(created_at at time zone 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS.MS\"Z\"') AS created_at";

}  // namespace

void ChatRepo::CreateConversation(const std::string& conversation_id, const std::string& tenant_id,
                                  const std::string& creator_principal_id)
{
    conn_.Execute("INSERT INTO conversations (conversation_id, tenant_id, created_by) VALUES ($1, $2, $3)",
                  {conversation_id, tenant_id, creator_principal_id});
    conn_.Execute(
        "INSERT INTO participants (participant_id, conversation_id, participant_type, principal_id)"
        " VALUES ($1, $2, 'principal', $3)",
        {util::GenerateUuid(), conversation_id, creator_principal_id});
    conn_.Execute(
        "INSERT INTO participants (participant_id, conversation_id, participant_type, principal_id)"
        " VALUES ($1, $2, 'assistant', NULL)",
        {util::GenerateUuid(), conversation_id});
}

std::vector<ConversationRow> ChatRepo::ListForPrincipal(const std::string& principal_id, int limit,
                                                        const std::optional<std::string>& cursor, bool* has_more)
{
    // 排序键：coalesce(last_message_at, created_at) 降序；游标为上一页最后一条 conversation_id
    const db::Result result = conn_.Query(
        std::string("SELECT ") + kConversationColumns +
            " FROM conversations c"
            " JOIN participants p ON p.conversation_id = c.conversation_id AND p.principal_id = $1"
            " WHERE EXISTS (SELECT 1 FROM memberships m WHERE m.principal_id = $1 AND m.tenant_id = c.tenant_id)"
            "   AND ($2::uuid IS NULL OR (coalesce(c.last_message_at, c.created_at), c.conversation_id) <"
            "        (SELECT coalesce(last_message_at, created_at), conversation_id FROM conversations"
            "         WHERE conversation_id = $2))"
            " ORDER BY coalesce(c.last_message_at, c.created_at) DESC, c.conversation_id DESC"
            " LIMIT $3",
        {principal_id, cursor.has_value() ? *cursor : std::optional<std::string>(), std::to_string(limit + 1)});

    std::vector<ConversationRow> rows;
    const int count = result.RowCount();
    *has_more = count > limit;
    for (int i = 0; i < count && i < limit; ++i)
    {
        ConversationRow row;
        row.conversation_id = result.Value(i, 0);
        row.tenant_id = result.Value(i, 1);
        row.created_at = result.Value(i, 2);
        row.has_last_message_at = result.Value(i, 3) == "t";
        row.last_message_at = result.Value(i, 4);
        rows.push_back(std::move(row));
    }
    return rows;
}

std::optional<ConversationRow> ChatRepo::FindForPrincipal(const std::string& conversation_id,
                                                          const std::string& principal_id)
{
    const db::Result result = conn_.Query(
        std::string("SELECT ") + kConversationColumns +
            " FROM conversations c"
            " JOIN participants p ON p.conversation_id = c.conversation_id AND p.principal_id = $2"
            " WHERE c.conversation_id = $1"
            "   AND EXISTS (SELECT 1 FROM memberships m WHERE m.principal_id = $2 AND m.tenant_id = c.tenant_id)",
        {conversation_id, principal_id});
    if (result.RowCount() == 0)
    {
        return std::nullopt;
    }
    ConversationRow row;
    row.conversation_id = result.Value(0, 0);
    row.tenant_id = result.Value(0, 1);
    row.created_at = result.Value(0, 2);
    row.has_last_message_at = result.Value(0, 3) == "t";
    row.last_message_at = result.Value(0, 4);
    return row;
}

std::vector<ParticipantRow> ChatRepo::Participants(const std::string& conversation_id)
{
    const db::Result result = conn_.Query(
        "SELECT participant_type, (principal_id IS NOT NULL), coalesce(principal_id::text, '')"
        " FROM participants WHERE conversation_id = $1 ORDER BY created_at",
        {conversation_id});
    std::vector<ParticipantRow> rows;
    for (int i = 0; i < result.RowCount(); ++i)
    {
        ParticipantRow row;
        row.participant_type = result.Value(i, 0);
        row.has_principal = result.Value(i, 1) == "t";
        row.principal_id = result.Value(i, 2);
        rows.push_back(std::move(row));
    }
    return rows;
}

bool ChatRepo::HasAssistantMessageForRun(const std::string& run_id)
{
    const db::Result result = conn_.Query("SELECT 1 FROM messages WHERE run_id = $1 LIMIT 1", {run_id});
    return result.RowCount() > 0;
}

std::optional<std::string> ChatRepo::AssistantMessageIdForRun(const std::string& run_id)
{
    const db::Result result = conn_.Query(
        "SELECT message_id FROM messages WHERE run_id = $1 AND sender_type = 'assistant' LIMIT 1", {run_id});
    if (result.RowCount() == 0)
    {
        return std::nullopt;
    }
    return result.Value(0, 0);
}

void ChatRepo::CreateUserMessage(const std::string& message_id, const std::string& conversation_id,
                                 const std::string& principal_id, const std::string& content)
{
    conn_.Execute(
        "INSERT INTO messages (message_id, conversation_id, sender_type, sender_principal_id, addressed_type,"
        " addressed_principal_id, content, state)"
        " VALUES ($1, $2, 'principal', $3, 'assistant', NULL, $4, 'completed')",
        {message_id, conversation_id, principal_id, content});
    conn_.Execute("UPDATE conversations SET last_message_at = now() WHERE conversation_id = $1", {conversation_id});
}

void ChatRepo::CreateAssistantMessage(const std::string& message_id, const std::string& conversation_id,
                                      const std::string& run_id, const std::string& addressed_principal_id,
                                      const std::string& content)
{
    conn_.Execute(
        "INSERT INTO messages (message_id, conversation_id, sender_type, sender_principal_id, addressed_type,"
        " addressed_principal_id, content, state, run_id)"
        " VALUES ($1, $2, 'assistant', NULL, 'principal', $3, $4, 'completed', $5)"
        " ON CONFLICT DO NOTHING",
        {message_id, conversation_id, addressed_principal_id, content, run_id});
    conn_.Execute("UPDATE conversations SET last_message_at = now() WHERE conversation_id = $1", {conversation_id});
}

void ChatRepo::CreateAssistantPlaceholder(const std::string& message_id, const std::string& conversation_id,
                                          const std::string& run_id, const std::string& addressed_principal_id)
{
    // 策略 A：失败或取消时不入库部分输出，仅落空内容 state=failed 占位
    conn_.Execute(
        "INSERT INTO messages (message_id, conversation_id, sender_type, sender_principal_id, addressed_type,"
        " addressed_principal_id, content, state, run_id)"
        " VALUES ($1, $2, 'assistant', NULL, 'principal', $3, '', 'failed', $4)"
        " ON CONFLICT DO NOTHING",
        {message_id, conversation_id, addressed_principal_id, run_id});
    conn_.Execute("UPDATE conversations SET last_message_at = now() WHERE conversation_id = $1", {conversation_id});
}

MessageRow ChatRepo::ReadMessage(const db::Result& result, int row)
{
    MessageRow message;
    message.message_id = result.Value(row, 0);
    message.conversation_id = result.Value(row, 1);
    message.sender_type = result.Value(row, 2);
    message.has_sender_principal = result.Value(row, 3) == "t";
    message.sender_principal_id = result.Value(row, 4);
    message.addressed_type = result.Value(row, 5);
    message.has_addressed_principal = result.Value(row, 6) == "t";
    message.addressed_principal_id = result.Value(row, 7);
    message.content = result.Value(row, 8);
    message.state = result.Value(row, 9);
    message.has_run_id = result.Value(row, 10) == "t";
    message.run_id = result.Value(row, 11);
    message.created_at = result.Value(row, 12);
    return message;
}

std::vector<MessageRow> ChatRepo::ListMessages(const std::string& conversation_id, int limit,
                                               const std::optional<std::string>& cursor, bool* has_more)
{
    // 契约 v1.0.1：无 cursor 返回最新一页，cursor 指向更早方向；结果按时间正序返回。
    const db::Result result = conn_.Query(
        std::string("SELECT * FROM (SELECT ") + kMessageColumns +
            " FROM messages"
            " WHERE conversation_id = $1"
            "   AND ($2::uuid IS NULL OR (created_at, message_id) <"
            "        (SELECT created_at, message_id FROM messages WHERE message_id = $2))"
            " ORDER BY created_at DESC, message_id DESC LIMIT $3) page"
            " ORDER BY created_at ASC, message_id ASC",
        {conversation_id, cursor.has_value() ? *cursor : std::optional<std::string>(), std::to_string(limit + 1)});

    std::vector<MessageRow> rows;
    const int count = result.RowCount();
    *has_more = count > limit;
    // 多取的一条是页内最旧消息（正序结果首位），跳过以维持 limit 条上限。
    const int skip = *has_more ? 1 : 0;
    for (int i = skip; i < count; ++i)
    {
        rows.push_back(ReadMessage(result, i));
    }
    return rows;
}

std::vector<MessageRow> ChatRepo::RecentMessages(const std::string& conversation_id, int limit)
{
    // 先按倒序取 N 条，再翻转为正序，供模型上下文使用
    const db::Result result = conn_.Query(
        std::string("SELECT * FROM (SELECT ") + kMessageColumns +
            " FROM messages WHERE conversation_id = $1 ORDER BY created_at DESC, message_id DESC LIMIT $2) recent"
            " ORDER BY created_at ASC, message_id ASC",
        {conversation_id, std::to_string(limit)});
    std::vector<MessageRow> rows;
    for (int i = 0; i < result.RowCount(); ++i)
    {
        rows.push_back(ReadMessage(result, i));
    }
    return rows;
}

}  // namespace repo
