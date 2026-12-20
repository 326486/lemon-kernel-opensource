# 小柠檬内核 LemonCore（开源发布）

**最新发布：LemonCore v1.28.0**（2026-12-20）— 审计闭环 + 角色化沙箱 + L2 enforce 端到端版本：只读审计 v1.22–v1.27 P0=0、P1 3/3 修复、P2 9 修+1 部分保留、P3 5 修+2 文档+8 排期 v1.29；生产 client/readonly 默认 standard 沙箱（admin off，一键回滚），影子 8899 35/35（L2 deny/quarantine_session 真实命中+kills0）；m1121 中位 2.964s（10/10）；门禁 quick/full 0/5 FAIL。

## 核心事实（v1.28.0）
- 生产二进制 md5 `10b2e9ad09332faca6ac0468d849172e`（888640 B，aarch64 静态，build `Dec 20 2026 16:53:18`），源码 md5 `dea88166f73bd8cf1c46f65b6449ad29`（604547 B，纯 C 单文件，生产权限 0600）。
- Release：https://github.com/326486/lemon-kernel-opensource/releases/tag/v1.28.0
- 发布目录：`releases/v1.28.0/`
- 审计：`audit_v127.md` 482 行，P0=0，P1=3/3（A-1/C-1/D-1），P2 10（9 修+B-2 部分修保留缓存/compaction v1.29），P3 15（5 修+2 文档+8 保留 v1.29）。
- 角色沙箱：`standard` = cpu10/as16384/data4096/mmap0/nproc0继承/nofile0继承/fsize64/seccomp0/uid-1/ns0；`strict` = cpu2/as16384/data64/mmap128/nproc16/nofile64/fsize16/seccomp3/uid65534/ns1；生产 `client_mode=1 readonly_mode=1`（小步启用），admin base off；回滚 `kernel/sandbox set client_mode=off readonly_mode=off` 或恢复 `/data/adb/lemon_core/sandbox.conf` 备份；真机原因：app_process 在 nofile=256 报 CANNOT LINK、DATA≤2GB SIGABRT、mmap seccomp 下 Aborted，standard 兼容化并保留 CPU/AS/DATA/FSIZE 上限，strict 保留完整收紧。
- 影子 8899：`shadow_role_l2_test_v128.py` **35/35 PASS**，metrics `hits=4 observe=1 applied=3 denied=3 quarantined=1 whitelist_denied=1 kills=0`，audit 206/206 valid broken_at=0，含 policy_deny/policy_quarantine_session/quarantine_session/l2_policy_observe；测试后 `NO_8899_LISTEN`。
- 生产 8788：`/version` 1.28.0 build `Dec 20 2026 16:53:18`；`/readyz` 1322/417；`/audit/verify` ok valid verified 5288+ records broken_at=0；`/capabilities` 匿名 401；`/watch` observe interval1600 kills0；`/l2/enforce` enforce 2 规则；`/sandbox` base off + client/readonly standard + counters rlimit/uid/ns/seccomp/hardening 失败均 0；`/quota/panel` ok；`/tokens` 0600。生产 client `shadow_status` 返回 `[exit=3] {"ok":false,"err":"daemon_down"}`。
- `device_accept_v128.py` **10/10 PASS**：m1121 10/10，中位 **2.964s**（v1.27 2.965s），max 3.005s；event seq delta 10；L2 enforce 2 rules；sandbox/mmap_mb 128/memory_policy。
- watchd CPU 600s 长窗：`overall **0.573%**（≤0.9%），各分钟区间 **0.483%–0.717%**（avg 0.573%，max 0.717%，目标 ≤1.0%），RSS 3976KB 恒定，fds 12，scan_ms_avg 10.22–10.78ms（首 10.78，末 10.29），watch_samples_delta 373；observer pid 25632，600.0s / 10 个 60s 子样本；对照 v1.27 基线 overall 0.767%、区间 0.583–0.933%、RSS 5644KB、scan_ms_avg 13.03–14.73ms，CPU 与内存均不回退且更低`。
- 测试：本地 x86 sandbox 13/13、L1 59/59、NEW 58/58、V122 33/33、V124NEW 33/33、WATCH 22/22、REGRESS 179/3（A27 旧版预期差异）；ASAN+UBSAN 同套通过，fuzz 334 bad=0 `SANITIZER_REPORTS=0`；conformance 最新隔离实例 109 passed/59 failed（最小实例夹具缺失，不宣称全绿）。
- 门禁：quick `20261220-165615-内核门禁.txt` 通过（0/5 FAIL，lb_fuzz 100/100 25.3s）；full `20261220-165939-内核门禁.txt` 通过（0/5 FAIL，SEG5 700/700 165.5s，SEG4B issues=0、SEG4C 30/0、SEG4D 128/0、SEG4E SECFAIL=0、收尾存活）。
- soak：截至 2026-12-20 17:07:52 共 841 行 bad=0；v1.20 43 / v1.21 18 / v1.22 308 / v1.23 118 / v1.24 80 / v1.25 96 / v1.26 82 / v1.27 58 / v1.28 38；audit_errors=0 kills=0，v1.27/v1.28 evictions_max=0；缺口 02:59:06→03:17:07 1080.7s、09:16:14→09:32:49 994.5s、14:10:03→14:14:37 273.3s；deadline `1797792840`（2026-12-21 02:54 CST）未到点，不宣称 24h 完成。
- 红线：不碰 boot/AVB/dm-verity/SELinux/lemonbpf loader/内核模块/pinned maps；kills=0；纯 C 单文件。

## 版本历史
- v1.27.0：m1121 延迟优化（2.965s）、watchd 0.767%、沙箱 mmap 单次 length 上限、守卫感知持久化、ATCB retained cap 256、soak 双层守护。
- v1.26.0：工具子进程内核原语沙箱（默认 off、影子 strict）、生产保守 L2 enforce 试点、watchd 0.895%、开机自启实测。
- v1.25.0：L2 策略执行闭环（observe-only 默认，显式 enforce deny/throttle/revoke/quarantine_session）。
- v1.24.0：token 生命周期、只读白名单 441/1322、watchd CPU 0.892%、soak 守护。
- v1.23.0：ATCB PID 复用修正、持久化 l2_policy/quota_rules/token_revoked。
- v1.22.0：L2-mini 事件策略 observe-only、配额。
- v1.21.0：token 文件、角色、supervisor、软件配额并发闸门。
