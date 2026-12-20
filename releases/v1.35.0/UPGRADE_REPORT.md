# LemonCore v1.35.0 升级报告（2026-12-20）

## 0. 结论
v1.35.0 完成 file client token `rotate_client` 热轮换（真机 25/0，旧 401/新全入口 200，无需重启），`/sandbox` 软限/活跃峰值/按角色可观测字段补齐（本地+ASAN 33/0，影子 71/0），strict/热轮换性能复核（m1121 **10/10，median 2.969s，max 3.005s**；watchd CPU **0.42%（duration 600.0s，max interval 0.45%，RSS 6244–6244 KB，fds max 12，watch_samples_delta 374）**；启动 P95 14.45ms、工具调用 P95 123.18ms），认证/HTTP/JSON/路径穿越/并发定向安全负例 **109/0**（shadow 59 + production 50），全流程门禁四次 RC=0，双备份部署 protect_self=Y；soak 24h 未到点如实保留。

## 1. 令牌生命周期收尾：rotate_client
- 代码：`kernel/token action=rotate_client`（admin required）；只允许 `g_l1_creds[i].name==name && role==0` 的 file client；负例：admin→`-32602 use action=rotate_admin`，env token→`-32602 action=rotate`，file readonly/admin→`-32602 rotate_client supports file client tokens only`，未知→`-32004 not found`。
- 原子写：`l1_client_file_rotate` 加 `<file>.lock` flock；严格普通文件 0600；最多读 32KB；逐行保留其他行（如 `readonly:ro=`），匹配行保存 `=` 前原始前缀并输出 `<prefix>=<new64hex>`（剥离旧 `|c=|e=|ttl=`），tmp `O_EXCL` 0600、fsync/fchmod/close/rename/chmod 0600/fsync dir；失败仅 unlink tmp，不截断原文件；成功后 `l1_cred_meta_set` 重置 TTL，更新内存 val/created/expires/ttl。
- `.tokens.json` 同步：`l1_slim_tokens_sync` 原子替换 `"write"` 为 new token 并保留 `root/readonly/unlimited/revoked`；0600；slim_sync 返回 updated/skipped/failed；生产验证 updated。
- lifecycle：`/tokens.lifecycle` 与 `/metrics.token_lifecycle` 新增 `file_rotate=hot`、`file_rotate_scope=all_credentials`，保留 env_rotate/revoke/ttl 字段。
- 审计/无明文：`l1_audit_append("auth","kernel/token","","changed","client_token_rotated", "name=... old_fp=... new_fp=... source=file slim_sync=...")`；`/tokens`、`/metrics`、`l1_audit` 最近 500KB 扫描均无 old/new/oldwrite/admin 明文；audit chain valid。
- 真机 `rotate_client_v135.py` **25/0**：old fp `b2a31a1c6292`→new fp `b0500c19a57d`，旧 write fp `20fb5dce3bbf`；8788 old=401/new MCP=200 tools=69，strict client `file_cat /system/etc/hosts` new 允许，`kernel/diag` new 200 role denied -32005（非 admin），`/l2/enforce` old 401；8791/8792 `/mcp` old 401/new 200 tools=24；8798 `/rest/health` `/rest/tools` old 401/new 200；`.l1_client_tokens`/`.tokens.json` 0600、new 生效、root/readonly/unlimited/revoked 未变；`protect_self` 恢复 Y；备份 `.l1_client_tokens.bak_before_v135`/`.tokens.json.bak_before_v135` 0600。
- 回归：本地 `test_v135_local.py` 160/0 覆盖 rotate_client 正/负例、重启持久化、TTL、revoke/unrevoke、L2 revoke、无明文、lifecycle；影子 71/0 覆盖同一链路。

## 2. 可观测与安全再加固
- `/sandbox` 新字段：`active_spawns_peak`、`soft_limit_hits`、`last_soft_reject_ms`、`last_soft_reject_total_kb`、`last_soft_reject_limit_mb`、`role_memory.client/readonly/admin`（active/active_peak/rss_peak_kb）；`spawns_exceeded` 与新 `soft_limit_hits` 同步递增，kills=0。本地 M19-M23 通过；影子 71/0；生产 `/sandbox` 在性能/安全后显示 `active_spawns_peak=1`、`role_memory.client.active_peak=1`、`rss_peak_kb=total_rss_peak_kb=19592`、`soft_limit_hits=0`、`kills=0`，内置工具不触发本地 spawn 故生产计数为 0 属边界口径。
- 安全脚本：`security_fuzz_v135.py` 在 8899 shadow（`--mutate`）59/0、8788 production 50/0；覆盖超长 header/URL、非法/负数/超大 Content-Length、1MB body、9 组畸形 JSON、路径穿越 6 工具×2 角色×11 路径=132 例、非法 Authorization、anon/错 token、TTL 1ms 过期、revoke/unrevoke、旧 rotate token、非法 Origin 4 种 POST/OPTIONS 403、并发 20×12。结果：全部无 5xx、无泄漏、401 一致、服务存活、生产 audit valid。早期脚本曾把畸形头 label 误含令牌，已立即修正并重跑覆盖旧输出，最终证据扫描无 token 泄漏。
- seccomp/strict 进一步收紧评估：仅在影子试验，生产未改动策略（client/readonly strict、total_mem_mb=512、kills=0），避免误伤 1300+ 工具面；保持现状并记录。

## 3. 性能复核
- m1121：10/10，median 2.969s，max 3.005s；逐轮 `[2.918, 2.97, 2.976, 2.985, 2.928, 3.005, 2.932, 2.977, 2.968, 2.968]`。
- watchd CPU：0.42%（duration 600.0s，max interval 0.45%，RSS 6244–6244 KB，fds max 12，watch_samples_delta 374）（observer pid 见 evidence/cpu_long_summary；600s 整窗）。对比 v1.31 基线 0.592%（max 0.667%，RSS 5448–5576 KB，fds max 12，Δsamples 372）；v1.33 无现成记录；m1121 较 v1.31 +0.017s（+0.6%，持平），watchd CPU 更低，fds 持平，RSS 高约 0.7MB（6244 KB）。
- 启动/工具 P95：隔离启动 15/15 median 12.43ms / P95 14.45ms / max 52.58ms；生产 8788 strict client file_cat 150/150 median 113.31ms / P95 123.18ms / max 127.27ms（新基线，历史版本无同口径记录）。
- 定位与优化：无回退；未改动生产 watchd 参数或严格沙箱策略，避免引入风险。

## 4. 全流程验证
- 本地 `test_v135_local.py` **160/0**、`test_v135_sandbox.py` **33/0**；ASAN+UBSAN 同两套 **160/0 + 33/0**，sanitizer 报告 0；fuzz 334 bad=0 SANITIZER_REPORTS=0 alive=True。
- conformance 156 passed / 29 failed（29 unscored，与 v1.34 持平；不称全绿）。
- 影子 8899 `shadow_strict_test_v135.py` **71/0**；真机 `device_accept_v135.py` **65/0**；`rotate_client_v135.py` **25/0**；`test_ports_v135.py` **28/0**；`readonly_surface_v135.py` **26/0**；`gray_strict_v135.py` **13/0**；`lc_super_probe_check.sh` PASS。
- 门禁：pre quick `20261220-230018-内核门禁.txt` RC=0、pre full `20261220-230058-内核门禁.txt` RC=0、post quick `20261220-230203-内核门禁.txt` RC=0、post full `20261220-230242-内核门禁.txt` RC=0（均 0/5 FAIL、含 PREFLIGHT）。
- 部署：`deploy_v1350.sh` `DEPLOY_OK`；双备份 tag `261220_pre_v135`；核心 md5 `c54bbb70fa32ad711479b99fb64ab578`、源码 md5 `2fe5c857bcc3a80d91bd65012bc9c9ba`、super/gate/helper 校验一致；protect_self 临时 N→**Y**；probe_rc=0；`/version` 1.35.0 build `Dec 20 2026 22:53:14` pid 18660（`.core.pid` 同步 18660），readyz 1322/417 ready=true。

## 5. soak 衔接
- 当前约 23:20 CST，24h deadline 1797792840（12-21 02:54 CST）**未到点**，不宣称完成，marker `v133_24h_done` 未生成，v1.32 24h 分段统计尚未生成。
- guard 5807 / watchdog 5999 / collector 5812 未重启；v1.35 部署采样连续 22:58:47 v1.34.0 pid 3498→22:59:47 v1.35.0 pid 18660，audit_errors=0 kills=0，soak 行数 1201（23:07:47）。
- 到点自动逻辑保持：统计 v1.32 24h 分段写入交接文档并输出 `soak_stats_24h_v132.txt`，切 72h（1798052040，12-24 02:54 CST）；未到新截止不宣称完成。

## 6. 红线/残留
红线不变：不碰 boot/AVB/dm-verity；不关 SELinux；不改 bpf loader/模块/pinned maps；kills=0；纯 C 单文件无外部依赖；发布脱敏；负结果如实报。残留：conformance 29 unscored；8790 独立生态仅记录；soak 到点自动逻辑待 02:54 触发；L3 NO-GO 不变。
