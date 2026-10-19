/**
 * @file Password.h
 * @brief 口令哈希：Argon2id（ADR-07）
 */
#pragma once

#include <string>

namespace auth
{

/// 生成 Argon2id 编码哈希（含随机盐）
std::string HashPassword(const std::string& password);

/// 校验口令；哈希非法或口令不符时返回 false
bool VerifyPassword(const std::string& password, const std::string& encoded_hash);

}  // namespace auth
