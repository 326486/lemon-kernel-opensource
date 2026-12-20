# 小柠檬内核 LemonCore（开源发布）

**最新发布：LemonCore v1.27.0**（2026-12-20）— 不铺新功能的优化/稳定性版本：m1121 延迟中位 2.965s（v1.26 4.582–4.607s，10/10 召回）、watchd 600s 长窗 CPU 0.767%（分钟 0.583–0.933%）、沙箱 mmap/mprotect 单次 length 上限（strict 21/0，如实标注非精确 RSS 上限）、守卫感知持久化（protect_self=Y 影子 6/0 重启保留规则）、ATCB retained cap 256（evictions 增量 0）、soak 双层守护（guard+watchdog）。

## 核心事实（v1.27.0）
- 生产二进制 md5 `e617b3adf8d7e4f898dc2cb4684bdcc4`（878464 B，aarch64 静态，build `Dec 20 2026 15:23:54`），源码 md5 `7cf052ce2f40f4803e818dc2bc126897`（585814 B，纯 C 单文件，生产权限 0600）。
- Release：https://github.com/326486/lemon-kernel-opensource/releases/tag/v1.27.0
- 发布目录：`releases/v1.27.0/`
- m1121：真机 8788 10 次 `[2.306, 2.987, 2.922, 2.970, 3.040, 2.929, 2.954, 2.959, 2.974, 2.981]`，median **2.965s**，max 3.040s，召回 **10/10**。
- watchd CPU：生产 pid 3369，600.0s / 10 个 60s 间隔，ticks 460，overall **0.767%**（≤0.9%），分钟 **0.583–0.933%**（≤1.0%），RSS 5644KB 恒定，fds 12，scan_ms_avg 13.03–14.73ms（首 13.03/末 13.48）；对照 v1.26：600.1s/537 ticks/0.895%/max 0.983%/RSS 5272/fds12/scan_ms_avg 19.32ms。
- 沙箱：新增 `mmap_mb`（默认 128）与 seccomp 对 `mmap`/`mprotect` length 的 64 位比较，超限且非 PROT_NONE 返回 `ENOMEM`；放行 PROT_NONE 大预留以兼容 bionic_tls/CFI shadow；`/sandbox` 新增 `memory_policy` 明确「RLIMIT_DATA + seccomp mmap/mprotect length cap (PROT_NONE large reservations allowed); not an exact total-RSS cap」。影子 8899 strict **21/0**：dd 1G malloc 失败；`sbx_probe_v127 mem 1024` 触碰内存被拦 `Scudo ERROR: internal map failure` exit=134；32MB touched OK；off 对照 1GB touched OK；测试后按 pid 清理无 8899 监听。
- 守卫感知持久化：`lc_safe_save`（tmp+fsync+0600+rename 失败回退 flock 锁内直接写+fsync+回读 memcmp 校验）用于 `l2exec_save`/`sbx_save`；真机 protect_self=Y 影子 6/0（API set 新增/修改规则→落盘→重启影子规则保留）；测试后生产 `l2_exec.conf` 已恢复原 md5 `e83994c616f7f3cee578153a4fe8ed18`。
- 生产 8788：`/readyz` 1322/417；`/audit/verify` ok valid verified 2893 records 2893 broken_at 0；`/capabilities` 匿名 401；`/watch` observe interval1600 kills0；`/l2/enforce` enforce 2 条保守规则；`/sandbox` off + mmap_mb 128 + memory_policy；`/quota/panel` 200 ok；`/tokens` 0600。
- ATCB evictions：v1.26 根因 active≈1053+retained≈995 占满 2048 槽触发容量驱逐（14:36 累计 37331，部署前 15:31:52 达 127026）；retained cap 256 后部署实测 `atcb_retained=260、atcb_evictions_total=0`，v1.27 soak 段 `evictions_max=0`。
- 测试：本地 sandbox 13/13、L1 59/59、V124NEW 33/33、NEW 58/58、WATCH 22/22、REGRESS 168/168、V122 33/33；ASAN+UBSAN 同套通过；fuzz 334 bad=0/SANITIZER_REPORTS=0；conformance `--requirements 2026-07-28` 148 passed/31 failed（5 custom-header NotTestable + 1 JSON Schema 2020-12 + 25 未评分 Tasks 扩展；如实不宣称全绿）。
- 门禁：quick `20261220-154454-内核门禁.txt` 通过（0/5 FAIL、lb_fuzz 100/100）；full `20261220-154714-内核门禁.txt` 通过（0/5 FAIL、700/700 130.0s）；门禁前轮转 watch_audit，门禁后 logs 3.4MB <20MB。
- soak：旧 guard 09:16 空档为 guard shell 被外部 SIGTERM；新增 guard127（忽略 TERM/HUP/INT/PIPE）+ watchdog（20s 巡检拉起），实测 collector/guard 被杀后自动恢复、空读保护无坏行。截至 15:51:52 共 765 条（v1.20 43 / v1.21 18 / v1.22 308 / v1.23 118 / v1.24 80 / v1.25 96 / v1.26 82 / v1.27 20），bad=0、audit_errors 0、kills 0；deadline 2026-12-21 02:54 CST 未到点，不宣称 24h 完成；缺口如实记录（02:59→03:17 1080.7s、09:16→09:32 994.5s、14:10→14:14 273.3s、本次测试 15:29:37→15:30:52 75s）。
- 红线：不碰 boot/AVB/dm-verity/SELinux/lemonbpf loader/内核模块/pinned maps；kills=0；纯 C 单文件。

## 版本历史
- v1.26.0：工具子进程内核原语沙箱（默认 off、影子 strict 16/16）、生产保守 L2 enforce 试点、watchd 0.895%、开机自启实测。
- v1.25.0：L2 策略执行闭环（observe-only 默认，显式 enforce deny/throttle/revoke/quarantine_session）。
- v1.24.0：token 生命周期、只读白名单 441/1322、watchd CPU 0.892%（v1.24 长窗）、soak 守护。
- v1.23.0：ATCB PID 复用修正、持久化 l2_policy/quota_rules/token_revoked。
- v1.22.0：L2-mini 事件策略 observe-only、配额。
- v1.21.0：token 文件、角色、supervisor、软件配额并发闸门。
