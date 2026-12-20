# LemonCore v1.27.0

LemonCore 是运行在 Android 上的单文件 C 内核观测/受控执行服务（8788）。v1.27.0 **不铺新功能**，专注修复 v1.26 暴露的问题并做性能/稳定性优化：**m1121 延迟达标**、**watchd CPU 长窗稳定**、**沙箱 mmap 内存上限加固**、**守卫感知持久化**、**soak 守护加固**。

附件：`LemonCore_v127.c` 源码（md5 `7cf052ce2f40f4803e818dc2bc126897`，585814 B）、`lemoncore_v127_aarch64`/`lemoncore_v127_prod`（同一生产字节，md5 `e617b3adf8d7e4f898dc2cb4684bdcc4`，878464 B）、`lemon_full_v261220_public_v127.zip`、`MD5SUMS.txt`、本说明、`RELEASE_NOTES.md`、`UPGRADE_REPORT.md`。

核心结果与边界：
- **m1121（真机 8788，10 轮）**：召回 **10/10**，中位 **2.965s**（v1.26 为 4.582–4.607s，目标 ≤4.5s、余量 ≤4.4s），最大 3.040s；10 次明细见升级报告。靠年轻/新进程更早判定（首个高 CPU 采样后第二 tick 发出），interval 仍 1600ms、stride 仍 128。
- **watchd CPU（生产 8788，pid 3369，600.0s）**：overall **0.767%**（≤0.9%），各分钟 0.583%–0.933%（目标 ≤1.0%）；RSS 5644KB，fds 12，scan_ms_avg 13.03–14.73（首 13.03，末 13.48）ms。分钟样本分布与优化前对照见升级报告。
- **沙箱内存上限**：`SbxCfg` 新增 `mmap_mb`（默认 off/standard 128、strict 128MB），`sbx_install_seccomp` 对 `mmap`/`mprotect` 的 length 做 64 位比较，超 `mmap_mb` 且 `prot!=PROT_NONE` 返回 `ENOMEM`；允许 PROT_NONE 大预留以保留 bionic_tls/CFI shadow 启动。`/sandbox` 新增 `memory_policy` 字段，明确写明该上限**不是精确总 RSS 上限**（多次小 mmap 可绕过、PROT_NONE 预留放行，仅约束单次 mmap/mprotect length）。影子 8899 strict **21/0**：`dd bs=1G` malloc 失败；新探针 `sbx_probe_v127 mem 1024`（触碰内存）被拦截 `Scudo ERROR: internal map failure (Out of memory)` exit=134；32MB touched 分配正常；关闭沙箱后 1GB touched 分配成功（对照）。
- **守卫感知持久化**：`l2exec_save` 与 `sbx_save` 改用 `lc_safe_save`：先 tmp+fsync+rename，rename/chmod 失败（`lemon_guard_v6 protect_self=Y` 对 `/data/adb/lemon_core` 顶层 rename 返回 EPERM）则回退锁内直接写（`flock`、`ftruncate(0)`、write、`fsync`、`pread` 回读 memcmp 校验、0600）。真机 protect_self=Y 下影子 8899 实测 **6/0**：API set 新增 `v127_guard_probe` → 磁盘落盘；API 修改规则 → 磁盘同步；停影子并重启 → 3 条规则与 enforce=1 保留；测试后生产 `l2_exec.conf` 已恢复原样。
- **ATCB evictions**：v1.26 生产 `/watch` 显示 active≈1053 + retained≈995 占满 2048 槽（exited 保留 300s），新 PID 走容量驱逐并写大量审计，导致14:36:37 累计 37331，部署前 15:31:52 soak 已达 127026。v1.27 在 `w_scan_once` 前按 `exited_ms` 最旧裁剪 retained 至 256 槽（`retained_cap`，`reaped_total++`），释放空槽；部署后实测见升级报告。
- **soak 守护**：09:16 空档根因是旧 guard shell 本身被外部 SIGTERM 终止（`soak.err` 只有 `Terminated`，无 collector 退出行）。新 `soak_guard_v127.sh` 忽略 TERM/HUP/INT/PIPE；新增 `soak_watchdog_v127.sh` 每 20s 检查 guard pid，死了就 `setsid` 拉起。实测精确 kill collector 后 guard 记录 `rc=137` 并在 5s 后拉起新 collector；kill 旧 guard 后 watchdog 约 20s 内拉起新 guard。空读保护实测（port 1 临时输出）3s 内未写任何坏行。soak 将继续跑到 deadline `1797792840`（2026-12-21 02:54 CST）；本报告为截至 2026-12-20 15:51:52 的快照，不宣称 24h 完成，历史空档与本次测试空档均已如实记录。
- **源码权限**：生产 `/data/adb/lemon_core/LemonCore.c` 已改为 0600（守卫 N→chmod→Y 流程）。
- **conformance 31 FAILURE 归类**：5 项 custom-header `NotTestable`（套件夹具不可测）+1 项 JSON Schema 2020-12 未支持 +25 项未评分 Tasks 扩展场景（v1.26 CLI 口径 `148 passed, 31 failed`；13 个未评分扩展场景 11 failing）。如实保留，不宣称全绿；清单见升级报告。
- **红线**：不碰 boot/AVB/dm-verity/SELinux/lemonbpf loader/内核模块/pinned maps；不自动杀进程（kills=0）；纯 C 单文件，无外部依赖；不夸大。
