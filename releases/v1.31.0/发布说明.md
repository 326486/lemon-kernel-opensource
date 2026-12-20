# LemonCore v1.31.0 发布说明（2026-12-20）

v1.31.0 为 **沙箱总内存记账 + total_mem_mb 软上限轮**：对角色化沙箱工具 spawn 增加子进程树 RSS 观测与软配额；超限只拒绝新 spawn 并写审计，不杀运行中进程（kills=0）。红线不变：不碰 boot/AVB/dm-verity/SELinux/lemonbpf loader/内核模块/pinned maps；不自动杀进程；纯 C 单文件、无外部依赖；不夸大。

## 新增/变更
- **配置**：`SbxCfg.total_mem_mb`（0..65536，0=只记账）；`kernel/sandbox set total_mem_mb=<n>` 持久化到 `sandbox.conf`，返回 config 含 `total_mem_mb`；无 conf 时支持 env `LEMON_SBX_TOTAL_MEM_MB`；角色预设（standard/readonly）继承 base 的 `total_mem_mb`；越界返回 -32602。
- **采样与汇总**：`sbx_mem_register/sample/finish` 在 `run_sh` 沙箱 spawn 的 fork 后登记根 pid、约 100ms 采样、waitpid 后结束；`sbx_read_rss_kb` 读 `/proc/<pid>/smaps_rollup` 的 Rss，失败回退 `/proc/<pid>/status` VmRSS；`sbx_tree_sum` 递归 `/proc/<pid>/task/*/children`，并新增 `sbx_proc_ppid`+`sbx_tree_scan` 扫描 `/proc/<pid>/stat` PPid 做传递后代兜底（Android 内核常无 children 文件）；去重最多 128 后代/根。
- **共享状态**：`SbxMetrics` 共享 mmap 扩展 `rss_kb_last/rss_peak_kb/rss_samples/spawns_exceeded/total_rss_kb/mem_lock/mem_pid[64]/mem_rss_kb[64]/mem_ts[64]`；共享自旋锁 `sbx_mem_lock/unlock` 保护 pid 表与汇总。
- **对外观测**：`/sandbox` 顶层新增 `memory`（含 `rss_kb_last/rss_peak_kb/total_rss_kb/total_rss_mb/active_spawns/rss_samples/spawns_exceeded/total_mem_mb/soft_limit_enabled/kills/policy`），`counters` 追加 `rss_samples/rss_kb_last/rss_peak_kb/spawns_exceeded/total_rss_kb/total_rss_mb`，`config` 含 `total_mem_mb`；`/metrics` 新增 `sandbox_memory`。
- **软上限行为**：`run_sh` 在 `sbx_active()` 且 `SBXM` 存在时、`total_mem_mb>0` 且活跃沙箱 spawn RSS 总和 ≥ `total_mem_mb*1024` 时，不 fork、不杀进程，直接输出 `[sandbox] spawn rejected: total memory soft budget exceeded...` 并返回 `exit_code=126`；`spawns_exceeded++`；写审计 `kind=sandbox_memory reason=sandbox_memory_exceeded action=reject_new_spawn kills=0`。
- **文案边界**：`memory_policy` 写明「accounting+soft_limit only: RLIMIT_DATA/AS + seccomp single-call mmap length cap + /proc/<pid>/smaps_rollup tree RSS sampled ~100ms via children-file + /proc PPid scan fallback; reject NEW spawn when total_rss >= total_mem_mb; never kills running processes; NOT a cgroup hard limit and NOT an exact total-memory cap」。
- **默认路径**：沙箱 base off 时不采集/不记账；admin/base 请求零采样开销；`strict` 角色保留既有 rlimit/seccomp 行为不变。

## 验证摘要
- 本机 x86：`test_v131_local.py` **PASS=23 FAIL=0**（版本、字段/策略、off 不采集、小工具、64MB 软限下大内存子进程 RSS 峰值、并发持有→第二 spawn 拒绝、持有者未杀、审计、rollback、非法参数）；ASAN+UBSAN 同套件 **23/0** 无 sanitizer 报告；fuzz **334 用例 bad=0 alive=True SANITIZER_REPORTS=0**。
- 影子 8899：`shadow_role_l2_test_v131.py` **PASS=50 FAIL=0**；96MB 子进程 `rss_peak_kb=103200`；并发持有 96MB 时 `total_rss_kb=103136`、`active_spawns=1`，第二 spawn 被拒（`[exit=126]`，0.04s），`spawns_exceeded=1`，审计 `sandbox_memory_exceeded` 1 条，持有者 `hold_end` 完成（5.07s）且 `kills=0`；持有结束后小工具正常；回滚 `total_mem_mb=0` 后 `soft_limit_enabled=false`；审计链 31/31 valid；测试后按 pid 清理并确认 8899 无监听。
- 真机验收：`device_accept_v131.py` **PASS=10 FAIL=0**（1.31.0；`/readyz` 1322/417；m1121 10/10 median **2.952s** max 3.010s；watchd observe interval 1600ms kills=0；7 pinned maps；sandbox off + mmap128 + 内存记账字段/策略 + kills=0）。
- 生产 L2 端到端：`probe_l2_prod_v131.py` **PASS=9 FAIL=0**；本轮 counters `hits=2 observe=0 applied=2 denied=2 quarantined=1 unquarantined=1 kills=0`；审计链 10294/10294 verified broken_at=0；unquarantine 后隔离表空。
- 生产内存记账：`probe_mem_prod_v131.py` **PASS=8 FAIL=0**（ops client 触发 1 次只读工具 spawn：spawns +1、rss_samples +3、rss_peak_kb 118560；结束后 total_rss_kb=0、active_spawns=0、spawns_exceeded=0、kills=0；/metrics sandbox_memory 可见；审计链 10295/10295 valid；`total_mem_mb=0` 只记账不拒绝）。
- CPU 长窗：watchd CPU 长窗 600.0s 实测 **0.592%**（max interval 0.667%，rss 5448–5576 KB，fds max 12，watch_samples_delta 372；≤0.9% 不回退）。
- 门禁 quick：**0/5 FAIL 全绿**（报告 `20261220-194959-内核门禁.txt`；SEG1 21/21、SEG2 防空转 790 PASS/0 FAIL、固定 1032/1032、变体 100/100、SEG3 自测 130/130 + stress 6/6 + invariant 35/35 + e2e 21/21、SEG4 插件 1316 在位 0 FAIL、SEG4D 128/128、SEG4E SECFAIL 0、SEG5 100/100，收尾存活）；门禁前归档 `watch_audit.jsonl`（外部轮转，未删审计链；logs 11MB <20MB）。
- 部署：`DEPLOY_OK`；备份 `lemoncore.bak.261220_pre_v131f` 等；supervisor 自动拉起；`protect_self=Y`；源码回写 md5 一致；生产 `/version`=1.31.0、`/readyz` ready=true；旧版本 1.30.0 可回滚。
- 构建：源码 md5 `81f11b06417491b2e77922b7ff9c45fb`（618865 B）；aarch64 静态二进制 md5 `6318dc5d95b1f1319fb4b7994b288b92`（941728 B，build `Dec 20 2026 19:42:41`，NDK r28c `-O2 -static -s`）。
- 24h soak：deadline `1797792840`（2026-12-21 02:54 CST）未到点，不宣称完成。
