/**
 * @file Uuid.cpp
 * @brief UUID v4 生成与校验实现
 */
#include "util/Uuid.h"

#include <cctype>
#include <cstdio>

#include "util/Random.h"

namespace util
{

std::string GenerateUuid()
{
    std::string bytes = RandomBytes(16);
    // 版本位（v4）与变体位（RFC 4122）
    bytes[6] = static_cast<char>((bytes[6] & 0x0F) | 0x40);
    bytes[8] = static_cast<char>((bytes[8] & 0x3F) | 0x80);

    const unsigned char* b = reinterpret_cast<const unsigned char*>(bytes.data());
    char out[37];
    std::snprintf(out, sizeof(out), "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x", b[0], b[1],
                  b[2], b[3], b[4], b[5], b[6], b[7], b[8], b[9], b[10], b[11], b[12], b[13], b[14], b[15]);
    return out;
}

bool IsUuid(const std::string& text)
{
    if (text.size() != 36)
    {
        return false;
    }
    for (size_t i = 0; i < text.size(); ++i)
    {
        const char c = text[i];
        if (i == 8 || i == 13 || i == 18 || i == 23)
        {
            if (c != '-')
            {
                return false;
            }
            continue;
        }
        if (!std::isxdigit(static_cast<unsigned char>(c)))
        {
            return false;
        }
    }
    return true;
}

}  // namespace util
