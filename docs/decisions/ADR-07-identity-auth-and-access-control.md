# ADR-07：身份、认证与访问控制

- 状态：已批准

## 背景

产品服务患者、医生、医院与平台管理员；MVP 要求已认证用户、不提供访客模式；医疗记录与流程需要组织级隔离；旧系统曾带默认密钥回退与初始密码输出，不得重演。

## 备选方案

认证：不透明会话 Cookie；JWT Cookie；客户端令牌；第三方 SSO。隔离：单租户；共享库 + tenant_id；分库/分 schema。

## 决定

- 登录会话（AuthSession）与对话（Conversation）的命名与存储分离。
- 认证采用不透明会话 ID + HttpOnly Cookie：128 位随机、仅存哈希；`__Host-` 前缀、Secure、SameSite=Lax；`auth_sessions` 表由 Core 独占；空闲 7 天、绝对 30 天；登录轮换，登出/改密撤销全部。
- CSRF：双提交 token + Origin 校验，全部写接口强制；密码 Argon2id；15 分钟内 10 次失败锁定 15 分钟；认证错误不区分账号是否存在。
- MVP 关闭注册，账号由所有者手工创建；邀请码/开放注册为 P1 议题。
- 配置缺省或密钥缺失必须显式启动失败，禁止默认凭据回退。
- 租户=医院：`Tenant`（类型 `platform | hospital`）、`Principal`（全局自然人）、`Membership`（租户内角色：patient/doctor/hospital_admin/platform_admin）。
- 患者为平台级，不绑定医院；就诊关系后续按需建立。
- 医疗记录、审核与审计强制 `tenant_id=所属医院`；跨租户访问一律拒绝且不泄露资源存在性。
- 授权判定集中在 Core；平台管理员操作强制审计；医院管理员仅限本院范围。
- MVP 落表与授权检查，管理界面推迟至 Phase 2。

## 影响

Gateway 负责 Cookie 下发、CSRF 与限流；Core 负责身份与会话权威校验。数据模型新增 Tenant/Membership/tenant_id；威胁模型需增加跨租户测试矩阵。

## 风险

Cookie 依赖 HTTPS 与同源部署；CSRF 配置错误；锁定策略可能被用于拒绝服务；角色矩阵随功能膨胀。

## 复审条件

引入 SSO、多域名/多地区部署、移动端或 API 消费者时；出现转诊、多院就诊、医院合并或监管要求时复审。
