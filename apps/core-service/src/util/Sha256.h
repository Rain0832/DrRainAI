/**
 * @file Sha256.h
 * @brief SHA-256 摘要：用于会话令牌与幂等请求哈希
 *
 * 说明：密码存储使用 Argon2id（见 auth/Password.h）；此处仅用于
 * 高熵随机令牌的索引哈希与请求体指纹，不用于口令类低熵秘密。
 */
#pragma once

#include <cstdint>
#include <string>

namespace util
{

/// 计算 SHA-256，输出 64 位小写十六进制
std::string Sha256Hex(const std::string& data);

/// 原始 32 字节摘要
std::string Sha256Bytes(const std::string& data);

}  // namespace util
