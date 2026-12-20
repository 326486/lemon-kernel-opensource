# LemonCore v1.23.0 升级报告（2026-12-20）

## 1. 修复与新增
1. **ATCB recon_mismatch 根因修复**：v1.22 中 pid 槽命中但 `start_ticks` 不同（PID 复用）被计入 `atcb_recon_mismatch`，线上 162 万次 checks 中出现的 5 次属此路径。v1.23 将其分离为 `atcb_pid_reuse`，仅真正 start_ticks 不一致才计 `recon_mismatch`；`/watch` 与 `/metrics` 新增字段。回归用例覆盖 PID 复用不再误报。线上实测长窗 `recon_mismatch=0`、`pid_reuse=0`。
2. **orphan≈383 说明**：ATCB 快照包含存活但父进程不在当前进程表的进程（父进程未被本轮采样或已退出），是观测口径而非 eBPF 泄漏；`orphan_cleaned=0` 表示未做清理动作，符合 observe-only。
3. **watchd CPU 收敛**：自适应扫描 stride 改为内核线程 1/32 轮、稳态用户进程 1/20 轮，新进程与已 flagged 进程每 tick 采样保召回；稳态 scan_ms_avg 从 ~23.5ms 降至 ~12.1–15.5ms。生产 watchd 实测 40s 窗口 0.95% 单核（38 ticks），阴影收容验收 1.00% 边界；RSS 5.7–6.3MB。m1121 同型 10/10 召回，中位 4.136s、最大 4.181s（优化前 4.151s），L2 事件处理持续（生产 l2 total 增长，kills=0）。
4. **策略与状态持久化（0600，tmp+rename 原子写）**：L2 policy `l2_policy.conf`（set_policy 生效即保存、启动自动加载）；配额规则 `quota_rules.conf`；token 吊销表 `token_revoked.txt`，支持 `action:revoke|unrevoke`（客户端凭据即时 401、计入 `auth_revoked_denied` 审计 `token_revoked/token_unrevoked`）。readonly 角色仍拒绝 revoke 等写动作，只读白名单仅允许 status/list。**未完成/边界**：token TTL 显式过期字段未实现（当前靠显式 revoke）；只读 action 白名单仅覆盖 kernel/* 子集，客户端全量只读方法白名单未扩展到所有工具；revoke 仅作用于文件凭据，不作用于环境变量 token/管理员令牌。
5. **安全红线**：不触碰 boot/AVB/dm-verity/SELinux/lemonbpf loader/pinned maps；observe-only，不自动杀进程（kills=0）；纯 C 单文件。

## 2. 验证
- 本地单测：V123 NEW 17/17、L1 59/59、NEW 58/58、WATCH 22/22、REGRESS 168/168（--no-old）、V122 33/33。
- ASAN+UBSAN：同套全部 PASS，零 sanitizer 报告；fuzz 334 bad=0、SANITIZER_REPORTS=0。
- conformance：148 SUCCESS / 31 FAILURE / 37/37 计分场景通过（profile 模式）。
- 真机影子 8899：L2 observe-only、kills=0、would_freeze=0；该轮重置后重新采样 recon_mismatch=0、pid_reuse=0；m1121 10/10、中位 4.136s；D5 30s CPU 1.00%（边界）。
- 生产 8788：v1.23.0 build Dec 20 2026 09:00:57，pid 20336（observer 20349）；readyz local_tools=1322 upstream_tools=417；audit verify 2390/2390 valid；/capabilities 无 token 401、有 token 200；/watch recon_mismatch=0 pid_reuse=0 kills=0 interval=1500 scan_avg≈12.1ms；token 文件 0600；/quota/panel、/tokens 正常；watchd 实测 0.95%（40.01s，38 ticks，RSS 5668KB，fds 12）。
- 门禁 quick/full、Release 打包与 curl 复核见交接文档；24h soak 未到点（约 12-21 02:38），已累计 372 条：v1.20 43、v1.21 18、v1.22 308、v1.23 3；全程 fds=5、audit_errors=0、kills=0，v1.23 段 RSS 7928KB；6h 段 v1.22 282 条 evictions 0→5005 为 full 门禁并发所致。跨版本重启后脚本自动跟随新 pid/version，连续性在行级记录版本字段，不中断采集。
