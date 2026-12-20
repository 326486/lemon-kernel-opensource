# LemonCore v1.26.0 升级报告（2026-12-20）

## 变更
1. **工具子进程内核原语沙箱（A 路线强制力）**：沙箱在 `run_sh` fork 后、exec 前对 exec/shell 类工具子进程生效，不影响 lemoncore 父进程；默认 `mode=off`，既有默认路径回归全过。
   - 配置：`SbxCfg{mode,cpu_s,as_mb,data_mb,nproc,nofile,fsize_mb,seccomp,uid,ns}`；`off` / `standard`（cpu10/as16384/data512/nproc64/nofile256/fsize64/seccomp off/uid -1/ns0）/ `strict`（cpu2/as16384/data64/nproc16/nofile64/fsize16/seccomp all/uid65534/ns1）。
   - 持久化 `state/sandbox.conf`（0600 原子 tmp+rename）；可用环境变量 `LEMON_SBX_MODE=off|standard|strict`、`LEMON_SBX_CPU/AS_MB/DATA_MB/NPROC/NOFILE/FSIZE_MB/SECCOMP(off|net|danger|all)/UID/NS`；配置读取逻辑为 conf 文件存在时优先（保证 API 持久化配置跨 fork 请求生效）。
   - 施加顺序：可选 `unshare(CLONE_NEWNS)`（成功/失败计数并可降级）；`setrlimit(RLIMIT_CPU/AS/DATA/NPROC/NOFILE/FSIZE)`；`setgroups(0,NULL)+setgid+setuid` 降权（strict 为 nobody 65534）；seccomp-bpf：`prctl(PR_SET_NO_NEW_PRIVS)` + `prctl(PR_SET_SECCOMP,SECCOMP_MODE_FILTER)`，BPF 按 syscall nr 逐条 JEQ → `SECCOMP_RET_ERRNO|EPERM`，默认 allow；profile `net`/`danger`/`all` 可配置；任一步失败只计数并降级继续 exec，不阻断父进程。
   - 观测：`GET /sandbox` 返回 enabled/mode/config/kills=0/counters（spawns、execd_bypassed、prepared、rlimit_fail、uid_dropped、uid_fail、ns_ok、ns_fail、seccomp_ok、seccomp_fail、last_errno）；管理员 MCP `kernel/sandbox`（status/set），set 写 conf 并审计 `sandbox_config`。
   - **Android 兼容修正（重要口径）**：bionic linker / scudo 在 Android 16 会预留 >8GB 虚拟地址，`RLIMIT_AS` 低于此值会使 `sh`/动态二进制在 linker/allocator 启动阶段失败（实测 AS=64/256/1024/4096MB 均失败；AS=4096MB linker MapShadow 失败；scudo 报告请求 8650752KB）。因此 strict/standard 采用 `RLIMIT_AS=16384MB` 作为虚拟地址上限，并用 `RLIMIT_DATA=64MB(strict)/512MB(standard)` 作为实际内存分配上限；toybox `dd bs=1G` 的 `libc: malloc(1073741824) failed` 负例通过；scudo 探针因 scudo 启动时预留大 arena，内部 1GB malloc 未被 RLIMIT_DATA 拦住（已如实记录，不做虚假宣称）。
2. **生产保守 enforce 试点（8788）**：v1.26 新增 L2 管理员豁免（`l1_pre_tool_gate` 的 `l2exec_tool_gate` 开头 `gl_l1_role==2 return 1`，仅作用 client token 会话）。生产配置持久化：删除 `exec_orphan`；保留 `opencap_sensitive`（tool `file_write_text,file_delete,file_remove` action `deny`）；保留 `cap_deny`（tool `kernel/exec,kernel/shell` action `quarantine_session`）；`set_enforce enabled=1`。持久化文件 `/data/adb/lemon_core/l2_exec.conf` 0600；开启前后 `/l2/enforce`、审计 `l2_policy`、`/metrics.l1.l2exec` 已核对。
   - 误拒复核：`GET /l2/enforce` 查看 rules hits/actions_taken、quarantined、counters；审计 `/data/lemonbrain/logs/l1_audit.jsonl` 中 `kind=l2_policy|l2_enforce`（policy id/action/object/session/tool）；admin bearer role=2 豁免（admin 调用 `kernel/shell` 返回 unknown tool 而非 quarantine，证明未命中/未隔离 admin）；client 写类调用先被只读白名单拒绝（审计 `client_tool_not_in_readonly_whitelist`），本次试点未出现 l2 hits（hits=0, denied=0, quarantined=0, kills=0），属预期防线叠加而非规则失效。
   - 一键回滚：admin bearer 调用 MCP `kernel/l2` `{"action":"set_enforce","enabled":0}`（只回 observe-only；若需重启后仍保持回滚，需按守卫流程临时 `echo N > /sys/module/lemon_guard_v6/parameters/protect_self` 写盘后恢复 Y，或删除 `l2_exec.conf`）；如需解除已隔离会话 `{"action":"unquarantine","session":"<sid>"}`；也可 `del_rule` 移除单条规则。注意 lemon_guard_v6 `protect_self=Y` 会拦截 `/data/adb/lemon_core` 的 rename（EPERM），本轮生产规则落盘在临时 N→写→Y 后完成，重启加载验证通过；这是后续需固化为“守卫感知原子写”的剩余项。
3. **watchd CPU 收敛**：`w_scan_once` 稳态 stride 64→128（new/young/flagged 仍每 tick 采样以保 m1121 召回），interval 仍 1600ms；长窗实测见下。
4. **开机自启实测（用户同意重启）**：先部署稳定；通过专用 `power_reboot` 工具重启一次；验证 `/data/adb/service.d/lemon_lemoncore_boot.sh` 自动拉起 8788；记录时间线/soak 空档/回退预案（若失败：supervisor `/data/adb/lemon_core/lemoncore_super.sh daemon` 或手动启动 `setsid /data/adb/lemon_core/lemoncore 8788 8790 1`；本轮未触发回退）。
5. **24h soak**：继续运行到 deadline `1797792840`（2026-12-21 02:54 CST）；本报告发布时未到点，不宣称完成；分段统计为截至当前快照，重启造成空档如实记录。

## 实测数字（本地/真机）
### 本地（x86 v1.26.0，默认路径 + 沙箱）
- 单测：sandbox 13/13、L1 59/59、V124 NEW 33/33、NEW 58/58、WATCH 22/22、REGRESS 168/168、V122 33/33。
- ASAN+UBSAN（v1.26 重编）：sandbox 13/13、L1 59/59、V124 NEW 33/33、NEW 58/58、WATCH 22/22、REGRESS 168/168、V122 33/33；fuzz 334 cases bad=0 / SANITIZER_REPORTS=0。
- conformance `--requirements 2026-07-28`（正确 profile 夹具，port 19605）：CLI 汇总 `Total: 148 passed, 31 failed`；结果目录 50 个已评分场景 checks 状态 SUCCESS 148 / FAILURE 31 / INFO 1 / SKIPPED 6；另 CLI 打印“Not scored for 2026-07-28: 13 scenario(s) run, 11 failing”（未评分扩展场景）。如实记录，不宣称全绿/未宣称 37/37。

### 影子 8899 沙箱负例实测（v1.26，strict 默认）
- 配置：`as_mb=16384, data_mb=64, cpu_s=2, nproc=16, nofile=64, fsize_mb=16, seccomp=all, uid=65534, mount_ns=1`；`RESULT PASS=16 FAIL=0`。
- S1 version 1.26.0；S2 strict enabled；B1 `echo hello` exit0；B2 `id -u` 65534；B3 子进程 `/proc/self/status`/`getrlimit` 观测 `cpu=2 as_mb=16384 data_mb=64 nproc=16 nofile=64 fsize_mb=16` 且 `Seccomp=2/Seccomp_filters=1`、`CapEff=0`；
- N1 内存：`dd if=/dev/zero of=/dev/null bs=1G count=1` → exit=1，`libc: malloc(1073741824) failed: returning null pointer`（RLIMIT_DATA=64MB 拦截；说明：scudo 预分配 arena 的探针二进制 1GB malloc 仍可成功，已如实列为边界）；
- N2 CPU：`while :; do :; done` → 2.0s 被终止，exit=137 (`Killed`)；
- N3 NPROC：fork 风暴探针 `fork_ok=14 errno=11 Try again uid=65534`（未达到 40，EAGAIN）；
- N4 seccomp：socket 探针 `socket_fail errno=1 Operation not permitted uid=65534`；关闭沙箱后同探针 `socket_ok fd=4 uid=0`（对照）；
- O2-O4 counters：`spawns=8, prepared=8, rlimit_fail=0, uid_dropped=8, uid_fail=0, ns_ok=8, ns_fail=0, seccomp_ok=8, seccomp_fail=0`（Magisk 域允许 `unshare(CLONE_NEWNS)`，8/8 成功）；
- C1/C2/C3：API `kernel/sandbox set mode=off` 生效，off 后 echo 正常、socket 对照成功。影子按 pid 精确清理，确认 8899 无监听、无 `lemoncore_v126` 残留（另清理一个遗留 execd pid 17804）。

### 生产 8788（v1.26.0）
- 部署：`DEPLOY_OK`，双备份 `/data/adb/lemon_core/lemoncore.bak.261230_pre_v126f`（实际命名）与 `/data/adb/lemon_core/backup_bin_history/261230_pre_v126f/lemoncore.bak`，旧源码备份 `LemonCore.c.bak_261230_pre_v126f`；新二进制 876208 B md5 `98e153d8aad5f52b513172e0544c3845`，源码 579318 B md5 `f0f3d847cf90f8735154162940211219`，build `Dec 20 2026 14:03:13`。
- 重启前（14:09:45）：pid 27004，readyz 1322/417，版本 1.26.0，`/l2/enforce enabled=true mode=enforce 2 rules`，`/sandbox off`，audit valid records 1129；重启后（14:14:27 起）：自动拉起 pid 3819（ppid1，supervisor 3383，watchd 4373），md5 一致，`/version` 1.26.0 build 14:03:13，`/readyz` ready 1322/417，`/watch` observe interval1600 kills0 samples124，`/l2/enforce enabled=true mode=enforce` 2 条规则（持久化加载成功），`/sandbox` off（默认，未在生产开沙箱），`/audit/verify` valid records 1133 verified 1133 broken_at 0（重启续接有效），`/capabilities` 匿名 401，8899 无监听、无影子进程；`/quota/panel` checks 1 allowed 1、`/tokens` admin_file/client_file 0600 且 auth_required true。
- 重启时间线：14:09:45 重启前快照；约 14:10:4x 调用 `power_reboot`；14:11:29 本机探测连接断开（期间 MCP 转发提示非 JSON/ConnectionRefused）；14:14:21 设备恢复 `OK up 3 min`（uptime 201s at 14:14:27，boot 约 14:11:06）；14:14:27 完成自动拉起核对；14:14:38 恢复 soak guard（pid 3479/3489）。soak 空档 `14:10:03 → 14:14:37` = 273.3s。回退预案未触发。
- 生产保守 enforce：开启前 `/l2/enforce enabled=false mode=observe-only` 3 条默认规则；配置后 `enabled=true mode=enforce` 仅 2 条：`opencap_sensitive` deny（file_write_text,file_delete,file_remove）、`cap_deny` quarantine_session（kernel/exec,kernel/shell）；admin 豁免验证通过；client `file_write_text` 请求返回 `[denied] client/readonly role limited to read-only whitelist` 且 `/data/local/tmp/l2_deny_probe.txt` 未创建；`/l2/enforce` hits=0/actions_taken=0/quarantined=[]/counters 全 0/kills=0；`/metrics.l1.l2exec` `{enabled:true,hits:0,observe:0,applied:0,denied:0,throttled:0,throttle_denied:0,revoked:0,quarantined:0,kills:0}`；审计 seq 1126 l2_rule_set cap_deny、seq 1127 l2_enforce_toggled from=0 to=1、seq 1129 tool_call client file_write_text denied reason=client_tool_not_in_readonly_whitelist；开启/观察后 `/audit/verify` 有效 records 2890（gate 后快照）broken_at0。持久化 conf 内容 `enforce=1` + 2 rule 行，0600，重启后加载生效。
- watchd CPU 候选长窗（v1.26 生产，pid 4373，600.1s，10 个 60s 样本，重启后开始 14:15:00–14:25:00）：总 ticks 537，overall **0.895%**（≤0.9%），单分钟区间 0.783%–0.983%（avg interval 0.895%），RSS 5272KB 恒定，fds 12，watch_samples_delta 371；相比 v1.25 长窗 1.077%（646 ticks/600.1s）下降，满足综合 ≤0.9% 目标，但单分钟仍有个别 >0.9%，如实记录。
- 真机受控验收（production 8788，`device_accept_v126.py`）：两次运行 PASS=8 FAIL=1 / PASS=8 FAIL=1；S1–S5、S7、S8 通过；S6 m1121 召回两次均 **10/10**（run1 延迟 [4.856,4.625,4.549,4.576,4.612,4.618,4.591,4.509,4.603,4.626] median **4.607s** max 4.856s；run2 [4.647,4.604,4.612,4.576,4.562,4.541,4.588,4.629,4.555,4.557] median **4.582s** max 4.647s）；两次中位均高于 4.5s 目标约 0.082–0.107s，如实列为未达标项；事件 seq 每轮 +10（run2 bpf events 84860→90458，overwrite_gaps 583→614），事件处理量未下降。
- 门禁（先确认 logs <20MB；quick 脚本自身轮转日志）：quick `20261220-142925-内核门禁.txt` GATE_RC=0、结论通过，`lb_fuzz` 100/100 19.8s；full `20261220-143143-内核门禁.txt` 结论通过，SEG3 stress 6/6、invariant 35/35、e2e 21/21；SEG4 插件注册 1316/1316 真调只读 12 跳过危险 1304 FAIL 0；SEG4B issues 0；SEG4C pass 30 fail 0；SEG4D 128/0；SEG4E SECFAIL 0；SEG5 700/700 131.0s；收尾存活。门禁后日志 l1_audit 1.2M / watch_audit 3.8M（<20MB）。
- 24h soak 快照（截至 2026-12-20 14:36:37，689 条，bad=0；deadline 2026-12-21 02:54 CST 未到点）：v1.20.0 43 条 02:38:06–03:37:07 rss_avg 6461.2/max 7640 fds5 audit_errors0 kills0 evictions_max0 watch_delta2337；v1.21.0 18 条 03:38:07–03:55:07 rss_7704 fds5 audit0 kills0 evictions0 watch_delta669；v1.22.0 308 条 03:56:07–09:03:14 rss_7892 fds5 audit0 kills0 evictions_max7676 watch_delta12094；v1.23.0 118 条 09:04:14–11:14:02 rss_7928 fds5 audit0 kills0 evictions_max8390 watch_delta5131；v1.24.0 80 条 11:14:51–12:31:03 rss_avg6526.6/max7856 fds5 audit0 kills0 evictions_max2738 watch_delta538；v1.25.0 96 条 12:32:03–14:07:03 rss_7500 fds5 audit0 kills0 evictions_max10448 watch_delta3522；v1.26.0 26 条 14:08:03–14:36:37 rss_avg5993.1/max7716 fds5 audit0 kills0 evictions_max37331（累计计数器）watch_delta916。静默缺口 >90s：02:59:06→03:17:07 1080.7s、09:16:14→09:32:49 994.5s、14:10:03→14:14:37 273.3s（本次重启）。未到点，不宣称 24h 完成。

## 剩余项
- 24h soak 到 2026-12-21 02:54 CST 收数并做最终 v1.20–v1.26 分段统计（当前仅快照）；
- m1121 中位 4.582–4.607s 仍略高于 4.5s 目标（召回 10/10、事件处理量未降），后续需在 CPU 0.895% 与延迟间调 stride/interval 或采样策略；
- conformance 31 项 FAILURE + 13 个未评分扩展场景（如实保留，不宣称全绿）；
- L2 配置持久化在 lemon_guard_v6 `protect_self=Y` 下 rename 被 EPERM，本轮以临时 N→写→Y 完成并验证重启加载；后续可做守卫感知原子写/回退直接写；
- 生产 L2 当前 hits=0（client 写类调用被只读白名单前置拒绝），后续如需验证 quarantine 的端到端命中，应使用受控影子/测试 client token 做隔离测试并清理隔离表；
- 生产沙箱默认 off（本版仅完成原语与影子负例，生产未启用沙箱）。
