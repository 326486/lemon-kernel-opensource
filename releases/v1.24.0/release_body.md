# LemonCore v1.24.0（2026-12-20）

纯 C 单文件 Android MCP 内核增量发布：token 生命周期补全 + 只读工具白名单 + watchd CPU 收敛 + soak 守护。

## 变更
- **Token 生命周期**：`set_ttl` 显式设置凭据过期（到期自动拒绝并计 `auth_expired_denied`、审计 `token_expired`）；`rotate_admin` 轮换管理员 token（/dev/urandom 32B→64hex，0600 原子写，旧 token 401/新 token 200）；`/tokens` 输出 `lifecycle` 作用域声明（`env_revoke:false, env_ttl:false`）。
- **client/readonly 只读白名单**：工具分级优先读取插件 `annotations.readOnlyHint=true`（经硬危险动词/命令串保守校验），回退原有分级；1322 工具中只读白名单 **441** 个，其余 client/readonly 调用默认拒绝，`auth_client_tool_denied++` + 审计 `client_tool_not_in_readonly_whitelist`。
- **watchd CPU 留余量**：稳态 stride 统一 64，watch 默认间隔 1500→1600ms；生产 10 分钟长窗 **0.892%** 单核，m1121 10/10（中位 4.4105s，最大 4.479s）。
- **soak 空读保护/自动重启守护**：守护 pid 存活，24h 窗口到 2026-12-21 02:54 CST 未到点。

## 实测
- 单测：L1 59/59、NEW 33/33、NEW 58/58、WATCH 22/22、REGRESS 168/168、V122 33/33；ASAN+UBSAN 全过；fuzz 334 bad=0；conformance 37/37。
- 影子 8899 受控验收：62 PASS / 0 FAIL；D5 CPU 0.83%；m1121 10/10。
- 生产 8788：`version 1.24.0`，pid 28029，md5 `619c649bbe7c08f97aba05e1734ba686`，/readyz 1322/417，/watch kills=0、would_actions=0。

红线不变：不碰 boot/AVB/SELinux/lemonbpf/pinned maps、不杀进程（kills 恒 0）、默认 observe-only。