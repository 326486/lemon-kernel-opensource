# 小柠檬内核源码仓库

## 🚀 最新发布：LemonCore v1.21.0（2026-12-20）

- 发布页：[Releases · v1.21.0](https://github.com/326486/lemon-kernel-opensource/releases/tag/v1.21.0)
- 发布目录：[releases/v1.21.0](https://github.com/326486/lemon-kernel-opensource/tree/main/releases/v1.21.0)
- 源码：[`LemonCore_v121.c`](https://github.com/326486/lemon-kernel-opensource/blob/main/releases/v1.21.0/LemonCore_v121.c) ｜ 生产构建：[`lemoncore_v121_prod`](https://github.com/326486/lemon-kernel-opensource/blob/main/releases/v1.21.0/lemoncore_v121_prod) ｜ 静态构建：[`lemoncore_v121_aarch64`](https://github.com/326486/lemon-kernel-opensource/blob/main/releases/v1.21.0/lemoncore_v121_aarch64)
- 本次更新（**审计收尾 + 软件层配额/调度 + 服务化**，面向“系统内核”目标补齐 L1 系统服务层原语；**尚不是真正的系统内核**，纯 C 单文件、无外部依赖）：
  ① **审计收尾（本轮只读审计 P0=0 / P1=0）**：ATCB P2-1 闭环——eBPF exec/connect/kill 事件统一 `w_recon_event_proc(pid,ktime)` 按槽位 `start_ticks`（watchd 每轮扫描现场重读 `/proc/pid/stat` 对账）与 ktime tick 强对账，失配分类计数 `bpf_reconciled_events / bpf_pid_mismatch / bpf_untracked_events / bpf_ktime_stale_events`；退出保留窗默认 300s（`LEMON_ATCB_EXIT_RETAIN_MS` 可配），EXITED 固化 terminal 审计、期满 REAPED；watch 审计 inode 轮转重开；g_pids 溢出计数；v1.19 剩余 P2/P3 逐条处置（修或写明保留理由）见 `audit_v120_to_v121.md`。
  ② **软件配额/限流/并发（纯用户态，不改内核/cgroup）**：namespace / session / client 三维规则（`*` 通配），`per_min`、`budget_calls`、`max_concurrency`；同一 `ns_lock` 临界区判定+记账，拒绝不消耗预算并写审计（`quota_per_min|quota_budget|quota_concurrency|namespace_quota_*`）；共享租约按 `(pid,start_ticks)` 回收，**不杀进程，kills=0**；新增 MCP `kernel/quota`（status/list/set/delete/clear）、HTTP GET `/quota`（Bearer）、`/metrics` `quota_*` 字段，namespace 支持 `quota_concurrency`。
  ③ **服务化/鉴权**：client token 文件默认 `/data/adb/lemon_core/.l1_client_tokens`，强制 0600（非 0600 fail-closed 不加载并标记 `auth_client_file=insecure_mode`）；`admin:` / `readonly:` / `client` 角色，只读可 GET 观测面与只读管理 action、变更拒绝并审计；每请求重读 token 文件，改写即时轮换；supervisor 正规 pause/resume，部署脚本首次生成 0600 client token 文件。
- 关键校验（**生产构建与静态构建同字节**）：`lemoncore_v121_prod` = 生产构建 md5 `58109288d9a8e66a5b07a5dc9d9b3bd1`（824448 B，8788 在线字节；NDK clang API28 aarch64 -O2 -static -s）｜ `lemoncore_v121_aarch64` = 静态构建 md5 `58109288d9a8e66a5b07a5dc9d9b3bd1`（824448 B）｜ `LemonCore_v121.c` md5 `0d99a504927e5b4be9b73a2ccac08da9`（503421 B）
- 验证摘要：
  - 本地：回归 **182/182**、L1 专项 **59/59**、watch **22/22**、新增能力 **58/58**、v1.21 NEW **25/25**；ASAN+UBSAN 同套全过（stage5 定稿后 ASAN 版重跑 L1 59/59 与 v1.21 NEW 25/25 通过）；fuzz **334 cases bad=0 / SANITIZER_REPORTS=0**。
  - 官方 MCP conformance（requirements 2026-07-28）：**148 passed / 31 failed**（31 项全为非计分扩展/pending，与基线一致；**37/37 计分 server 场景全绿**）。
  - 真机影子 8899 受控验收：**61 PASS / 1 FAIL（62 项）**；唯一 FAIL 为 D5 watchd CPU 绝对阈值 <=1% 单核（实测 **1.38%**，55 ticks/40s）；同机同条件对照 v1.20 生产 watchd **1.37%**（62 ticks/45.2s），相对基线 +0.01pp 无恶化，当前 v1.20 自身 scan_ms_avg≈14.5ms（历史约 6ms），判定为设备环境扫描耗时上升导致的绝对阈值未达，非 v1.21 回退；m1121 同型 **10/10 召回**（中位 **4.151s**，max 4.162s）；120s soak RSS 5252→5252 KB、fd 12→12、kills=0、audit_errors=0；L1.22、V1.20.10/11/12、D11 等其余 61 项全 PASS。
  - 生产门禁：quick `20261220-033156-内核门禁.txt` **全链通过（0/5 段 FAIL）**；full `20261220-031645-内核门禁.txt` 全链通过（0/5 段 FAIL）。（此前 quick 与 full 并发误跑导致 quick SEG1 存储可写瞬时失败，串行重跑后 0/5。）
  - 生产 8788：已备份部署并逐项复核（2026-12-20 03:37，`/version` **1.21.0**，pid 1876；线上 md5 `58109288d9a8e66a5b07a5dc9d9b3bd1` / 源码 `0d99a504927e5b4be9b73a2ccac08da9`；`/readyz` ready=true **1322 local + 417 upstream**；`/audit/verify` valid=true records=633 verified=633；`/capabilities` 无 token **401**、带 token **200**；`/quota` 200；`/watch` observe-only kills=0；`/metrics` auth_admin=bearer、auth_source=strict、auth_admin_file=0600、auth_client_file=0600、audit_degraded=false、quota_rules=0；`protect_self=Y`、SELinux Enforcing、双备份 3 份且前备份 md5 `bd60fd03b9d115505c6edeca14aba985`；影子 8899 已停并清理）
  - **如实标注**：6h soak 未满（截至 03:39 约 1h；v1.20 43 条 02:38–03:37、span 59min，max_rss 7640KB/fds 5；03:37 部署后采样已自动跟随 v1.21.0/pid 1876，2 条、rss 7704KB/fds 5；02:59–03:16 因清理测试脚本误用 `pkill` 导致采样中断约 17min，生产 8788 未受影响，soak 已重启并 append 同一文件）；**24h 连续只读 soak 未完成**（自 03:37 v1.21 部署起计）。不宣称 6h/24h 完成。
- 红线遵守：不碰 boot.img/AVB/dm-verity、不关 SELinux、不改 lemonbpf loader/内核模块与 `/sys/fs/bpf` pinned maps、不自动杀进程（observe-only，kills 恒 0）、不引外部依赖、不做 L3/B、暂不改名。
- v1.22.0 规划：① L2 事件驱动策略引擎（exec/connect/kill/unlink/opencap 关联 ATCB+capability，observe-only → 可配置开关，enforce 只输出 would_freeze）；② ATCB 长稳收敛（flagged 阈值、孤儿/僵尸清理、start_ticks 持续对账）；③ 多客户端 token 生命周期（轮换/吊销/只读角色）；④ 配额/调度只读观测面板 + 限流规则持久化；⑤ 24h 连续只读 soak 完成入报告；改名评估待 L2 闭环与 24h 数据。
- 上一版：v1.20.0（A 路线鉴权/来源认证/verify 机读/ATCB 降险）—— 见 [releases/v1.20.0](https://github.com/326486/lemon-kernel-opensource/tree/main/releases/v1.20.0)

## 这是什么

**小柠檬内核**是跑在已 Root 安卓手机上的**端侧 MCP 工具内核**：把设备能力（shell、文件、App 控制、网络、逆向分析、审计）统一封装成 MCP 工具，供支持 MCP 的客户端直接调用，不依赖云端。

- 协议：MCP 2025-06-18（兼容 2025-11-25/2025-03-26/2024-11-05，现代 2026-07-28 dual-era）
- 常驻端口：LemonCore `8788`、Java 桥 `8790`、slim 门面 `8791`/`8792`、控制面板 `8794` 等
- v1.21 增强（仅用户态）：软件配额/限流/并发 + 0600 client token 文件 + 只读角色/在线轮换 + ATCB start_ticks 强对账/退出保留窗/审计轮转；默认 observe-only、kills=0。

## 仓库组成

| 层 | 目录 | 说明 |
| --- | --- | --- |
| C 核心 | `01-lemoncore` | LemonCore.c，监听 8788 |
| MCP 门面 | `02-mcp-server` | slim 门面 / safe 门面 / 令牌闸 / 维护通道 |
| 工具薄壳 | `06-plugins` / `06-plugins-private` | 公开 + 私有工具 JSON |
| 实现层 | `04-nettools` | 联网、逆向、审计等 shell/python 实现 |
| 控制面板 | `05-panel` | 8794 后端 + Web UI + 壳 APK 源码 |
| 用户态加固 | `08-guard-userspace` | 检测 + 恢复 + 开机自启 |
| 发布目录 | `releases/v1.x.0/` | 源码、aarch64 静态/生产构建、文档、MD5SUMS、公开 zip |

## v1.21.0 发布物

- `lemoncore_v121_prod` / `lemoncore_v121_aarch64`：MD5 `58109288d9a8e66a5b07a5dc9d9b3bd1`，824448 B（同字节，NDK r28 API28 静态构建）
- `LemonCore_v121.c`：MD5 `0d99a504927e5b4be9b73a2ccac08da9`，503421 B
- `lemon_full_v261218_public_v121.zip`：公开源码包 + 测试/部署脚本 + 文档
- `MD5SUMS.txt`：生产构建/静态构建分列校验
- 发布说明与验证证据见 `README.md`、`升级报告.md`、`发布说明.md`、`调研与决策.md`、`路线图.md`、`audit_v120_to_v121.md`

## 合规声明

- 本项目仅用于**自有设备**的运维、调试与安全研究；`04-nettools` 含逆向与探测类脚本，请自行评估所在地法律与授权范围，**不要用于未授权目标**。
- 仓库内凭据、私有路径、隧道地址均已脱敏；运行时令牌需自行注入并妥善保管。
- 只读观测与能力门禁默认保守：不自动杀进程、不修改系统分区、不关闭 SELinux。

## 已知限制（v1.21.0）

1. **24h 连续只读 soak 未完成**；6h soak 截至发布约 1h（含 02:59–03:16 误 pkill 导致的约 17min 采集中断），不宣称完成。
2. **watchd CPU 绝对阈值 1% 未达**（1.38%），但同期同机 v1.20 生产为 1.37%，相对基线无恶化；当前设备 scan_ms_avg≈14.5ms（历史约 6ms），列入 v1.22 继续观测/优化。
3. L2 事件驱动策略引擎未完成；enforce 仍只输出 would_freeze，不自动杀进程；L3 BPF LSM 本机缺 FTRACE/FTRACE_SYSCALLS（attach ENOTSUPP，红线内不做）；L4 未开始；cgroup cpu/mem 控制器为空、无 USER_NS/PID_NS/Landlock。
4. 配额规则/namespace 配额存共享内存，重启清零（v1.22 持久化）；固定 60s 窗口；租约表满时按 quota_concurrency 拒绝。
5. 保留项：verify 整文件读（64MB 上限，v1.22 流式）、namespace 控制面 create/update/delete 写锁（规则/配额/租约已同锁）、`/watch` 读侧 seqlock、审计链跨文件轮转锚点。
6. conformance 非计分扩展/pending 项存在 31 项失败，与基线逐项一致，非本次回归。
