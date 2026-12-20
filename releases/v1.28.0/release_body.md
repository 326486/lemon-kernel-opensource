# LemonCore v1.28.0 发布说明（2026-12-20）

v1.28.0 为**审计闭环 + 角色化沙箱 + L2 enforce 端到端**版本，红线不变：不碰 boot/AVB/dm-verity/SELinux/lemonbpf loader/内核模块/pinned maps；不自动杀进程（kills=0）；纯 C 单文件、无外部依赖；不夸大。

## 变更与修复
- **只读审计 v1.22–v1.27（audit_v127.md 482 行）**：P0=0；P1 3/3 修复（A-1 batch 授权口径、C-1 strict 硬化 fail-closed、D-1 safe_save 回滚+校验）；P2 10 项全部处置（9 修 + B-2 部分修保留缓存/compaction v1.29）；P3 15 项：5 修 + 2 文档化 + 8 保留至 v1.29（均附理由/版本/回归）。
- **角色化沙箱**：`role_policy` admin/base、client/readonly standard、`tool_overrides`；生产小步启用 client/readonly standard，admin base off，支持一键回滚。真机调优：standard=`cpu10/as16384/data4096/mmap0/nproc0继承/nofile0继承/fsize64/seccomp0/uid-1/ns0`，strict 保留 `cpu2/as16384/data64/mmap128/nproc16/nofile64/fsize16/seccomp3/uid65534/ns1`；原因：Android app_process 在 nofile=256 报 CANNOT LINK、DATA≤2GB SIGABRT、mmap seccomp 下 Aborted；standard 仍保留 CPU/AS/DATA/FSIZE 上限，strict 完整收紧。
- **L2 enforce 端到端**：tools/call 与 kernel/batch 统一走 L2 前置再白名单，新增 `l2exec_whitelist_denied` 区分两层拒绝；影子 8899 35/35，真实命中 `hits=4 observe=1 applied=3 denied=3 quarantined=1 whitelist_denied=1 kills=0`，审计 206/206 valid，含 policy_deny/policy_quarantine_session/quarantine_session/l2_policy_observe。
- **持久化**：`lc_safe_save` 每路径 flock+`.bak`+唯一 tmp+fsync+rename+目录 fsync，失败回退锁内直写+回读校验+恢复旧内容；l2exec/sbx/quota/token_ttl 均检查返回并回滚；env/legacy token 补 revoke 校验。

## 验证摘要
- 本地：sandbox 13/13、L1 59/59、NEW 58/58、V122 33/33、V124NEW 33/33、WATCH 22/22、REGRESS 179/3（A27 旧版预期差异）；ASAN+UBSAN 同套通过、fuzz 334 bad=0 `SANITIZER_REPORTS=0`；conformance 最新隔离实例 109 passed/59 failed（最小实例夹具缺失，不宣称全绿）。
- 影子 8899：35/35 PASS、`NO_8899_LISTEN`；严格 tester 验证角色覆盖、白名单负例、L2 deny/quarantine、回滚；生产配置已恢复/保留备份。
- 生产 8788：1.28.0 build `Dec 20 2026 16:53:18`；二进制 md5 `10b2e9ad09332faca6ac0468d849172e`、源码 md5 `dea88166f73bd8cf1c46f65b6449ad29`（0600）；`device_accept_v128.py` 10/10；m1121 10/10 中位 **2.964s**（v1.27 2.965s，不回退），max 3.005s；`/sandbox` base off + client/readonly standard + 0 hardening failures；production client `shadow_status` = `[exit=3] daemon_down`。
- 门禁：quick `20261220-165615-内核门禁.txt` 通过（0/5 FAIL）；full `20261220-165939-内核门禁.txt` 通过（0/5 FAIL，SEG5 700/700 165.5s，SEG4B 0、SEG4D 128/0、收尾存活）；先轮转日志 <20MB。
- watchd CPU 600s 长窗：`overall **0.573%**（≤0.9%），各分钟区间 **0.483%–0.717%**（avg 0.573%，max 0.717%，目标 ≤1.0%），RSS 3976KB 恒定，fds 12，scan_ms_avg 10.22–10.78ms（首 10.78，末 10.29），watch_samples_delta 373；observer pid 25632，600.0s / 10 个 60s 子样本；对照 v1.27 基线 overall 0.767%、区间 0.583–0.933%、RSS 5644KB、scan_ms_avg 13.03–14.73ms，CPU 与内存均不回退且更低`。
- 24h soak：截至 2026-12-20 17:07:52 快照 841 行 bad=0（v1.28 段 38 行，audit_errors=0 kills=0 evictions=0）；deadline `1797792840` 未到点，不宣称 24h 完成。
