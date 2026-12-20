# LemonCore v1.33.0

LemonCore 是运行在 Android 上的纯 C 单文件内核观测/受控执行服务（本机 8788）。v1.33.0 是 **A 计划彻底完善 + 安全闭环版**：收口 8791 slimproxy 本机口与 8798 rest_bridge 的无鉴权 root 工具面（统一 Bearer token、调用方改造、负例/正例回归）；清理 MCP conformance 剩余失败项；把 client/readonly 生产沙箱从 standard 灰度到 strict；启用 `total_mem_mb=512MB` 内存软限；让环境变量（env）token 的吊销与 TTL 在所有入口一致生效；复核 L2 enforce（observe 余项=0）与 `bpf_stale_events` 来源；并完成 v1.33.0 生产部署与门禁。

附件（8 件套）：`LemonCore_v133.c`（md5 `3624f455846dfefa33692d38f2c0e3d9`，630603 B，0600）、`lemoncore_v133_aarch64` 与 `lemoncore_v133_prod`（同一生产字节，md5 `248dce4ffc460e55090c219d799ac6b5`，474424 B，build `Dec 20 2026 21:00:06`，NDK r28c aarch64-linux-android28-clang -O2）、`lemon_full_v261220_public_v133.zip`、`MD5SUMS.txt`、`README.md`、`RELEASE_NOTES.md`、`UPGRADE_REPORT.md`。

## 1. P0 安全收口：8791 / 8798 强制 Bearer
- **8791 slimproxy 本机口**（`slim_proxy_v190.py`，`start_current.sh` 的 glob 实际选中 v190 而非 v200，因此对 v190 应用与 v200 同一组补丁并部署）：
  - 新增 Bearer-only `_local_token_scope`：热读 `.tokens.json` 的 unlimited/revoked/root/write/readonly 与 `SLIM_TOKEN` 元数据；不再对 8791 恒 root。
  - `do_GET` / `do_POST` 最前统一 `_auth_ok`：无 token / 错 token 一律 **HTTP 401 `{"error":"unauthorized"}`** 并写 `AUTH_DENY(401)` 审计；`/messages` SSE 已鉴权 session 回退鉴权；scope 回退由 `"root"` 改为 `"none"`；`slim_tools_list` 对未知 scope 采用 fail-closed（rank 0）过滤。
  - 补丁后 `py_compile` OK；临时端口 18891/18892 自测 **PASS=8 FAIL=0**；生产备份 `slim_proxy_v190.py.bak_pre_v133` 后部署，重启 pid 12570 → 17001。
- **8798 rest_bridge**：强制 Bearer；无鉴权 `/rest/health`、`/rest/tools`、`/rest/openapi.json`、`/rest/call` 全部 401，错误 token 401；合法 token 200（`/rest/tools` 28 门面工具）；不再在无鉴权路径自动注入 root token；本机合法调用方改走带 token 路径；备份 `.bak_pre_v133` 后部署（pid 32295）。
- **live 端口回归** `test_ports_live.py`：**PASS=26 FAIL=0 TOTAL=26**。含 8798 负例 5 项（noauth 4 路径 + wrong token）+ 正例 health/tools/find + readonly health；8796 正负例/query-token 转换；8791 noauth `/mcp`、`/metrics`、`/` 均 401，错 token 401，合法 tools=28、`/metrics` 200、`/` 200；8792 noauth 401、合法 tools=28；8788 noauth 401 -32005 不回归。8794 壁纸控制台属非内核生态，未改动；8790 新观察到 `lemon-kernel-manager`（pid 25352）监听，仅记录、不改动。

## 2. A 计划彻底完善
### 2.1 conformance 失败项清理与归因
- 套件：官方 MCP conformance，requirements `2026-07-28`，profile=1；本地隔离 8788 夹具 19628 + node 认证代理 19629 注入 admin Bearer（不打印 token）。
- **前后对比**：基线 v1.32（`results_v133_base`）**Total 148 passed, 31 failed** → v1.33（`results_v133_final3`）**Total 156 passed, 29 failed**：成功 +8、失败 −2。
  - 修绿项：补齐 `server-json-schema-2020-12` 夹具（`json_schema_2020_12_tool`：`$schema`、`$defs.address.$anchor`、`allOf` 内嵌 `anyOf`、`if/then/else`、`additionalProperties:false`；`tools/list` profile 追加 `test_missing_capability`）→ 8 项全绿；`server/discover` 移除 v1 风格 `capabilities.tasks:{}`（保留 `extensions.io.modelcontextprotocol/tasks`），`tasks-extension-advertised` 转绿，tasks 扩展由 33 失败降为 24。
- **剩余 29 失败的逐项归因（0 未知失败）**：全部为报告标注 **"Not scored for 2026-07-28"** 的扩展/pending 场景，不影响计分核心：
  - 24 项为未实现的 draft **tasks extension**（`tasks-lifecycle` 7、`tasks-request-headers` 3、`tasks-request-state-removal` 1、`tasks-mrtr-input` 3、`tasks-dispatch-and-envelope` 3、`tasks-wire-fields` 3、`tasks-capability-negotiation` 2、`tasks-required-task-error` 1、`tasks-mrtr-composition` 1；`tasks-status-notifications` 0/0）。
  - 5 项为 **pending** `http-custom-header-server-validation`（`x-mcp-header` server validation，尚未定稿；无该头部工具故不可测）。
  - 计分核心场景 **0 失败**；不宣称「全绿」。

### 2.2 生产沙箱 strict（client/readonly）
- 影子 8899：v1.33 二进制 + `LEMON_SBX_MODE=off`、`LEMON_SBX_CLIENT_MODE=strict`、`LEMON_SBX_READONLY_MODE=strict`、`LEMON_SBX_TOTAL_MEM_MB=8`；`shadow_strict_test_v133.py` **PASS=32 FAIL=0**。覆盖：版本 1.33.0；role_policy strict；strict 下合法 `file_cat` 世界可读文件通过、readonly `id -u`=65534 nobody、`/proc/self/status` Seccomp=2、seccomp 禁 socket、敏感路径/写/执行仍拒；内存软限在活跃树 RSS ≥ 阈值时拒绝新 spawn 且 `spawns_exceeded>=1`、`kills=0`，退出后恢复；审计链 valid；测后清理 8899。
- 生产灰度：经 admin `kernel/sandbox set` 一步持久化 `client_mode=strict`、`readonly_mode=strict`、`total_mem_mb=512`；`gray_strict_v133.py` **PASS=13 FAIL=0**：
  - `/sandbox` `role_policy`: client=strict、readonly=strict；admin=base 不变；`config.total_mem_mb=512`；`memory.soft_limit_enabled=true`、`kills=0`。
  - 合法调用不误伤：client `file_cat /system/etc/hosts` 200 内容正常；`file_head` 仍按既有 client 只读白名单拒绝（政策未放宽，非 strict 误伤）；错误 token 401；敏感路径/写/`tx_exec` 仍拒；审计链 valid。
  - strict 角色预设（client/readonly 生效）：`cpu_s=2`、`as_mb=16384`、`data_mb=64`、`mmap_mb=128`、`nproc=16`、`nofile=64`、`fsize_mb=16`、`seccomp=3`、`uid=65534`、`ns=1`。
  - **一键回退**：`rollback_strict_v133.py` 实测 OK（回到 client/readonly=standard、total_mem_mb=0、soft=false、kills=0），随后重新应用灰度为 strict+512。
  - 配置双备份：`sandbox.conf.bak_261220_pre_gray` + `backup_cfg_history/261220_pre_gray/sandbox.conf.bak` + `_tmp_lc/v133/sandbox.conf.bak_pre_gray`（md5 均为 `0d7848f45dad70a75a22d1fde7b24215`；改前 md5 一致）。

### 2.3 内存软限（total_mem_mb）
- 从 v1.31 的 0=仅记账改为生产启用 **512 MB 软限**（合理安全区间：live 观测 `rss_peak_kb≈38.8MB`（38848 KB），512MB 约 13× 峰值、远低于手机内存；并发大任务时只拒绝新 spawn，不杀已运行进程）。
- 行为口径：`/proc/<pid>/smaps_rollup` 树 RSS 约 100ms 采样 + children/PPid fallback；`total_rss >= total_mem_mb` 时拒绝 **新** spawn（exit 126 + 审计 `sandbox_memory_exceeded`），`kills` 恒 0；不是 cgroup/VM 硬限，也不是精确总量上限。
- 影子以极低阈值（8MB / 复测 1MB）验证拒绝新 spawn、`spawns_exceeded>=1`、持有者未被杀、退出后恢复；生产灰度 `total_mem_mb=512`、soft enabled、`kills=0`、`spawns_exceeded=0`（未触发拒绝）。

### 2.4 env token 吊销 / TTL 全入口一致
- 新增 env client token 元数据 `created_ms/expires_ms/ttl_ms[8]`；`l1_auth_role_of` 对 env token 增加 revoked 与 expiry 拒绝（`auth_expired_denied++`、审计 `token_expired`）；`l1_load_cred_meta` / `l1_cred_meta_set` 同步 env 元数据；`l1_load_credentials` 重置。
- `/tokens` 包含 env token 条目（name/role=client/source=env/fp/created/expires/ttl/expired/revoked；不输出明文），admin/creds 增加 revoked；`lifecycle` 变为 `revoke_scope=all_credentials`、`ttl_scope=all_credentials`、`env_revoke=true`、`env_ttl=true`、`env_rotate=restart_required`；`/metrics` 的 `token_lifecycle` 同步。
- `kernel/token set_ttl` 可定位 env token；`revoke/unrevoke` 可按名对 env token 写入/移除 `token_revoked.txt`（admin env token 仍拒绝 rotate）；L2 `action=revoke` 新增 `l2exec_env_token_for_raw`，env/file token 均可吊销（不再报 `unsupported_env_token`；审计 object 记录 name/fp，不写明文）。
- **边界（如实）**：env token 的轮换需通过进程重启并更换环境变量完成（`env_rotate=restart_required`）；env admin token 的 API `rotate_admin` 仍拒绝；吊销与 TTL 在 GET / MCP / kernel / L2 入口一致生效。

### 2.5 L2 enforce 与指标
- 生产 L2 enforce 启用 2 条规则：`opencap_sensitive`（`file_write_text,file_delete,file_remove` deny）与 `cap_deny`（`kernel/exec,kernel/shell` → `quarantine_session`）；**observe 余项 = 0**（无待灰度 observe 规则），`kills=0`；生产探针快照 `observe=0`、`applied/denied` 均生效、`whitelist_denied` 计数正常，审计链 valid。
- `bpf_stale_events` 来源解释（源码 sbx/watch 事件 reconciliation，约 6105–6116 行）：事件对应 PID 的 `start_ticks==0` → `bpf_pid_mismatch++` 且 `bpf_stale_events++`；事件 ktime 换算 tick 早于进程 `start_ticks` → `bpf_ktime_stale_events++` 且 `bpf_stale_events++`。基线 live 244 = `pid_mismatch=244` + `ktime_stale=0`，属事件到达时 ATCB 尚未建立跟踪/启动 tick 的时序对账计数，不是内核异常或丢事件（`untracked_events` 为独立计数）；本轮无 bpf loader/模块/pinned maps 改动。

## 3. 验证摘要（2026-12-20）
- **本地单测**：`test_v133_local.py` **PASS=93 FAIL=0**（env token 存在/list、TTL 生效/清零、revoke/unrevoke、L2 revoke env token、文件 token 轮换对 GET/MCP/kernel 立即生效、L2 规则触发 revoke 等）；`test_v133_sandbox.py` **PASS=17 FAIL=0**（strict 配置/禁 socket/软限拒绝新 spawn/`spawns_exceeded>=1`/`kills=0`/恢复）。
- **ASAN+UBSAN**：local **93/0**、sandbox **17/0**，sanitizer 报告 0；fuzz `test_v1160_fuzz.py --asan` **cases=334 bad=0 alive=True SANITIZER_REPORTS=0**。
- **conformance**：`156 passed / 29 failed`（基线 `148/31`；29 全为 unscored extension/pending，计分核心 0 失败；详见 §2.1）。
- **P0 端口 live**：`test_ports_live.py` **26/0**；8791/8798 noauth 与 wrong token 均 401，合法调用 200；8788 noauth 401 -32005 不回归。
- **影子 8899**：`shadow_strict_test_v133.py` **32/0**（strict+软限+安全负例+审计）。
- **真机受控验收 8788**：`device_accept_v133.py` **PASS=61 FAIL=0**：版本 1.33.0（build `Dec 20 2026 21:00:06`）；`/readyz` 1322/417 ready；`/tokens` lifecycle `env_revoke=true env_ttl=true revoke_scope=all_credentials ttl_scope=all_credentials`；开放 GET 无 token/secret；保护 GET 匿名/client 401、admin 200；`/watch` 脱敏+详情 403；生产 2 角色×6 读工具×8 敏感路径=96 用例全拒/需确认、`leak=False`；client `tx_exec`/写/kernel 全拒；Origin/OPTIONS 403；审计链 valid。
- **门禁 quick**：**0/5 FAIL 全绿，RC=0**（报告 `20261220-210430-内核门禁.txt`）：SEG1 21/21；SEG2 防空转 792 PASS/0 FAIL（401 文件，70 WARN）+ 固定 1032/1032 + 变体 100/100；SEG3 130/130 + 6/6 + 35/35 + 21/21；SEG4 插件 1316 在位/真调只读 12/0 FAIL、4B issues 0、4C 30/0、4D 179/0、4E SECFAIL 0；SEG5 100/100 22.0s 收尾存活。
- **门禁 full**：**0/5 FAIL 全绿，RC=0**（报告 `20261220-210619-内核门禁.txt`）：SEG1 21/21；SEG2 792/0 + 1032/1032 + 1000/1000；SEG3 130/130 + 6/6 + 35/35 + 21/21；SEG4 1316 在位/真调只读 12/0 FAIL、4B issues 0、4C 30/0、4D 179/0、4E SECFAIL 0；SEG5 700/700 131.9s 收尾存活。
  - 说明：门禁由 root shell 的 `setsid sh run_gate_*.sh` 执行，wrapper 显式导出 Termux `PATH/LD_LIBRARY_PATH`（否则 SEG4D/4E 直接调用 `python3` 报 `No such file or directory` 导致误 FAIL）；门禁本体脚本未改动语义。
- **部署**：`DEPLOY_OK`；v1.32.0 → v1.33.0；双备份 `lemoncore.bak.261220_pre_v133f`、`backup_bin_history/261220_pre_v133f`、`LemonCore.c.bak_261220_pre_v133f`、配置 `.bak_261220_pre_v133f`；`protect_self` 临时 N 写入后恢复 **Y**；supervisor 已 relaunch；源码回写 md5 `3624f455846dfefa33692d38f2c0e3d9`；生产 `/version`=1.33.0（build `Dec 20 2026 21:00:06`、pid 29222、`/readyz` 1322/417 ready=true）；旧 v1.32.0 可回滚。
- **灰度后状态**：client/readonly=strict；total_mem_mb=512；soft_limit_enabled=true；kills=0；配置已持久化到 `/data/adb/lemon_core/sandbox.conf`；回退脚本已实测。

## 4. soak 状态（不宣称完成）
- v1.32/v1.33 共享 24h soak deadline **1797792840**（2026-12-21 02:54 CST）；本报告撰写时（2026-12-20 21:xx CST）**尚未到点**，不宣称 24h/72h soak 完成。
- 已部署 `soak_guard_v133.sh` / `soak_watchdog_v133.sh` / `soak_on_24h.sh`（旧脚本备份 `.bak_pre_v133`）：到点先运行 `soak_stats.py` 生成 v1.32.0 分段统计并追加到手机交接文档（同时保留 `/data/小柠檬资源/_tmp_lc/v133/soak_stats_24h_v132.txt`），然后自动切入 **72h 持续观测**，新截止 epoch **1798052040**（2026-12-24 02:54:00 CST）；到点前 guard 仍按 24h deadline 采样。

## 5. 边界与遗留（不夸大）
- conformance 仍有 29 个 **unscored** extension/pending 失败（24 tasks draft extension + 5 pending x-mcp-header），非计分核心；不宣称全绿。
- strict 角色按设计降权 uid=65534 + seccomp net/危险系统调用 + mount ns；client 只读白名单保持不变（`file_head` 等不在白名单的工具仍拒绝，这是策略非 strict 误伤）；读到 root-only 0600 文件的合法需求需走 admin 通道。
- 内存软限是记账+拒绝新 spawn 的软配额，不是 cgroup 硬限；`kills` 恒 0。
- env token 轮换需重启换环境变量；env admin 的 rotate API 仍不支持；TTL/吊销全入口一致。
- 8790 新观察到 `lemon-kernel-manager`（pid 25352）监听，仅记录未核实未改动；8794 非内核未动。
- L3 内核态强制 **NO-GO** 不变；无内核态强制；红线不变：不碰 boot/AVB/dm-verity/SELinux、不改 lemonbpf loader/模块/pinned maps、不自动杀进程、纯 C 单文件无外部依赖、对外发布脱敏。
