# LemonCore v1.31.0

LemonCore 是运行在 Android 上的单文件 C 内核观测/受控执行服务（8788）。v1.31.0 是 **沙箱总内存记账 + total_mem_mb 软上限轮**：为角色化沙箱的标准/只读工具 spawn 增加子进程树 RSS 观测与软配额，超限只拒绝新的 spawn 并写审计，**不杀已运行进程（kills 恒 0）**；生产默认 `total_mem_mb=0`（只记账，不拒绝），可按需通过管理面启用软上限。

附件：`LemonCore_v131.c`（md5 `81f11b06417491b2e77922b7ff9c45fb`，618865 B）、`lemoncore_v131_aarch64`/`lemoncore_v131_prod`（同一生产字节，md5 `6318dc5d95b1f1319fb4b7994b288b92`，941728 B，build `Dec 20 2026 19:42:41`）、`lemon_full_v261220_public_v131.zip`、`MD5SUMS.txt`、本说明、`RELEASE_NOTES.md`、`UPGRADE_REPORT.md`。

核心结果与边界：
- **内存观测**：对每次沙箱 spawn 登记子进程树根 pid，约每 100ms 采样 `/proc/<pid>/smaps_rollup` 的 Rss（失败回退 `/proc/<pid>/status` VmRSS）；Android 内核常无 `/proc/<pid>/task/<tid>/children`，增加 `/proc/<pid>/stat` PPid 全表传递后代扫描兜底（无递归深度风险、最多 128 个后代/根）。共享 mmap 记录当前/峰值/最近/活跃 spawns/样本数/超限拒绝数。
- **对外字段**：`/sandbox` 新增顶层 `memory` 与 `counters.rss_samples/rss_kb_last/rss_peak_kb/spawns_exceeded/total_rss_kb/total_rss_mb`；`/metrics` 新增 `sandbox_memory`；`memory_policy` 明确为「记账+软限，**非 cgroup/VM 硬限、非精确总量**」。
- **软上限**：`total_mem_mb` 可经 `kernel/sandbox set total_mem_mb=<0..65536>` 或 `LEMON_SBX_TOTAL_MEM_MB` 配置（0=只记账）；当活跃沙箱 spawn 的 RSS 总和 ≥ 上限时，新工具 spawn 直接以 `exit_code=126` 拒绝并输出 `[sandbox] spawn rejected: total memory soft budget exceeded`，写审计 `kind=sandbox_memory reason=sandbox_memory_exceeded action=reject_new_spawn kills=0`，已运行子进程不受影响。
- **默认路径**：沙箱 base off 时不采集、不记账；角色请求无沙箱（admin/base）时零采样开销；仅角色化 `standard`/`strict` spawn 启用采样，且仅在 `total_mem_mb>0` 时拒绝。
- **本机 x86 单测/负例**：`test_v131_local.py` **PASS=23 FAIL=0**；ASAN+UBSAN 同套件 **PASS=23 FAIL=0**、无 sanitizer 报告；fuzz **334 用例 bad=0 alive=True SANITIZER_REPORTS=0**。
- **影子 8899（负例实测）**：`shadow_role_l2_test_v131.py` **PASS=50 FAIL=0**。96MB 子进程单次 spawn 采到 `rss_peak_kb=103200`（约 100.8MB）；设 `total_mem_mb=64` 后并发持有 96MB 时 `/sandbox` 见 `total_rss_kb=103136`（约 100.7MB，`active_spawns=1`），第二 spawn 0.04s 内被拒（`[exit=126]`），`spawns_exceeded=1`、审计 `sandbox_memory_exceeded` 1 条，持有进程完整打印 `hold_end`（5.07s，未被杀），`kills=0`；持有结束后小工具恢复正常，`total_mem_mb=0` 回滚后 `soft_limit_enabled=false`；负值参数返回 -32602；审计链 31/31 valid。
- **真机验收 8788**：`device_accept_v131.py` **PASS=10 FAIL=0**（1.31.0；m1121 10/10 median **2.952s** max 3.010s ≤4.5s；watchd observe interval 1600ms kills=0；7 pinned maps；readyz 1322/417；sandbox off + mmap128 + 内存记账字段/策略 + kills=0）。
- **生产 L2 端到端**：`probe_l2_prod_v131.py` **PASS=9 FAIL=0**（cap_deny quarantine_session → 同会话拦截 → 管理面见表 → unquarantine 恢复）；本轮 counters `hits=2 observe=0 applied=2 denied=2 quarantined=1 unquarantined=1 kills=0`，审计链 10294/10294 verified broken_at=0。
- **生产内存记账**：`probe_mem_prod_v131.py` **PASS=8 FAIL=0**（ops client 调只读工具 1 次：spawns +1、rss_samples +3、`rss_peak_kb=118560`；结束后 `total_rss_kb=0`、`active_spawns=0`、`spawns_exceeded=0`、`kills=0`；`/metrics sandbox_memory` 可见；审计链 10295/10295 valid；生产 `total_mem_mb=0` 只记账不拒绝）。
- **CPU 长窗**：watchd CPU 长窗 600.0s 实测 **0.592%**（max interval 0.667%，rss 5448–5576 KB，fds max 12，watch_samples_delta 372；≤0.9% 不回退）。
- **门禁 quick**：**0/5 FAIL 全绿**（报告 `20261220-194959-内核门禁.txt`；SEG1 21/21、SEG2 防空转 790 PASS/0 FAIL、固定 1032/1032、变体 100/100、SEG3 自测 130/130 + stress 6/6 + invariant 35/35 + e2e 21/21、SEG4 插件 1316 在位 0 FAIL、SEG4D 128/128、SEG4E SECFAIL 0、SEG5 100/100，收尾存活）。门禁前按既有约定将不断增长的 `watch_audit.jsonl` 归档至 `archive_logs/watch_audit_20261220_1950.jsonl`（外部轮转，未删审计链；logs 11MB <20MB）。
- **部署**：备份 `lemoncore.bak.261220_pre_v131f` 等；`DEPLOY_OK`，supervisor 自动拉起，`protect_self=Y` 恢复，源码回写 md5 一致，8788 `/version`=1.31.0、`/readyz` ready=true；旧版本 1.30.0 可回滚。
- **取舍/边界**：采样为 ~100ms 轮询、聚焦单次 spawn 的进程树汇总，不覆盖逃逸后重挂到其他父进程的后代；非 cgroup/VM 硬限、非精确总量；`strict` 模式下更低权限 uid 读 `/proc/<pid>` 可能受限（仅标准 root 角色实测）；软上限只拒新 spawn，不杀已有进程；长驻子进程回收后槽位按 `/proc/<pid>` 存在性清理。
- **遗留**：无内核态强制（L3 NO-GO 不变）；生产软上限默认 0，可按需开启；soak 24h deadline `1797792840`（2026-12-21 02:54 CST）未到点，不宣称完成。
- **红线**：不碰 boot/AVB/dm-verity/SELinux/lemonbpf loader/内核模块/pinned maps；不自动杀进程（kills=0）；纯 C 单文件，无外部依赖；不夸大。
