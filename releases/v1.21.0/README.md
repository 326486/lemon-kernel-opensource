# LemonCore v1.21.0

小柠檬内核（LemonCore）纯 C 单文件 MCP 内核服务，面向“系统内核”目标持续补齐 L1 系统服务层原语。

## 本版亮点
- ATCB P2-1 eBPF 事件 `(pid,start_ticks)` 强对账闭环；退出保留窗 300s 可配与 terminal 快照；watch 审计轮转；g_pids 溢出计数。
- 纯用户态软件配额/限流/并发：namespace/session/client 三维，`per_min`、`budget_calls`、`max_concurrency`，拒绝写审计；`kernel/quota`、`GET /quota`、`/metrics` 可观测。
- 服务化：client token 文件 0600（fail-closed）、readonly/admin/client 角色、每请求重读实现 token 轮换、supervisor 正规部署。
- 审计收尾：本轮只读审计 P0=0 / P1=0；v1.19 剩余 P2/P3 逐条处置见 `audit_v120_to_v121.md`。

## L1 内核原语化能力（对“系统内核”目标的推进）
| 原语 | 状态 |
|---|---|
| 统一工具调用门 `lk_syscall` 语义 | 部署实测 1322 本地 + 417 上游只读账本覆盖（v1.20 为 1312+417）；所有本地 tool_call 经统一 gate |
| capability 校验/规则/默认拒绝 | enforce/observe 可配，负例拒绝并审计 |
| ATCB 进程表（生命周期/来源/祖先/资源） | 强对账 + 保留窗 + 容量驱逐审计 |
| 逻辑 namespace | 绑定/过滤/工具视图/配额/并发上限 |
| 软件配额/限流调度 | 本版新增，三维规则 + 租约槽 |
| 审计哈希链 | SHA-256 链 + `/audit/verify` + `/audit/head` 外部锚点 |
| 事件总线 / 崩溃隔离 / supervisor | watchd 只读事件消费；fork-per-connection 隔离；supervisor pause/resume 正规化 |
| 管理面只读角色/token 轮换 | 本版新增，0600 token 文件即时轮换 |

## 距离真正系统内核的阶段
L2 事件驱动策略（需 24h soak）→ L3 BPF LSM 强制（本机缺 FTRACE/FTRACE_SYSCALLS，attach ENOTSUPP，红线内不做）→ L4；现实边界：cgroup cpu/mem 控制器缺失、无 USER_NS/PID_NS/Landlock。**本版不宣称已是系统内核**。

## 红线
不碰 boot.img/AVB/dm-verity、不关 SELinux、不改 lemonbpf loader/内核模块/pinned maps、不自动杀进程（kills=0）、不引外部依赖进 C 内核、不做 L3/B 路线、暂不改名。

## 文件
- `LemonCore_v121.c`：源码（纯 C 单文件）
- `lemoncore_v121_aarch64` / `lemoncore_v121_prod`：aarch64 静态二进制
- `lemon_full_v261218_public_v121.zip`：公开包（含文档与测试摘要）
- `MD5SUMS.txt`、`audit_v120_to_v121.md`、`UPGRADE_REPORT.md`、`RELEASE_NOTES.md`
