/**
 * @file CoreAdmin.cpp
 * @brief core-admin：手工建号与口令管理（MVP 无注册入口）
 *
 * 用法（口令从标准输入读取，避免进入命令历史）：
 *   core-admin create-user --identifier <登录标识> --display-name <显示名> \
 *       [--role patient|doctor|hospital_admin|platform_admin] [--tenant-id <租户>]
 *   core-admin set-password --identifier <登录标识>
 *
 * 依赖 CORE_DATABASE_URL；口令长度要求 8..128 字符。
 */
#include <iostream>
#include <map>
#include <string>

#include "auth/Password.h"
#include "config/Config.h"
#include "db/Db.h"
#include "repo/IdentityRepo.h"
#include "util/Uuid.h"

namespace
{

constexpr size_t kMinPasswordLength = 8;
constexpr size_t kMaxPasswordLength = 128;

void PrintUsage()
{
    std::cerr << "用法:\n"
              << "  core-admin create-user --identifier <id> --display-name <名> [--role <角色>] [--tenant-id <租户>]\n"
              << "  core-admin set-password --identifier <id>\n"
              << "口令从标准输入读取（单行，8..128 字符）。" << std::endl;
}

/// 解析 --name value 形式参数
bool ParseFlags(int argc, char** argv, int start, std::map<std::string, std::string>* flags)
{
    for (int i = start; i < argc; i += 2)
    {
        const std::string name = argv[i];
        if (name.compare(0, 2, "--") != 0 || i + 1 >= argc)
        {
            return false;
        }
        (*flags)[name.substr(2)] = argv[i + 1];
    }
    return true;
}

std::string ReadPasswordFromStdin()
{
    std::string password;
    std::getline(std::cin, password);
    while (!password.empty() && (password.back() == '\n' || password.back() == '\r'))
    {
        password.pop_back();
    }
    return password;
}

bool IsValidRole(const std::string& role)
{
    return role == "patient" || role == "doctor" || role == "hospital_admin" || role == "platform_admin";
}

}  // namespace

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        PrintUsage();
        return 2;
    }
    const std::string command = argv[1];
    if (command != "create-user" && command != "set-password")
    {
        PrintUsage();
        return 2;
    }

    std::map<std::string, std::string> flags;
    if (!ParseFlags(argc, argv, 2, &flags))
    {
        std::cerr << "参数格式错误" << std::endl;
        return 2;
    }
    const std::string identifier = flags.count("identifier") > 0 ? flags["identifier"] : "";
    if (identifier.empty())
    {
        std::cerr << "缺少 --identifier" << std::endl;
        return 2;
    }

    const std::string password = ReadPasswordFromStdin();
    if (password.size() < kMinPasswordLength || password.size() > kMaxPasswordLength)
    {
        std::cerr << "口令长度要求 8..128 字符" << std::endl;
        return 2;
    }

    try
    {
        const config::Config config = config::Load();
        db::Connection conn(config.database_url);
        repo::IdentityRepo identity(conn);

        if (command == "set-password")
        {
            const std::optional<repo::PrincipalRow> principal = identity.FindByIdentifier(identifier);
            if (!principal.has_value())
            {
                std::cerr << "主体不存在" << std::endl;
                return 1;
            }
            identity.SetPassword(principal->principal_id, auth::HashPassword(password));
            std::cout << "password updated: " << principal->principal_id << std::endl;
            return 0;
        }

        // create-user
        const std::string display_name = flags.count("display-name") > 0 ? flags["display-name"] : identifier;
        const std::string role = flags.count("role") > 0 ? flags["role"] : "patient";
        if (!IsValidRole(role))
        {
            std::cerr << "非法角色: " << role << std::endl;
            return 2;
        }
        if (identity.FindByIdentifier(identifier).has_value())
        {
            std::cerr << "登录标识已存在" << std::endl;
            return 1;
        }
        const std::string tenant_id = flags.count("tenant-id") > 0 ? flags["tenant-id"] : identity.PlatformTenantId();
        if (tenant_id.empty() || !identity.TenantExists(tenant_id))
        {
            std::cerr << "租户不存在" << std::endl;
            return 1;
        }

        const std::string principal_id =
            identity.CreatePrincipal(identifier, display_name, auth::HashPassword(password));
        identity.AddMembership(principal_id, tenant_id, role);
        std::cout << "created: " << principal_id << std::endl;
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << "core-admin 失败: " << error.what() << std::endl;
        return 1;
    }
}
