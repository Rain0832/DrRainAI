/**
 * @file Serialize.h
 * @brief 领域行到合同 JSON 的序列化（contracts/openapi/openapi.yaml）
 */
#pragma once

#include <string>
#include <vector>

#include "json/Json.h"
#include "repo/ChatRepo.h"
#include "repo/IdentityRepo.h"

namespace api
{

/// Participant：type=principal 时含 principal_id
json::Value ParticipantJson(const std::string& type, const std::string& principal_id);

json::Value MembershipJson(const repo::MembershipRow& row);

/// Principal：principal_id、display_name、memberships
json::Value PrincipalJson(const repo::PrincipalRow& principal, const std::vector<repo::MembershipRow>& memberships);

/// Conversation：conversation_id、participants、created_at、last_message_at（可选）
json::Value ConversationJson(const repo::ConversationRow& row, const std::vector<repo::ParticipantRow>& participants);

/// Message：message_id、conversation_id、sender、addressed_to、content、state、created_at
json::Value MessageJson(const repo::MessageRow& row);

}  // namespace api
