cmake_minimum_required(VERSION 3.16)
project(drrain_core_service LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wall -Wextra -O2")

find_package(PostgreSQL REQUIRED)
find_library(ARGON2_LIBRARY argon2 REQUIRED)
find_path(ARGON2_INCLUDE_DIR argon2.h REQUIRED)

add_library(core_lib STATIC
    src/Health.cpp
    src/api/ApiUtil.cpp
    src/api/Routes.cpp
    src/api/Serialize.cpp
    src/auth/AuthService.cpp
    src/auth/Password.cpp
    src/config/Config.cpp
    src/db/Db.cpp
    src/http/HttpRequest.cpp
    src/http/HttpResponse.cpp
    src/http/HttpServer.cpp
    src/http/Router.cpp
    src/json/Json.cpp
    src/repo/ChatRepo.cpp
    src/repo/IdentityRepo.cpp
    src/repo/RunRepo.cpp
    src/util/Random.cpp
    src/util/Sha256.cpp
    src/util/Uuid.cpp
)
target_include_directories(core_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_include_directories(core_lib PRIVATE ${ARGON2_INCLUDE_DIR})
# libpq 头文件出现在公开头（db/Db.h），故传递到链接方；argon2 仅实现内部使用
target_link_libraries(core_lib PUBLIC PostgreSQL::PostgreSQL PRIVATE ${ARGON2_LIBRARY})

add_executable(core-service src/main.cpp)
target_link_libraries(core-service PRIVATE core_lib)

# 运维工具：手工建号与口令管理
add_executable(core-admin tools/CoreAdmin.cpp)
target_link_libraries(core-admin PRIVATE core_lib)

enable_testing()

# 测试命名与旧项目一致：tests/test_*.cpp，每个文件一个可执行目标
function(core_add_test name)
    add_executable(${name} tests/${name}.cpp)
    target_link_libraries(${name} PRIVATE core_lib)
    add_test(NAME ${name} COMMAND ${name})
endfunction()

core_add_test(test_json)
core_add_test(test_http)
core_add_test(test_util)
core_add_test(test_password)
core_add_test(test_health)
