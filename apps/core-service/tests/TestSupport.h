/**
 * @file TestSupport.h
 * @brief C++ 单元测试最小断言框架
 *
 * 不引入外部测试库：每个测试可执行文件调用 CHECK 记录失败，
 * 主函数末尾调用 test::Summary 返回退出码（0 通过）。
 */
#pragma once

#include <iostream>
#include <string>

namespace test
{

inline int& Failures()
{
    static int failures = 0;
    return failures;
}

inline void Check(bool condition, const std::string& expression, const char* file, int line)
{
    if (!condition)
    {
        std::cerr << "FAIL " << file << ":" << line << " -> " << expression << std::endl;
        ++Failures();
    }
}

inline int Summary(const std::string& suite)
{
    if (Failures() == 0)
    {
        std::cout << suite << " 通过" << std::endl;
        return 0;
    }
    std::cerr << suite << " 失败: " << Failures() << " 处" << std::endl;
    return 1;
}

}  // namespace test

/// 断言表达式为真
#define CHECK(expression) test::Check((expression), #expression, __FILE__, __LINE__)
