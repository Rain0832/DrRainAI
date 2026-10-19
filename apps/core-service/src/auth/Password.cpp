/**
 * @file Password.cpp
 * @brief 口令哈希实现：libargon2（Argon2id）
 */
#include "auth/Password.h"

#include <argon2.h>

#include <stdexcept>
#include <vector>

#include "util/Random.h"

namespace auth
{

namespace
{

// 参数与 docs/decisions/ADR-07 一致：Argon2id；数值取 libargon2 常用基线
constexpr uint32_t kTimeCost = 3;
constexpr uint32_t kMemoryCostKib = 64 * 1024;
constexpr uint32_t kParallelism = 1;
constexpr size_t kSaltBytes = 16;
constexpr size_t kHashBytes = 32;
constexpr size_t kEncodedBytes = 256;

}  // namespace

std::string HashPassword(const std::string& password)
{
    const std::string salt = util::RandomBytes(kSaltBytes);
    std::vector<char> encoded(kEncodedBytes, '\0');
    const int rc =
        argon2id_hash_encoded(kTimeCost, kMemoryCostKib, kParallelism, password.data(), password.size(), salt.data(),
                              salt.size(), kHashBytes, encoded.data(), encoded.size());
    if (rc != ARGON2_OK)
    {
        throw std::runtime_error(std::string("Argon2id 哈希失败: ") + argon2_error_message(rc));
    }
    return encoded.data();
}

bool VerifyPassword(const std::string& password, const std::string& encoded_hash)
{
    if (encoded_hash.empty())
    {
        return false;
    }
    const int rc = argon2id_verify(encoded_hash.c_str(), password.data(), password.size());
    return rc == ARGON2_OK;
}

}  // namespace auth
