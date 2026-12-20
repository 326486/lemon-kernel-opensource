# LemonCore v1.27.0 升级报告（2026-12-20）

v1.27.0 是 **优化/稳定性版本**（不铺新功能）。红线：不碰 boot/AVB/dm-verity/SELinux/lemonbpf loader/内核模块/pinned maps；不自动杀进程（kills=0）；纯 C 单文件、不引外部依赖；不夸大。

## 一、变更
1. **watchd m1121 延迟**：判持续逻辑由 `last_dt_ms>=2500` 单阈值改为：
   `youngp=(first_gen>1 && gen-first_gen<8); if(last_dt_ms>=2500 || (youngp && last_dt_ms>=1200)) cpu_streak+=2; else cpu_streak++;`
   新/年轻进程满一个 1600ms 高 CPU 采样即视作持续，第二 tick 发事件；老进程阈值仍 2500。interval 仍 1600ms、stride 仍 128。未改 execmon 唤醒/未改 interval。
2. **沙箱内存上限加固**：`SbxCfg` 新增 `mmap_mb`（off 默认128、standard 512、strict 128 MB）；`sbx_save/load` 新增 `mmap_mb=`（`LEMON_SBX_MMAP_MB` / `kernel/sandbox set {"mmap_mb":N}`）；`/sandbox` config 输出 `mmap_mb` 并新增 `memory_policy`:
   `"RLIMIT_DATA + seccomp mmap/mprotect length cap (PROT_NONE large reservations allowed); not an exact total-RSS cap"`。
   重写 `sbx_install_seccomp`：保留 net/danger/all 黑名单，新增 classic BPF 64 位比较（`sbx_bp_ld/ret/jmp/set`，`sbx_filter_add` 上限提到 180，filter[192]），对 `__NR_mmap`/`__NR_mprotect` 的 `length(args[1]) > mmap_mb*1024*1024` 且 `prot(args[2]) != 0(PROT_NONE)` 返回 `SECCOMP_RET_ERRNO|ENOMEM`；放行 PROT_NONE 大预留以保留 bionic_tls/CFI shadow 启动（设备实测 bionic 启动需单次 mmap ≥4096MB，limit 16–3072MB 均 `failed to allocate bionic_tls`，放行 PROT_NONE 后 limit 16MB shell 可启动）。`sbx_apply_child` 在 `seccomp>0 || mmap_mb>0` 时安装 seccomp。
   **如实边界**：该上限不是精确总 RSS 上限：多次小 mmap 可绕过；PROT_NONE 大预留放行；仅约束单次 mmap/mprotect length。`/sandbox` 的 `memory_policy` 已写明。
   旧探针 1GB malloc 不触碰内存且受 scudo arena 影响会成功，新增探针 `sbx_probe_v127`（aarch64 static，419112 B，md5 `8b493080173a5795e56ce798f41cae5f`，`mem N MB` 会 memset 触碰内存，另支持 rlim/fork/socket）。
3. **守卫感知持久化**：新增 `lc_safe_save(p,data,len)`：写 `p.tmp`→write 循环→fsync→fchmod0600→rename；失败（rename/chmod，含 protect_self=Y EPERM）则 unlink tmp 后回退 `open(p,O_RDWR|O_CREAT,0600)`→`flock(LOCK_EX)`→`ftruncate(0)`→write 循环→`fsync`→`pread` 回读 memcmp 校验→fchmod600→unlock/close。`sbx_save` 与 `l2exec_save` 均改用该 helper（l2 缓冲 16384 B 拼 enforce/rules/quarantine）。真机确认 protect_self=Y 下 `/data/adb/lemon_core` 顶层 `mv` 被 guard 拒绝（guard 事件 `mv lemon_core/...`），子目录 mv 可行；顶层已有文件直接 `open O_RDWR/ftruncate/write/fsync` 可行。
4. **ATCB retained cap**：新增 `LK_WATCH_RETAIN_MAX 256` 与 `w_atcb_trim_retained()`（在 `w_hash_rebuild()` 前）：每 tick 统计 `used && atcb_state==EXITED` 槽数，超 256 按 `exited_ms` 最旧逐个 `w_atcb_push(EXITED,REAPED,"retained_cap")`、`atcb_reaped_total++`、`p->used=0`。
5. **soak 守护**：`soak_guard_v127.sh` 同旧逻辑 + `trap '' HUP TERM INT PIPE`；`soak_watchdog_v127.sh` 每 20s 检查 `soak_guard.pid`，死则 `setsid sh soak_guard_v127.sh` 拉起；`start_soak_guard_v127.sh` 启动 watchdog。
6. **源码权限 600** 与发布包/脚本同步。

## 二、本地测试（v1.27.0，x86 构建 `_fix1140/lemoncore_v127`）
- 单测：sandbox 13/13、L1 59/59、V124NEW 33/33、NEW 58/58、WATCH 22/22、REGRESS 168/168、V122 33/33，全 PASS。
- ASAN+UBSAN（`lemoncore_v127_asan`）：同套全部通过，grep sanitizer 报告=0；fuzz `--bin ..._asan --port 8937 --asan` → `FUZZ cases=334 bad=0 alive=True` / `SANITIZER_REPORTS=0`。
- 构建：NDK r28 `/home/user/android-sdk/ndk/28.2.13676358/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android28-clang -O2 -static -s -w LemonCore_v127.c -o lemoncore_v127_aarch64`；prod/aarch64 同字节 md5 `e617b3adf8d7e4f898dc2cb4684bdcc4`（878464 B，build `Dec 20 2026 15:23:54`）；源码 585814 B md5 `7cf052ce2f40f4803e818dc2bc126897`。

## 三、影子 8899 strict 实测（v1.27.0）
- 启动 `/data/小柠檬资源/_tmp_lc/v127/start_shadow_v127.sh`，`shadow_sandbox_test_v127.py` → **PASS=21 FAIL=0**（输出 `/data/小柠檬资源/_tmp_lc/v127/sandbox_test.out`）。
- 关键项：S3 `mmap_mb=128 + memory_policy`；B3 rlimits `cpu=2 as_mb=16384 data_mb=64 nproc=16 nofile=64 fsize_mb=16`；B5 `malloc_ok size=33554432 touched=1`；N1 `dd bs=1G` → `libc: malloc(1073741824) failed: returning null pointer` / `dd: xmalloc(1073741824)` 非0；N1b `sbx_probe_v127 mem 1024` → `scudo: Scudo ERROR: internal map failure (error desc=Out of memory)` exit=134；N2 CPU 2.0s exit137；N3 `fork_ok=14 errno=11 Try again uid=65534`；N4 `socket_fail errno=1 Operation not permitted uid=65534`；O1 `CapEff:0 / Seccomp:2 / Seccomp_filters:1`；O2 counters `spawns=11 prepared=11 seccomp_ok=11`；O3 `uid_dropped=11`；O4 `ns_ok=11 ns_fail=0`；C1 API set off；C3 `socket_ok fd=4 uid=0`；C4 `malloc_ok size=1073741824 touched=1`（off 对照）。
- **守卫感知持久化**：`guard_test_v127.py` 在影子 8899 + `LEMON_STATE_DIR=/data/adb/lemon_core`、真机 `protect_self=Y` 下 **PASS=6 FAIL=0**（输出 `guard_test.out`）：G2 API set_rule add `v127_guard_probe`；G3 `l2_exec.conf` 落盘含新规则（fallback write）；G4 API 改规则为 `file_write_text,file_remove` 磁盘同步；G5 停影子；G6 重启影子后 `/l2/enforce` 仍 3 条规则且修改保留、enforce=1。测试后已按守卫流程 N→恢复生产 `l2_exec.conf` 为原备份 md5 `e83994c616f7f3cee578153a4fe8ed18`（enforce=1 + opencap_sensitive deny + cap_deny quarantine_session），清理测试残留（`.v127_guardtest` 测试目录因 protect_self=Y 删除被拒，已如实保留为无害空目录；其余测试文件/tmp 已清理），确认 protect_self=Y、8899 无监听、无 lemoncore_v127 进程。

## 四、真机生产 8788 部署与验收
- 部署 `deploy_v1270.sh`：`DEPLOY_OK`；双备份 `/data/adb/lemon_core/lemoncore.bak.261220_pre_v127f` 与 `backup_bin_history/261220_pre_v127f/lemoncore.bak`、源码备份 `LemonCore.c.bak_261220_pre_v127f`（保留 v1.26 历史备份）；新二进制 878464 B md5 `e617b3adf8d7e4f898dc2cb4684bdcc4`；源码 585814 B md5 `7cf052ce2f40f4803e818dc2bc126897` 权限 0600；`protect_self=Y`。
- 版本/build：`{"version":"1.27.0","build":"Dec 20 2026 15:23:54"}`；`/readyz` ready 1322/417 pid 3359（watchd pid 3369，supervisor daemon 3383）；`.core.pid` 已在部署后校正为 3359；`/watch` observe interval1600 kills0；`/l2/enforce enabled=true mode=enforce` 2 条规则；`/sandbox enabled=false mode=off config.mmap_mb=128 memory_policy` 含说明。
- `device_accept_v127.py` PASS=10 FAIL=0（S1 version；S2 readyz 1322/417；S3 observe/1600/kills0；S4 processes total>500；S5 7 pinned maps；S6 recall 10/10 与 median≤4.4s；S7 event seq delta≥10；S8 L2 enforce 2 rules；S9 sandbox off+mmap_mb128+memory_policy）。
- **m1121 优化前后 10 次明细**（真机 8788）：
  - v1.26.0 最终 run（run2）：`[4.647, 4.604, 4.612, 4.576, 4.562, 4.541, 4.588, 4.629, 4.555, 4.557]`，median **4.582s**，max 4.647s，recall 10/10；run1 median 4.607s max 4.856s（median 均 >4.5s）。
  - v1.27.0：`[2.306, 2.987, 2.922, 2.970, 3.040, 2.929, 2.954, 2.959, 2.974, 2.981]`，median **2.965s**（≤4.4 余量目标），max **3.040s**，recall **10/10**；事件 seq +10/轮（seq0→seq1 0→10），bpf events 1983→5777、overwrite_gaps 16→41（部署后早期计数，仅观测）。
- **watchd CPU 长窗（生产 8788，3369，600.0s，10 个子样本）**：ticks 460，overall **0.767%**（≤0.9%），分钟区间 **0.583%–0.933%**（avg interval 0.767%，max interval 0.933%），RSS 5644–5644KB，fds max 12，scan_ms_avg 13.03–14.73（首 13.03，末 13.48）ms。行数据：`[0.933, 0.850, 0.833, 0.900, 0.700, 0.650, 0.767, 0.733, 0.717, 0.583]`。对照 v1.26：600.1s/537 ticks/overall 0.895%/max interval 0.983%/RSS 5272KB/fds 12/scan_ms_avg 19.32ms。
- **ATCB evictions 原因与验证**：v1.26 根因是容量 2048 被 active≈1053 + retained≈995（exited 保留 300s）占满，新 PID 每次容量驱逐并写 `atcb_exit`/转移审计：14:36:37 累计 37331，到部署前 15:31:52 soak 已达 **127026**（evictions_max）。v1.27 retained cap 256；部署后 15:44:36 实测：`/metrics.l1` atcb_tracked=1054、atcb_retained=260（cap 256，下一 tick 继续裁剪）、atcb_evictions_total=0、audit_errors=0、kills=0；`/watch` observer pid=3369 interval=1600 samples=479 scan_ms_avg=13.30ms。soak 的 v1.27 段 20 行 `evictions_max=0`，确认容量驱逐已止住、CPU 下降。

## 五、soak 连续性与守护
- **09:16 空档根因**：旧 guard `/data/小柠檬资源/_tmp_lc/soak_guard_v124.sh` 是 while 循环运行 collector，退出后 echo `exited rc=$?` 再睡 5s；`soak.err` 只有一条 `Terminated`，没有 `[guard ...] soak_v124 exited rc=`，说明 **guard shell 本身被外部 SIGTERM 终止**（单 guard 单点），不是 collector 退出未拉起的 bug。
- **新守护实测**：15:30 启动新 guard127 + watchdog（watchdog pid 18435）。精确 `kill -9` 新 collector（20953）后，guard127 记录 `[guard127 ... 15:30:47] soak_v124 exited rc=137`，5s 后拉起新 collector pid 28319；另用精确 kill 旧 guard 时 watchdog 在 15:30:01 检测 `guard pid=3479 dead -> relaunch`，15:30:03 新 guard pid 20947。说明 guard 与 watchdog 两层均真实拉起。
- **空读保护实测**：对 port 1 临时输出跑 `timeout 3 python3 soak_v124.py 1 /data/小柠檬资源/_tmp_lc/v127/empty.jsonl 1799999999`，输出文件不存在（未写任何坏行）；`soak_v124.py` 对 `/healthz` `_err` 或 pid 非正整数继续 sleep/continue，不写行。
- **当前运行**：soak collector pid 28319（父 guard 20947，watchdog 18435），deadline 1797792840（2026-12-21 02:54 CST）未到点；截至 2026-12-20 15:51:52 共 765 行，分段：v1.20.0 43 条(02:38:06–03:37:07) rss_avg6461.2/max7640 fds5 audit0 kills0 evictions_max0 watch_delta2337；v1.21.0 18 条(03:38:07–03:55:07) rss7704 fds5 audit0 kills0 evictions0 watch_delta669；v1.22.0 308 条(03:56:07–09:03:14) rss7892 fds5 audit0 kills0 evictions_max7676 watch_delta12094；v1.23.0 118 条(09:04:14–11:14:02) rss7928 fds5 audit0 kills0 evictions_max8390 watch_delta5131；v1.24.0 80 条(11:14:51–12:31:03) rss_avg6526.6/max7856 fds5 audit0 kills0 evictions_max2738 watch_delta538；v1.25.0 96 条(12:32:03–14:07:03) rss7500 fds5 audit0 kills0 evictions_max10448 watch_delta3522；v1.26.0 82 条(14:08:03–15:31:52) rss_avg5409.3/max7716 fds5 audit0 kills0 evictions_max127026 watch_delta2963；v1.27.0 20 条(15:32:52–15:51:52) rss_avg7544/max7544 fds5 audit0 kills0 evictions_max0 watch_delta707；bad=0；缺口 >90s：02:59:06→03:17:07 1080.7s、09:16:14→09:32:49 994.5s、14:10:03→14:14:37 273.3s（重启），以及本次守护实测 15:29:37→15:30:52 75s（<90s 未入脚本 gaps 表，已如实记录）。不宣称 24h 完成，最终分段统计待 deadline 由 `soak_stats.py` 生成。

## 六、conformance 31 FAILURE 归类（v1.26 本地结果，`conf_v116/results_v126_profile/`，11 个场景）
CLI `--requirements 2026-07-28`：`Total: 148 passed, 31 failed`；50 个评分场景 checks：SUCCESS 148 / FAILURE 31 / INFO 1 / SKIPPED 6；另 13 个未评分扩展场景 11 failing。31 FAILURE 清单：
- **custom-header（5）**：`server-http-custom-header-server-validation-*` ×5，均 `NotTestable`（server exposes no tool with x-mcp-header annotations，套件夹具不可测）。
- **JSON Schema 2020-12（1）**：`server-json-schema-2020-12-*` 的 `JsonSchema2020_12ToolFound`（toolFound False，未支持该 schema 校验器/夹具工具）。
- **Tasks 未评分扩展（25）**：`server-tasks-capability-negotiation-*` 3（TasksExtensionAdvertised/TasksMethodsGatedWithoutExtension/TasksPerRequestMetaOptIn）；`server-tasks-dispatch-and-envelope-*` 3（TasksServerDirectedCreationNoHint/TasksStrongConsistencyImmediateGet/TasksGetUnknownTaskIdRejected）；`server-tasks-lifecycle-*` 7（TasksServerTaskCreation/TasksGetDuringWorking/TasksGetTerminalInlinedResult/TasksToolErrorCompletedIsError/TasksProtocolErrorFailedShape 等）；`server-tasks-mrtr-composition-*` 1（Sep2663MrtrSynchronousBeforeTaskCreation）；`server-tasks-mrtr-input-*` 3（TasksMRTRInputRequestsOnTasksGet/TasksMRTRTasksUpdateResumes/TasksMRTRPartialFulfillment）；`server-tasks-request-headers-*` 3（TasksHeadersTolerateMcpMethodOnToolsCall/Sep2663RoutingHeadersAcceptedOnTasksGet/Sep2663ServerRejectsMismatchedMcpNameOnTasksGet）；`server-tasks-request-state-removal-*` 1（TasksRequestStateRemovalSetup）；`server-tasks-required-task-error-*` 1（Sep2663ServerReturnsMissingCapabilityWhenRequired）；`server-tasks-wire-fields-*` 3（TasksWireFieldRenames/TasksNoEarlyTtlExpiry/TasksNoRelatedTaskMetaOnInlinedResult）。
结论：5 项属套件不可测夹具；1 项未支持 JSON Schema 2020-12；25 项属未评分的 Tasks 扩展，不宣称全绿。

## 七、门禁与发布复核
- 门禁前轮转 `watch_audit.jsonl`（31.0MB → `log_path/watch_audit.261220_1531.jsonl`，新文件 0），`l1_audit.jsonl` 1.3MB；均 <20MB。
- quick：`20261220-154454-内核门禁.txt` GATE_RC=0，结论 通过（0/5 段 FAIL，lb_fuzz 100/100 16.9s，收尾存活）。
- full：`20261220-154714-内核门禁.txt` 结论通过（0/5 段 FAIL、SEG5 700/700 130.0s、收尾存活）（SEG3 6/6、35/35、21/21；SEG4 插件注册/只读/FAIL0；SEG4B 0；SEG4C 30/0；SEG4D 128/0；SEG4E SECFAIL 0；SEG5 700/700；收尾存活）。
- GitHub Release v1.27.0 八件套：`LemonCore_v127.c`、`lemoncore_v127_aarch64`、`lemoncore_v127_prod`、`lemon_full_v261220_public_v127.zip`、`MD5SUMS.txt`、`README.md`、`RELEASE_NOTES.md`、`UPGRADE_REPORT.md`；仓库 `releases/v1.27.0/` 与根 README 更新。
- curl 复核：`/version`=1.27.0 build Dec 20 2026 15:23:54；二进制 md5 与源码 md5 一致；`/readyz` ready 1322/417；`/audit/verify` ok=true valid=true verified=2893 records=2893 broken_at=0；`/capabilities` 匿名 401；`/watch` observe interval1600 kills0；`/l2/enforce` enforce 2 规则；`/sandbox` off + mmap_mb 128 + memory_policy；`/quota/panel` HTTP 200 ok=true（summary/rules/namespaces/leases 结构）；`/tokens` HTTP 200 auth_required=true admin_file/client_file 0600 token_file_reloads=3。

## 八、剩余项/边界
- 24h soak 未到 deadline（2026-12-21 02:54 CST），本报告不宣称完成；到点需用 `soak_stats.py` 做最终 v1.20–v1.27 分段统计；历史空档（02:59:06→03:17:07 1080.7s、09:16:14→09:32:49 994.5s、14:10:03→14:14:37 273.3s）与本次守护测试小空档（75s）已记录。
- 沙箱内存上限为「RLIMIT_DATA + seccomp mmap/mprotect 单次 length 上限（PROT_NONE 大预留放行）」，**非精确总 RSS 上限**：多次小 mmap 可绕过；`/sandbox` 与发布说明已写明，不硬凑。
- 生产沙箱默认 off；生产 L2 仍仅 2 条保守规则、hits=0（client 写类先被只读白名单拒绝），本轮未验证 quarantine 端到端命中。
- conformance 31 FAILURE 如上述归类，不宣称全绿；unscored Tasks 扩展未做支持。
- `.v127_guardtest` 空测试目录因 protect_self=Y 删除被拒，保留为无害残留；生产 `l2_exec.conf` 已恢复原 md5。
