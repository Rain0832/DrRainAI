/**
 * @file test_password.cpp
 * @brief 口令哈希单元测试：Argon2id 往返校验
 */
#include <string>

#include "TestSupport.h"
#include "auth/Password.h"

int main()
{
    const std::string hash = auth::HashPassword("s3cret-密码");
    CHECK(hash.rfind("$argon2id$", 0) == 0);
    CHECK(auth::VerifyPassword("s3cret-密码", hash));
    CHECK(!auth::VerifyPassword("wrong", hash));
    CHECK(!auth::VerifyPassword("", hash));

    // 相同口令两次哈希应不同（随机盐）
    CHECK(auth::HashPassword("same") != auth::HashPassword("same"));

    // 非法编码哈希返回 false 而非抛异常
    CHECK(!auth::VerifyPassword("x", "not-a-hash"));
    CHECK(!auth::VerifyPassword("x", ""));

    return test::Summary("口令哈希单元测试");
}
