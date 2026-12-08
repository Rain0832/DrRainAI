# Core Service

C++ Core Service 负责领域规则、授权校验和业务持久化边界。

已实现：`GET /healthz`、会话认证（登录/登出/当前用户、锁定与轮换）、会话与消息持久化、运行生命周期与幂等（创建/授权查询/取消/终态 finalize）、审计日志；`core-admin` 手工建号与改口令（MVP 无注册）。内部接口见 `docs/architecture/INTERNAL_API.md`。

模块边界与安全约束见 [TECHDOC.md](TECHDOC.md)。

构建与测试：`cmake -S . -B build && cmake --build build && ctest --test-dir build`。配置见 `docs/operations/CONFIGURATION.md`。
