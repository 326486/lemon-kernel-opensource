# 小柠檬内核源码仓库

## 🚀 最新发布：LemonCore v1.19.0（2026-12-20）

- 发布页：[Releases · v1.19.0](https://github.com/326486/lemon-kernel-opensource/releases/tag/v1.19.0)
- 发布目录：[releases/v1.19.0](https://github.com/326486/lemon-kernel-opensource/tree/main/releases/v1.19.0)
- 源码：[`LemonCore_v119.c`](https://github.com/326486/lemon-kernel-opensource/blob/main/releases/v1.19.0/LemonCore_v119.c) ｜ 生产构建：[`lemoncore_v119_prod`](https://github.com/326486/lemon-kernel-opensource/blob/main/releases/v1.19.0/lemoncore_v119_prod) ｜ 静态构建：[`lemoncore_v119_aarch64`](https://github.com/326486/lemon-kernel-opensource/blob/main/releases/v1.19.0/lemoncore_v119_aarch64)
- 本次更新（**A 路线 L1.0：Agent OS 用户态内核面**，在 v1.18 只读观测基础上补齐四块）：
  ① **完整 ATCB 进程表**：生命周期状态机（discovered/running/orphan/exited/reaped + 转移环）、会话来源（`X-Lemon-Client`/`X-Lemon-Session`/`Mcp-Session-Id`/`Authorization` token_fp=sha256 前 16 位不落原文）、父子祖先链（最多 8 层，带缓存与错峰刷新）、资源记账（rss_peak/threads/vsize_rss/sid/源 env 标签 `LEMON_SOURCE`/`LEMON_NAMESPACE` 与父进程继承）；`/atcb` 与 MCP `kernel/atcb`。
  ② **Capability 模型**：per-tool/按来源授权规则，readonly/readwrite/dangerous 分级 + 显式 deny_tool/deny_all，默认 `enforce=false` 保持现状；支持 `kernel/capability` 的 status/add_rule/remove_rule/clear_rules/check/override set|clear 与 set_enforce（true/false/observe/enforce）；observe 仅记录 would_deny，enforce 在 `tools/call`/`kernel/batch` 预门禁拒绝；`/capabilities`。
  ③ **SHA-256 审计哈希链**：`audit.jsonl` 逐条 `prev_hash→entry_hash` 可独立用 hashlib 复算，`/audit/verify` 返回 records/verified/broken_at/reason；篡改可定位；`/audit` 分页。
  ④ **逻辑命名空间**：软件层工具视图/允许工具/最大 class/调用配额（quota_calls）；`kernel/namespace` create/update/delete/list，HTTP `/namespaces`；未知 namespace 拒绝；不依赖 mount namespace。
  ⑤ 对外统一面：MCP `kernel/l1` 与 `kernel/atcb`、`kernel/capability`、`kernel/namespace`、`kernel/audit`；HTTP `GET /capabilities /namespaces /audit/verify /audit /atcb /l1`；`/metrics.l1` 汇总；`tools/list` 增加 namespace 感知且无 namespace 时逐字节兼容。
- 关键校验（**生产构建与静态构建分列**）：`lemoncore_v119_prod` = 生产构建 md5 `67e23a9cd1fa399f547ad803af678773`（786752 B，8788 在线字节；NDK clang API28 aarch64 -O2 -static -s，与静态构建同字节）｜ `lemoncore_v119_aarch64` = 静态构建 md5 `67e23a9cd1fa399f547ad803af678773`（786752 B）｜ `LemonCore_v119.c` md5 `c1e2f98b5a01f0ede4852059bf830188`（444972 B）
- 验证摘要：
  - 本地：回归 **182/182**、L1 专项 **59/59**、watch **24/24**；ASAN+UBSAN 回归 168/168、L1 59/59、watch 24/24、fuzz 334 cases bad=0 SANITIZER_REPORTS=0。
  - 官方 MCP conformance（requirements 2026-07-28）：**148 passed / 31 failed**，逐场景与 v1.18 基线完全一致（diff_rc=0，37/37 计分 server 场景全绿；非计分扩展/pending 失败不变）。
  - 真机影子 8899 受控验收：**50/50 PASS**。m1121 同型 **10/10 召回**（中位 4.145s，max 4.357s）；进程组 3.708s；孤儿 sh 1.436s；watchd CPU **1.00% 单核**（预热后 40s 稳态窗口，40 ticks；较早期构建 1.30% 优化，启动首批进程不再 young 连采、内核线程 1/20 采样、cmdline/祖先链分槽错峰）；120s soak 无泄漏、kills=0、audit_errors=0；ATCB tracked 1206、/atcb 与 /metrics.l1 一致；L1.1–L1.27 全 PASS（含审计链 Python hashlib 独立复算、中间行篡改检测、namespace 配额/拒绝、per-source 规则、enforce 拒绝 dangerous、observe 恢复）。
  - 生产 8788 已部署 v1.19.0（DRY_RUN→FORCE=1；双备份 `lemoncore.bak.261220_pre_v119` + `backup_bin_history/261220_pre_v119` + `LemonCore.c.bak_261220_pre_v119`；副本 md5 与源/二进制一致；`/version` 1.19.0、`/readyz` 1312/417、`/watch` observe-only/kills=0、`protect_self=Y`、SELinux Enforcing）；影子 8899 已停并清理。
  - **如实标注**：24h 连续 soak 未完成——只读采集器实际仅运行约 20 分钟、4 条样本（00:12–00:27，无异常：kills=0、audit_errors=0、7 maps present、watchd 0.726–0.746% 单核），为部署 v1.19 提前收数并停止，不能宣称 24h 完成。D5 的 1.00% 为预热后稳态窗口；冷启动首轮全表建链/读取有一次性开销（前 40s 窗口曾测 1.12–1.57%，随预热消失）。ASAN 的回归为 168 项（ASAN 模式跳过旧二进制对照项，与 v1.18 一致）。
- 红线遵守：不改 boot.img/AVB/dm-verity、不关 SELinux、不改 lemonbpf loader/内核模块与 `/sys/fs/bpf` pinned maps、不自动杀进程（observe-only，kills 恒 0）、无外部依赖、不做 L3/B；不碰支付、不发真人消息、不改账号。
- 上一版：v1.18.0（L2-mini 只读观测 + 最小 ATCB 进程表）—— 见 [releases/v1.18.0](https://github.com/326486/lemon-kernel-opensource/tree/main/releases/v1.18.0)

## 这是什么

**小柠檬内核**是跑在已 Root 安卓手机上的**端侧 MCP 工具内核**：把设备能力（shell、文件、App 控制、网络、逆向分析、审计）统一封装成 MCP 工具，供支持 MCP 的客户端直接调用，不依赖云端。

- 协议：MCP 2025-06-18（兼容 2025-11-25/2025-03-26/2024-11-05，现代 2026-07-28 dual-era）
- 常驻端口：LemonCore `8788`、Java 桥 `8790`、slim 门面 `8791`/`8792`、控制面板 `8794` 等
- v1.19 新增（仅用户态）：`/capabilities`、`/namespaces`、`/audit`、`/audit/verify`、`/atcb`、`/l1`，`/metrics.l1`，MCP `kernel/capability|namespace|audit|atcb|l1`；全部默认保守：capability enforce=false、namespace 空、observe-only、kills=0。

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

## v1.19.0 发布物

- `lemoncore_v119_prod` / `lemoncore_v119_aarch64`：MD5 `67e23a9cd1fa399f547ad803af678773`，786752 B（同字节，NDK r28 API28 静态构建）
- `LemonCore_v119.c`：MD5 `c1e2f98b5a01f0ede4852059bf830188`，444972 B
- `lemon_full_v261218_public_v119.zip`：公开源码包 + 测试/部署脚本 + 文档
- `MD5SUMS.txt`：生产构建/静态构建分列校验
- 发布说明与验证证据见 `README.md`、`升级报告.md`、`发布说明.md`、`调研与决策.md`、`路线图.md`

## 合规声明

- 本项目仅用于**自有设备**的运维、调试与安全研究；`04-nettools` 含逆向与探测类脚本，请自行评估所在地法律与授权范围，**不要用于未授权目标**。
- 仓库内凭据、私有路径、隧道地址均已脱敏；运行时令牌需自行注入并妥善保管。
- 只读观测与能力门禁默认保守：不自动杀进程、不修改系统分区、不关闭 SELinux。

## 已知限制（v1.19.0）

1. 24h 连续 soak 未完成（仅 20min/4 样本归档，无异常）；长稳观察应在后续版本补齐。
2. watchd CPU 指标依赖设备负载与预热；冷启动首轮全表建链存在一次性开销，稳态窗口测量 1.00% 单核（阈值边界）。
3. ATCB 内核线程（ppid=2）统计按 1/20 轮转刷新（≈30s），cpu/rss 对内核线程略滞后；用户进程保持 1/5 轮转 + 新进程 fast lane。
4. capability/namespace 为软件层策略，不构成内核强制隔离；L3 BPF LSM 仍未做；enforce 仅门禁工具调用、不冻结进程。
5. conformance 非计分扩展/pending 项存在 31 项失败，与 v1.18 逐项一致，非本次回归。
