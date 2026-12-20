# LemonCore v1.35.0

LemonCore 是 Android 上的纯 C 单文件内核观测/受控执行服务（本机 8788）。v1.35.0 收尾 file client token 热轮换（`rotate_client`，原子改写 0600 `.l1_client_tokens` + 同步 `.tokens.json write`，旧令牌立即失效、新令牌在 8788/8791/8792/8798/MCP/kernel/L2 生效，无需重启）；`/sandbox` 增加软限命中/活跃 spawn 峰值/按角色内存可观测字段；完成严格沙箱/热轮换后的性能复核、认证与 HTTP/JSON 定向安全负例/fuzz；soak 24h deadline 未到点如实保留。

附件（8 件套）：`LemonCore_v135.c`（md5 `2fe5c857bcc3a80d91bd65012bc9c9ba`，649125 B，0600）、`lemoncore_v135_aarch64` / `lemoncore_v135_prod`（同一生产字节，md5 `c54bbb70fa32ad711479b99fb64ab578`，486744 B，build `Dec 20 2026 22:53:14`，NDK r28c aarch64-linux-android28-clang -O2）、`lemon_full_v261220_public_v135.zip`、`MD5SUMS.txt`、`README.md`、`RELEASE_NOTES.md`、`UPGRADE_REPORT.md`。

## 1. file client token 热轮换（rotate_client，不重启）
- `kernel/token action=rotate_client name=<file client>`（调用者 admin）：仅允许 file role=0 client token；负例 name=admin → `-32602 use action=rotate_admin`，env token → `-32602 use action=rotate`，file readonly/admin → `-32602 rotate_client supports file client tokens only`，未知 → `-32004 not found`。
- 原子写 `.l1_client_tokens`（`<clientfile>.lock` flock，0600 严格校验，读最多 32KB，保留其他行如 readonly，剥离旧行 `|c=|e=|ttl=` 后缀，写 tmp O_EXCL 0600 + fsync + rename + fsync dir，失败只 unlink tmp 不截断原文件）；生成 64-hex 新 token，更新内存与 TTL 元数据；同步 `/data/lemonbrain/slimproxy/.tokens.json` 的 `write`（原子 tmp rename 0600，保留 root/readonly/unlimited/revoked 不动）；返回 `slim_sync=updated|skipped|failed`。
- `/tokens` 与 `/metrics` lifecycle 新增 `file_rotate=hot`、`file_rotate_scope=all_credentials`（与 env_rotate=hot 口径一致）；审计 `client_token_rotated` 只记 `old_fp/new_fp/source/slim_sync`，不出现明文。
- 真机验证 `rotate_client_v135.py` **PASS=25 FAIL=0**：old fp `b2a31a1c6292` → new fp `b0500c19a57d`；旧 file client 在 8788 MCP/kernel/L2/file_cat 立即 401，新 token 在 8788 MCP tools/list=200（69 工具）且 strict client file_cat 允许、kernel/diag 仍 client role denied -32005（非 admin）；8791/8792 `/mcp tools/list` 旧 401/新 200（24 工具）；8798 `/rest/health`、`/rest/tools` 旧 401/新 200；旧 `.tokens.json write`（fp `20fb5dce3bbf`）在 8791/8792/8798 均 401；`.l1_client_tokens`/`.tokens.json` 均 0600、新 token 生效、root/readonly/unlimited/revoked 未变；`/tokens`、`/metrics`、`l1_audit` 最近 500KB 无明文；audit chain valid；`protect_self` 临时 N 后恢复 **Y**；备份存 `backup_pre_client_rotate`（0600）。
- 回归：本地 `test_v135_local.py` 新增 rotate_client 正/负例、重启持久化、TTL 过期/清零、revoke/unrevoke、L2 revoke、无明文与 lifecycle；影子 8899 复验（见 §5）。

## 2. 性能与延迟复核（v1.35 对比 v1.31/v1.33）
- m1121 延迟基准（10 轮，生产 8788）：**10/10，median 2.969s，max 3.005s**；v1.31 基线 median **2.952s** max 3.010s（10/10）；v1.30 2.960s、v1.29 2.958s。v1.33 未留下现成 m1121 实测记录，不编造对比。
- watchd CPU 长窗（600s/60s 采样）：**0.42%（duration 600.0s，max interval 0.45%，RSS 6244–6244 KB，fds max 12，watch_samples_delta 374）**；v1.31 基线 **0.592%**（max interval 0.667%，RSS 5448–5576 KB，fds max 12，watch_samples_delta 372）。v1.33 未留下现成 watchd CPU 记录。
- 启动与工具调用 P95（新基线，v1.31/v1.33 无同口径数字）：隔离启动 15 轮 **15/15**，P50 **12.43 ms**、P95 **14.45 ms**、max **52.58 ms**；生产 8788 strict client `file_cat /system/etc/hosts` 150 轮 **150/150**，P50 **113.31 ms**、P95 **123.18 ms**、max **127.27 ms**。
- 结论：热轮换/严格沙箱改动未改变 watchd 扫描参数；m1121 median 2.969s 对 v1.31 2.952s 为 **+0.017s（约 +0.6%，噪声级持平）**、max 3.005s 对 3.010s 略低；watchd CPU 0.42% 对 0.592% **更低**（max interval 0.45% 对 0.667%），fds max 12 对 12 持平，watch_samples_delta 374 对 372 持平；唯一变化是 RSS 6244 KB 对 v1.31 5448–5576 KB 增加约 0.7MB（静态/记账结构增大，如实记录，未发现 CPU/延迟回退）。若后续出现回退将以本基线对比；性能脚本 `perf_v135.py`、`m1121_v135.py`、`cpu_long_v135.py` 复用。

## 3. 安全负例与定向 fuzz（报告）
- 工具：`security_fuzz_v135.py`；影子 8899（含状态变异：rotate/TTL/revoke/unrevoke）**59/0**，生产 8788（只读/负例，不改动生产 token 状态）**50/0**，合计 **109/0**。全程检查响应不含 admin/client/filec 令牌明文，最终 `/version` 1.35.0 存活，生产 audit chain valid。
- 认证负例：anon/空 Bearer/错误 token/`null`/512B/4096B 垃圾 token 均 401；`Basic`/`Token`/`BearerX`/`Bearer<无空格>` 畸形 Authorization 均 401；`/tokens` `/sandbox` `/audit/verify` `/l1` `/l2/enforce` anon+wrong 401；8791/8792/8798 wrong token 401；shadow TTL 1ms 过期 401→清零恢复 200、revoke 401→unrevoke 200、旧 file client rotate 后 401/新 200。
- HTTP/JSON 畸形：raw 8KB 长 URL 414、64KB 长 header 200（不崩溃）、坏请求行 404、非法/负数/999999999 Content-Length 400/400/413；1MB JSON body 正常处理无 5xx/无泄漏；9 组畸形 JSON（截断、非 JSON、数组、null、600 层嵌套、重复键、随机字节等）全部 <500、无泄漏、服务存活。
- 路径穿越（file_cat/file_head/file_read/file_find/text_search_regex/fs_file_grep）：2 角色 × 6 工具 × 11 条穿越/畸形路径 = **132** 案例，无 5xx、无 token 泄漏、服务存活；穿越到 `.l1_admin_token` 的 file_cat/file_read 客户端均返回 `[denied]`；严格沙箱内生产合法 `file_cat` 保持允许。
- CSRF/Origin：`http://evil.example`、`https://evil.example`、`null`、`file://` 的 POST `/mcp` 与 OPTIONS 均 403；并发 20 线程×12 混合请求（240 请求：version/anon tokens/admin MCP/client MCP）无 5xx、无泄漏、服务存活。详细逐项结果见 `v135work/evidence/security_{shadow,production}.json`。

## 4. /sandbox 可观测字段（内存记账）
- `SbxMetrics` 新增：`active_spawns_peak`、`soft_limit_hits`、`last_soft_reject_ms`、`last_soft_reject_total_kb`、`last_soft_reject_limit_mb`、`role_memory{client,readonly,admin}`（active/active_peak/rss_peak_kb）；`/sandbox.memory` 与 `/sandbox.counters` 输出；软限拒绝新 spawn 同时增加 `soft_limit_hits` 并记录最近拒绝详情，kills 恒 0。
- 本地 `test_v135_sandbox.py` **33/0**（新增 M19-M23：soft_limit_hits 与 spawns_exceeded 一致且 ≥1、active_spawns_peak≥1、last reject 详情、role_memory.admin peaks、kills=0）；ASAN/UBSAN 同套 33/0。影子 strict 8899 验证 soft_limit_hits/active_spawns_peak/last_reject/role_memory.client 且 kills=0；生产 `/sandbox`（性能/安全测试后）`active_spawns_peak=1`、`role_memory.client.active_peak=1`、`rss_peak_kb=total_rss_peak_kb=19592`、`soft_limit_hits=0`、`spawns_exceeded=0`、`kills=0`；生产内置 file_cat 不经过本地 spawn，因此计数为 0 属边界口径（shadow 关闭 builtin 后已实测软限命中）。
- seccomp/strict 进一步收紧评估：仅在影子验证，未改动生产角色策略/预设（生产 `client/readonly=strict`、`total_mem_mb=512`、`kills=0`），避免误伤 1300+ 工具面；保持现有 strict 预设并记录。

## 5. 验证摘要（2026-12-20 22:53 build）
- 本地：`test_v135_local.py` **160/0**；`test_v135_sandbox.py` **33/0**。
- ASAN+UBSAN：同两套 **160/0 + 33/0**，sanitizer 报告 0；fuzz `test_v1160_fuzz.py --asan` **cases=334 bad=0 alive=True SANITIZER_REPORTS=0**。
- conformance：**156 passed / 29 failed**（与 v1.34 持平；29 全 unscored：24 draft tasks extension + 5 pending x-custom-header；6 skipped / 1 info；scored 0 失败、0 未知失败，不称全绿）。
- 影子 8899：`shadow_strict_test_v135.py` **71/0**（strict、rotate_client 全链、TTL/revoke/L2、并发软限、v1.35 可观测字段、审计链）。
- 真机验收：`device_accept_v135.py` **65/0**；`rotate_client_v135.py` **25/0**；`test_ports_v135.py` **28/0**；`readonly_surface_v135.py` **26/0**；`gray_strict_v135.py` **13/0**；`probe_check` PASS。
- 安全：shadow **59/0** + production **50/0** = **109/0**。
- 门禁：pre-gray quick RC=0（`20261220-230018-内核门禁.txt`）、full RC=0（`20261220-230058-内核门禁.txt`）；post-gray quick RC=0（`20261220-230203-内核门禁.txt`）、full RC=0（`20261220-230242-内核门禁.txt`），均 0/5 FAIL。
- 部署：`DEPLOY_OK` v1.34.0→v1.35.0；双备份 tag `261220_pre_v135`（`lemoncore.bak.261220_pre_v135`、`backup_bin_history/261220_pre_v135/lemoncore.bak`、`LemonCore.c.bak_261220_pre_v135`、`lemoncore_super.sh.bak_261220_pre_v135`、`kernel_gate.sh.bak_261220_pre_v135`、配置备份）；`protect_self` N→**Y**；supervisor daemon relaunch，`probe_rc=0`；生产 `/version` 1.35.0 build `Dec 20 2026 22:53:14`、pid 18660（.core.pid 已同步 18660），`/readyz` 1322/417 ready=true；旧 v1.34.0 可回滚。

## 6. soak 衔接（未到点不宣称完成）
- 24h deadline **1797792840**（2026-12-21 02:54:00 CST）撰写时（约 23:20 CST）**未到点，不宣称完成**；marker `v133_24h_done` 不存在；`v1.32` 24h 分段统计尚未触发。
- guard pid 5807 / watchdog pid 5999 / collector pid 5812 未重启；v1.35 部署期间采样连续无缺口：22:58:47 v1.34.0 pid 3498 → 22:59:47 v1.35.0 pid 18660，`audit_errors=0 kills=0`；soak 行数 1201（23:07:47 样本）。
- 到点后既定自动逻辑：`soak_on_24h.sh` / `soak_guard_v133.sh` / `soak_watchdog_v133.sh` 先统计 v1.32 分段写回手机交接文档并生成 `soak_stats_24h_v132.txt`，再切 72h 截止 **1798052040**（2026-12-24 02:54:00 CST）；未到新截止不宣称完成。

## 7. 红线与边界
不碰 boot/AVB/dm-verity；不关 SELinux；不改 bpf loader/模块/pinned maps；不自动杀进程（kills=0）；纯 C 单文件无外部依赖；对外发布严格脱敏；负结果如实报；未到 soak 新截止不宣称完成。
