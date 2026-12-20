# LemonCore v1.27.0 发布说明（2026-12-20）

v1.27.0 为 **优化/稳定性版本**（不铺新功能），红线不变：不碰 boot/AVB/dm-verity/SELinux/lemonbpf loader/内核模块/pinned maps；不自动杀进程（kills=0）；纯 C 单文件、无外部依赖；不夸大。

## 优化与修复
- **m1121 延迟**：新进程/年轻进程（`first_gen>1 && gen-first_gen<8`）若一次高 CPU 采样 `last_dt_ms>=1200` 即按持续处理（`cpu_streak+=2`），第二 tick 发 `idle_cpu_process` 事件；老进程阈值仍 2500ms。interval 1600ms/stride 128 不变。生产 8788 10/10 召回，中位 2.965s（v1.26 4.582–4.607s），最大 3.040s。
- **watchd CPU 稳定性**：通过 retained cap 减少容量驱逐与审计写入；600.0s 长窗 overall 0.767%（目标 ≤0.9%）、分钟区间 0.583–0.933%（目标 ≤1.0%）、RSS 5644KB、fds 12、scan_ms_avg 13.03–14.73（首 13.03，末 13.48）ms；样本分布见报告。
- **沙箱内存上限**：新增 `mmap_mb` 配置与 seccomp mmap/mprotect length 上限（64 位比较；`SECCOMP_RET_ERRNO|ENOMEM`），放行 PROT_NONE 大预留以兼容 bionic/scudo；`/sandbox` 输出 `memory_policy`。影子 8899 strict 21/0：dd 1G malloc 失败；`sbx_probe_v127 mem 1024` 触碰内存被拦 `Scudo ERROR: internal map failure` exit=134；32MB touched OK；off 对照 1GB touched OK。**边界**：仅单次 mmap/mprotect length 上限，非精确总 RSS 上限（多次小 mmap 可绕过）。
- **守卫感知持久化**：`lc_safe_save`（tmp+fsync+0600+rename 失败回退 flock 锁内直接写+fsync+回读 memcmp 校验）用于 `l2exec_save`/`sbx_save`；真机 `protect_self=Y` 影子 8899 下 6/0：API set/改规则→落盘→重启影子规则仍在。
- **ATCB evictions**：根因 active≈1053+retained≈995 占满 2048 槽触发容量驱逐；新增 retained cap 256，`/watch` 实测见报告。
- **soak 守护**：09:16 空档为旧 guard shell 被外部 SIGTERM 终止；新增 `soak_guard_v127.sh`（trap 忽略 TERM/HUP/INT/PIPE）+ `soak_watchdog_v127.sh`（20s 巡检拉起），实测 collector/guard 被杀后自动恢复；空读保护实测无坏行；soak 继续到 2026-12-21 02:54 CST（报告为截至 2026-12-20 15:51:52 快照，不宣称 24h 完成）。
- **源码权限**：生产 `/data/adb/lemon_core/LemonCore.c` 0600。
- **conformance 31 FAILURE 归类**：5 custom-header NotTestable + 1 JSON Schema 2020-12 未支持 + 25 未评分 Tasks 扩展；见报告清单，不宣称全绿。

## 验证摘要
- 本地（x86 v1.27.0）：sandbox 13/13、L1 59/59、V124NEW 33/33、NEW 58/58、WATCH 22/22、REGRESS 168/168、V122 33/33；ASAN+UBSAN 同套通过、sanitizer 报告 0；fuzz 334 cases bad=0 / SANITIZER_REPORTS=0。
- 影子 8899：sandbox strict 21/0；守卫持久化 6/0；测试后精确按 pid 清理，确认无监听/无残留；生产配置已恢复原 md5。
- 生产 8788：部署 v1.27.0，二进制 md5 `e617b3adf8d7e4f898dc2cb4684bdcc4`（878464 B，build `Dec 20 2026 15:23:54`），源码 md5 `7cf052ce2f40f4803e818dc2bc126897`（585814 B，0600）；`/readyz` 1322/417；`/l2/enforce` enforce 2 规则；`/sandbox` off + mmap_mb 128 + memory_policy；`device_accept_v127.py` 10/0；`/watch` observe interval1600 kills0。
- 门禁：quick `20261220-154454-内核门禁.txt` RC=0；full `20261220-154714-内核门禁.txt` 结论通过（0/5 段 FAIL、SEG5 700/700 130.0s、收尾存活）（先轮转 watch_audit，logs <20MB）。
- 24h soak：截至 2026-12-20 15:51:52 快照（详见报告）；deadline `1797792840` 未到点。
