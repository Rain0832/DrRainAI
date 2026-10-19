/**
 * @file ChatRepo.h
 * @brief 会话与消息数据访问
 *
 * 会话（Conversation）为房间；参与者（Participant）含 AI（assistant）；
 * 消息（Message）带 addressed_to。失败/取消占位消息内容为空串（策略 A）。
 */
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "db/Db.h"

namespace repo
{

struct ConversationRow
{
    std::string conversation_id;
    std::string tenant_id;
    std::string created_at;
    bool has_last_message_at = false;
    std::string last_message_at;
};

struct MessageRow
{
    std::string message_id;
    std::string conversation_id;
    std::string sender_type;
    bool has_sender_principal = false;
    std::string sender_principal_id;
    std::string addressed_type;
    bool has_addressed_principal = false;
    std::string addressed_principal_id;
    std::string content;
    std::string state;
    bool has_run_id = false;
    std::string run_id;
    std::string created_at;
};

/// 参与者行
struct ParticipantRow
{
    std::string participant_type;
    bool has_principal = false;
    std::string principal_id;
};

class ChatRepo
{
public:
    explicit ChatRepo(db::Connection& conn) : conn_(conn) {}

    /// 创建 1:1 AI 会话：会话 + 创建者参与者 + AI 参与者
    void CreateConversation(const std::string& conversation_id, const std::string& tenant_id,
                            const std::string& creator_principal_id);

    /// 当前主体可见的会话，按最近更新倒序；cursor 为上一页最后一条的 conversation_id
    std::vector<ConversationRow> ListForPrincipal(const std::string& principal_id, int limit,
                                                  const std::optional<std::string>& cursor, bool* has_more);

    /// 按所有权查找会话；非参与者返回 nullopt（不泄露存在性）
    std::optional<ConversationRow> FindForPrincipal(const std::string& conversation_id, const std::string& principal_id);

    /// 会话参与者（创建者与 AI）
    std::vector<ParticipantRow> Participants(const std::string& conversation_id);

    /// 该运行是否已有 assistant 消息（终态消息幂等写入用）
    bool HasAssistantMessageForRun(const std::string& run_id);

    /// 该运行的 assistant 消息 ID（run.completed 事件回传用；不存在时返回 nullopt）
    std::optional<std::string> AssistantMessageIdForRun(const std::string& run_id);

    /// 用户消息（sender=principal，投递对象=assistant，state=completed）并刷新 last_message_at
    void CreateUserMessage(const std::string& message_id, const std::string& conversation_id,
                           const std::string& principal_id, const std::string& content);

    /// assistant 完成消息（state=completed）
    void CreateAssistantMessage(const std::string& message_id, const std::string& conversation_id,
                                const std::string& run_id, const std::string& addressed_principal_id,
                                const std::string& content);

    /// assistant 失败占位消息（空内容、state=failed，策略 A）
    void CreateAssistantPlaceholder(const std::string& message_id, const std::string& conversation_id,
                                    const std::string& run_id, const std::string& addressed_principal_id);

    /// 消息按时间正序；cursor 为上一页最后一条的 message_id
    std::vector<MessageRow> ListMessages(const std::string& conversation_id, int limit,
                                         const std::optional<std::string>& cursor, bool* has_more);

    /// 最近 N 条消息（时间正序），用于 AI 上下文
    std::vector<MessageRow> RecentMessages(const std::string& conversation_id, int limit);

private:
    static MessageRow ReadMessage(const db::Result& result, int row);

    db::Connection& conn_;
};

}  // namespace repo
