# 小柠檬内核 LemonCore（开源发布）

**最新发布：LemonCore v1.26.0**（2026-12-20）— 工具子进程内核原语沙箱（rlimit/seccomp-bpf/降权/mount ns，默认 off，影子 strict 16/16 负例通过）、生产保守 L2 enforce 试点（2 条 client 规则 + admin 豁免、重启持久化生效）、watchd 600.1s 长窗 0.895% CPU、开机自启重启实测通过。

## 核心事实（v1.26.0）
- 生产二进制 md5 `98e153d8aad5f52b513172e0544c3845`（876208 B，aarch64 静态），源码 md5 `f0f3d847cf90f8735154162940211219`（579318 B，纯 C 单文件）。
- Release：https://github.com/326486/lemon-kernel-opensource/releases/tag/v1.26.0
- 发布目录：`releases/v1.26.0/`
- 沙箱：默认 `mode=off`；`standard/strict` 可配置，`GET /sandbox` 可观测，管理员 MCP `kernel/sandbox`（status/set），`sandbox.conf` 持久化；fork 后 exec 前设置 RLIMIT_CPU/AS/DATA/NPROC/NOFILE/FSIZE、降权 uid 65534、unshare(CLONE_NEWNS)、seccomp-bpf（net/danger/all），失败计数降级。
- 影子 8899 负例：16/16 PASS——CPU 2.0s exit137；NPROC `fork_ok=14 errno=11`；seccomp socket `errno=1 EPERM`；dd 1G `malloc failed`；uid 65534；ns_ok8/uid_dropped8/seccomp_ok8/rlimit_fail0；已清理无 8899 监听。
- 生产 enforce：`enabled=true mode=enforce` 仅 2 条规则 `opencap_sensitive`（file_write_text,file_delete,file_remove→deny）与 `cap_deny`（kernel/exec,kernel/shell→quarantine_session）；admin 豁免；hits=0/actions=0/quarantined=[]/kills=0；`/metrics.l1.l2exec` 归零复核；审计 l2_policy/l2_enforce 正常；回滚 `kernel/l2 set_enforce enabled=0`。
- watchd CPU：600.1s/10 样本 overall **0.895%**（≤0.9%），ticks 537，RSS 5272KB，fds 12，单分钟 0.783–0.983%；m1121 两次 10/10，中位 4.607/4.582s（略超 4.5s），事件 seq +10/轮、bpf events 84860→90458，事件处理量未降。
- 重启实测：自动拉起 pid 3819，version 1.26.0，md5 一致，readyz 1322/417，`/audit/verify` valid records 1133 续接，`/l2/enforce` 持久化规则加载，watchd 起，`/sandbox off`，8899 无残留；soak 空档 273.3s 已记录并恢复。
- 测试：本地 sandbox 13/13、L1 59/59、V124NEW 33/33、NEW 58/58、WATCH 22/22、REGRESS 168/168、V122 33/33；ASAN+UBSAN 同套通过；fuzz 334 bad=0/SANITIZER_REPORTS=0；conformance `--requirements 2026-07-28` 148 passed/31 failed（50 评分场景 SUCCESS 148/FAILURE 31/INFO 1/SKIPPED 6；13 未评分扩展 11 failing，如实）。门禁 quick `20261220-142925`、full `20261220-143143` 均通过。
- 24h soak：截至 14:36:37 689 条（v1.20 43 / v1.21 18 / v1.22 308 / v1.23 118 / v1.24 80 / v1.25 96 / v1.26 26），audit_errors 0、kills 0、fds≤5；deadline 2026-12-21 02:54 CST 未到点。
- 红线：不碰 boot/AVB/dm-verity/SELinux/lemonbpf loader/内核模块/pinned maps；kills=0；纯 C 单文件。

## 版本历史
- v1.25.0：L2 策略执行闭环（observe-only 默认，显式 enforce deny/throttle/revoke/quarantine_session）。
- v1.24.0：token 生命周期、只读白名单 441/1322、watchd CPU 0.892%（v1.24 长窗）、soak 守护。
- v1.23.0：ATCB PID 复用修正、持久化 l2_policy/quota_rules/token_revoked。
- v1.22.0：L2-mini 事件策略 observe-only、配额。
- v1.21.0：token 文件、角色、supervisor、软件配额并发闸门。
