# LemonCore v1.28.0 升级报告（2026-12-20）

v1.28.0 聚焦 **只读审计闭环 + 角色化沙箱 + L2 enforce 端到端**。红线：不碰 boot/AVB/dm-verity/SELinux/lemonbpf loader/内核模块/pinned maps；不自动杀进程（kills=0）；纯 C 单文件、不引外部依赖；不夸大。

## 一、只读审计与处置（audit_v127.md，482 行）
- 源码审计对象 v1.22–v1.27，最终统计 **P0=0，P1=3，P2=10，P3=15（共 28 条）**；全部条目附文件/函数/行号、触发条件、影响、修复建议与回归用例。
- **P1（3/3 修复）**：
  - A-1 `kernel/batch` 现在与 `tools/call` 统一授权口径：逐项匿名/吊销/过期拒绝、L2 前置闸门、client/readonly 只读白名单、`l1_pre_tool_gate`；拒绝按单条 `ok=false` 记账，不整批失败。
  - C-1 strict 沙箱 rlimit/uid/seccomp 任一失败改 `sbx_harden_fail()`：stderr `[sandbox] strict hardening failed: ...; refusing to exec` + `hardening_failed++` + `_exit(127)` 不 exec；standard 保留告警计数。非 root strict UID=65534 探针实测 exit=127、`uid_fail=1 hardening_failed=1`。
  - D-1 `lc_safe_save` 增加每路径 `.lock` flock、`.bak`、唯一 `tmp.<pid>`+fsync+rename+目录 fsync；rename 被 guard 拒绝时回退锁内直写 + 精确回读，失败恢复旧内容并返回 -1；`l2exec_save`/`sbx_save`/quota/token_ttl 检查失败并回滚内存/报错。
- **P2（10/10 处置：9 修+1 部分修）**：A-2 `!L1S` fail-closed；A-3 调整 L2 优先于白名单并新增 `l2exec_whitelist_denied` 计数器（消除 hits 恒 0 观测盲区）；B-1 env/legacy token 补 revoke 校验；B-2 部分修（revoke 追加 flock+fsync+0600，缓存/compaction 保留 v1.29）；C-2 drop ambient/bounding caps；C-3 mount ns 后 MS_REC|MS_PRIVATE（无 pivot_root，文档边界）；C-4 mmap cap 文档边界（非总 RSS）；C-5 `/sandbox set` 范围校验；C-6 env 仅无 conf 生效文档化；C-7 upstream/builtin 不在沙箱边界文档化；D-2 每路径 `.lock`+唯一 tmp；D-3 备份+回读校验+恢复；D-5 quota_rules/token_ttl 改 `lc_safe_save`。
- **P3（15/15 处置：5 修+2 文档+8 保留 v1.29）**：修复 A-4 原子计数、B-3/D-4 落盘/目录 fsync 等；保留项（L2 counters 持久化、ATCB trim O(n²)、retained_cap 终态审计、retained 口径、watchdog PID 复用、guard 退避、soak 轮转/参数化）均写明理由、版本归属与回归/证据。
- 最终评审注记见 `audit_v127.md` 附录 C/D（含最终 standard 预设与复验）。

## 二、角色化沙箱与 L2 enforce 端到端
- **角色策略**：`role_policy` 新增/保留 `admin=base`、`client_mode`、`readonly_mode`、`tool_overrides`；`tool_overrides` 支持 `class:readonly:off` 等按工具组覆盖；`/sandbox` 显示角色策略与 counters；`kernel/sandbox set` 支持改角色模式/覆盖并持久化 `sandbox.conf`。
- **预设与真机兼容性**（最终口径）：
  - standard：`cpu=10s, as=16384MB, data=4096MB, mmap_mb=0, nproc=0(继承), nofile=0(继承), fsize=64MB, seccomp=0, uid=-1, ns=0`。
  - strict：`cpu=2s, as=16384MB, data=64MB, mmap=128MB, nproc=16, nofile=64, fsize=16MB, seccomp=3, uid=65534, ns=1`（opt-in；系统 app_process 在 strict 下受限）。
  - 调优实测：root shell `ulimit -n 256` 复现 `CANNOT LINK EXECUTABLE "app_process": library "libstatssocket.so" not found`；`ulimit -d 524288` 直接 Terminated/SIGABRT；`mmap_mb=512` 的 seccomp mmap 过滤器令 app_process Aborted；改为 nofile/nproc 继承 + data=4096 + standard 关闭 mmap cap 后，生产 client 调 `shadow_status` 返回 `[exit=3] {"ok":false,"err":"daemon_down"}`（0.44s，与 admin 一致），不再 exit=1/134。
- **影子 8899 35/35**（`start_shadow_v128.sh` + `shadow_role_l2_test_v128.py`，输出记录 `shadow_run3.out`）：
  - 版本 1.28.0；base off，client_mode=standard，readonly_mode=standard；client `rlim` 实测 `cpu=10 as_mb=16384 data_mb=4096` 且 nproc/nofile 继承、Seccomp:0；strict override 实测 `cpu=2 as_mb=16384 data_mb=64 nproc=16 nofile=64 fsize_mb=16`；standard 5GB touched malloc 被 DATA cap 拦、32MB touched 正常。
  - 负例：client 只读白名单拒绝（`denied` reason），匿名调用拒绝；L2 enforce 前置真实命中：`hits=4 observe=1 applied=3 denied=3 quarantined=1 whitelist_denied=1 kills=0`；审计链 `206/206 valid broken_at=0`，含 `policy_deny`/`policy_quarantine_session`/`quarantine_session`/`l2_policy_observe` 原因链；RB1 回滚 client/readonly off，RB2 回滚后 client 调用正常。
  - 结束后按 shadow.pid 精确清理，`NO_8899_LISTEN`；全套 35/35 PASS。
- **生产小步启用与回滚**：`/data/adb/lemon_core/sandbox.conf` 0600：base `mode=0 cpu10 as1024 data512 mmap128 nproc64 nofile256 fsize64 seccomp0 uid-1 ns0` + `client_mode=1 readonly_mode=1 tool_overrides=`（admin 保持 base off）。回滚：`kernel/sandbox set client_mode=off readonly_mode=off`（影子 RB1/RB2 已验证）或恢复备份 `sandbox.conf.bak_261220_pre_v128f`；配置备份同存。
- **L2 两层职责**：工具调用与 batch 均先过 L2 enforce，再只读白名单；白名单拒绝单独记 `l2exec_whitelist_denied`，L2 命中不会因白名单先拒而不可见；生产 `l2_exec.conf` 保持 md5 `e83994c616f7f3cee578153a4fe8ed18`（enforce=1，`opencap_sensitive` deny、`cap_deny` quarantine_session）。

## 三、本地测试与构建
- 源码 `LemonCore_v128.c` md5 `dea88166f73bd8cf1c46f65b6449ad29`（604547 B）；aarch64 NDK r28 `-O2 -static -s` 二进制 md5 `10b2e9ad09332faca6ac0468d849172e`（888640 B，build `Dec 20 2026 16:53:18`），prod 与 aarch64 同字节。
- x86 最新构建：`test_v128_sandbox.py` 13/13、`test_v128_l1.py` 59/59、`test_v128_new.py` 58/58、`test_v128_v122.py` 33/33、`test_v128_v124new.py` 33/33、`test_v128_watch.py --bin` 22/22、`test_v128_regress.py --new` 179 PASS/3 FAIL（仅 A27 旧版逐字节/版本号预期差异）。
- 审计修复专项（会话内 /tmp 测试已随系统清理，结果记录）：`test_role_l2_quick.py` 25/25、`test_auditfix_quick.py` 40/40（含 batch A-1 X1–X4、L2 优先于白名单、token revoke/unrevoke、D5–D7 `.bak/.lock`）。
- ASAN+UBSAN（`lemoncore_v128_asan` 由最终源码编译）：sandbox 13/13、L1 59/59、NEW 58/58、V122 33/33、V124NEW 33/33、REGRESS 179/3（A27 预期差异）均通过，grep 测试日志 sanitizer 报告 0；fuzz `test_v1160_fuzz.py --bin ..._asan --asan` → `FUZZ cases=334 bad=0 alive=True`、`SANITIZER_REPORTS=0`。
- conformance：`./node_modules/.bin/conformance server --url http://127.0.0.1:19628 --requirements 2026-07-28 -o results_v128_final` → `Total: 109 passed, 59 failed`（隔离最小实例缺少资源/提示/图片等夹具工具；v1.26 profile 为 148/31，均如实不宣称全绿；结果目录 `conf_v116/results_v128_final/`）。

## 四、生产 8788 部署与验收
- `deploy_v1280.sh`：`DEPLOY_OK`；双备份 `/data/adb/lemon_core/lemoncore.bak.261220_pre_v128f`、`backup_bin_history/261220_pre_v128f/lemoncore.bak`、`LemonCore.c.bak_261220_pre_v128f`，配置备份 `l2_exec.conf.bak_261220_pre_v128f`/`sandbox.conf.bak_261220_pre_v128f`；生产二进制 md5 `10b2e9ad09332faca6ac0468d849172e`、源码 md5 `dea88166f73bd8cf1c46f65b6449ad29` 0600、`protect_self=Y`。
- 版本与核心接口：`/version`=1.28.0 build `Dec 20 2026 16:53:18`；`/readyz` ready 1322/417；`/audit/verify` ok valid verified 5288+ broken_at=0；`/capabilities` 匿名 401；`/watch` observe interval1600 kills0 audit errors0；`/l2/enforce` enforce 2 rules；`/sandbox` enabled=false mode=off, role_policy admin=base/client/readonly=standard, counters spawns=629 prepared=629 rlimit_fail=0 uid_fail=0 ns_fail=0 seccomp_fail=0 hardening_failed=0；`/quota/panel` HTTP200 ok；`/tokens` admin/ops 0600。
- `device_accept_v128.py` **PASS=10 FAIL=0**：S1 version 1.28.0；S2 readyz 1322/417；S3 watch observe interval1600 kills0；S4 7 pinned maps；S6 m1121 召回 10/10、latencies `[1.714,2.965,2.995,2.943,2.972,2.991,2.94,3.005,2.93,2.963]`、median **2.964s**（v1.27 基线 2.965s，不回退）max 3.005s；S7 event seq delta=10；S8 L2 enforce 2 rules；S9 sandbox off+mmap_mb128+memory_policy。
- 生产 client 实测：用 `ops` client token 调 `shadow_status` 返回 `[exit=3] {"ok":false,"err":"daemon_down"}` HTTP 200 0.44s；无 link error，证明 standard 生效（admin 同为 daemon_down）。

## 五、watchd CPU 长窗
- 生产 8788 watch observer pid 由最新部署确定，`cpu_long_v128.py` 600s/60s 采样，结果：`overall **0.573%**（≤0.9%），各分钟区间 **0.483%–0.717%**（avg 0.573%，max 0.717%，目标 ≤1.0%），RSS 3976KB 恒定，fds 12，scan_ms_avg 10.22–10.78ms（首 10.78，末 10.29），watch_samples_delta 373；observer pid 25632，600.0s / 10 个 60s 子样本；对照 v1.27 基线 overall 0.767%、区间 0.583–0.933%、RSS 5644KB、scan_ms_avg 13.03–14.73ms，CPU 与内存均不回退且更低`。

## 六、门禁
- 门禁前轮转日志（`start_gateq_v124.sh` 备份并截断 watch_audit，logs 约 10MB <20MB）。
- quick：`/data/小柠檬资源/小柠檬bug检测/扫描记录/20261220-165615-内核门禁.txt`，GATE_RC=0，FAIL段：无，全链通过（0/5 段 FAIL）；SEG4C `pass:30 fail:0`、SEG4D `PASS:128 FAIL:0`、SEG4E `SECFAIL:0`、SEG5 lb_fuzz 100/100 25.3s、收尾存活。
- full：`20261220-165939-内核门禁.txt`，rc=0，FAIL段：无，全链通过（0/5 段 FAIL）；SEG4B `issues:0`、SEG4C 30/0、SEG4D 128/0、SEG4E SECFAIL 0、SEG5 700/700 165.5s、收尾存活。
- 修复过程中发现并解决：SEG4B `kb_audit` 对新 `sbx_load` 的 while 报 `unbounded_while`（#249），增加 256 行解析上限后 `issues=0`；SEG4D `shadow_status` 失败由 nofile=256 导致，按上述标准预设调优后 PASS:128 FAIL:0。

## 七、24h soak 快照（未到 deadline，如实不宣称完成）
- deadline `1797792840`（2026-12-21 02:54 CST）在本报告写入时尚未到点；截至 2026-12-20 17:07:52 共 841 行、bad=0：
  - v1.20.0 43 条（02:38:06–03:37:07）rss_avg 6461.2/max7640 fds5 audit0 kills0 evictions0 watch_delta2337
  - v1.21.0 18 条（03:38:07–03:55:07）rss7704 fds5 audit0 kills0 evictions0 watch_delta669
  - v1.22.0 308 条（03:56:07–09:03:14）rss7892 fds5 audit0 kills0 evictions_max7676 watch_delta12094
  - v1.23.0 118 条（09:04:14–11:14:02）rss7928 fds5 audit0 kills0 evictions_max8390 watch_delta5131
  - v1.24.0 80 条（11:14:51–12:31:03）rss_avg6526.6/max7856 fds5 audit0 kills0 evictions_max2738 watch_delta538
  - v1.25.0 96 条（12:32:03–14:07:03）rss7500 fds5 audit0 kills0 evictions_max10448 watch_delta3522
  - v1.26.0 82 条（14:08:03–15:31:52）rss_avg5409.3/max7716 fds5 audit0 kills0 evictions_max127026 watch_delta2963
  - v1.27.0 58 条（15:32:52–16:29:52）rss7544 fds5 audit0 kills0 evictions_max0 watch_delta2119
  - v1.28.0 38 条（16:30:52–17:07:52）rss_avg6016.4/max7720 fds5 audit0 kills0 evictions_max0 watch_delta475
- 历史 >90s 缺口：02:59:06→03:17:07 1080.7s、09:16:14→09:32:49 994.5s、14:10:03→14:14:37 273.3s；最终分段统计待 deadline 后由 `soak_stats.py` 生成。

## 八、剩余项/边界
- 24h soak 未到 deadline，不宣称完成；到点需重跑 `soak_stats.py`（设备 `/data/小柠檬资源/_tmp_lc/v128/soak_stats.py`）并决定是否启动 72h soak（不建议在未验完 24h 前自动启动）。
- standard 标准档为兼容三星/ART 调优，mmap cap 仅 strict 启用；strict 为 opt-in，app_process 等系统工具可能在 strict 下受限，文档已注明。
- conformance 109/59 为隔离最小实例口径，资源/提示/图片夹具不全，不宣称全绿。
- B-2 缓存/compaction 与 P3 8 项明确排期 v1.29，不在 v1.28 扩大风险面。
