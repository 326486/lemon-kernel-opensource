# LemonCore v1.34.0

LemonCore 是 Android 上的纯 C 单文件内核观测/受控执行服务（本机 8788）。v1.34.0 收口 A 路线剩余 20%：env admin/client token 热轮换（不重启、旧令牌立即失效、新令牌全入口生效、revoke/TTL 一致并写回归）；运维固化（日志自动轮转保护 l1_audit 哈希链、supervisor 探针回归进门禁/验收、部署脚本同步 super.sh+校验）；多并发/多级子孙进程内存记账增强（total_mem_mb 软限、total_rss_peak_kb、kills=0）；端口/只读入口脱敏复核；conformance 29 个 unscored 项核实记录；soak 连续采样未中断。

附件（8 件套）：`LemonCore_v134.c`（md5 `491bf244b8df522a526dfd007ec433b7`，637324 B，0600）、`lemoncore_v134_aarch64` / `lemoncore_v134_prod`（同一生产字节，md5 `16c84cf0a52a41c0be2935a897b2001e`，478840 B，build `Dec 20 2026 22:16:52`，NDK r28c aarch64-linux-android28-clang -O2）、`lemon_full_v261220_public_v134.zip`、`MD5SUMS.txt`、`README.md`、`RELEASE_NOTES.md`、`UPGRADE_REPORT.md`。

## 1. 令牌热轮换（不重启）
- 代码：`g_l1_admin_from_env` / `g_l1_admin_override_active`；`l1_rotate_override_load()` 读取 0600 `token_override.conf`（override > env）；`l1_rotate_override_set()` 原子写 0600；`l1_gen_token()` `/dev/urandom` 32B → 64 hex；token value 缓冲 64→96 修复 64 字符截断。
- `kernel/token rotate_admin`：env 来源写 `token_override.conf` 的 `admin=`（restart 后仍生效）；file 来源仍原子写 `.l1_admin_token`（rename+fchmod 0600）；返回 `new_token`/`source`；审计仅 old/new fp。`kernel/token action=rotate name=<env client>` 写 override、更新内存与 TTL/created/expires、审计仅 name/fp。
- `/tokens` 与 `/metrics` lifecycle：`env_rotate=hot`、`env_rotate_scope=all_credentials`、`override_file=token_override.conf`；仍保留 revoke/TTL all_credentials。
- 真机热轮换：`token_rotate_v134.py` **PASS=18 FAIL=0**；旧 admin fp `48a3159b0339` → 新 fp `38d3c9603055`；8788 `/tokens`、MCP `tools/list`、`kernel/token`、`/l2/enforce` 及 8791/8792 `/mcp`、8798 `/rest/health`、8796 `/rest/health`、`/mt/mcp` 全部旧 401 / 新 200（热重读，无重启）；`.tokens.json` root 原子同步 mode 0600、mtime 热加载；`.unlimited_token_doubao` 未动；`/tokens`/审计无明文 token；audit chain valid。
- 回归：本地 `test_v134_local.py` 新增 env client rotate/TTL/revoke/L2/override 0600 与 env admin rotate+重启持久化；影子 8899 复验 49/0。

## 2. 门禁与运维固化
- `lc_log_rotate.sh`：`/data/lemonbrain/logs` 超过 `LC_LOG_LIMIT_MB=20` 自动归档 toolout 文件与 watch_audit/osense_kill（copy+truncate），**绝不改 l1_audit.jsonl**，归档前后 md5 校验一致；supervisor 主循环每 300s 调用；门禁预检也调用。真机实测（阈值 1MB 强制）`before_kb=18035 toolout_files=196 truncated=2 l1_audit_md5_before=db3dca7458bbf623fff242701a4f13c0 l1_audit_md5_after=db3dca7458bbf623fff242701a4f13c0 chain_unchanged=true`。
- supervisor：`probe_service()` 已接受 `*unauthorized*|*-32005*`；v1.34 固化 `lc_super_probe_check.sh`（super 模式含两关键字、supervisor daemon 存活、live 未鉴权 initialize 返回 -32005 且被接受，3 次重试 + unset LD_LIBRARY_PATH 避免 Termux 库污染），接入 `lc_gate_preflight.sh` 与门禁 `gated()`（失败计入 `pre` 段），并纳入真机验收/部署后校验。
- 部署脚本 `deploy_v1340.sh` 同步安装并校验 `lemoncore_super.sh`（md5 `0ef7096300bee6e496c45620133b51c9`）、`kernel_gate.sh`（md5 `98c5f5691de3123edbccc5f5efbedaad`）与 3 个 helper；部署后 `probe_rc=0`、`protect_self=Y`。
- 门禁：灰度前 quick RC=0（`20261220-222534-内核门禁.txt`，0/5 FAIL）、full RC=0（`20261220-222617-内核门禁.txt`，0/5 FAIL）；灰度后 quick RC=0（`20261220-222812-内核门禁.txt`，0/5 FAIL）、full RC=0（`20261220-222857-内核门禁.txt`，0/5 FAIL）。四次报告均含 PREFLIGHT 日志轮转 NOOP（<20MB）与 PROBE_CHECK PASS。

## 3. 沙箱与内存记账
- `SbxMetrics` 新增 `total_rss_peak_kb`；`sbx_mem_refresh_active_locked()` 遍历活跃 slot（dead 清理；rss<=0 或 >80ms 重新 `sbx_tree_rss_kb(pid)`）；`sbx_mem_total_now()` / `sbx_mem_reject_spawn()` 使用刷新后 total，软限对所有活跃 spawn 生效并拒绝新 spawn；`sbx_mem_sample/recompute` 更新 total peak；`/sandbox` 与 counters 输出现有字段 + `total_rss_peak_kb`。
- 本地 `test_v134_sandbox.py` **PASS=28 FAIL=0**：M8-M18 覆盖 total_mem_mb=64 并发 2×30MB spawn → 第三 spawn 拒绝（`soft budget`）、active_spawns>=2、total_rss_kb>=64MB、total_rss_peak_kb 跟踪、两并发正常完成、kills=0、退出归零；多级子孙树 24MB RSS peak 记账、kills=0。
- 真机影子 8899 strict：并发软限 1MB 拒绝新 spawn、spawns_exceeded>=1、total_rss_peak_kb>0、kills=0；生产 strict 合法工具面 `gray_strict_v134.py` 13/0、`device_accept_v134.py` 65/0，kills 恒 0，total_rss_peak_kb=18016 tracked。
- seccomp/uid 评估：strict 角色已具备 uid=65534、seccomp filter、net/unix/危险系统调用限制与 mount ns；进一步收紧（如全 seccomp allowlist/额外 drop）设备上无法充分证明不误伤 1300+ 合法工具面，故保持现有 strict 预设并记录，不做无把握收紧。

## 4. 端口/入口收尾
- `test_ports_v134.py` **PASS=28 FAIL=0 TOTAL=28**：8788 noauth 401 -32005；8791/8792 noauth & wrong 401、合法 tools=28；8798 `/rest/health`、`/rest/tools`、`/rest/openapi.json`、`/rest/call` noauth 401、wrong 401、合法 health/tools(28)/find 200；8796 noauth 401、wrong 401、合法 health/tools(28)/query-token 200；8790 记录：listener pid=28568 comm=`lemon-kernel-ma` exe=`/system/bin/app_process64`，未鉴权 tools/list HTTP 200，属独立手机侧 lemon-kernel-manager，**非 LemonCore C 二进制，不纳入 LemonCore 强制鉴权/不改动**；8794 壁纸控制台 pid=19409 非内核未动。
- `readonly_surface_v134.py` **PASS=26 FAIL=0**：开放 `/watch`、`/metrics`、`/healthz` 无 token/无原始 `/data/adb/lemon_core` 路径泄漏；`/watch` audit.path=`[redacted]`；admin `resources/read ui://kernel/status` 200 且内容无 token/敏感路径；`resources/list` 无泄漏；`tasks/get|update|cancel|list` anon 401、admin 200 无 token 泄漏；Origin `http://evil.example`、`null` POST/OPTIONS 403；loopback `http://127.0.0.1:9999` 允许（本地原生/桌面客户端策略，已记录）；`/tokens` 仅元数据无明文。

## 5. conformance / 审计尾项
- 环境：官方 conformance requirements `2026-07-28`，隔离 8788 19628 + 代理 19629；结果 **156 passed / 29 failed**（与 v1.33 相同），另 6 skipped、1 info 不计失败；29 个失败全部是 **Not scored for 2026-07-28**：24 个 draft tasks extension（`tasks-lifecycle` 7、`tasks-request-headers` 3、`tasks-request-state-removal` 1、`tasks-mrtr-input` 3、`tasks-dispatch-and-envelope` 3、`tasks-wire-fields` 3、`tasks-capability-negotiation` 2、`tasks-required-task-error` 1、`tasks-mrtr-composition` 1），5 个 pending `http-custom-header-server-validation`（x-mcp-header 未定稿/无对应工具）。计分核心 0 失败，0 未知失败；**不宣称全绿**。
- 审计/指标遗留保留项：conformance 上述 29 unscored；env token 轮换仅 env 支持 API 热轮换，file client 凭据需外部改写文件；env admin 持久化 override 文件 `token_override.conf`（0600）为设计状态；8790 独立生态仅记录；L3 NO-GO 不变。

## 6. 验证摘要（2026-12-20 22:16 build）
- 本地：`test_v134_local.py` **128/0**；`test_v134_sandbox.py` **28/0**。
- ASAN+UBSAN：同两套 **128/0 + 28/0**，sanitizer 报告 0；fuzz `--asan` **cases=334 bad=0 alive=True SANITIZER_REPORTS=0**。
- conformance：**156 passed / 29 failed**（29 unscored）。
- 影子 8899：`shadow_strict_test_v134.py` **49/0**（strict、热轮换 env admin/client、TTL/revoke/L2、并发软限、审计链）。
- 真机验收：`device_accept_v134.py` **65/0**；`token_rotate_v134.py` **18/0**；`test_ports_v134.py` **28/0**；`readonly_surface_v134.py` **26/0**；`gray_strict_v134.py` **13/0**；`probe_check` PASS。
- 门禁：pre-gray quick/full RC=0，post-gray quick/full RC=0（见 §2）。
- 部署：`DEPLOY_OK` v1.33.0→v1.34.0；备份 tag `261220_pre_v134`（`lemoncore.bak.261220_pre_v134`、`backup_bin_history/261220_pre_v134/lemoncore.bak`、`LemonCore.c.bak_261220_pre_v134`、`lemoncore_super.sh.bak_261220_pre_v134`、`kernel_gate.sh.bak_261220_pre_v134`、配置备份）；`protect_self` N→**Y**；安装 core md5 `16c84cf0a52a41c0be2935a897b2001e`、源码 md5 `491bf244b8df522a526dfd007ec433b7`、super md5 `0ef7096300bee6e496c45620133b51c9`、gate md5 `98c5f5691de3123edbccc5f5efbedaad`、helpers；生产 `/version` 1.34.0 build `Dec 20 2026 22:16:52`，pid 3498（readyz 1322/417 ready=true）。

## 7. soak 衔接（未到点不宣称完成）
- 24h deadline **1797792840**（2026-12-21 02:54:00 CST）撰写时（22:30 CST）未到点，不宣称完成；marker `v133_24h_done` 未生成。
- phase-aware guard/watchdog 已确认配置（pids 5807/5999，脚本 `soak_guard_v133.sh`/`soak_watchdog_v133.sh`/`soak_on_24h.sh`）：到点先统计 v1.32 分段写手机交接文档并输出 `soak_stats_24h_v132.txt`，之后自动切 72h，新截止 **1798052040**（2026-12-24 02:54:00 CST）。
- v1.34 部署未重启 guard/watchdog/collector；sample 连续无缺口：22:21:47 v1.33.0 pid 5491 → 22:22:47 v1.34.0 pid 3498，之后每 60s 持续；最新 22:29:47 `audit_errors=0 kills=0`；总行数 1160+，版本分段口径按 `soak_stats.py` 输出记录。

## 8. 红线与边界
不碰 boot/AVB/dm-verity；不关 SELinux；不改 bpf loader/模块/pinned maps；不自动杀进程（kills=0）；纯 C 单文件无外部依赖；对外发布严格脱敏；负结果如实报；未到 soak 新截止不宣称完成。
