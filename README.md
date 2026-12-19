# 小柠檬内核源码仓库

## 🚀 最新发布：LemonCore v1.20.0（2026-12-20）

- 发布页：[Releases · v1.20.0](https://github.com/326486/lemon-kernel-opensource/releases/tag/v1.20.0)
- 发布目录：[releases/v1.20.0](https://github.com/326486/lemon-kernel-opensource/tree/main/releases/v1.20.0)
- 源码：[`LemonCore_v120.c`](https://github.com/326486/lemon-kernel-opensource/blob/main/releases/v1.20.0/LemonCore_v120.c) ｜ 生产构建：[`lemoncore_v120_prod`](https://github.com/326486/lemon-kernel-opensource/blob/main/releases/v1.20.0/lemoncore_v120_prod) ｜ 静态构建：[`lemoncore_v120_aarch64`](https://github.com/326486/lemon-kernel-opensource/blob/main/releases/v1.20.0/lemoncore_v120_aarch64)
- 本次更新（**v1.19 只读审计修复 + A 路线安全增强**，单二进制、无外部依赖）：
  ① **管理面鉴权**：生产通过 `/data/adb/lemon_core/.l1_admin_token`（0600）或 env 启用 Bearer；HTTP `/capabilities /namespaces /audit* /atcb /l1` 无 token → 401 JSON；MCP `kernel/capability|namespace|audit|atcb|l1|bench` 无 token → -32005 + auth 审计；`/metrics /watch /healthz` 保持开放；`/metrics` 增加 `auth_admin/auth_source/auth_denied`。
  ② **来源认证与 capability/namespace 联动**：`LEMON_L1_CLIENT_TOKENS`、`LEMON_L1_SOURCE_AUTH`；未验证来源强制 anonymous、自声明头不参与授权；verified token→client+token_fp；规则 source `*` 通配；新增 `kernel/capability validate` 机读校验（ok/errors/warnings/admin_auth/source_auth，tool_group 合法范围 -2..2），add_rule 先校验后落槽；配额记账加锁且拒绝不耗额度；审计 fail-closed/degraded、0600、body 4096；namespace 绑定/缺省 ns、名称白名单≤47、缺省 max_class=readonly、非法 class 拒绝、`kernel/search` 与 `kernel/tool_info` 按 ns 过滤。
  ③ **审计 verify/head 机读化**：verify 加 `flock LOCK_SH`、严格 tail/hash/hex 校验，支持 `expect_seq`/`expect_hash` 外部锚点与 `anchor_mismatch`，输出 scheme/algorithm/domain/reason_code/tail_complete/anchored/head_hash/last_hash；新增 HTTP `/audit/head` 与 MCP `kernel/audit action=head`；计数与 `audit_records` 解耦。
  ④ **bench 收紧**：仅允许默认只读 `cat /proc/uptime`，自定义 cmd 一律 -32003 拒绝并审计；非 admin 走 gate。
  ⑤ **ATCB/watchd 归属与降险**：子进程与 watchd 传递/读取 LEMON_CLIENT/SESSION_ID/TOKEN_FP/TASK_ID/NS，ATCB 输出 client/session/token_fp/task_id/rss_kb；2048 满员驱逐先 EXITED→REAPED 并写 terminal 审计与 `evictions_total`；PID 复用补 EXITED；stat 瞬时失败连续 3 次才回收；vanished 先 EXITED 后 REAPED 并固化 terminal 审计；eBPF 事件按 ktime/start_ticks 过滤 stale；watch audit 0600。
- 关键校验（**生产构建与静态构建分列**）：`lemoncore_v120_prod` = 生产构建 md5 `bd60fd03b9d115505c6edeca14aba985`（807648 B，8788 在线字节；NDK clang API28 aarch64 -O2 -static -s，与静态构建同字节）｜ `lemoncore_v120_aarch64` = 静态构建 md5 `bd60fd03b9d115505c6edeca14aba985`（807648 B）｜ `LemonCore_v120.c` md5 `a3fd48cf0077826dd8c2ca9b0f12eced`（474057 B）
- 验证摘要：
  - 本地：回归 **182/182**、L1 专项 **59/59**、watch **22/22**、新增能力 **58/58**；ASAN+UBSAN L1 59/59、new 58/58、watch 22/22；fuzz **334 cases bad=0 SANITIZER_REPORTS=0**。
  - 官方 MCP conformance（requirements 2026-07-28）：**148 passed / 31 failed**（31 项全为非计分扩展/pending，与基线一致；**37/37 计分 server 场景全绿**）。
  - 真机影子 8899 受控验收：**62/62 PASS**。m1121 同型 **10/10 召回**（中位 **4.127s**，max 4.162s）；进程组 3.737s；孤儿 sh 1.505s；watchd CPU **0.68% 单核**（40s 稳态窗口，27 ticks）；120s soak RSS 3856→3856 KB、fd 12→12、kills=0、audit_errors=0；ATCB tracked 1187、7 个 pinned maps present；L1.1–L1.27、V1.20.1–V1.20.12 全 PASS（401/-32005、audit head/verify 外部锚点、bench 拒绝、policy validate、ns 缺省 readonly、伪造头→anonymous、0600、metrics 鉴权/strict/degraded=false）。
  - 生产门禁：quick `20261220-020454-内核门禁.txt` **全链通过（0/5 段 FAIL）**；full `20261220-020847-内核门禁.txt` 全链通过（0/5 段 FAIL）。
  - 生产 8788：已备份部署并复核（md5 `bd60fd03b9d115505c6edeca14aba985` / `a3fd48cf0077826dd8c2ca9b0f12eced`，`/version` 1.20.0、`/readyz` 1312/417、`/watch` observe-only/kills=0、`/metrics` auth_admin=bearer/strict/audit_degraded=false、管理面 401 与带 token 200、audit verify valid records 3517、`protect_self=Y`、SELinux Enforcing、双备份齐全；影子 8899 已停并清理）
  - **如实标注**：未额外补做 24h 连续只读 soak（仅 v1.18 历史约 20 分钟/4 样本归档；本版真机验收含 120s 受控 soak），不宣称 24h 完成。审计 P2-1 完整 `start_ticks` 强对账闭环及部分 P3 留待后续；生产仅启用 admin token（未配置 client tokens），strict 下普通请求审计来源为 anonymous 属预期；`/metrics.l1` 实际为 `/metrics` 响应内 `l1` 段。
- 红线遵守：不改 boot.img/AVB/dm-verity、不关 SELinux、不改 lemonbpf loader/内核模块与 `/sys/fs/bpf` pinned maps、不自动杀进程（observe-only，kills 恒 0）、无外部依赖、不做 L3/B；不碰支付、不发真人消息、不改账号。
- 上一版：v1.19.0（A 路线 L1.0：ATCB/capability/namespace/audit）—— 见 [releases/v1.19.0](https://github.com/326486/lemon-kernel-opensource/tree/main/releases/v1.19.0)

## 这是什么

**小柠檬内核**是跑在已 Root 安卓手机上的**端侧 MCP 工具内核**：把设备能力（shell、文件、App 控制、网络、逆向分析、审计）统一封装成 MCP 工具，供支持 MCP 的客户端直接调用，不依赖云端。

- 协议：MCP 2025-06-18（兼容 2025-11-25/2025-03-26/2024-11-05，现代 2026-07-28 dual-era）
- 常驻端口：LemonCore `8788`、Java 桥 `8790`、slim 门面 `8791`/`8792`、控制面板 `8794` 等
- v1.20 增强（仅用户态）：管理面 Bearer 鉴权（默认 0600 令牌文件）、strict 来源认证与 capability/namespace 联动、`/audit/head` + verify 外部锚点、bench 收紧、ATCB 归属与终态/驱逐审计；默认 observe-only、kills=0。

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

## v1.20.0 发布物

- `lemoncore_v120_prod` / `lemoncore_v120_aarch64`：MD5 `bd60fd03b9d115505c6edeca14aba985`，807648 B（同字节，NDK r28 API28 静态构建）
- `LemonCore_v120.c`：MD5 `a3fd48cf0077826dd8c2ca9b0f12eced`，474057 B
- `lemon_full_v261218_public_v120.zip`：公开源码包 + 测试/部署脚本 + 文档
- `MD5SUMS.txt`：生产构建/静态构建分列校验
- 发布说明与验证证据见 `README.md`、`升级报告.md`、`发布说明.md`、`调研与决策.md`、`路线图.md`

## 合规声明

- 本项目仅用于**自有设备**的运维、调试与安全研究；`04-nettools` 含逆向与探测类脚本，请自行评估所在地法律与授权范围，**不要用于未授权目标**。
- 仓库内凭据、私有路径、隧道地址均已脱敏；运行时令牌需自行注入并妥善保管。
- 只读观测与能力门禁默认保守：不自动杀进程、不修改系统分区、不关闭 SELinux。

## 已知限制（v1.20.0）

1. 未额外补做 24h 连续 soak（仅 v1.18 历史 20min/4 样本归档，无异常）；本版含 120s 受控 soak，长稳观察应在后续补齐。
2. 审计 P2-1 完整 `start_ticks` 强对账闭环及部分 P3 仍列后续；本版加 stale 事件过滤、PID 复用转移、stat 容错、容量驱逐审计等降险。
3. 生产仅启用 admin token（default 文件）；client tokens 仅 env 支持（未文件化），strict 下未认证请求审计来源为 anonymous；需 per-source 规则时另行注入。
4. capability/namespace 为软件层策略，不构成内核强制隔离；L3 BPF LSM 仍未做；enforce 仅门禁工具调用、不冻结进程。
5. conformance 非计分扩展/pending 项存在 31 项失败，与基线逐项一致，非本次回归。
