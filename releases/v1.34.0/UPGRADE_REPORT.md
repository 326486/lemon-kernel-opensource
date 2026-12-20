# LemonCore v1.34.0 升级报告（2026-12-20）

## 0. 结论
v1.34.0 完成 A 路线剩余 20% 收口并部署生产：token 热轮换真机 18/0（旧立即 401、新全入口 200、无重启）；日志自动轮转保 l1_audit 哈希链 + supervisor 探针回归入 preflight/验收/部署校验；多并发与多级子孙内存记账 28/0、软限拒新 spawn、kills=0；端口基线 28/0、只读面 26/0；conformance 156/29（29 unscored，0 未知失败）；灰度前后 quick/full 全 RC=0；部署双备份 protect_self=Y；soak 24h 未到点如实保留，采样跨版本连续。

## 1. 令牌热轮换
- 实现：env admin/client override 文件 0600（`token_override.conf`，override>env，重启持久化）；`rotate_admin` 对 file 源原子 rename `.l1_admin_token` 0600；`action=rotate name=<env client>` 更新内存/TTL/created/expires；token 缓冲 64→96 修复 64-hex 截断；`/tokens`/`/metrics` lifecycle `env_rotate=hot scope=all_credentials`；revoke/TTL 对新令牌全入口一致；审计仅 old/new fp/name，无明文。
- 验证：本地 `test_v134_local.py` 128/0 含 env admin rotate+重启持久化、env client rotate/TTL/revoke/L2、override 0600 无明文；影子 49/0；真机 `token_rotate_v134.py` 18/0：old fp `48a3159b0339`→new fp `38d3c9603055`，8788 GET/MCP/kernel/L2 + 8791/8792/8798/8796/mt 旧 401 新 200，`.tokens.json` root 原子同步 mtime 热加载，`.unlimited_token_doubao` 未动，审计链 valid 无明文。注意：file rotate 写入需要临时 `protect_self=N` 后恢复 `Y`（本次已执行并确认 Y）。

## 2. 门禁与运维固化
- 日志轮转：`lc_log_rotate.sh` 归档 toolout/watch_audit/osense_kill，保护 l1_audit；实测 before_kb=18035, toolout_files=196, truncated=2, l1_audit md5 `db3dca7458bbf623fff242701a4f13c0` 前后不变；supervisor 每 300s 调用；门禁 preflight 自动调用。
- supervisor 探针：脚本接受 `-32005/unauthorized`，新增 `lc_super_probe_check.sh`（3 次重试，unset Termux LD_LIBRARY_PATH 防系统 curl 误判），门禁 gated() 失败计入 pre；部署后 probe_rc=0。修复了门禁内 Termux LD_LIBRARY_PATH 导致 live 探针误 FAIL 的问题并复验。
- 部署脚本：`deploy_v1340.sh` 校验并安装 core/src/super/gate/3 helpers，双备份 tag 261220_pre_v134，protect_self N→Y，健康检查 v1.34.0，supervisor relaunch，probe_check RC=0。

## 3. 沙箱与内存记账
- 代码：`total_rss_peak_kb`；`sbx_mem_refresh_active_locked` 活跃 slot 刷新（>80ms/<=0 重算树 RSS）；`sbx_mem_total_now`/`reject_spawn` 用刷新 total；sample/recompute 更新 peak；`/sandbox` counters 输出新字段。
- 测试：`test_v134_sandbox.py` 28/0（M9-M18 并发双 30MB → 第三拒、active>=2、total>=64MB、peak 跟踪、两并发正常完成、kills=0、归零；多级子孙 24MB peak、kills=0）；影子 8899 strict 并发软限拒新 spawn、spawns_exceeded>=1、peak>0、kills=0；生产 strict/512MB 灰度 13/0，kills=0，peak=18016 KB。
- seccomp/uid 评估：strict 已启用 uid65534/seccomp/ns 等；进一步收紧无法在真机证明 1300+ 工具合法面不误伤，保持并记录。

## 4. 端口/只读入口
- `test_ports_v134.py` 28/0（8788/8791/8792/8798/8796 负例 401 正例 200；8790 INFO pid 28568 app_process64 lemon-kernel-ma 无鉴权 200 独立生态仅记录；8794 pid 19409 未动）。
- `readonly_surface_v134.py` 26/0：/watch /metrics /healthz 无 token/原始路径；/watch audit.path redacted；resources/read 无敏感路径/token；resources/list 无泄漏；tasks/* anon 401/admin 200 无泄漏；evil/null Origin POST/OPTIONS 403，loopback Origin 允许（策略记录）；/tokens 元数据无明文。

## 5. conformance 与审计尾项
- conformance 156/29（同 v1.33），29 全 unscored：24 tasks draft extension + 5 pending x-custom-header；6 skipped + 1 info；scored 0 fail/0 未知失败；不称全绿。
- 保留项：上述 29 unscored；file client token 旋转需外部改写文件（API 仅 env client）；env override 设计文件保留；8790 仅记录；L3 NO-GO 不变。

## 6. 验收与门禁
- 单测 128/0 + 28/0；ASAN/UBSAN 同两套 0 报告；fuzz 334 bad=0 reports=0；conformance 156/29；影子 49/0；真机 65/0；token 18/0；端口 28/0；只读 26/0；灰度 13/0。
- 门禁：pre-gray quick `20261220-222534-内核门禁.txt` RC=0、full `20261220-222617-内核门禁.txt` RC=0；post-gray quick `20261220-222812-内核门禁.txt` RC=0、full `20261220-222857-内核门禁.txt` RC=0；均 0/5 FAIL、preflight PASS。
- 部署：`deploy_v1340.sh` DEPLOY_OK；prod pid 3498 readyz 1322/417 ready=true；build `Dec 20 2026 22:16:52`；protect_self=Y。

## 7. soak
- 24h deadline 1797792840（2026-12-21 02:54 CST）22:30 撰写时未到点，不宣称完成；marker 未生成；guard/watchdog pids 5807/5999 未重启；样本连续 22:21:47 v1.33.0→22:22:47 v1.34.0→22:29:47，audit_errors=0 kills=0；phase-aware 脚本确认到点自动统计 v1.32 分段写交接文档并切 72h（1798052040，2026-12-24 02:54 CST）；未到新截止不宣称完成。
