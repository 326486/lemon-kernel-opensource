# 小柠檬内核 LemonCore（开源发布）

**最新发布：LemonCore v1.24.0**（2026-12-20）— token 生命周期补全（显式 TTL/管理员轮换/作用域声明）、client/readonly 全量只读工具白名单（441/1322）、watchd 稳态 CPU 再收敛、soak 空读保护与自动重启守护。

- Release: https://github.com/326486/lemon-kernel-opensource/releases/tag/v1.24.0
- 发布目录: `releases/v1.24.0`
- 生产二进制 md5 `619c649bbe7c08f97aba05e1734ba686`（853360 B，aarch64 静态）；源码 md5 `f844bd33abdd1d07529f2c6cc3df2af2`（543984 B，纯 C 单文件）。
- 上一版：v1.23.0 https://github.com/326486/lemon-kernel-opensource/releases/tag/v1.23.0

## 定位口径：目标是系统内核，v1.24.0 仍是 L1/L2 阶段，不称「已是系统内核」
- **已具备（L1 系统服务层原语 + L2 事件策略观测）**：单进程纯 C MCP 服务化（supervisor 托管、token 文件 0600、readonly/admin/client 角色、文件凭据显式 created/expires/ttl、管理员令牌 0600 原子轮换）；ATCB 进程表（生命周期/来源/祖先链/资源记账、start_ticks 强对账与 PID 复用分离）；审计哈希链持续追加；软件配额/限流/会话并发；逻辑 namespace 工具视图；L2 只读消费 7 个 eBPF pinned maps（observe-only，`would_freeze` 仅输出不执行）；`/capabilities`、`/quota/panel`、`/tokens`、`/watch`、`/metrics` 鉴权接口。
- **量化覆盖（v1.24 生产实测）**：8788 本地工具 **1322** + 上游工具 **417**（`/readyz` ready，pid 28029）；client/readonly 只读白名单 **441** 个（1322 中按分级判定为 RO；其余默认拒绝），真机负例 `tx_exec`、`file_write_text` 均拒绝；/tokens lifecycle 显式暴露 `env_revoke:false, env_ttl:false`；/watch interval=1600ms、scan_ms_last≈8–14ms、scan_ms_avg≈14.5ms、kills=0、would_actions=0；watchd 长窗 CPU 与 m1121 结果见升级报告；L2 处理持续增长，would_freeze=0；测试：V124 NEW 33/33、L1 59/59、NEW 58/58、WATCH 22/22、REGRESS 168/168、V122 33/33，ASAN+UBSAN 全过，fuzz 334 bad=0，conformance 37/37 计分场景全绿。
- **还差的边界（不夸大）**：
  - **L2 尚未闭环**：当前为 observe-only / 可配置策略位 + `would_freeze` 观测；不自动杀进程是红线；误报统计与真正策略执行仍未做。
  - **L3 BPF LSM 强制**：现 NO-GO（内核缺 FTRACE 配置，attach ENOTSUPP）；**L4 kprobe/调度**：未启动。
  - **隔离/配额边界**：仅逻辑 namespace 与用户态软件限流；无 cgroup cpu/mem 控制器、无 USER_NS/PID_NS/Landlock、无 SELinux 域迁移，不碰 boot/AVB/dm-verity/SELinux/lemonbpf loader/内核模块/pinned maps。
  - **token 边界**：revoke/TTL 仅覆盖文件凭据（TTL 覆盖文件凭据+管理员文件令牌）；env token 不支持 revoke/TTL，已在 `/tokens` 与 `/metrics` lifecycle 字段明示。
  - **长稳**：24h 连续只读 soak 未到点（到点约 12-21 02:54 CST；guard pid 18544 运行，soak_v124+空读保护），不宣称完成。
  - 里程碑改名条件：真正具备「系统服务 + 事件 + 策略执行闭环 + 24h 长稳」后再改名，当前暂不改名。

## v1.24.0 新增/修复
1. **token 生命周期**：`token_ttl.conf` 0600 持久化；过期即时 401 并计 `auth_expired_denied`/审计 `token_expired`；`set_ttl`、`rotate_admin`（旧 token 立即 401、新 token 立即 200）；env token 不覆盖并在 `/tokens` 声明。
2. **client/readonly 白名单**：`tools/call` 角色<=readonly 必须命中 `l1_client_tool_allowed`（仅 `LK_CAP_RO`），漏判即拒绝；计 `auth_client_tool_denied`/`auth_role_denied` 并审计 `client_tool_not_in_readonly_whitelist`。
3. **watchd CPU 留余量**：稳态 stride 统一 64（新进程 young/已 flagged 每 tick），watch 默认间隔 1500→1600ms（m1121 最大 4.479s≤4.5s）；长窗复测 0.892%。
4. **soak 稳健性**：`soak_v124.py` 空读保护（health `_err` 或 pid<=0 跳过不写）＋ `soak_guard_v124.sh` 固定 deadline 自动重启守护（sleep 5，不忙等），继续追加原 `soak.jsonl`。
5. **部署脚本**：修正 health 版本判定为 1.24.0；双备份 v1.23 到 `pre_v124`，二次构建备份到 `pre_v124b`。

## 合规红线
不碰 boot.img/AVB/dm-verity；SELinux 保持 Enforcing；不改 lemonbpf loader/内核模块/pinned maps；不自动杀进程（kills=0）；纯 C 单文件无外部依赖；不做 L3/B；暂不改名；不夸大。

## v1.24.0 实测摘要
- 生产 8788 v1.24.0 build Dec 20 2026 11:31:18，pid 24643（readyz 1322+417）；/watch interval=1600ms、kills=0、would_actions=0。
- 真机影子 8899：D5 30s CPU 0.83%（25 ticks，RSS 3856KB，fds 12）；m1121 10/10，最大 4.479s、中位 4.4105s。
- token TTL/rotate：本地单测 TTL1–TTL8、RA1–RA4 全过；真机 /tokens 暴露 lifecycle 与 counters。
- 白名单：441/1322 只读；真机负例 2（tx_exec、file_write_text）+ 本地 1（t_echo），拒绝计数 auth_client_tool_denied=2、auth_role_denied=2。
- soak：空读保护+自动重启守护；24h 到点 2026-12-21 02:54 CST，未到点如实标注。
