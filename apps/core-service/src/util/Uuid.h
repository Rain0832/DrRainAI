/**
 * @file Uuid.h
 * @brief UUID v4 生成与校验
 */
#pragma once

#include <string>

namespace util
{

/// 生成 RFC 4122 v4 UUID（小写、带连字符）
std::string GenerateUuid();

/// 校验是否为 v4 风格 UUID 文本（只做格式校验，不校验版本位）
bool IsUuid(const std::string& text);

}  // namespace util
