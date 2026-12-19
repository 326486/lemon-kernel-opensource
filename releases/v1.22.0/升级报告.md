# LemonCore v1.22.0 升级报告（2026-12-20 夜间）

> 定位说明：v1.22.0 是「目标是系统内核」口径下的 **L1 服务层原语 + L2 事件策略观测** 增量，**不宣称已经是系统内核**，不改名，不做 L3/B。

## 一、本版变更
1. **L2 事件驱动策略引擎（observe-only）**
   - 新增 `w_l2_on_event`：将 eBPF 侧 exec / connect / kill / unlink / opencap 五类事件关联到 ATCB `(pid,start_ticks)` 强对账结果与 capability 决策；策略位 0–8：exec_unowned、connect_unowned、kill_unowned、unlink_unowned、opencap_unowned、exec_orphan、opencap_sensitive、exec_cap_deny、unlink_cap_deny；默认 mask=`0x1E0`（bit5–8），默认 observe-only。
   - 命中时写 `watch_audit` 的 `l2_policy`（含 rule/event/pid/reconciled/cap/action/client/namespace/detail/kill:false）；`enforce` 模式下仅输出 `action="would_freeze"`，**从不杀进程**；`l2_would_freeze` 计数用于将来策略评估。
   - 运行时配置：MCP `kernel/watch {"action":"set_policy","policy":"all|off|0xHEX|名称列表","enabled":0|1}`，写 `l2_policy_change` 审计；查询 `/watch`、`/watch?action=l2`（最近 128 条事件环）。
   - capability 标签 hook：按 ATCB 归属标签 client_tag/token_fp/session_tag 匹配 L1 规则输出 `cap_allow_* / cap_default_* / cap_deny_* / cap_unavailable` 只读标签（不改变现有执行路径）。
2. **ATCB 长稳收敛**
   - 新增 `LEMON_ATCB_FLAGGED_MS`（默认 600000ms）与 `flagged_stale` 计数：进程持续 flagged 超阈值标记 stale，恢复清零。
   - 修复 EXITED 记录在保留窗过后不回收的问题：扫描中对 `EXITED && age>=retain`（或 retain<=0）执行 REAPED 转移并写入 lifecycle reaped；`Z` 状态僵尸计入 `zombie_reaped`；orphan→running 计 `orphan_cleaned`；每轮同槽 start_ticks 对账 `atcb_recon_checks++`，失配 `atcb_recon_mismatch++`。
3. **多客户端 token 生命周期与只读分离**
   - 新增 `GET /tokens` 与 MCP `kernel/token`：仅输出令牌元数据（name/role/role_id/source/SHA-256 指纹）与计数（auth_denied/auth_role_denied/auth_revoked_denied），**绝不输出令牌明文**；`admin` 与只读角色可读，client token 401。
   - `kernel/quota action=panel` 放开给 readonly，变更类 action（set/delete/clear）仍仅 admin；无效/已被轮换令牌拒绝计数 `auth_revoked_denied`。
4. **配额/调度只读观测面板**
   - 新增 `GET /quota/panel` 与 MCP `kernel/quota action=panel`：`window_ms/lease_ttl_ms/summary/rules[]/namespaces[]/leases[]`，含 per_min/budget/concurrency 命中与利用率（x100）、活跃租约 `(pid,start_ticks,owner,age_ms)`；需 bearer 鉴权（无 token 401，client 401，readonly/admin 200）。

## 二、验证结果（全部为本机或设备实测）
- 本地 x86（`_fix1140/lemoncore_v122`，md5 `f3b6342bc783e4a89d41ddc57478cf0f`）：L1 **59/59**、NEW **58/58**、WATCH **22/22**、REGRESS **168/168**（`--no-old` 组件回归；带 v1.21 旧版逐字节 A27 契约 3 项因新增字段预期不再逐字节一致）、新增 v1.22 NEW **33/33**。
- ASAN+UBSAN（`lemoncore_v122_asan`，md5 `79f69a94a7a67d2af13ed08c67f7d05f`）：上述 5 套全过（59/58/22/168/33），无 sanitizer 报错。
- fuzz：**334 cases bad=0，SANITIZER_REPORTS=0**（ASAN 二进制）。
- 官方 MCP conformance（`--requirements 2026-07-28`，`LEMON_CONFORMANCE_PROFILE=1`）：**148 passed / 31 failed，37/37 计分场景全绿**（剩余失败均为套件标明的 not_scored：tasks-* 扩展、json-schema-2020-12、http-custom-header-server-validation 等，与 v1.21 一致）。
- 真机影子 8899（v1.22 aarch64，实际 7 个 BPF pinned maps，只读）：`/watch` observe、kills=0；L2 在 `set_policy all` 后 `total=1779 / matched=678 / unowned=1532 / would_freeze=0`，watch_audit 882 行、其中 `l2_policy` 678 行；`atcb_recon_checks=2006 / recon_mismatch=0`；`/quota/panel`、`/tokens` 无 token 401；影子已停止（按 pid 精确 kill，无 pkill）。
- 门禁：quick `20261220-035636` **0/5 段 FAIL 全链通过**；full `20261220-035952` **0/5 段 FAIL 全链通过**（与 quick 串行执行；SEG5 三种子 ×700 用例 700/700 PASS，404.9s）。
- 生产部署 8788：`DEPLOY_OK`，pid **6819**，`/version=1.22.0` build `Dec 20 2026 03:52:14`，线上二进制 md5 **`a8789c00389d23678fd02e6067c5568a`**（841104 B），源码 md5 **`d801e575524c3b813b984af42afefebb`**（525952 B）；`/readyz` local_tools=**1322** upstream_tools=**417**；`/audit/verify` valid=true records=633 verified=633；`/capabilities` 无 token 401、bearer 200；`/quota` 无 token 401、bearer 200；`/quota/panel` 401/200；`/tokens` admin 200 且不含明文；`/watch` observe、`l2.enabled=true mask=480`、`kills=0`；`/metrics` auth_admin=bearer、auth_admin_file=0600、auth_client_file=0600、audit_degraded=false、audit_errors=0、kills=0、atcb_recon_checks 持续增长、atcb_recon_mismatch=0。
- 备份（3 份，旧 v1.21.0 md5 `58109288d9a8e66a5b07a5dc9d9b3bd1`）：`lemoncore.bak.261220_pre_v122`、`backup_bin_history/261220_pre_v122/lemoncore.bak`、`LemonCore.c.bak_261220_pre_v122`；`protect_self=Y`，SELinux Enforcing。
- 长稳 soak：v1.21 线下采样随部署切至 v1.22（采集进程 pid 30023 自动跟随 8788 pid/version）。**24h 连续只读 soak 未完成**（v1.21 仅约 17 分钟、v1.22 自 03:55 起计），报告如实标注，不宣称完成；采集数据见设备 `/data/小柠檬资源/_tmp_lc/soak_v121/soak.jsonl`（按 version 字段分段统计）。full 门禁并发压力期间观测到 ATCB 槽位容量 2048 触发 evictions（atcb_evictions_total 增长），属高压下容量淘汰并写 REAPED 审计，待门禁结束后继续观察是否稳定。

## 三、红线自查
不碰 boot.img/AVB/dm-verity；SELinux 保持 Enforcing；不改 lemonbpf loader/内核模块/pinned maps；不自动杀进程 kills=0；纯 C 单文件无外部依赖；不做 L3/B；暂不改名；不夸大。

## 四、已知限制与下一步（v1.23 候选）
1. D5 watchd CPU 绝对阈值仍未达 1%（v1.21 对照 1.38% vs 同机 v1.20 1.37%，属设备环境扫描耗时上升；v1.22 扫描逻辑增加 L2 分类，需下一轮评估其增量并优化逐事件 `/proc` 读取）。
2. `enforce` 仅输出 `would_freeze` 计数与事件，未启用任何自动动作（红线）；仍缺策略持久化到磁盘。
3. token 仅支持文件重读轮换，缺显式吊销列表/过期 TTL；readonly 仍仅覆盖只读 HTTP 与部分 MCP action，需补齐完整 action 白名单审计。
4. 24h 连续只读 soak 尚未跑满，待下一窗口收数并核验 RSS/fd/audit_errors/kills。
