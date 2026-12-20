# 小柠檬内核 LemonCore（开源发布）

**最新发布：LemonCore v1.23.0**（2026-12-20）— 稳定性修复（ATCB recon_mismatch 根因 + PID 复用分离）、watchd CPU 收敛（生产 0.95% 单核）、策略/配额/吊销状态 0600 持久化、显式 token revoke 与只读约束。

- Release: https://github.com/326486/lemon-kernel-opensource/releases/tag/v1.23.0
- 发布目录: `releases/v1.23.0`
- 生产二进制 md5 `2b11369d8c567cf25e1b03d870260010`（845296 B，aarch64 静态）；源码 md5 `fe92ac783a46034f4ded275bea014757`（532363 B，纯 C 单文件）。
- 上一版：v1.22.0 https://github.com/326486/lemon-kernel-opensource/releases/tag/v1.22.0

## 定位口径：目标是系统内核，v1.23.0 仍是 L1/L2 阶段，不称「已是系统内核」
- **已具备（L1 系统服务层原语 + L2 事件策略观测）**：单进程纯 C MCP 服务化（supervisor 托管、token 文件 0600、readonly/admin/client 角色）；ATCB 进程表（生命周期/来源/祖先链/资源记账、`start_ticks` 强对账与 PID 复用分离）；审计哈希链（v1.23 线上 `2390/2390 valid`，持续追加）；软件配额/限流/会话并发（namespace/session/client 三维，active_capacity=128、rule_capacity=64）；逻辑 namespace 工具视图；L2 只读消费 7 个 eBPF pinned maps（observe-only，`would_freeze` 仅输出不执行）；`/capabilities`、`/quota/panel`、`/tokens`、`/watch`、`/metrics` 鉴权接口。
- **量化覆盖（v1.23 生产实测）**：8788 本地工具 **1322** + 上游工具 **417**（`/readyz` ready）；审计 2390/2390 valid；ATCB tracked ≈1191（容量 2048）；`/watch` recon_mismatch=0、pid_reuse=0、kills=0、interval=1500ms、scan_avg≈12.1ms；watchd CPU 实测 0.95% 单核（40.01s/38 ticks）、RSS 5668KB；m1121 同型 10/10 召回、中位 4.136s、最大 4.181s；L2 处理持续增长，would_freeze=0；测试：V123 NEW 17/17、L1 59/59、NEW 58/58、WATCH 22/22、REGRESS 168/168、V122 33/33，ASAN+UBSAN 全过，fuzz 334 bad=0，conformance 37/37 计分场景全绿。
- **还差的边界（不夸大）**：
  - **L2 尚未闭环**：当前为 observe-only / 可配置策略位 + `would_freeze` 观测；不自动杀进程是红线；误报统计与真正策略执行仍未做。
  - **L3 BPF LSM 强制**：现 NO-GO（内核缺 FTRACE 配置，attach ENOTSUPP）；**L4 kprobe/调度**：未启动。
  - **隔离/配额边界**：仅逻辑 namespace 与用户态软件限流；无 cgroup cpu/mem 控制器、无 USER_NS/PID_NS/Landlock、无 SELinux 域迁移，不碰 boot/AVB/dm-verity/SELinux/lemonbpf loader/内核模块/pinned maps。
  - **token 边界**：显式 revoke 持久化并即时 401、计审计；token TTL 显式过期字段与客户端全量只读方法白名单仍为后续项；revoke 仅文件凭据。
  - **长稳**：24h 连续只读 soak 未满（到点约 12-21 02:38，采集进程 pid 30023 持续运行，按 version 分段），不宣称完成。
  - 里程碑改名条件：真正具备「系统服务 + 事件 + 策略执行闭环 + 24h 长稳」后再改名，当前暂不改名。

## v1.23.0 新增/修复
1. **ATCB recon_mismatch 根因**：v1.22 把 PID 复用（槽位存在但 start_ticks 变化）误计为对账失配；v1.23 分离 `atcb_pid_reuse`，长窗 recon_mismatch=0，并补回归用例。orphan≈383 为 ATCB 存活但父进程未被表命中的观测口径，非泄漏。
2. **watchd CPU 收敛**：自适应扫描 stride，内核线程 1/32、稳态用户 1/20；新进程与已 flagged 每 tick 采样；生产 CPU 0.95% 单核，scan_ms 23.5→12.1ms，召回与时延保持。
3. **持久化 0600**：`l2_policy.conf`、`quota_rules.conf`、`token_revoked.txt` 原子写；启动自动加载。
4. **显式 revoke 与只读约束**：`kernel/token action=revoke|unrevoke` 即时 401、审计 `token_revoked/token_unrevoked`；readonly 拒绝写动作。

## 合规红线
不碰 boot.img/AVB/dm-verity；SELinux 保持 Enforcing；不改 lemonbpf loader/内核模块/pinned maps；不自动杀进程（kills=0）；纯 C 单文件无外部依赖；不做 L3/B；暂不改名；不夸大。
