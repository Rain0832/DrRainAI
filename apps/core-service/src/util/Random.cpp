/**
 * @file Random.cpp
 * @brief 密码学随机数实现
 */
#include "util/Random.h"

#include <fcntl.h>
#include <unistd.h>

#include <stdexcept>

namespace util
{

std::string RandomBytes(size_t bytes)
{
    std::string out(bytes, '\0');
    const int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    if (fd < 0)
    {
        throw std::runtime_error("无法打开 /dev/urandom");
    }
    size_t received = 0;
    while (received < bytes)
    {
        const ssize_t n = read(fd, &out[received], bytes - received);
        if (n <= 0)
        {
            close(fd);
            throw std::runtime_error("读取 /dev/urandom 失败");
        }
        received += static_cast<size_t>(n);
    }
    close(fd);
    return out;
}

std::string RandomHex(size_t bytes)
{
    static const char kHex[] = "0123456789abcdef";
    const std::string raw = RandomBytes(bytes);
    std::string out;
    out.reserve(bytes * 2);
    for (const unsigned char c : raw)
    {
        out.push_back(kHex[c >> 4]);
        out.push_back(kHex[c & 0x0F]);
    }
    return out;
}

}  // namespace util
