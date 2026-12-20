# LemonCore v1.33.0 升级报告（2026-12-20）

## 0. 结论
v1.33.0 完成 A 计划彻底完善 + 安全闭环并部署生产 8788：P0 8791/8798 无鉴权 root 工具面统一 Bearer 并 live 26/0 通过；conformance 148/31→156/29（剩余全 unscored、0 未知失败）；strict 沙箱+512MB 软限生产灰度 13/0 且回退实测 OK；env token revoke/TTL 全入口一致；L2 observe 余项 0；quick/full 门禁双 0/5 FAIL。24h soak 未到点，不宣称完成，已自动轮转 72h 至 1798052040。

## 1. P0 安全收口（8791/8798）
### 发现/修复
- 8791 本机口（`slim_proxy_v190.py`，start_current glob 实际选 v190）原 `_auth_scope` 恒 root、上游注入 token；v1.33 改为 Bearer-only：热读 `.tokens.json` 的 unlimited/revoked/root/write/readonly 与 `SLIM_TOKEN`，`do_GET/do_POST` 最前 `_auth_ok`，无/错 token 401 `{"error":"unauthorized"}` + `AUTH_DENY(401)` 日志；`/messages` SSE 已鉴权 session 回退；scope 回退 `none`；工具列表未知 scope fail-closed rank 0。v200 同步补丁但未被 start_current 选中。临时端口自测 8/0；生产重启 slimproxy pid 12570→17001。
- 8798 `rest_bridge_8798.py` 原 /rest 未鉴权且自动注 root token；v1.33 全部 `/rest/*` 强制 Bearer，noauth `/rest/health`、`/rest/tools`、`/rest/openapi.json`、`/rest/call` 全 401 `{"ok":false,"error":"unauthorized"}`；合法 token health/tools(28)/find 200；readonly health 200；不再无鉴权注入 token；pid 32295。
- 本机合法调用方（lemon_mcp.py、slim 门面、门禁脚本、skill 路径）走带 token 路径；token 运行期读 0600 文件、不写明文到日志/发布物。
- 8794 壁纸控制台非生态未动；8790 新观察到 `lemon-kernel-manager` pid 25352 监听，仅记录；8796 仅回归通过。

### 验证
- `test_ports_live.py` **PASS=26 FAIL=0 TOTAL=26**：8798 负例 5 项 + 正例；8791 noauth `/mcp`、`/metrics`、`/` 401，wrong token 401，valid tools=28、metrics 200、/ 200；8792 noauth 401、valid tools=28；8788 noauth 401 -32005 不回归；INFO 8788 用 slimproxy root token 仍 401 属正常（不同凭据域）。

## 2. conformance 清理
- 环境：官方 conformance，requirements `2026-07-28`，profile=1；本地隔离 8788 19628 + node 代理 19629 注入 admin Bearer。
- 基线 v1.32 `results_v133_base`：**148 passed / 31 failed** → v1.33 `results_v133_final3`：**156 passed / 29 failed**（+8 成功、−2 失败）。
  - 修绿：JSON Schema 2020-12 夹具（`$defs.address.$anchor`、`allOf` 内嵌 `anyOf`、`if/then/else`、`additionalProperties:false`）→ `server-json-schema-2020-12` 8/8；`server/discover` 去掉 v1 风格 `capabilities.tasks:{}` 保留 extension → `tasks-extension-advertised` 转绿、tasks 失败 33→24。
- 剩余 29 项全部 **Not scored for 2026-07-28**：
  - 24 项 draft tasks extension：`tasks-lifecycle` 7、`tasks-request-headers` 3、`tasks-request-state-removal` 1、`tasks-mrtr-input` 3、`tasks-dispatch-and-envelope` 3、`tasks-wire-fields` 3、`tasks-capability-negotiation` 2、`tasks-required-task-error` 1、`tasks-mrtr-composition` 1。
  - 5 项 pending `http-custom-header-server-validation`（x-mcp-header server validation 未定稿/无工具不可测）。
  - 计分核心场景 0 失败；**0 未知失败**；报告不宣称全绿。

## 3. strict 沙箱与内存软限
- 影子 8899：v1.33 二进制 `lemoncore_v133`（md5 `248dce4ffc460e55090c219d799ac6b5`）+ 独立 state/plugins；client/readonly strict、`LEMON_SBX_TOTAL_MEM_MB=8`；`shadow_strict_test_v133.py` **32/0**：strict 下 readonly `id -u`=65534、Seccomp mode 2、socket 被禁、合法 world-readable `file_cat` 通过、敏感路径/写/执行拒；软限以 1MB 阈值验证活跃 `sleep` 持有 1.6s 时新 spawn 被拒、`spawns_exceeded>=1`、`kills=0`、退出恢复；审计链 valid；测后 8899 清理。
- 生产灰度：`gray_strict_v133.py` **13/0**；设置 `client_mode=strict`、`readonly_mode=strict`、`total_mem_mb=512`；`/sandbox` role_policy client/readonly=strict、admin=base；config total=512、memory soft_limit_enabled=true、kills=0、spawns_exceeded=0、rss_peak_kb=38848。
  - strict 预设：cpu_s=2、as_mb=16384、data_mb=64、mmap_mb=128、nproc=16、nofile=64、fsize_mb=16、seccomp=3、uid=65534、ns=1。
  - 合法调用：client `file_cat /system/etc/hosts` 200；`file_head` 仍按既有 client 只读白名单拒绝（策略不变，非 strict 误伤）；wrong token 401；敏感路径/写/`tx_exec` 拒；审计 valid。
  - 回退：`rollback_strict_v133.py` 实测 `ROLLBACK RESULT OK client=standard readonly=standard total_mem_mb=0 soft=False kills=0`，随后重跑灰度恢复 strict+512。
  - 配置双备份：`sandbox.conf.bak_261220_pre_gray`、`backup_cfg_history/261220_pre_gray/sandbox.conf.bak`、`_tmp_lc/v133/sandbox.conf.bak_pre_gray`，md5 `0d7848f45dad70a75a22d1fde7b24215`（与改前一致）。

## 4. env token revoke / TTL
- 代码：新增 env token `created_ms/expires_ms/ttl_ms[8]`；`l1_auth_role_of` 增加 revoked/expired 拒绝（`auth_expired_denied++`、审计 `token_expired`）；`l1_load_cred_meta`/`l1_cred_meta_set` 同步、`l1_load_credentials` 重置；`l1_tokens_json` 新增 env 条目（name/role=client/source=env/fp/created/expires/ttl/expired/revoked；admin/creds 增 revoked）；lifecycle 更新为 `revoke_scope=all_credentials ttl_scope=all_credentials env_revoke=true env_ttl=true env_rotate=restart_required`；`/metrics token_lifecycle` 同步。
- `kernel/token set_ttl` 可查找 env token；`revoke/unrevoke` 对 env token 写/移除 `token_revoked.txt`（env admin 仍拒）；L2 `action=revoke` 新增 `l2exec_env_token_for_raw`，env/file token 均可吊销（不再 `unsupported_env_token`；审计 object 仅 name/fp）。
- 本地 `test_v133_local.py` **93/0** 覆盖 env token 列表/TTL 生效与清零/revoke-unrevoke/L2 revoke env token/文件 token 轮换立即生效等；`test_v133_sandbox.py` **17/0**；ASAN+UBSAN **93/0 + 17/0** 报告 0；fuzz **334/0/0**。
- 边界：env token 轮换需进程重启换环境变量（`env_rotate=restart_required`）；env admin rotate API 仍拒；吊销/TTL 在 GET/MCP/kernel/L2 全入口一致。

## 5. L2 与指标
- 生产 `/l2/enforce`：enabled=true、mode=enforce、2 规则（`opencap_sensitive` file_write_text/file_delete/file_remove deny；`cap_deny` kernel/exec,kernel/shell quarantine_session）；observe 余项=0，kills=0；探针快照 `observe=0`、applied/denied 生效、whitelist_denied 计数正常、审计链 valid。无稳妥 observe 规则需灰度。
- `bpf_stale_events` 来源：源码 sbx/watch reconciliation（约 line 6105–6116）：事件 PID `start_ticks==0` → `bpf_pid_mismatch++` & `bpf_stale_events++`；事件 ktime tick 早于进程 `start_ticks` → `bpf_ktime_stale_events++` & `bpf_stale_events++`。基线 live 244 = pid_mismatch 244 + ktime_stale 0，说明事件到达时 ATCB 尚未跟踪/启动 tick 未建立（时序对账），不是内核异常/丢事件；`untracked_events` 独立计数。未动 bpf loader/模块/pinned maps。

## 6. 真机验收、门禁与部署
- 真机 `device_accept_v133.py` **61/0**（内容见 README §3）。
- 门禁 quick：**0/5 FAIL RC=0**（报告 `20261220-210430-内核门禁.txt`）；full：**0/5 FAIL RC=0**（报告 `20261220-210619-内核门禁.txt`）；数字见 README §3。注：wrapper 导出 Termux PATH/LD_LIBRARY_PATH 修复 SEG4D/4E 直接调用 python3 找不到的环境问题（首次 quick 曾因此 seg4 FAIL；门禁本体未改）。
- 部署 `deploy_v1330.sh`：`DEPLOY_OK`；v1.32.0→1.33.0；双备份 `pre_v133f`（core/bin history/LemonCore.c/配置）；`protect_self` 临时 N→恢复 Y；supervisor relaunch；源码回写 `/data/adb/lemon_core/LemonCore.c` md5 `3624f455846dfefa33692d38f2c0e3d9`；生产 `/version` 1.33.0 build `Dec 20 2026 21:00:06`、pid 29222、`/readyz` 1322/417 ready=true；旧 v1.32.0 可回滚。

## 7. soak 与遗留
- 24h deadline `1797792840`（2026-12-21 02:54 CST）撰写时未到点，**不宣称完成**；已部署 phase-aware `soak_guard_v133.sh`/`soak_watchdog_v133.sh`/`soak_on_24h.sh`（旧 v127 脚本备份 `.bak_pre_v133`），到点先运行 `soak_stats.py` 写 v1.32 分段统计到手机交接文档并输出 `soak_stats_24h_v132.txt`，随后切入 72h 持续观测，新截止 **1798052040**（2026-12-24 02:54:00 CST）；未到新截止不宣称完成。
- 遗留/边界：conformance 29 unscored extension/pending；strict 降权后 root-only 文件需 admin 通道；软限为拒绝新 spawn 的软配额非硬限；env token 轮换需重启；8790 新监听仅记录；8794 未动；L3 NO-GO 不变；红线不变。
