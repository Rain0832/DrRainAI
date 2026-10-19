/**
 * @file Serialize.cpp
 * @brief 领域行到合同 JSON 的序列化实现
 */
#include "api/Serialize.h"

namespace api
{

json::Value ParticipantJson(const std::string& type, const std::string& principal_id)
{
    json::Object participant;
    participant["type"] = json::Value(type);
    if (!principal_id.empty())
    {
        participant["principal_id"] = json::Value(principal_id);
    }
    return json::Value(std::move(participant));
}

json::Value MembershipJson(const repo::MembershipRow& row)
{
    json::Object membership;
    membership["tenant_id"] = json::Value(row.tenant_id);
    membership["tenant_type"] = json::Value(row.tenant_type);
    membership["role"] = json::Value(row.role);
    return json::Value(std::move(membership));
}

json::Value PrincipalJson(const repo::PrincipalRow& principal, const std::vector<repo::MembershipRow>& memberships)
{
    json::Object result;
    result["principal_id"] = json::Value(principal.principal_id);
    result["display_name"] = json::Value(principal.display_name);
    json::Array items;
    for (const repo::MembershipRow& membership : memberships)
    {
        items.push_back(MembershipJson(membership));
    }
    result["memberships"] = json::Value(std::move(items));
    return json::Value(std::move(result));
}

json::Value ConversationJson(const repo::ConversationRow& row, const std::vector<repo::ParticipantRow>& participants)
{
    json::Object conversation;
    conversation["conversation_id"] = json::Value(row.conversation_id);
    json::Array items;
    for (const repo::ParticipantRow& participant : participants)
    {
        items.push_back(ParticipantJson(participant.participant_type, participant.has_principal ? participant.principal_id : ""));
    }
    conversation["participants"] = json::Value(std::move(items));
    conversation["created_at"] = json::Value(row.created_at);
    if (row.has_last_message_at)
    {
        conversation["last_message_at"] = json::Value(row.last_message_at);
    }
    return json::Value(std::move(conversation));
}

json::Value MessageJson(const repo::MessageRow& row)
{
    json::Object message;
    message["message_id"] = json::Value(row.message_id);
    message["conversation_id"] = json::Value(row.conversation_id);
    message["sender"] = ParticipantJson(row.sender_type, row.has_sender_principal ? row.sender_principal_id : "");
    message["addressed_to"] =
        ParticipantJson(row.addressed_type, row.has_addressed_principal ? row.addressed_principal_id : "");
    message["content"] = json::Value(row.content);
    message["state"] = json::Value(row.state);
    message["created_at"] = json::Value(row.created_at);
    return json::Value(std::move(message));
}

}  // namespace api
