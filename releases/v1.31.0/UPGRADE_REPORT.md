# LemonCore v1.31.0 升级报告（2026-12-20）

## 版本定位
沙箱总内存记账 + `total_mem_mb` 软上限轮：把沙箱从 rlimit/seccomp 单调用约束扩展到「进程树 RSS 观测 + 软配额拒绝新 spawn」，不杀运行中进程（kills=0）。

## 1. 实现
- **配置与持久化**：`SbxCfg.total_mem_mb`（0..65536）；`sbx_defaults/fill_mode/apply_mode_defaults` 默认 0；`sbx_select` 角色预设保留 base 的 total_mem_mb；`save/load` 增 `total_mem_mb=%d`，解析 `total_mem_mb=`，无 conf 支持 `LEMON_SBX_TOTAL_MEM_MB`；`kernel/sandbox set total_mem_mb=` 校验越界 -32602，审计 detail 加 `total_mem_mb=%d`，返回 JSON 含 config.total_mem_mb。
- **子进程树 RSS 观测**：`SbxMetrics` 共享 mmap 扩展 `rss_kb_last/rss_peak_kb/rss_samples/spawns_exceeded/total_rss_kb/mem_lock/mem_pid[64]/mem_rss_kb[64]/mem_ts[64]`；helpers：`sbx_mem_lock/unlock`（共享自旋锁有界等待）、`sbx_read_rss_kb`（smaps_rollup Rss，失败 fallback status VmRSS）、`sbx_tree_sum`（递归 children，depth≤8、去重≤128 pid）、`sbx_proc_ppid`+`sbx_tree_scan`（/proc PPid 全表传递后代兜底，针对 Android 常无 children 文件）、`sbx_mem_register/sample/finish`、`sbx_mem_recompute_locked`、`sbx_mem_reject_spawn`、`sbx_mem_snapshot`、`sbx_mem_json`。
- **run_sh 集成**：入口若 `sbx_active() && sbx_mem_reject_spawn()` 则输出 `[sandbox] spawn rejected: total memory soft budget exceeded...` 并 `exit_code=126`（不 fork、不杀进程）；fork 后 register；poll 循环 `wait_ms=min(rem,100)` 约 100ms 采样并在读管道后再采样；结束前再采样，waitpid 后 finish。仅 `sbx_active()` 且 `SBXM` 存在时启采样；sandbox off 零开销/不采集。
- **软限与审计**：`total_mem_mb>0` 且 `total_rss_kb >= total_mem_mb*1024` → `spawns_exceeded++` + 审计 `kind=sandbox_memory reason=sandbox_memory_exceeded detail="tool=... total_rss_kb=... total_rss_mb=... limit_mb=... action=reject_new_spawn kills=0"`。
- **对外观测与文案**：`/sandbox` config 加 total_mem_mb，顶层 `memory` + counters 追加；`/metrics` 增 `sandbox_memory`；`memory_policy` 明确「记账+软限，非 cgroup/VM 硬限、非精确总量」；采样说明 `/proc/<pid>/smaps_rollup tree RSS sampled ~100ms via children-file + /proc PPid scan fallback`。

## 2. 验证
| 项目 | 结果 |
|---|---|
| 本机 x86 单测 | `test_v131_local.py` PASS=23 FAIL=0；ASAN+UBSAN 同套件 23/0 无报告；fuzz 334 用例 bad=0 alive=True SANITIZER_REPORTS=0 |
| 影子 8899 负例 | `shadow_role_l2_test_v131.py` PASS=50 FAIL=0；96MB 子进程 RSS 峰值 103200KB；并发持有 total_rss 103136KB (100MB)、active=1，第二 spawn 0.04s 内 `[exit=126]` 拒绝；spawns_exceeded=1；审计 `sandbox_memory_exceeded` 1 条；持有者完整 5.07s 未被杀；kills=0；回滚 0 后 normal；审计链 31/31 valid |
| 真机验收 | `device_accept_v131.py` PASS=10 FAIL=0；m1121 10/10 median 2.952s max 3.010s；watchd observe 1600ms kills=0；7 pinned maps；readyz 1322/417；S9 memory fields/policy/kills=0 |
| 生产 L2 端到端 | `probe_l2_prod_v131.py` PASS=9 FAIL=0；counters hits=2 observe=0 applied=2 denied=2 quarantined=1 unquarantined=1 kills=0；audit 10294/10294 valid broken_at=0 |
| 生产内存记账 | `probe_mem_prod_v131.py` PASS=8 FAIL=0；client spawn +1、samples +3、rss_peak_kb=118560；结束后 total_rss=0 active=0 spawns_exceeded=0 kills=0；audit 10295/10295 valid；total_mem_mb=0 只记账 |
| CPU 长窗 | watchd CPU 长窗 600.0s 实测 **0.592%**（max interval 0.667%，rss 5448–5576 KB，fds max 12，watch_samples_delta 372；≤0.9% 不回退） |
| 门禁 quick | 0/5 FAIL 全绿（报告 20261220-194959；SEG1 21/21；SEG2 防空转 790 PASS/0 FAIL、固定 1032/1032、变体 100/100；SEG3 自测 130/130 + stress 6/6 + invariant 35/35 + e2e 21/21；SEG4 插件 1316 在位 0 FAIL；SEG4D 128/128；SEG4E SECFAIL 0；SEG5 100/100；收尾存活）；门禁前归档 watch_audit.jsonl（外部轮转，未删审计链；logs 11MB） |
| 部署 | `DEPLOY_OK`；备份 `lemoncore.bak.261220_pre_v131f` 等；supervisor 自动拉起；`protect_self=Y`；版本 1.31.0；`/readyz` ready=true；旧版本 1.30.0 可回滚 |

## 3. 构建、取舍与遗留
- 源码 `LemonCore_v131.c` md5 `81f11b06417491b2e77922b7ff9c45fb`（618865 B，0600）；aarch64 静态二进制 md5 `6318dc5d95b1f1319fb4b7994b288b92`（941728 B，build `Dec 20 2026 19:42:41`，NDK r28c `-O2 -static -s`）。
- 取舍：采样为 ~100ms 轮询；仅覆盖同一次 spawn 的进程树，逃逸重挂后代不计；非 cgroup/VM 硬限、非精确总量；`strict` 低权限 uid 读 `/proc/<pid>` 可能受限（仅 standard root 角色实测）；软上限只拒新 spawn，不杀已有进程；生产默认 `total_mem_mb=0` 只记账，可管理面按需开启（如 `kernel/sandbox set total_mem_mb=1024`）。
- 遗留：无内核态强制（L3 NO-GO 不变）；24h soak deadline `1797792840`（2026-12-21 02:54 CST）未到点，不宣称完成。
- 红线不变：不碰 boot/AVB/dm-verity/SELinux/lemonbpf loader/内核模块/pinned maps；kills=0；纯 C 单文件。
