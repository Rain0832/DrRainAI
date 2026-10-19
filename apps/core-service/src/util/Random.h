/**
 * @file Random.h
 * @brief 密码学随机数：/dev/urandom 包装
 *
 * 会话令牌、CSRF 令牌与 UUID 均从此处取值；失败时抛异常而非降级。
 */
#pragma once

#include <cstddef>
#include <string>

namespace util
{

/// 生成 2*bytes 个十六进制字符的随机串（小写）
std::string RandomHex(size_t bytes);

/// 生成随机字节序列
std::string RandomBytes(size_t bytes);

}  // namespace util
