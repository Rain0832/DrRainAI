/**
 * @file Sha256.cpp
 * @brief SHA-256 实现（FIPS 180-4），单文件自包含
 */
#include "util/Sha256.h"

#include <cstring>

namespace util
{

namespace
{

constexpr uint32_t kRoundConstants[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98,
    0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786,
    0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8,
    0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
    0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819,
    0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a,
    0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7,
    0xc67178f2};

inline uint32_t RotateRight(uint32_t value, uint32_t bits)
{
    return (value >> bits) | (value << (32 - bits));
}

class Sha256
{
public:
    Sha256()
    {
        state_[0] = 0x6a09e667;
        state_[1] = 0xbb67ae85;
        state_[2] = 0x3c6ef372;
        state_[3] = 0xa54ff53a;
        state_[4] = 0x510e527f;
        state_[5] = 0x9b05688c;
        state_[6] = 0x1f83d9ab;
        state_[7] = 0x5be0cd19;
    }

    void Update(const uint8_t* data, size_t length)
    {
        for (size_t i = 0; i < length; ++i)
        {
            buffer_[buffer_size_++] = data[i];
            if (buffer_size_ == 64)
            {
                Transform();
                bit_length_ += 512;
                buffer_size_ = 0;
            }
        }
    }

    std::string Final()
    {
        // 填充：0x80 + 0x00... + 64 位大端比特长度
        const uint64_t total_bits = bit_length_ + buffer_size_ * 8;
        buffer_[buffer_size_++] = 0x80;
        if (buffer_size_ > 56)
        {
            while (buffer_size_ < 64)
            {
                buffer_[buffer_size_++] = 0;
            }
            Transform();
            buffer_size_ = 0;
        }
        while (buffer_size_ < 56)
        {
            buffer_[buffer_size_++] = 0;
        }
        for (int i = 7; i >= 0; --i)
        {
            buffer_[buffer_size_++] = static_cast<uint8_t>(total_bits >> (i * 8));
        }
        Transform();

        std::string out(32, '\0');
        for (int i = 0; i < 8; ++i)
        {
            for (int byte = 0; byte < 4; ++byte)
            {
                out[i * 4 + byte] = static_cast<char>(state_[i] >> (24 - byte * 8));
            }
        }
        return out;
    }

private:
    void Transform()
    {
        uint32_t w[64];
        for (int i = 0; i < 16; ++i)
        {
            w[i] = (static_cast<uint32_t>(buffer_[i * 4]) << 24) | (static_cast<uint32_t>(buffer_[i * 4 + 1]) << 16) |
                   (static_cast<uint32_t>(buffer_[i * 4 + 2]) << 8) | static_cast<uint32_t>(buffer_[i * 4 + 3]);
        }
        for (int i = 16; i < 64; ++i)
        {
            const uint32_t s0 = RotateRight(w[i - 15], 7) ^ RotateRight(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const uint32_t s1 = RotateRight(w[i - 2], 17) ^ RotateRight(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }

        uint32_t a = state_[0];
        uint32_t b = state_[1];
        uint32_t c = state_[2];
        uint32_t d = state_[3];
        uint32_t e = state_[4];
        uint32_t f = state_[5];
        uint32_t g = state_[6];
        uint32_t h = state_[7];
        for (int i = 0; i < 64; ++i)
        {
            const uint32_t s1 = RotateRight(e, 6) ^ RotateRight(e, 11) ^ RotateRight(e, 25);
            const uint32_t choice = (e & f) ^ (~e & g);
            const uint32_t temp1 = h + s1 + choice + kRoundConstants[i] + w[i];
            const uint32_t s0 = RotateRight(a, 2) ^ RotateRight(a, 13) ^ RotateRight(a, 22);
            const uint32_t majority = (a & b) ^ (a & c) ^ (b & c);
            const uint32_t temp2 = s0 + majority;
            h = g;
            g = f;
            f = e;
            e = d + temp1;
            d = c;
            c = b;
            b = a;
            a = temp1 + temp2;
        }
        state_[0] += a;
        state_[1] += b;
        state_[2] += c;
        state_[3] += d;
        state_[4] += e;
        state_[5] += f;
        state_[6] += g;
        state_[7] += h;
    }

    uint32_t state_[8];
    uint8_t buffer_[64] = {0};
    size_t buffer_size_ = 0;
    uint64_t bit_length_ = 0;
};

}  // namespace

std::string Sha256Bytes(const std::string& data)
{
    Sha256 sha;
    sha.Update(reinterpret_cast<const uint8_t*>(data.data()), data.size());
    return sha.Final();
}

std::string Sha256Hex(const std::string& data)
{
    static const char kHex[] = "0123456789abcdef";
    const std::string raw = Sha256Bytes(data);
    std::string out;
    out.reserve(64);
    for (const unsigned char c : raw)
    {
        out.push_back(kHex[c >> 4]);
        out.push_back(kHex[c & 0x0F]);
    }
    return out;
}

}  // namespace util
