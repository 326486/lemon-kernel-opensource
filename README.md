# 小柠檬内核 LemonCore（开源发布）

**最新发布：LemonCore v1.25.0**（2026-12-20）— L2 策略执行闭环（agent/工具调用层 deny/throttle/revoke/quarantine_session，默认 observe-only，显式 enforce，审计+/metrics+/l2/enforce 查询）、shadow 服务化闭环（supervisor 崩溃自拉/重启持久化/审计链续接）、watchd 维持 0.892% CPU 余量。

## 核心事实（v1.25.0）
- 生产二进制 md5 `f482f6b89b726d028ec45385ba5faf08`（866992 B，aarch64 静态）；源码 md5 `17292bb049e916822a9e7e5e65ebe48e`（562993 B，纯 C 单文件）。
- Release：https://github.com/326486/lemon-kernel-opensource/releases/tag/v1.25.0
- 发布目录：`releases/v1.25.0/`
- 默认 observe-only；`kernel/l2 set_enforce enabled=1` 才强制；`GET /l2/enforce` 查询规则/计数/隔离表；`/metrics` 的 `l1.l2exec` 计数。
- L2 动作只在 agent/工具调用层：`deny`、`throttle`（2000ms 窗口）、`revoke`（文件凭据）、`quarantine_session`（直到 unquarantine）；不操作进程、不杀进程，kills 恒 0。
- 量化覆盖：8788 本地工具 1322 + 上游 417（`/readyz` ready）；只读白名单 441；/watch kills=0；L2 执行默认 observe。
- 测试：L2EXEC 22/22、L1 59/59、V124 NEW 33/33、NEW 58/58、WATCH 22/22、REGRESS 168/168、V122 33/33；ASAN+UBSAN 同套通过；fuzz 334 bad=0/SANITIZER_REPORTS=0；conformance `--requirements 2026-07-28`：77 场景，SUCCESS 180 / FAILURE 51 / INFO 3 / SKIPPED 6。
- 影子 8899：L2 策略执行/服务化回归 17/0；受控验收 62/0（见升级报告）；watchd 召回与 CPU 见报告。
- 门禁：quick、full 结果见升级报告（均先轮转日志保持 logs<20MB）。
- 24h soak：未到点（deadline 2026-12-21 02:54 CST），守护存活如实标注。
- 红线：不碰 boot/AVB/dm-verity/SELinux/lemonbpf loader/pinned maps；纯 C 单文件；默认 observe-only；不夸大。

## 版本历史
- v1.24.0：token 生命周期（TTL/admin rotate/作用域）、client/readonly 只读白名单（441/1322，含插件 readOnlyHint 保守校验）、watchd CPU 0.892% 长窗、soak 空读保护/守护。
- v1.23.0：ATCB PID 复用修正、持久化 l2_policy/quota_rules/token_revoked。
- v1.22.0：L2-mini 事件策略 observe-only、配额。
- v1.21.0：token 文件、角色、supervisor、软件配额并发闸门。
