# 小柠檬内核 LemonCore（开源发布）

**最新发布：LemonCore v1.35.0**（2026-12-20）— file client token 热轮换收尾（`rotate_client` 真机 25/0，旧 401/新全入口 200，无需重启）；`/sandbox` 增加软限命中/活跃 spawn 峰值/按角色内存可观测字段；性能复核（m1121 median 2.969s、watchd CPU 0.42%、启动 P95 14.45ms/工具 P95 123.18ms）；认证/HTTP/JSON/路径穿越/并发安全负例 shadow 59/0 + production 50/0 = 109/0；conformance 156/29（29 unscored）；灰度前后 quick/full 四次门禁 RC=0；soak 24h 未到点不宣称完成。

## 最新版本（v1.35.0）
- Release：https://github.com/326486/lemon-kernel-opensource/releases/tag/v1.35.0
- 发布目录：`releases/v1.35.0/`
- 源码 md5 `2fe5c857bcc3a80d91bd65012bc9c9ba`（649125 B，纯 C 单文件，生产 0600）；生产二进制 md5 `c54bbb70fa32ad711479b99fb64ab578`（486744 B，aarch64，build `Dec 20 2026 22:53:14`，NDK r28c -O2）。
- **rotate_client 热轮换**：`kernel/token action=rotate_client name=<file client>`（admin 调用）仅支持 file role=0 client token（admin/env/readonly/未知负例明确）；flock + tmp O_EXCL 0600 + fsync + rename 原子改写 `.l1_client_tokens`（保留其他行/剥离旧后缀/失败不截断），64-hex 新 token、内存/TTL 更新；同步 `.tokens.json write`（root/readonly/unlimited/revoked 不动、0600）；`/tokens`+`/metrics` lifecycle `file_rotate=hot file_rotate_scope=all_credentials`；审计只记指纹无明文。真机 `rotate_client_v135.py` **25/0**：old fp `b2a31a1c6292`→new fp `b0500c19a57d`，旧 write fp `20fb5dce3bbf`；8788 old 401/新 MCP 200 tools=69、strict client `file_cat` 允许、`kernel/diag` new 仍 -32005；8791/8792 `/mcp` 与 8798 `/rest/health` `/rest/tools` old 401/新 200；旧 write 全 401；`protect_self` 临时 N→恢复 Y；备份 0600。
- **/sandbox 可观测**：新增 `active_spawns_peak`、`soft_limit_hits`、`last_soft_reject_ms`、`last_soft_reject_total_kb`、`last_soft_reject_limit_mb`、`role_memory.client/readonly/admin`（active/active_peak/rss_peak_kb）；软限拒新 spawn 同步计数、kills=0。本地/ASAN sandbox **33/0**（M19-M23）；影子 strict **71/0**；生产观测 `active_spawns_peak=1`、`role_memory.client.active_peak=1`、`rss_peak_kb=total_rss_peak_kb=19592`、`soft_limit_hits=0`、`spawns_exceeded=0`、`kills=0`（内置 file_cat 不触本地 spawn 的边界口径，影子已实测软限命中）；seccomp/strict 进一步收紧仅影子评估，未改生产策略/预设。
- **性能复核**：m1121 10 轮 **10/10**，延迟 `[2.918, 2.97, 2.976, 2.985, 2.928, 3.005, 2.932, 2.977, 2.968, 2.968]`，median **2.969s** max **3.005s**（v1.31 基线 2.952s/3.010s；v1.33 无记录）；watchd CPU **0.42%**（600.0s，max interval 0.45%，RSS 6244–6244 KB，fds max 12，Δsamples 374；v1.31 基线 0.592%/0.667%/RSS 5448–5576/fds12/Δ372，v1.33 无记录）；隔离启动 15/15 P95 **14.45ms**（median 12.43ms），生产 strict client `file_cat` 150/150 P95 **123.18ms**（median 113.31ms）（新基线，无历史同口径）；m1121 较 v1.31 +0.017s 持平，watchd CPU 更低、fds 持平，RSS 高约 0.7MB（如实记录）；无延迟/CPU 回退。
- **安全负例/fuzz**：`security_fuzz_v135.py` 影子 59/0 + 生产 50/0 = **109/0**；anon/错/畸形 Authorization 全部 401，TTL 1ms 过期 401/清零 200、revoke 401/unrevoke 200、旧 rotate token 401；raw 8KB URL 414、64KB header 200、坏行 404、非法/负/超大 CL 400/400/413、1MB body 无 5xx、9 组畸形 JSON <500；路径穿越 132 案例无 5xx/无泄漏/存活（客户端穿越 `.l1_admin_token` 得 `[denied]`）；4 种非法 Origin POST/OPTIONS 403；并发 20×12=240 无 5xx；生产 audit valid、alive。
- **验证数字**：本地 `test_v135_local.py` **160/0**、`test_v135_sandbox.py` **33/0**；ASAN+UBSAN 同两套 160/0、33/0、报告 0；fuzz 334 bad=0 SANITIZER_REPORTS=0 alive=True；conformance **156/29**（29 unscored，不称全绿）；影子 71/0；真机 `device_accept_v135.py` **65/0**；rotate 25/0；端口 28/0；只读 26/0；灰度 13/0。
- **门禁/部署**：pre-gray quick `20261220-230018-内核门禁.txt` RC=0、full `20261220-230058-内核门禁.txt` RC=0；post-gray quick `20261220-230203-内核门禁.txt` RC=0、full `20261220-230242-内核门禁.txt` RC=0（均 0/5 FAIL）。`DEPLOY_OK`（v1.34.0→1.35.0），双备份 tag `261220_pre_v135`（core/bin history/LemonCore.c/super/gate/配置）；`protect_self` N→**Y**；supervisor relaunch、probe_rc=0；生产 `/version` 1.35.0 build `Dec 20 2026 22:53:14` pid 18660、`/readyz` 1322/417 ready=true；旧 v1.34.0 可回滚。
- **soak**：24h deadline `1797792840`（2026-12-21 02:54 CST）撰写约 23:20 CST **未到点，不宣称完成**；guard/watchdog/collector 5807/5999/5812 未重启；部署采样连续 22:58:47 v1.34.0→22:59:47 v1.35.0，无缺口，audit_errors=0 kills=0；到点自动统计 v1.32 分段写交接文档并切 72h **1798052040**（2026-12-24 02:54 CST），未到新截止不宣称完成。
- **红线**：不碰 boot/AVB/dm-verity/SELinux/bpf loader/模块/pinned maps；不自动杀进程；纯 C 单文件；发布脱敏。

## v1.34.0（已发布）
- Release：https://github.com/326486/lemon-kernel-opensource/releases/tag/v1.34.0
- 发布目录：`releases/v1.34.0/`
- 源码 md5 `491bf244b8df522a526dfd007ec433b7`（637324 B，纯 C 单文件，生产 0600）；生产二进制 md5 `16c84cf0a52a41c0be2935a897b2001e`（478840 B，aarch64，build `Dec 20 2026 22:16:52`，NDK r28c -O2）。
- **令牌热轮换**：`token_override.conf`（0600，override>env，重启仍生效）；`kernel/token rotate_admin`（env→override；file→原子写 `.l1_admin_token`）与 `action=rotate name=<env client>`（64-hex，缓冲 64→96）；`/tokens`+`/metrics` lifecycle `env_rotate=hot env_rotate_scope=all_credentials`；revoke/TTL 全入口一致；审计仅 fp 无明文。真机 `token_rotate_v134.py` **18/0**：old fp `48a3159b0339`→new fp `38d3c9603055`，8788/8791/8792/8798/8796/MCP/kernel/L2 全部旧 401 新 200；`.tokens.json` root 原子同步、`.unlimited_token_doubao` 未动。
- **门禁与运维固化**：`lc_log_rotate.sh` >20MB 自动归档 toolout/watch_audit/osense_kill（实测 before_kb=18035、196 文件、truncated 2、l1_audit md5 `db3dca7458bbf623fff242701a4f13c0` 前后不变）；supervisor 每 300s 调用；`lc_super_probe_check.sh`（接受 `-32005/unauthorized`，3 次重试，unset LD_LIBRARY_PATH）进门禁 preflight 与验收；`deploy_v1340.sh` 校验/安装 super.sh（md5 `0ef7096300bee6e496c45620133b51c9`）、gate（md5 `98c5f5691de3123edbccc5f5efbedaad`）与 helpers。
- **沙箱/内存记账**：`total_rss_peak_kb` 新增；活跃 spawn 刷新（>80ms/<=0 重算树 RSS）；`total_mem_mb` 软限对所有活跃 spawn 生效并拒绝新 spawn；`test_v134_sandbox.py` **28/0**（并发双 30MB → 第三拒、peak 跟踪、两并发完成、kills=0、归零；多级子孙 24MB peak）；影子 8899 **49/0**；生产灰度 **13/0**（strict、512MB、soft enabled、kills=0、peak=18016 KB）；seccomp/uid 进一步收紧评估后保持现有 strict 预设。
- **端口/只读入口**：`test_ports_v134.py` **28/0**（8788/8791/8792/8798/8796 noauth/wrong 401 + valid 200）；8790 listener pid 28568 `lemon-kernel-ma` exe `/system/bin/app_process64` 无鉴权 tools/list 200，独立手机侧 manager 仅记录不改；8794 pid 19409 非内核未动；`readonly_surface_v134.py` **26/0**（resources/read、tasks/*、Origin evil/null 403、loopback 允许、/watch /metrics 无泄漏）。
- **conformance/审计尾项**：**156 passed / 29 failed**（与 v1.33 持平；29 全 unscored：24 draft tasks extension + 5 pending x-mcp-header；6 skipped/1 info；scored 0 失败、0 未知失败，不称全绿）。保留项：file client token 旋转需外部改写文件；env override 文件；8790 仅记录；L3 NO-GO 不变。
- **验证数字**：本地 `test_v134_local.py` **128/0**、`test_v134_sandbox.py` **28/0**；ASAN+UBSAN 同两套 128/0、28/0，报告 0；fuzz 334 bad=0 SANITIZER_REPORTS=0；conformance 156/29；影子 49/0；真机 `device_accept_v134.py` **65/0**；token 18/0；端口 28/0；只读 26/0；灰度 13/0；门禁灰度前 quick `20261220-222534-内核门禁.txt` RC=0、full `20261220-222617-内核门禁.txt` RC=0；灰度后 quick `20261220-222812-内核门禁.txt` RC=0、full `20261220-222857-内核门禁.txt` RC=0（均 0/5 FAIL，含 PREFLIGHT）。
- **部署**：`DEPLOY_OK`（v1.33.0→1.34.0）；双备份 tag `261220_pre_v134`（core/bin history/LemonCore.c/super/gate/配置）；`protect_self` N→**Y**；supervisor relaunch、probe_rc=0；生产 `/version`=1.34.0 build `Dec 20 2026 22:16:52` pid 3498、`/readyz` 1322/417 ready=true；旧 v1.33.0 可回滚。
- **soak**：24h deadline `1797792840`（2026-12-21 02:54 CST）未到点，**不宣称完成**；phase-aware guard/watchdog（pid 5807/5999 未重启）确认到点先统计 v1.32 分段写手机交接文档并切 72h **1798052040**（2026-12-24 02:54 CST）；部署跨版本采样连续 22:21:47 v1.33.0→22:22:47 v1.34.0，无缺口，audit_errors=0 kills=0。
- **红线**：不碰 boot/AVB/dm-verity/SELinux/bpf loader/模块/pinned maps；不自动杀进程；纯 C 单文件；发布脱敏。

## v1.33.0（已发布）
- Release：https://github.com/326486/lemon-kernel-opensource/releases/tag/v1.33.0
- 发布目录：`releases/v1.33.0/`
- 源码 md5 `3624f455846dfefa33692d38f2c0e3d9`（630603 B，纯 C 单文件，生产 0600）；生产二进制 md5 `248dce4ffc460e55090c219d799ac6b5`（474424 B，aarch64，build `Dec 20 2026 21:00:06`，NDK r28c -O2）。
- P0 安全收口：8791 slimproxy（实际生效 v190）改 Bearer-only（热读 `.tokens.json`/SLIM_TOKEN/revoked；无/错 token 401 + AUTH_DENY；SSE 回退鉴权；scope 回退 `none`；工具过滤 fail-closed）；8798 rest_bridge 全部 `/rest/*` 强制 Bearer（noauth 4 路径 + wrong 401，合法 token 28 工具 200，不再无鉴权自动注 root token）；调用方改走带 token 路径。`test_ports_live.py` **26/0**（含 8788 401 -32005、8796/8792 回归；8794 未动；8790 新监听仅记录）。
- A 计划：conformance 基线 148/31 → **156/29**（JSON Schema 2020-12 8/8、tasks 广告转绿；剩余 24 draft tasks extension + 5 pending x-mcp-header 均为 unscored，计分核心 0 失败、0 未知失败）；影子 8899 strict+软限 **32/0**；生产灰度 **13/0**：client/readonly strict（seccomp=3、uid=65534、ns=1、cpu=2、as=16384、data=64、mmap=128、nproc=16、nofile=64、fsize=16）、`total_mem_mb=512`、soft enabled、kills=0、spawns_exceeded=0；一键回退脚本实测 OK 后重应用；env token revoke/TTL 全入口一致（lifecycle `revoke_scope=all_credentials ttl_scope=all_credentials env_revoke=true env_ttl=true env_rotate=restart_required`；轮换需重启换 env，admin env rotate API 仍拒）；L2 enforce 2 规则、observe 余项 0、kills=0；`bpf_stale_events` 来自 sbx/watch 的 PID `start_ticks==0`（`bpf_pid_mismatch`）或 ktime 早于 `start_ticks`（`bpf_ktime_stale_events`）对账，基线 244 全为 pid_mismatch，非内核异常/丢事件。
- 验证：本地 `test_v133_local.py` 93/0、`test_v133_sandbox.py` 17/0；ASAN+UBSAN 同两套 93/0、17/0 报告 0；fuzz 334/0/0；conformance 156/29；P0 live 26/0；影子 32/0；真机 `device_accept_v133.py` 61/0（lifecycle env_revoke/env_ttl 实测、96 敏感路径矩阵 leak=False、审计 valid）；门禁 quick **0/5 FAIL RC=0**（`20261220-210430-内核门禁.txt`）、full **0/5 FAIL RC=0**（`20261220-210619-内核门禁.txt`，SEG5 700/700 131.9s 收尾存活；wrapper 需导出 Termux PATH/LD_LIBRARY_PATH）。
- 部署：`DEPLOY_OK`（v1.32.0→1.33.0）；双备份 `pre_v133f`（core/bin history/LemonCore.c/配置）；`protect_self` 临时 N→恢复 **Y**；supervisor relaunched；源码回写 md5 一致；生产 `/version`=1.33.0 build `Dec 20 2026 21:00:06` pid 29222、`/readyz` 1322/417 ready=true；旧 v1.32.0 可回滚；灰度配置双备份 `pre_gray`（md5 `0d7848f45dad70a75a22d1fde7b24215`）。
- soak：24h deadline `1797792840`（2026-12-21 02:54 CST）撰写时未到点，**不宣称完成**；已部署 phase-aware `soak_guard_v133.sh`/`soak_watchdog_v133.sh`/`soak_on_24h.sh`（旧 v127 备份 `.bak_pre_v133`）：到点先生成 v1.32 分段统计并追加手机交接文档，随后切入 72h 持续观测，新截止 **1798052040**（2026-12-24 02:54:00 CST）。
- 遗留：conformance 29 unscored extension/pending；strict 后 root-only 文件需 admin 通道；软限为拒绝新 spawn 的软配额非硬限；env token 轮换需重启；8790 新监听仅记录；L3 NO-GO 不变；红线不变。

## v1.32.0（已发布）
- Release：https://github.com/326486/lemon-kernel-opensource/releases/tag/v1.32.0
- 发布目录：`releases/v1.32.0/`
- 源码 md5 `84eec59969c722ad02b6ede2857e4bff`（626211 B）；二进制 md5 `8d3fce0c065b32751322a0f2289f1062`（470616 B，build `Dec 20 2026 20:19:21`）。
- P0 安全热修：8788 fail-closed 认证（匿名 401 -32005）、非 admin 敏感路径统一防线、admin confirm、/watch 脱敏、Origin/CSRF；BADFRIEND/CVE-2026-51936 与 BadUSB 对照；8791/8798 列为 v1.33 待办。
- 验证：本地 72/0；ASAN 72/0；fuzz 334/0；影子 55/0；真机 60/0；门禁 quick/full 全绿；`DEPLOY_OK`。

## 最新版本（v1.31.0）
- 生产二进制 md5 `6318dc5d95b1f1319fb4b7994b288b92`（941728 B，aarch64 静态，build `Dec 20 2026 19:42:41`）；源码 md5 `81f11b06417491b2e77922b7ff9c45fb`（618865 B，纯 C 单文件，生产权限 0600）。
- Release：https://github.com/326486/lemon-kernel-opensource/releases/tag/v1.31.0
- 发布目录：`releases/v1.31.0/`
- 新增：子进程树 RSS 观测（`/proc/<pid>/smaps_rollup`，回退 `/proc/<pid>/status` VmRSS；约 100ms 采样；Android 无 `children` 文件时用 `/proc/<pid>/stat` PPid 传递后代扫描兜底）；`/sandbox` 顶层 `memory` + `counters` 追加 `rss_kb_last/rss_peak_kb/spawns_exceeded/total_rss_kb/total_rss_mb/rss_samples`，`/metrics` 新增 `sandbox_memory`；`total_mem_mb`（0..65536，0=只记账）可经 `kernel/sandbox set total_mem_mb=<n>` 或 `LEMON_SBX_TOTAL_MEM_MB` 配置；超限只拒绝新工具 spawn（`exit_code=126` + 审计 `sandbox_memory_exceeded action=reject_new_spawn kills=0`），不杀已运行进程；`memory_policy` 明确「记账+软限，非 cgroup 硬限、非精确总量」。生产默认 `total_mem_mb=0` 只记账。
- 验证：本地 x86 `test_v131_local.py` **23/23 PASS**，ASAN+UBSAN 23/0 无报告，fuzz **334 用例 bad=0**；影子 8899 `shadow_role_l2_test_v131.py` **50/50 PASS**（96MB 子进程 RSS 峰值 103200KB；并发持有 total_rss 103136KB 时第二 spawn `[exit=126]` 拒绝、`spawns_exceeded=1`、审计 1 条、持有者未被杀、`kills=0`）；真机 `device_accept_v131.py` **10/10 PASS**（m1121 10/10 median **2.952s** max 3.010s；watchd observe 1600ms kills=0；7 pinned maps；readyz 1322/417）；生产 L2 `probe_l2_prod_v131.py` **9/0 PASS**（hits=2 applied=2 denied=2 quarantined=1 unquarantined=1 kills=0，审计 10294/10294 valid）；生产内存记账 `probe_mem_prod_v131.py` **8/0 PASS**（client spawn +1、samples +3、rss_peak_kb=118560、kills=0，审计 10295/10295 valid）；watchd CPU 长窗 600.0s 实测 **0.592%**（max interval 0.667%，rss 5448–5576 KB，fds max 12，watch_samples_delta 372；≤0.9% 不回退）。
- 门禁 quick：**0/5 FAIL 全绿**（报告 `20261220-194959-内核门禁.txt`；门禁前归档 `watch_audit.jsonl` 至 `archive_logs/`，外部轮转未删审计链，logs 11MB<20MB）；部署 `DEPLOY_OK`，`protect_self=Y`，旧版本 1.30.0 可回滚。
- 遗留：无内核态强制（L3 NO-GO 不变）；24h soak deadline `1797792840`（2026-12-21 02:54 CST）未到点，不宣称完成。

## v1.30.0（已发布）
- Release：https://github.com/326486/lemon-kernel-opensource/releases/tag/v1.30.0
- 发布目录：`releases/v1.30.0/`
- 源码 md5 `4dbc39c543dea83b77998238399bd7a3`（606631 B）；二进制 md5 `6959cb1771e07eb6309aee2e1982fe90`（932736 B，build `Dec 20 2026 18:22:44`）。
- 修复：L2 会话表并发竞态（`l2sess_lock()` 复用 `ns_lock` 自旋锁保护 find/add/del/thr_find/thr_set）；quarantine 表满淘汰最旧会话保持 32 条 + 审计 `quarantine_evicted_oldest` / `quarantine_table_error`；SB 动态缓冲 OOM fail-stop `_exit(70)` + 溢出检查 + cap 下限 8192；`lc_safe_save` fallback 并发复核无窗口。
- 验证：影子 35/35；真机 10/10（m1121 median 2.960s max 2.988s）；生产 L2 9/0（hits=2…kills=0，生产累计 hits=4 applied=4 denied=4 quarantined=1 unquarantined=1 kills=0）；门禁全绿 `20261220-183243`；`DEPLOY_OK`。

## v1.29.0（已补发）
- Release：https://github.com/326486/lemon-kernel-opensource/releases/tag/v1.29.0
- 发布目录：`releases/v1.29.0/`
- 源码 md5 `76a3ac5c2bb944283b7a52872fa152aa`（604769 B）；二进制 md5 `cbd59f993b55bff54597aaee2952b41d`（888896 B，build `Dec 20 2026 18:14:01`）。
- 定位：全面检测 bug 纯缺陷修复轮。clang 告警 17 条定性；clang --analyze 28 条诊断归 3 类；人工复核约 850 行 diff；x86 畸形请求 130+ 条存活。
- 修复：**P1** standard 档 nproc 不一致（`sbx_fill_mode(1)` 已 `nproc=0`，`sbx_apply_mode_defaults(1)` 与 `kernel/sandbox set mode=standard` 仍写 `nproc=64`，三处统一 `nproc=0`）；**P2** `LEMON_SBX_*` 13 处 getenv 二次读取改单次 + `>=0` 钳制；**P3** `/proc/`+`mem` 括号、删除 3 处死赋值、`kernel/execd` 纳入_admin 校验、注释嵌套修正。
- 验证：影子 8899 35/35；`device_accept_v129.py` 10/10（m1121 median 2.958s max 3.001s；watchd observe kills=0）；门禁 quick 0/5 FAIL 全绿（`20261220-181703`）；部署 `DEPLOY_OK`。

## 版本历史
- v1.28.0：审计闭环 + 角色化沙箱 + L2 enforce 端到端；Release https://github.com/326486/lemon-kernel-opensource/releases/tag/v1.28.0
- v1.27.0：m1121 延迟优化（2.965s）、watchd 0.767%、沙箱 mmap 单次 length 上限、守卫感知持久化、ATCB retained cap 256、soak 双层守护。
- v1.26.0：工具子进程内核原语沙箱（默认 off、影子 strict）、生产保守 L2 enforce 试点、watchd 0.895%、开机自启实测。
- v1.25.0：L2 策略执行闭环（observe-only 默认，显式 enforce deny/throttle/revoke/quarantine_session）。
- v1.24.0：token 生命周期、只读白名单 441/1322、watchd CPU 0.892%、soak 守护。
- v1.23.0：ATCB PID 复用修正、持久化 l2_policy/quota_rules/token_revoked。
- v1.22.0：L2-mini 事件策略 observe-only、配额。
- v1.21.0：token 文件、角色、supervisor、软件配额并发闸门。

## 红线
不碰 boot/AVB/dm-verity/SELinux/lemonbpf loader/内核模块/pinned maps；不自动杀进程（kills=0）；纯 C 单文件、无外部依赖；24h soak deadline `1797792840`（2026-12-21 02:54 CST）未到点前不宣称完成。
