/**
 * @file test_util.cpp
 * @brief 工具模块单元测试：SHA-256、UUID、随机串
 */
#include <string>

#include "TestSupport.h"
#include "util/Random.h"
#include "util/Sha256.h"
#include "util/Uuid.h"

namespace
{

void TestSha256Vectors()
{
    // FIPS 180-4 / NIST 标准测试向量
    CHECK(util::Sha256Hex("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(util::Sha256Hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(util::Sha256Hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
          "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    // 超过单块（64 字节）的输入，验证多块与填充路径
    CHECK(util::Sha256Hex(std::string(1000000, 'a')) ==
          "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
    CHECK(util::Sha256Bytes("abc").size() == 32);
}

void TestUuid()
{
    const std::string uuid = util::GenerateUuid();
    CHECK(util::IsUuid(uuid));
    CHECK(uuid[14] == '4');
    CHECK(uuid[19] == '8' || uuid[19] == '9' || uuid[19] == 'a' || uuid[19] == 'b');
    CHECK(util::GenerateUuid() != uuid);

    CHECK(!util::IsUuid(""));
    CHECK(!util::IsUuid("not-a-uuid"));
    CHECK(!util::IsUuid("12345678123412341234123456789012"));
    CHECK(!util::IsUuid("12345678-1234-1234-1234-12345678901g"));
}

void TestRandom()
{
    const std::string hex = util::RandomHex(16);
    CHECK(hex.size() == 32);
    for (const char c : hex)
    {
        CHECK((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'));
    }
    CHECK(util::RandomHex(16) != hex);
    CHECK(util::RandomBytes(16).size() == 16);
}

}  // namespace

int main()
{
    TestSha256Vectors();
    TestUuid();
    TestRandom();
    return test::Summary("工具模块单元测试");
}
