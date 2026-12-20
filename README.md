# 小柠檬内核 LemonCore（开源发布）

**最新发布：LemonCore v1.31.0**（2026-12-20）— 沙箱总内存记账 + `total_mem_mb` 软上限版（只拒绝新 spawn、不杀运行中进程，kills=0）；同时已补发 v1.29.0、v1.30.0。

## 最新版本（v1.31.0）
- 生产二进制 md5 `6318dc5d95b1f1319fb4b7994b288b92`（941728 B，aarch64 静态，build `Dec 20 2026 19:42:41`）；源码 md5 `81f11b06417491b2e77922b7ff9c45fb`（618865 B，纯 C 单文件，生产权限 0600）。
- Release：https://github.com/326486/lemon-kernel-opensource/releases/tag/v1.31.0
- 发布目录：`releases/v1.31.0/`
- 新增：子进程树 RSS 观测（`/proc/<pid>/smaps_rollup`，回退 `/proc/<pid>/status` VmRSS；约 100ms 采样；Android 无 `children` 文件时用 `/proc/<pid>/stat` PPid 传递后代扫描兜底）；`/sandbox` 顶层 `memory` + `counters` 追加 `rss_kb_last/rss_peak_kb/spawns_exceeded/total_rss_kb/total_rss_mb/rss_samples`，`/metrics` 新增 `sandbox_memory`；`total_mem_mb`（0..65536，0=只记账）可经 `kernel/sandbox set total_mem_mb=<n>` 或 `LEMON_SBX_TOTAL_MEM_MB` 配置；超限只拒绝新工具 spawn（`exit_code=126` + 审计 `sandbox_memory_exceeded action=reject_new_spawn kills=0`），不杀已运行进程；`memory_policy` 明确「记账+软限，非 cgroup 硬限、非精确总量」。生产默认 `total_mem_mb=0` 只记账。
- 验证：本地 x86 `test_v131_local.py` **23/23 PASS**，ASAN+UBSAN 23/0 无报告，fuzz **334 用例 bad=0**；影子 8899 `shadow_role_l2_test_v131.py` **50/50 PASS**（96MB 子进程 RSS 峰值 103200KB；并发持有 total_rss 103136KB 时第二 spawn `[exit=126]` 拒绝、`spawns_exceeded=1`、审计 1 条、持有者未被杀、`kills=0`）；真机 `device_accept_v131.py` **10/10 PASS**（m1121 10/10 median **2.952s** max 3.010s；watchd observe 1600ms kills=0；7 pinned maps；readyz 1322/417）；生产 L2 `probe_l2_prod_v131.py` **9/0 PASS**（hits=2 applied=2 denied=2 quarantined=1 unquarantined=1 kills=0，审计 10294/10294 valid）；生产内存记账 `probe_mem_prod_v131.py` **8/0 PASS**（client spawn +1、samples +3、rss_peak_kb=118560、kills=0，审计 10295/10295 valid）；watchd CPU 长窗 600.0s 实测 **0.592%**（max interval 0.667%，rss 5448–5576 KB，fds max 12，watch_samples_delta 372；≤0.9% 不回退）。
- 门禁 quick：**0/5 FAIL 全绿**（报告 `20261220-194959-内核门禁.txt`；门禁前归档 `watch_audit.jsonl` 至 `archive_logs/`，外部轮转未删审计链，logs 11MB<20MB）；部署 `DEPLOY_OK`，`protect_self=Y`，旧版本 1.30.0 可回滚。
- 遗留：无内核态强制（L3 NO-GO 不变）；24h soak deadline `1797792840`（2026-12-21 02:54 CST）未到点，不宣称完成。

## v1.30.0（已发布）
- Release：https://github.com/326486/lemon-kernel-opensource/releases/tag/v1.30.0
- 发布目录：`releases/v1.30.0/`
- 源码 md5 `4dbc39c543dea83b77998238399bd7a3`（606631 B）；二进制 md5 `6959cb1771e07eb6309aee2e1982fe90`（932736 B，build `Dec 20 2026 18:22:44`）。
- 修复：L2 会话表并发竞态（`l2sess_lock()` 复用 `ns_lock` 自旋锁保护 find/add/del/thr_find/thr_set）；quarantine 表满淘汰最旧会话保持 32 条 + 审计 `quarantine_evicted_oldest` / `quarantine_table_error`；SB 动态缓冲 OOM fail-stop `_exit(70)` + 溢出检查 + cap 下限 8192；`lc_safe_save` fallback 并发复核无窗口。
- 验证：影子 35/35；真机 10/10（m1121 median 2.960s max 2.988s）；生产 L2 9/0（hits=2…kills=0，生产累计 hits=4 applied=4 denied=4 quarantined=1 unquarantined=1 kills=0）；门禁全绿 `20261220-183243`；`DEPLOY_OK`。

## v1.29.0（已补发）
- Release：https://github.com/326486/lemon-kernel-opensource/releases/tag/v1.29.0
- 发布目录：`releases/v1.29.0/`
- 源码 md5 `76a3ac5c2bb944283b7a52872fa152aa`（604769 B）；二进制 md5 `cbd59f993b55bff54597aaee2952b41d`（888896 B，build `Dec 20 2026 18:14:01`）。
- 定位：全面检测 bug 纯缺陷修复轮。clang 告警 17 条定性；clang --analyze 28 条诊断归 3 类；人工复核约 850 行 diff；x86 畸形请求 130+ 条存活。
- 修复：**P1** standard 档 nproc 不一致（`sbx_fill_mode(1)` 已 `nproc=0`，`sbx_apply_mode_defaults(1)` 与 `kernel/sandbox set mode=standard` 仍写 `nproc=64`，三处统一 `nproc=0`）；**P2** `LEMON_SBX_*` 13 处 getenv 二次读取改单次 + `>=0` 钳制；**P3** `/proc/`+`mem` 括号、删除 3 处死赋值、`kernel/execd` 纳入_admin 校验、注释嵌套修正。
- 验证：影子 8899 35/35；`device_accept_v129.py` 10/10（m1121 median 2.958s max 3.001s；watchd observe kills=0）；门禁 quick 0/5 FAIL 全绿（`20261220-181703`）；部署 `DEPLOY_OK`。

## 版本历史
- v1.28.0：审计闭环 + 角色化沙箱 + L2 enforce 端到端；Release https://github.com/326486/lemon-kernel-opensource/releases/tag/v1.28.0
- v1.27.0：m1121 延迟优化（2.965s）、watchd 0.767%、沙箱 mmap 单次 length 上限、守卫感知持久化、ATCB retained cap 256、soak 双层守护。
- v1.26.0：工具子进程内核原语沙箱（默认 off、影子 strict）、生产保守 L2 enforce 试点、watchd 0.895%、开机自启实测。
- v1.25.0：L2 策略执行闭环（observe-only 默认，显式 enforce deny/throttle/revoke/quarantine_session）。
- v1.24.0：token 生命周期、只读白名单 441/1322、watchd CPU 0.892%、soak 守护。
- v1.23.0：ATCB PID 复用修正、持久化 l2_policy/quota_rules/token_revoked。
- v1.22.0：L2-mini 事件策略 observe-only、配额。
- v1.21.0：token 文件、角色、supervisor、软件配额并发闸门。

## 红线
不碰 boot/AVB/dm-verity/SELinux/lemonbpf loader/内核模块/pinned maps；不自动杀进程（kills=0）；纯 C 单文件、无外部依赖；24h soak deadline `1797792840`（2026-12-21 02:54 CST）未到点前不宣称完成。
