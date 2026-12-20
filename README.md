# 小柠檬内核 LemonCore（开源发布）

**最新发布：LemonCore v1.22.0**（2026-12-20）— L2 事件驱动策略（observe-only）+ ATCB 长稳收敛 + token 生命周期/只读分离 + 配额/调度只读观测面板。

- Release: https://github.com/326486/lemon-kernel-opensource/releases/tag/v1.22.0
- 发布目录: `releases/v1.22.0`
- 生产二进制 md5 `a8789c00389d23678fd02e6067c5568a`（841104 B，aarch64 静态）；源码 md5 `d801e575524c3b813b984af42afefebb`（525952 B，纯 C 单文件）。
- 上一版：v1.21.0 https://github.com/326486/lemon-kernel-opensource/releases/tag/v1.21.0

## 定位口径：目标是系统内核，v1.22.0 仍是 L1/L2 阶段，不称「已是系统内核」
- **已具备（L1 系统服务层原语 + L2 事件策略观测）**：单进程纯 C MCP 服务化（supervisor 托管、token 文件 0600、readonly/admin/client 角色）；ATCB 进程表（生命周期/来源/祖先链/资源记账，`start_ticks` 强对账）；审计哈希链（v1.22 线上 `633/633 valid`，records 持续追加）；软件配额/限流/会话并发（namespace/session/client 三维，active_capacity=128、rule_capacity=64）；逻辑 namespace 工具视图；L2 只读消费 7 个 eBPF pinned maps（exec/connect/kill/unlink/opencap 事件关联 ATCB 与 capability 标签，observe-only，`would_freeze` 仅输出不执行）；`/capabilities`、`/quota/panel`、`/tokens`、`/watch`、`/metrics` 鉴权接口。
- **量化覆盖（v1.22 生产实测）**：8788 本地工具 **1322** + 上游工具 **417**（`/readyz` ready）；审计 633/633 valid；ATCB tracked ≈1180（容量 2048，高压会写 evictions/REAPED 审计）、recon_checks 持续增长；L2 影子 8899 实测 total=1779 / matched=678 / unowned=1532 / would_freeze=0 / kills=0；readonly 与 client 角色分离（无 token 401、client 401、readonly/admin 200）；`/quota/panel` 返回 rules/namespaces/leases 利用率。测试：L1 59/59、NEW 58/58、WATCH 22/22、REGRESS 168/168、V122 NEW 33/33，ASAN+UBSAN 全过，fuzz 334 bad=0，conformance 37/37 计分场景全绿，门禁 quick `20261220-035636` + full `20261220-035952` 均 0/5 段 FAIL。
- **还差的边界（不夸大）**：
  - **L2 尚未闭环**：当前为 observe-only / 可配置策略位 + `would_freeze` 观测；策略持久化、误报统计与真正策略执行仍未做（不自动杀进程是红线）。
  - **L3 BPF LSM 强制**：现 NO-GO（内核缺 FTRACE 配置，attach ENOTSUPP）；**L4 kprobe/调度**：未启动。
  - **隔离/配额边界**：仅逻辑 namespace 与用户态软件限流；无 cgroup cpu/mem 控制器、无 USER_NS/PID_NS/Landlock、无 SELinux 域迁移（服务跑在 magisk 域），不碰 boot/AVB/dm-verity/SELinux/lemonbpf loader/内核模块/pinned maps。
  - **长稳**：24h 连续只读 soak 未满（采集进程 pid 30023 持续运行，按 version 分段），不宣称完成。
  - 里程碑改名条件：真正具备「系统服务 + 事件 + 策略执行闭环 + 24h 长稳」后再改名，当前暂不改名。

## v1.22.0 新增
1. **L2 事件驱动策略（observe-only）**：五类 eBPF 事件关联 ATCB 与 capability 决策；默认 mask=`0x1E0`；`kernel/watch action=set_policy` 运行时配置；命中写 `l2_policy` 审计；enforce 仅 `would_freeze`，kills=0。
2. **ATCB 长稳收敛**：`LEMON_ATCB_FLAGGED_MS` 阈值/`flagged_stale`；EXITED 到期 REAPED 回收、`zombie_reaped`、`orphan_cleaned`；每轮 `start_ticks` 对账 `atcb_recon_checks/recon_mismatch`。
3. **token 生命周期/只读分离**：`GET /tokens`、`kernel/token` 仅脱敏元数据 + SHA-256 指纹（绝不输出明文）；readonly 可读 `/tokens`、`/quota/panel`、`kernel/quota panel`、`kernel/token status`，client token 401；文件重读轮换即时 401 并计 `auth_revoked_denied`。
4. **配额/调度只读观测面板**：`GET /quota/panel`、`kernel/quota action=panel` 输出 summary/rules/namespaces/leases 与利用率（x100）、活跃租约 `(pid,start_ticks,owner,age_ms)`。

## 合规红线
不碰 boot.img/AVB/dm-verity；SELinux 保持 Enforcing；不改 lemonbpf loader/内核模块/pinned maps；不自动杀进程（kills=0）；纯 C 单文件无外部依赖；不做 L3/B；暂不改名；不夸大。
