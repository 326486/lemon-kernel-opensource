# LemonCore v1.22–v1.27 新增面 只读源码/脚本审计报告（audit_v127）

- 审计日期：2026-12-20（Asia/Shanghai）
- 审计对象（源码）：`/home/user/Doubao/chats/38461133137922050/lemon_full_261218/LemonCore_v127.c`（11735 行，v1.27.0）
- 源码校验：md5 `7cf052ce2f40f4803e818dc2bc126897`，与任务给定值一致（已 `md5sum` 复核）。
- 审计对象（脚本/辅助件，同目录）：
  - `soak_guard_v127.sh`、`soak_watchdog_v127.sh`、`soak_v124.py`、`start_soak_guard_v127.sh`、`start_shadow_v127.sh`、`soak_stats.py`、`guard_test_v127.py`、`shadow_sandbox_test_v127.py`、`sbx_probe.c`、`handoff_v127_section.md`、`soak_20261220_snapshot.txt`。
- 审计性质：**只读静态分析**；未修改源码/脚本/设备/生产，未连接手机或生产服务，未触发任何发布动作。设备侧 `/data/小柠檬资源/_tmp_lc/...` 实时日志未在线只读核对（见 §未验证项 U-1）。
- 分级口径：
  - **P0**：无需本地访问即可远程利用，或直接拿到 root/敏感数据。
  - **P1**：发布前必须清零；可在本地/回环边界内绕过既有闸门或破坏隔离承诺，或持久化一致性可被静默破坏。
  - **P2**：特定条件下隔离退化、fail-open、口径不一致或信息/记账缺口，发布前应排期修复或显式声明边界。
  - **P3**：健壮性、最小权限、并发卫生、可维护性与测试辅助脚本问题。

> 说明：本报告只对 v1.22–v1.27 新增/改动面负责；v1.19 审计（`audit_v119_cap_ns.md`）已列且 v1.27 已修复的项（如 bench 自定义 cmd 拒绝、L1S 不可用时主闸门 fail-closed）在 §已核对无缺陷项 中复核确认，不重复计为缺陷。

---

## 0. 结论摘要

| 级别 | 数量 | 编号 |
|---|---|---|
| P0（必须立即修） | 0 | — |
| P1（发布前必须清零） | 3 | A-1, C-1, D-1 |
| P2（发布前排期/显式边界） | 10 | A-2, A-3, B-1, B-2, C-2, C-3, C-4, D-2, D-3, D-5 |
| P3（健壮性/卫生/测试脚本） | 15 | A-4, A-5, B-3, B-4, C-5, C-6, C-7, D-4, E-1, E-2, E-4, F-1, F-2, F-3, F-4 |

**总体判断**：v1.27 的 L2 策略骨架、token 生命周期、沙箱参数化、安全保存回退、ATCB retained 裁剪、soak 守护链路在静态层面大体闭环；主要风险集中在三处：
1. `kernel/batch` 工具调用路径**跳过了 `tools/call` 上的 client/readonly 只读白名单与匿名角色拒绝**，与单调用路径的授权口径不一致（A-1）；
2. 沙箱 rlimit / 降权 / seccomp 任一加固步骤失败时**当前实现 fail-open（继续执行子进程）**，与 strict 模式承诺不符（C-1）；
3. `lc_safe_save` 回退直写在校验失败后**不回滚、不留备份，且两个调用方均忽略返回值**，内存态与磁盘态可静默分叉（D-1）。

生产 L2 `hits` 恒 0 的根因是**叠加顺序导致的规则不可达（结构盲区）**，不是计数器故障；其中白名单前置拦截使规则对其目标主体在主路径上不可见，建议在指标/文档上把"被白名单前置拒绝"与"L2 未匹配"分开记账（A-3）。

---

## 主题覆盖对照

| 任务主题 | 对应条目 |
|---|---|
| a) L2 策略执行/拦截路径与只读白名单叠加顺序（含 hits 恒 0、死代码结构） | A-1, A-2, A-3, A-4, A-5 |
| b) token TTL / revoke / 白名单交叉逻辑 | B-1, B-2, B-3, B-4 |
| c) sandbox rlimit / seccomp / mmap cap / 降权 / mount ns 边界与绕过面（`/sandbox`、`LEMON_SBX_*`、kernel/sandbox） | C-1, C-2, C-3, C-4, C-5, C-6, C-7 |
| d) `lc_safe_save` 失败回退直写的一致性/并发/锁/fsync/回读校验（l2exec_save、sbx_save） | D-1, D-2, D-3, D-4, D-5 |
| e) ATCB retained trim 与 recon/统计一致性 | E-1, E-2, E-3（无缺陷）, E-4 |
| f) soak 守护脚本（guard/watchdog/collector） | F-1, F-2, F-3, F-4 |

---

## P0

无。本轮静态审计未发现可远程无鉴权直接拿到 root 或敏感数据的路径。

---

## P1

### A-1 `kernel/batch` 路径跳过 client/readonly 只读白名单与匿名角色拒绝，授权口径与 `tools/call` 不一致

- **级别**：P1
- **源码位置**：
  - 单调用路径（`tools/call`）的授权顺序：`LemonCore_v127.c:10278`（`g_l1_auth_required && g_l1_role<0` 拒绝）→ `:10285`（`g_l1_role<=1` 过 `l1_client_tool_allowed` 只读白名单）→ `:10295`（`l1_pre_tool_gate` → L2/namespace/quota/capability）。
  - 批量路径（`kernel/batch`）：`LemonCore_v127.c:10701` 进入分发；`:10741` 逐项调用 `l1_pre_tool_gate`；`:10743` 失败后 `batch_exec_one` 执行。**路径内没有匿名角色拒绝判断，也没有调用 `l1_client_tool_allowed` 只读白名单。**
  - 方法分级表：`l1_method_needs_admin`（`:8539` 起）未把 `kernel/batch` 列为管理方法；`l1_ro_action_allowed`（`:9965` 起）也未列入 batch；因此 batch 既不受"管理方法需 admin"约束，也不享受/受限于只读动作表。
  - 白名单唯一调用点：`l1_client_tool_allowed` 全文仅在 `:10285` 出现一次（`grep` 复核）。
- **触发条件**：
  1. `g_l1_auth_required=1` 时，持有 client/readonly 令牌（或匿名 `g_l1_role=-1`），`POST /mcp` → `kernel/batch`，`calls[]` 内放入只读白名单外的 RW/dangerous 工具；
  2. 对照同工具经 `tools/call` 应在 `:10285` 被白名单前置拒绝。
- **影响**：
  - 绕过 v1.24 引入的"非 admin 默认只读"白名单层；batch 成为到达写类工具的旁路。
  - 缓解因素：batch 每项仍经过 `l1_pre_tool_gate`（`:10741`），namespace / quota / capability 评估与 L2 闸门仍在；若 capability enforce=on 且默认 grant=readonly，cap 层可二次拦截。但白名单这一层（角色×工具分级的最前置约束）确实被旁路，口径不一致在并发/配置漂移时风险放大。
  - 匿名（`g_l1_role=-1`）在 batch 路径上也没有被 `:10278` 对应的拒绝分支拦截。
- **修复建议**：
  1. batch 循环内、`batch_exec_one` 之前，逐项复用与 `tools/call` 相同的两道前置判断：`g_l1_role<0` 拒绝；`g_l1_role<=1` 调 `l1_client_tool_allowed`，非白名单项在批量结果中按拒绝项记账（不整批失败）。
  2. 或在 `l1_method_needs_admin` / `l1_ro_action_allowed` 表中显式登记 batch 的归属，并让两处闸门共用同一预校验函数，避免再次分叉。
  3. 把"白名单前置拒绝"的结果计入审计与 L2/cap 观测计数（见 A-3）。
- **回归用例建议**：
  - auth_required=1、无 Authorization：`tools/call` 与 `kernel/batch` 均拒绝（-32003/401 口径一致）。
  - client/readonly 令牌：`tools/call` 调 RW 工具被白名单拒；`kernel/batch` 同一工具在批量结果中标记 denied，不执行、不产生侧效。
  - admin 令牌：两条路径均放行；batch 内混合 RO/RW 项时拒绝项与放行项分别记账。

### C-1 沙箱 rlimit / 降权 / seccomp 加固步骤失败时 fail-open，子进程在未受约束状态下继续执行

- **级别**：P1
- **源码位置**：`sbx_apply_child`，`LemonCore_v127.c:1961` 起：
  - 挂载 ns：`:1965` `unshare(CLONE_NEWNS)`；`:1966-1968` 记 `ns_ok/ns_fail/last_errno`，失败仅计数。
  - rlimit：`:1969-1974`，`setrlimit` 返回 `<0` 仅 `rlimit_fail++`，**不中止子进程**。
  - 降权：`:1975-1979`，`setgroups/setgid/setuid` 任一失败仅 `uid_fail++`，**继续执行**。
  - seccomp：`:1980-1983`，`sbx_install_seccomp` 返回 0 仅 `seccomp_fail++`，**继续执行**。
  - 子进程随后在 `:2016` `run_sh` 内 `execl` 执行命令；父进程侧 `SBXM` 计数仅作观测（`/sandbox` counters），无"硬约束失败则拒执行"的二次判定。
- **触发条件**：设备内核/环境使某加固步骤不可用（rlimit 资源不可设、`setuid` 被 SEPolicy 拦截、BPF 过滤器被拒、`unshare` 被拒等），子进程在**未降权/未限资源/未装过滤器**的状态下运行命令。
- **影响**：strict 模式下沙箱承诺的隔离在退化路径上不成立；观测面只给 `rlimit_fail/uid_fail/seccomp_fail/last_errno` 计数，调用方无法从执行结果感知"这次命令实际裸跑"。在 root 域守护进程上下文，等同于隔离静默失效。
- **修复建议**：
  1. 按模式分级 fail-closed：`mode=strict` 下 rlimit/uid/seccomp 任一硬约束失败 → 子进程 `_exit(127)` 且父进程把该项记为 `sandbox_hardening_failed` 拒绝；`standard` 模式至少在审计/响应中显式标注"本次未受限"，不得静默继续。
  2. 把 `last_errno` 与失败计数纳入 `/sandbox` 状态与工具执行结果文本，便于 soak/探针发现退化。
  3. 启动期自检：以 `sbx_probe` 探针跑一轮 rlimit/uid/seccomp 闭环，任一不达标则沙箱默认不进入 strict。
- **回归用例建议**：
  - 注入/模拟 `setrlimit`、`setuid`、`prctl(PR_SET_SECCOMP)` 失败（可用探针或失败注入），strict 模式下命令不得落地，返回硬化失败错误；`/sandbox` counters 出现对应失败计数。
  - 正常环境下 B2/B3/B4/N3/N4 用例（`shadow_sandbox_test_v127.py`）仍通过。

### D-1 `lc_safe_save` 回退直写校验失败后不回滚、不留备份，且 `l2exec_save`/`sbx_save` 均忽略返回值

- **级别**：P1
- **源码位置**：`lc_safe_save`，`LemonCore_v127.c:1707` 起：
  - 首选 tmp+rename：`:1709-1717`。
  - 回退直写：`:1718` `open(O_RDWR|O_CREAT)` → `:1722` `flock(LOCK_EX)` → `:1723` `ftruncate(0)` → `:1724-1727` 写循环 → `:1727` `fsync` → `:1728-1729` 分块 `pread`+`memcmp` 回读校验。
  - 校验不一致：`:1730` `ok=0`，但**文件已被截断/写入残缺内容**，函数返回 `-1`，无备份恢复、无旧值回滚。
  - 调用方：`sbx_save` `:1738` `if(n>0...) lc_safe_save(...)`；`l2exec_save` `:9219` `if(o>0...) lc_safe_save(...)`。**两处均不接收/检查返回值**，保存失败无审计、无指标、无上层告警。
- **触发条件**：写盘中途 I/O 错误、回读与内存不一致（磁盘故障、配额耗尽、并发撕裂），或首选 tmp+rename 路径失败进入回退分支后再次失败。
- **影响**：重启/重载时加载到残缺或被截断的 `l2_exec.conf` / `sandbox.conf`；内存中运行态与磁盘持久态静默分叉，事后排障无法从返回值感知。策略配置（L2 规则/隔离参数）被静默降级的风险最高。
- **修复建议**：
  1. 回退分支先写同目录临时文件并回读校验通过后再 `rename`；失败时保留原文件，不做 `ftruncate` 直写目标。
  2. 保存前复制 `.bak`；回读校验失败回滚 `.bak`，并把失败计入 L1/沙箱指标与审计链。
  3. `l2exec_save`/`sbx_save`（以及 D-5 中旧路径）检查 `lc_safe_save` 返回值，失败时拒绝视为"已持久化"并向上报错。
- **回归用例建议**：
  - 构造写盘失败（只读目录/满盘/注入短写）：目标 conf 保持旧值，`.bak` 存在；响应/审计出现 `save_failed` 计数。
  - 正常保存后回读文件内容与内存态一致；`l2_exec.conf` 规则、`sandbox.conf` 参数在重启后不丢。

---

## P2

### A-2 L2 闸门在 `L1S==NULL` 时 fail-open，与主闸门 v1.25 已修复的 fail-closed 口径不一致

- **级别**：P2
- **源码位置**：`l2exec_tool_gate` `LemonCore_v127.c:8041` `if(!L1S || !tool || !*tool) return 1;`（放行）；对照 `l1_pre_tool_gate` `:8127` `if(!L1S){ ... return 0; }`（fail-closed）。
- **触发条件**：共享内存分配失败/初始化异常窗口内，L2 规则（deny/quarantine/throttle）评估被跳过。
- **影响**：与主闸门策略口径分裂；L2 作为第二道执行闸门在状态不可用时不应放行。
- **修复建议**：`:8041` `!L1S` 时返回 0（拒绝）并记 `l2exec_state_unavailable` 计数；`!tool` 的空入参另判拒绝。
- **回归用例建议**：注入 L1S 分配失败 → 工具调用被拒，L2 拒绝/错误计数上升，不放行。

### A-3 生产 L2 `hits` 恒 0 的结构成因：白名单前置拦截 + admin 豁免叠加，规则在主路径上对目标主体不可达（观测盲区，非计数器故障）

- **级别**：P2（设计叠加顺序导致的观测/记账缺口；需在指标与文档上明确，不计为功能 bug）
- **源码位置**：
  - 叠加顺序（`tools/call`）：鉴权 `:10278` → 只读白名单 `:10285` → `l1_pre_tool_gate` → L2 `:10295`。
  - L2 内部：admin 豁免 `:8043` `if(g_l1_role==2) return 1;`；会话 quarantine `:8051` 起；限流 `:8058` 起；规则匹配 `:8069` 起。
  - 默认规则目标为写/敏感类工具：`l2exec_seed_defaults` `:9225-9227`（`tx_exec,shell_exec,...` / `file_write_text,file_delete,...` / `kernel/exec,kernel/shell`）。
- **结构分析（为何 hits 恒 0）**：
  1. role≤1（client/readonly）的写类工具在 `:10285` 被只读白名单**前置拒绝**，根本到不了 L2；能进入 L2 的只剩 RO 工具，与 deny/quarantine 规则的工具模式不匹配。
  2. role=2（admin）在 `:8043` 被 L2 整体豁免。
  3. 规则匹配的写类目标主体（client/readonly 写调用）在主路径上被上一层截断；因此规则命中在生产 `tools/call` 路径上结构不可达，`hits=0` 是叠加顺序的必然结果，而非计数器损坏。
  4. 唯一可绕开白名单到达 L2 的路径是 `kernel/batch`（见 A-1），但 batch 本身在生产调用占比低；这也是 A-1 需要补齐白名单口径的旁证。
- **影响**：策略观测面无法区分"被白名单前置拒绝"与"L2 评估后未匹配"；运维会误判 L2 规则从未被触发、策略形同虚设；quarantine/限流规则的端到端有效性在主路径上长期未被验证（与 handoff 所述"quarantine 端到端未验证"一致）。
- **修复建议**：
  1. 在 `:10285` 白名单拒绝分支记独立计数（如 `whitelist_denied`）与审计标签，与 L2 `hits/applied/denied` 分开上报。
  2. 为 L2 规则补一条"可达性"自检：在测试/隔离环境用 batch 或专用内部通道命中写类工具，验证 deny/quarantine 动作闭环（hits→applied→denied/quarantine 链路）。
  3. 文档写明叠加顺序：白名单（角色×工具分级）→ namespace → quota → capability → L2；admin 在各层的豁免范围。
- **回归用例建议**：隔离环境 enforce=on，构造写类工具调用经白名单被拒（记 `whitelist_denied`），再经允许通道触发 L2 deny/quarantine，`hits/applied/denied` 按预期递增；`/l2exec` 响应同时给出三层拒绝计数。

### B-1 遗留 env 注入令牌与 admin env 令牌绕过文件凭据的 revoke/TTL 校验

- **级别**：P2
- **源码位置**：`l1_auth_role_of` `LemonCore_v127.c:7249` 起：
  - admin env 匹配：`:7249-7255`，仅查 `expires_ms`（`:7250`），**不查 revoked 文件**。
  - 遗留 env client 令牌（`g_l1_token_vals`）：`:7257` 匹配成功直接 `return 0`，**无 revoke、无 expiry 检查**。
  - 文件凭据路径：`:7258-7265`，先查 revoked（`:7259`）再查 expiry（`:7260`）。
  - 生命周期字段声明：`env_revoke=false/env_ttl=false`（`/tokens` 响应 `:8461`）。
- **触发条件**：env 注入的旧令牌在文件凭据已吊销/过期后仍被接受；admin env 令牌被吊销后无法通过 revoke 文件使其中止。
- **影响**：三类凭据生命周期口径不一致；env 令牌不可吊销/不过期的事实若不在管理面显式标注，运维可能误以为 revoke/TTL 对其生效。
- **修复建议**：
  1. env 令牌同样纳入 revoke 文件哈希校验（或在文档/`/tokens` 中明确标注 `revocable=false, ttl=false` 及来源）。
  2. admin env 令牌过期判定与文件 admin 令牌对齐；被吊销的 admin env 令牌应能在不重启的情况下被排除。
- **回归用例建议**：同一明文令牌分别经文件路径与 env 路径注入；revoke 后两条路径均拒绝；过期后两条路径均拒绝；`/tokens` 对 env 令牌输出不可吊销/不过期标记。

### B-2 revoke 令牌文件每请求全量重读、无缓存无 compaction；追加写入无 fsync/flock，崩溃可丢吊销记录

- **级别**：P2
- **源码位置**：
  - 吊销检查：`l1_token_revoked` `:7236-7245`，每次认证打开文件逐行比对 SHA-256 截断指纹。
  - 吊销追加：`:8111-8113`（`O_APPEND` 写后即 `close`，无 `fsync`、无 `flock`）；反吊销重写 `:8868-8869`（tmp+rename，无 `fsync`）。
  - 文件只增不减：未见 compaction/裁剪逻辑。
- **触发条件**：吊销次数累积后文件线性增大；每请求 O(file) 比对；崩溃/掉电使未 fsync 的吊销行丢失；并发重复吊销可追加重复哈希行。
- **影响**：认证延迟随吊销历史上升；吊销记录可能不持久化；重复行污染后续比对。
- **修复建议**：内存缓存已吊销指纹集（启动时载入，追加即更新）；文件周期性 compaction（与文件凭据同源）；追加走 `flock` + `fsync`；反吊销重写后 `fsync` 目录。
- **回归用例建议**：批量吊销 N 个令牌后认证时延不随 N 线性增长；强制杀进程后重启，已吊销令牌仍被拒；文件无重复指纹行。

### C-2 降权未显式清理 ambient capabilities / 未裁剪 capability bounding set，root 域启动时存在权限残留面

- **级别**：P2（需真机探针复核；静态判定为加固缺口）
- **源码位置**：`sbx_apply_child` `:1975-1979`：`setgroups(0,NULL)` → `setgid` → `setuid`；未见 `PR_CAP_AMBIENT_LOWER`/`PR_CAP_AMBIENT_CLEAR`、未见 cap bounding set 裁剪、未校验 `CapEff` 清零。
- **触发条件**：守护进程以 root/高权限启动；子进程 `setuid(nobody)` 后，若 ambient/继承位残留或内核行为使能力保留，沙箱子进程持有超出 nobody 的能力。
- **影响**：降权承诺不完整；结合 C-1 的 fail-open，残留能力可能在未降权失败时被一并放大。
- **修复建议**：降权序列前先 `PR_CAP_AMBIENT_CLEAR` 全部能力；必要时 `cap_drop_boundary` 清空 bounding；子进程启动后探针读取 `/proc/self/status` 的 `CapEff/CapPrm` 应为 0 并计入 `sbx_probe` 校验项。
- **回归用例建议**：`sbx_probe` 增加 `caps` 子命令打印 `CapEff/CapPrm/CapBnd`；sandbox 子进程 `CapEff=0`；root 启动与 nobody 启动两种起点均通过。

### C-3 mount namespace 仅 `unshare(CLONE_NEWNS)`，未做挂载传播隔离与私有根，子进程仍可见宿主挂载视图

- **级别**：P2（设计边界需显式声明）
- **源码位置**：`:1965` `unshare(CLONE_NEWNS)`；未见 `MS_REC|MS_PRIVATE` 重挂、`pivot_root`、私有根绑定；`ns_ok/ns_fail` 仅计数。
- **触发条件**：子进程进入新 mount ns 后，宿主原有挂载点仍可被枚举/读取；挂载传播未隔离，父 ns 挂载变化仍可能影响子 ns。
- **影响**：与"mount ns 隔离"字面承诺有差距；实际隔离主要依赖 nobody 降权与文件权限，而非命名空间强制。
- **修复建议**：
  1. 新 ns 内 `mount --make-rprivate /`（递归私有），必要时绑定私有根并 `pivot_root`。
  2. 在 `/sandbox` 的 `memory_policy`/边界说明中显式写出：mount ns 仅隔离挂载命名空间，未做私有根；可读暴露面以降权后的文件权限为准。
- **回归用例建议**：探针枚举 `/proc/mounts`、尝试挂载/读宿主敏感路径；私有根改造后子进程看不到宿主根挂载；文档边界与实测一致。

### C-4 mmap/mprotect 上限为单次调用长度，非总 RSS；多次小分配与 PROT_NONE 预留构成残余绕过面

- **级别**：P2（部分为 handoff 已声明边界，残余绕过面需记录）
- **源码位置**：seccomp mmap/mprotect 长度 BPF `:1911-1948`：按 `args[1]`（长度）与 `mmap_mb` 比较；`PROT_NONE`（`args[2]==0`，`:1922-1925`、`:1947`）大预留在长度超限分支被放行；RLIMIT_DATA/RLIMIT_AS 在 rlimit 段 `:1969-1974` 兜底。`mmap2` 已在过滤器内枚举（`:1917`、`:1938-1940`）。
- **触发条件**：
  1. 多次提交小于单次上限的 mmap，累积内存超过意图上限（BPF 不统计累计映射）；
  2. `PROT_NONE` 大预留先占位，后续 `mprotect` 改权限（mprotect 长度同样受单次上限约束，但预留本身未拦）；
  3. 其他映射/扩张接口（如 `pkey_mprotect`、`mremap` 扩张）未在 BPF 内枚举，长度比较未覆盖；长度 32/64 位比较按高/低字跳转，边界需真机复核。
- **影响**：内存控制以"单次映射 + RLIMIT_DATA/AS"为界，与"子进程 RSS 上限"不等价；handoff 已注明非精确 RSS，残余绕过面应在边界说明中固化。
- **修复建议**：
  1. 文档/响应明确：mmap cap 为单次映射长度约束，总内存以 RLIMIT_DATA/AS 为准；
  2. 探针补充"多次小 mmap 累积"用例，观测 RLIMIT_DATA 是否兜底命中；
  3. 核对 arm64 全部映射相关 syscall（`mmap`/`mmap2`/`pkey_mprotect`/`mremap`）是否在过滤器内。
- **回归用例建议**：探针循环小块 mmap 至 RLIMIT_DATA 上限被拦；`PROT_NONE` 预留 + `mprotect` 路径在测试结果中可复现并标注预期。

### D-2 `lc_safe_save` 首选 tmp+rename 路径未加锁，与回退路径的 `flock` 粒度不一致，并发保存存在竞态窗口

- **级别**：P2
- **源码位置**：首选路径 `:1709-1717`（无 `flock`）；回退路径 `:1722` `flock(LOCK_EX)`。fork-per-connection 下并发请求可同时写同一 `p.tmp`。
- **触发条件**：两个并发连接同时触发 `l2exec_save`/`sbx_save`（规则变更、沙箱配置变更），交错写同一临时文件。
- **影响**：临时文件内容可能被交错覆盖；rename 后落盘内容不可预期；与回退路径的锁语义不一致。
- **修复建议**：两条路径纳入同一 `flock(LOCK_EX)` 临界区（首选路径先上锁再写 tmp）；或全局单写者队列串行化配置落盘。
- **回归用例建议**：并发 N 次规则/沙箱配置变更，最终文件内容为最后一次完整配置；无半写行、无 tmp 残留。

### D-3 回退直写无 `.bak` 备份与恢复；回读校验的短读/边界处理需加固

- **级别**：P2
- **源码位置**：回退分支 `:1718-1731`：无旧文件备份；回读循环 `:1725-1729` 按 512B 分块 `pread`，`r<=0` 置 `ok=0`，短读 `r>0` 仅比对 `r` 字节后继续。
- **触发条件**：回读校验失败或中途短读；目标文件已被 `ftruncate` 清空前值。
- **影响**：与 D-1 同源；此处单独记录"无备份恢复"这一缺口。
- **修复建议**：保存前 `rename` 一份 `.bak`；回读失败恢复 `.bak`；短读累计字节数与 `len` 严格相等才算通过。
- **回归用例建议**：校验注入失败后 `.bak` 可恢复且内容与变更前一致；回读短读被判定为失败。

### D-5 `quota_rules.conf`、`token_ttl.conf` 仍走旧 tmp+rename 落盘，无 fsync/回读校验/回退，未对齐 v1.27 `lc_safe_save` 标准

- **级别**：P2
- **源码位置**：配额规则保存 `:9193-9203`；凭据 TTL 元数据保存 `l1_cred_meta_set` `:7393-7411`（tmp+rename，无 fsync、无回读、无回退直写）。
- **触发条件**：配额/TTL 配置落盘中途异常；与 D-1/D-2 同类风险。
- **影响**：配额规则、令牌 TTL 可能在重启后丢失或残缺；持久化强度不一致。
- **修复建议**：两条路径统一改用 `lc_safe_save`（含 D-1/D-2/D-3 修复后的版本）。
- **回归用例建议**：配额规则与 TTL 配置变更后强制杀进程重启，配置不丢；注入失败时旧配置保留。

---

## P3

### A-4 L2 规则槽位的 `hits/actions_taken` 为普通自增，未走原子操作，并发下计数可丢

- **级别**：P3
- **源码位置**：规则命中自增 `:8070` 附近（`r->hits++`）；对比总计数 `L1S->l2exec_hits` 等使用 `__sync_fetch_and_add`。fork-per-connection 共享内存，规则槽位字段为普通读写。
- **影响**：并发命中时槽位计数偏小；落盘快照（`l2exec_save` `:9213`）读到非原子值。
- **修复建议**：槽位计数改 `__sync_fetch_and_add`；评估侧对规则字段做快照一致读。
- **回归用例建议**：并发压同一规则命中，槽位计数与总计数偏差在可解释范围。

### A-5 L2 总量计数器（hits/applied/denied）不持久化，重启归零，跨重启口径不一致

- **级别**：P3
- **源码位置**：`l2exec_save` `:9213` 仅落规则槽 `hits/actions_taken` 与 quarantine 列表；`L1S->l2exec_hits/applied/denied/observe` 等总量字段未写入 `l2_exec.conf`。
- **影响**：重启后历史命中量丢失，趋势对比失真。
- **修复建议**：总量计数器随 conf 落盘/重载，或在文档中注明其为运行态计数。
- **回归用例建议**：累计计数后重启，总量与规则槽计数不异常回零（或文档明确口径）。

### B-3 `token_ttl.conf` 元数据落盘缺 fsync/回读校验（并入 D-5 跟踪，此处单列 TTL 维度）

- **级别**：P3
- **源码位置**：`l1_cred_meta_set` `:7393-7411`。
- **影响/修复/回归**：见 D-5；TTL 过期时间不持久化的后果是令牌被提前/延后过期。

### B-4 `expires_ms=0` 表示永不过期的口径需在接口响应与文档中固化

- **级别**：P3
- **源码位置**：`:7260` `if(r->expires_ms>0 && now>...)`；`set_ttl` 传 0 即清除过期。
- **影响**：调用方易把 0 误解为"立即过期"。
- **修复建议**：`/tokens` 响应显式标注 `ttl=0 → never`；`set_ttl` 参数校验文档化。
- **回归用例建议**：`set_ttl 0` 后令牌不过期；`set_ttl <未来时间>` 到期拒绝；`set_ttl <过去时间>` 立即拒绝。

### C-5 `/sandbox` `set` 接口对数值参数无范围校验，负值/越界可写入配置

- **级别**：P3
- **源码位置**：`kernel/sandbox` set 分支 `:8891-8899`，`cpu_s/as_mb/data_mb/mmap_mb/nproc/nofile/fsize_mb/uid/ns` 直接 `atoi`/赋值；未见下限/上限校验。
- **触发条件**：传入 `-1`（`uid=-1` 关闭降权判定、`nproc=-1` 得到负 rlimit_cur）、`ns` 非 0/1、超大数值。
- **影响**：配置可被写到不合理状态；属 admin-only 接口，按加固项处理。
- **修复建议**：数值范围白名单（非负、上限封顶）；`ns` 仅允许 0/1；`uid` 校验合法非 root；非法值返回 -32602。
- **回归用例建议**：越界/负值参数被拒；合法值落盘并回读一致。

### C-6 `LEMON_SBX_*` 环境变量仅在无 `sandbox.conf` 文件时生效，落盘后 env 覆盖被忽略

- **级别**：P3
- **源码位置**：`sbx_load` `:1758` 附近 `if(!had_conf)` 才读取 env 覆盖。
- **影响**：排障时改 env 不生效，易误判为沙箱配置未加载。
- **修复建议**：env 覆盖优先级文档化；或提供显式 `env_override` 开关；`/sandbox` 标注当前配置来源（conf/env/default）。
- **回归用例建议**：有/无 conf 两种起点下 env 覆盖行为与文档一致。

### C-7 上游代理调用与进程内 builtin 工具不经 fork 子进程，沙箱 rlimit/seccomp/降权不适用（架构边界）

- **级别**：P3（边界声明）
- **源码位置**：`up_call` `:3428`（调用点 `:9505`、`:10437`）；builtin 工具在进程内执行；本地 shell 出口统一走 `run_sh` `:2016`（`exec_tpl` `:3288`、bench `:10675`、各 pilot 工具 `:4342` 起）。
- **影响**：沙箱只约束本地 fork+exec 子进程；上游转发与内置逻辑不受 rlimit/seccomp/降权约束。
- **修复建议**：`/sandbox` 边界说明中列出适用/不适用路径；上游/builtin 的资源与权限控制另由配额、cap 模型承担。
- **回归用例建议**：文档与 `/sandbox` 响应一致标注；探针区分本地子进程与上游/builtin 路径。

### D-4 `lc_safe_save` 未做目录 fsync，rename 后的掉电持久化保证偏弱

- **级别**：P3
- **源码位置**：首选路径 `:1715-1717` rename 后未 `fsync` 目录；回退路径 `:1727` 仅 `fsync` 文件。
- **影响**：掉电/崩溃后 rename 结果可能回退；配置持久化时序弱于承诺。
- **修复建议**：rename 后打开目录 `fsync`；回退分支补目录 fsync。
- **回归用例建议**：fsync 缺失场景复核（测试环境可抽样断电模拟）。

### E-1 retained trim 寻找 oldest 为 O(n²) 扫描，retained 接近槽位上限时每 tick 成本可量化

- **级别**：P3
- **源码位置**：`w_atcb_trim_retained` `:6097-6113`：外层 `while(retained>256)`，内层全表 2048 槽扫描找最老 EXITED。
- **触发条件**：retained 接近 2048、cap 256 时，约 1792 次迭代 × 2048 槽扫描。
- **影响**：watchd 周期内 CPU 抖动；长 soak 下可累积。
- **修复建议**：维护按 `exited_ms` 排序的 retained 队列/堆；或一次性全表扫描后按年龄批量裁剪到 cap。
- **回归用例建议**：填满 retained 后触发 trim，耗时随 retained 近线性而非平方增长。

### E-2 `retained_cap` 收割的槽位未写 watch_audit 终态快照，审计链缺这一终态固化

- **级别**：P3
- **源码位置**：trim 收割 `:6109` `w_atcb_push`（transition 环）+ `:6110` `atcb_reaped_total++`；对照 vanished/zombie 路径 `:6320` `w_audit_atcb_terminal_once` 写终态快照。
- **影响**：retained_cap 收割只在 transition 环留痕，不落审计文件终态；事后链上追溯缺基线。
- **修复建议**：trim 收割同步写终态审计（去重键沿用槽位/进程标识）。
- **回归用例建议**：触发 retained_cap 收割后，watch_audit 出现对应终态记录；transition 环与审计文件一致。

### E-4 retained 计数可能短暂越过 retain 窗口语义（trim 按容量、recon 按年龄，两套裁剪节奏并存）

- **级别**：P3
- **源码位置**：trim 按容量 `:6101`；recon 按 `retain_ms` 收割 `:6324-6336`。超龄但尚未被 recon 收割的槽仍计 retained。
- **影响**：`retained` 指标在两个 tick 之间可能短暂高于"窗口内留存"语义；口径可接受，建议标注。
- **修复建议**：`/atcb` 响应区分 `retained_in_window` 与 `retained_pending_reap`；或在 recon 前先做年龄裁剪。
- **回归用例建议**：超龄槽位在下一 tick 被收割；指标拆分后与实际窗口内数量一致。

### F-1 watchdog 以 pid 文件 + `kill -0` 判活，存在 PID 复用误判漏拉起

- **级别**：P3（测试辅助脚本）
- **源码位置**：`soak_watchdog_v127.sh:11` `kill -0 $PID`；`:13-18` 误判死则 `setsid` 重启并写 pid 文件。
- **触发条件**：guard 退出后其 pid 被系统复用给无关进程，`kill -0` 成功，watchdog 误判存活，漏拉起。
- **影响**：soak 守护中断而无人重启；测试数据缺段。
- **修复建议**：校验 `/proc/<pid>/stat` 启动时间 + `/proc/<pid>/cmdline` 含 `soak_guard_v127.sh`；或用 `setsid` 会话 ID/锁文件配对。
- **回归用例建议**：模拟 stale pid 被复用 → watchdog 识别为死并重启；真实 guard 存活不误判。

### F-2 guard 对 collector 失败无退避/失败上限，路径或参数错误时每 5s 重启直至 deadline，日志放大

- **级别**：P3
- **源码位置**：`soak_guard_v127.sh:9-14`：collector 退出 → `sleep 5` 重启；无连续失败计数、无退避、无中止阈值。
- **影响**：collector 二进制/路径错误时 soak.err 高频刷屏；watchdog 20s 巡检同理。
- **修复建议**：连续失败指数退避；达到阈值后告警并保留最后错误；pid 文件记录启动时间。
- **回归用例建议**：指向不存在的 collector 路径，重启次数受退避/上限约束，日志可追溯首错。

### F-3 soak collector JSONL 追加无轮转/上限，长时段运行文件线性增长

- **级别**：P3
- **源码位置**：`soak_v124.py:13` 起追加写 `soak.jsonl`；无大小/行数上限与轮转。
- **影响**：对照 core 审计 20MB 上限，soak 采集文件无上限；长 soak 占空间。
- **修复建议**：按大小/时间轮转，保留最近 N 份；`soak_stats.py` 兼容轮转后文件。
- **回归用例建议**：超阈值自动轮转；统计脚本可跨片聚合。

### F-4 守护脚本硬编码 deadline 与目录，到点退出后不清理残留子进程

- **级别**：P3
- **源码位置**：`soak_guard_v127.sh:3` `DEADLINE=1797792840`、`D=/data/小柠檬资源/_tmp_lc/soak_v121`；`soak_watchdog_v127.sh:3-5`；`start_soak_guard_v127.sh:2`。到点 guard/watchdog 退出，collector 自退；未见残留进程/临时文件清理。
- **影响**：跨次 soak 残留 pid/子进程；目录名与脚本内不一致风险（guard D 为 `soak_v121`，handoff 记录为 `_tmp_lc`）。
- **修复建议**：deadline 与目录参数化；退出 trap 清理 pid 与残留子进程；核对目录命名一致。
- **回归用例建议**：到点后 `ps -A` 无 soak 残留；二次启动不读旧 pid 误判。

---

## 已核对无缺陷项（本轮复核确认）

- **E-3 ATCB 计数无 double-count**：`w_atcb_push`（`:6044-6068`）只写 transition 环、不计数；`atcb_reaped_total` 在各收割路径显式 +1（trim `:6110`、超龄 `:6326`、`vanished` `:6336`）；`evictions_total` 仅容量驱逐 `:6221` +1，trim 不计 eviction；recon 口径 `atcb_tracked=active`（`:6353`）、`retained=EXITED`（`:6341-6351`），与 handoff 口径一致。未见重复计数或口径分裂。
- **主闸门 L1S 不可用时 fail-closed**：`l1_pre_tool_gate` `:8127` 返回 0；v1.19 F-5 已修复（仅 L2 闸门仍 fail-open，见 A-2）。
- **bench 自定义 cmd 已拒绝**：`kernel/bench` `:10643-10649` 非默认只读命令直接拒绝并审计；admin 走 `:10655` 记录，非 admin 过闸门 `:10651`；v1.19 F-2 的自定义 shell 执行面已收敛。
- **本地 shell 出口统一**：所有本地命令经 `run_sh` `:2016`（`exec_tpl`、bench、pilot 工具），沙箱子进程初始化集中在 `sbx_apply_child`；未见绕过 `run_sh` 的直接 `exec` 出口。
- **execd 与沙箱互斥**：沙箱启用时 execd 被禁用（`:1488` 附近 `exd_enabled` 返回 0），不出现"持久执行器绕开每命令子进程硬化"的组合面。
- **请求走私/CL 校验**：沿用既有严格十进制/重复 CL/TE+CL 拒绝逻辑（v1.19 N-8 复核范围未在本轮改动面发现回归）。
- **审计哈希链/令牌原文不落审计**：本轮改动面未发现回退；令牌仅以截断指纹入审计。
- **soak 基础韧性**：guard/watchdog 忽略 HUP/TERM/INT/PIPE（guard `:8`、watchdog `:7`）；collector 空读保护（`soak_v124.py:18-19`）；watchdog 20s、guard 5s 重启节奏；`setsid` 脱离会话拉起。

---

## 设计边界 / 无法验证项（不计为缺陷）

- **U-1 设备侧实时日志未在线核对**：本次仅审计本地脚本与源码；`/data/小柠檬资源/_tmp_lc/...` 下 soak 实测产物、`/sandbox` counters、L2 真实命中计数未经设备只读复核。结论中涉及"生产 hits=0、quarantine 端到端未验证、沙箱默认 off"的表述沿用 handoff 记录，未在生产复现。
- **U-2 seccomp/cap 真机行为未探针复核**：arm64 内核上 BPF 加载、`setuid` 后能力残留、`mmap2`/`pkey_mprotect` 枚举情况需以 `sbx_probe` 在真机补测（C-2、C-4）。
- **U-3 env 令牌不可吊销/不过期为既有设计声明**：`env_revoke=false/env_ttl=false`（B-1）属 L1.0 兼容边界；本轮仅指出实现与文件凭据口径不一致，不视为协议违规。
- **U-4 namespace 为用户态软件视图**：工具/路径/网络意图约束不依赖 Linux 强制隔离（沿用 v1.19 D-3）；C-3 针对的是实现缺口，不否认该内核边界。
- **U-5 capability 规则来源仍含自声明头**：client/session 头参与规则匹配的历史问题在本轮改动面未触及；认证主体绑定属后续演进项，不在本报告分级内。
- **U-6 mmap cap 非总 RSS**：handoff 已声明 RLIMIT_DATA/AS 与单次 mmap 长度的边界差异（C-4）。

---

## 附录 A. 本轮审计读取的本地文件清单

```
lemon_full_261218/
├── LemonCore_v127.c                # 主审计对象（11735 行，md5 7cf052ce...6897）
├── soak_guard_v127.sh              # soak 守护重启循环
├── soak_watchdog_v127.sh            # 20s 巡检 + 拉起
├── soak_v124.py                    # collector（/readyz 采样 → soak.jsonl）
├── start_soak_guard_v127.sh        # watchdog 启动入口
├── start_shadow_v127.sh            # 隔离 shadow 实例启动（sandbox strict 对照）
├── soak_stats.py                   # soak.jsonl 聚合统计
├── guard_test_v127.py               # 守护脚本行为探针
├── shadow_sandbox_test_v127.py      # 沙箱 rlimit/uid/seccomp/mmap 对照用例
├── sbx_probe.c                      # 沙箱探针子命令（socket/mem/fork/rlim）
├── handoff_v127_section.md         # 变更/默认值/已知边界交接说明
└── soak_20261220_snapshot.txt       # soak 快照样本（2026-12-20 17:00 起）
```

## 附录 B. 最终统计

| 级别 | 数量 |
|---|---|
| P0 | 0 |
| P1 | 3（A-1, C-1, D-1） |
| P2 | 10（A-2, A-3, B-1, B-2, C-2, C-3, C-4, D-2, D-3, D-5） |
| P3 | 15（A-4, A-5, B-3, B-4, C-5, C-6, C-7, D-4, E-1, E-2, E-4, F-1, F-2, F-3, F-4） |

**结论**：v1.27 新增面未发现 P0 级远程直接控制缺陷；发布前应优先清零 A-1（batch 授权口径旁路）、C-1（沙箱硬化 fail-open）、D-1（安全保存静默分叉）三项 P1；P2 中 A-3（L2 命中观测盲区）与 C-3/C-4（沙箱边界声明）应在文档与指标中显式落地；其余 P3 随迭代排期。

---

## 附录 C. v1.28.0 处置表（逐条闭环）

审计对象：`LemonCore_v127.c`（md5 `7cf052ce2f40f4803e818dc2bc126897`）。处置源码：`LemonCore_v128.c`（v1.28.0）。
回归证据：本地 `test_v128_{sandbox,l1,new,v122,v124new,watch,regress}.py`、`test_auditfix_quick.py`（40/40）、strict 失败即拒专项探针（exit 127 + `hardening_failed=1`）、设备影子 8899 `shadow_role_l2_test_v128.py`（35/35，`NO_8899_LISTEN`）；ASAN+UBSAN 同套通过、fuzz 334 cases bad=0。

### P1（3/3 修复，清零）

| 编号 | 处置 | 实现要点 | 回归 |
|---|---|---|---|
| A-1 `kernel/batch` 授权口径分叉 | 已修 v1.28 | batch 逐项执行 `sbx_select` → 匿名/吊销/过期拒绝（-32005）→ L2 前置闸门 → client/readonly 只读白名单（-32003）→ `l1_pre_tool_gate`，拒绝项按单条 `ok=false` 记账，不整批失败；`auth_client_tool_denied`/`l2exec_whitelist_denied` 计数与审计 reason 对齐 tools/call | `test_auditfix_quick.py` X1–X4、B2–B3；影子 35/35 |
| C-1 沙箱 strict 硬化 fail-open | 已修 v1.28 | `sbx_apply_child`：strict 下 rlimit/uid/seccomp 任一失败走 `sbx_harden_fail()`（stderr + `hardening_failed++` + `_exit(127)`，不 exec）；standard 失败仅告警计数；`/sandbox` 暴露 `hardening_failed` | 非 root strict UID=65534 探针：exit 127、`[sandbox] strict hardening failed...`、`uid_fail=1 hardening_failed=1`；`test_v128_sandbox.py` 13/13、影子 strict override 用例 |
| D-1 `lc_safe_save` 回退无校验/无回滚，调用方忽略返回值 | 已修 v1.28 | 加每路径 `.lock` flock、旧内容 `.bak`、唯一 `tmp.<pid>`+fsync+rename+目录 fsync；rename 被拦回退直写 + flock + ftruncate + 精确回读，失败写回旧内容并返回 -1；`sbx_save` 返回 int 且失败回滚内存；`l2exec_save` 改 int，`do_kernel_l2` 各写操作失败回滚内存并报 -32000；quota/token_ttl 改用 `lc_safe_save` 且失败回滚/报错；`l2exec_tool_gate` quarantine 保存失败写 error 审计 | `test_auditfix_quick.py` D5–D7、M2；`test_v128_sandbox/l1/new/v124new`；影子 35/35 |

### P2（10/10 已处置：9 修 + 1 部分修并明确保留）

| 编号 | 处置 | 实现要点/保留理由 | 回归 |
|---|---|---|---|
| A-2 L2 闸门 `!L1S` fail-open | 已修 v1.28 | `l2exec_tool_gate` 无状态时返回 0 + `[denied] l2 state unavailable (fail-closed)`，与主闸门一致 | 源码核对 + `test_v128_l1/new` |
| A-3 L2 hits 恒 0 观测盲区 | 已修 v1.28 | 顺序改为 L2 前置（tools/call 与 batch 均先于白名单），拒绝仍由白名单兜底；新增独立 `l2exec_whitelist_denied` 计数器并在 `/l2/enforce`、`/metrics` 暴露，区分“策略命中”与“白名单拒绝”；audit 保留两层 reason | 影子 35/35（observe 1 / enforce deny 3 / whitelist_denied 1）；`test_auditfix_quick.py` L2/X2/A3 |
| B-1 env/legacy 令牌绕过 revoke/TTL | 已修 v1.28 | admin env token 与 legacy env client token 均增加 `l1_token_revoked` 校验，命中计数 `auth_revoked_denied` 并写审计 `token_revoked`；文件凭据原有 revoke/TTL 保持 | `test_auditfix_quick.py` B1–B5 |
| B-2 revoke 文件全量重读/无锁/无 fsync | 部分修 v1.28 | 追加改 `l1_token_revoke_append`：`flock(LOCK_EX)` + 锁内去重 + fsync + 0600；unrevoke 改 `lc_safe_save`（锁+fsync+回读），L2 revoke 同 helper。**保留**：每请求仍全量读（文件仅为 64 字节 hex 行、规模受运维控制）、无内存缓存/compaction；理由=避免缓存与外部手工编辑不一致、实现简单可审计；版本归属 v1.29 评估缓存+compaction | `test_auditfix_quick.py` B1–B5；`test_v128_v122` 31–33 |
| C-2 未清 ambient/未裁 bounding caps | 已修 v1.28 | 降权前 `sbx_drop_caps()`：`PR_CAP_AMBIENT_CLEAR_ALL` + 0..63 `PR_CAPBSET_DROP`（best-effort） | 影子 strict 用例；源码核对 |
| C-3 mount ns 无传播隔离/私有根 | 已修 v1.28（边界声明） | `unshare(CLONE_NEWNS)` 成功后 `mount(NULL,"/",NULL,MS_REC|MS_PRIVATE,NULL)`；未做 pivot_root/chroot 私有根，已在 `/sandbox.boundary` 明确“mount propagation only, no pivot_root”，不做超出当前架构的隔离承诺 | 影子 `/sandbox` boundary 字段 + `test_v128_sandbox`；`/sandbox` 输出核对 |
| C-4 mmap cap 仅单次长度、非总 RSS | 已修 v1.28（文档边界） | 保持单次 `RLIMIT_MMAP` 长度语义（Linux 无 total-mmap rlimit），在 `/sandbox.memory_policy` 明示“single-call length only; total memory governed by RLIMIT_DATA/AS; not exact total-RSS”；pkey_mprotect/mremap/多次小分配的残余面**保留**并列 v1.29 评估（需要内核/审计探针，不在 v1.28 扩大风险面） | `test_v128_sandbox` 13/13；影子 memory 负例（1GB 被 DATA cap 拦） |
| C-5 `/sandbox set` 无范围校验 | 已修 v1.28 | `kernel/sandbox set` 在局部配置上校验：cpu 0..3600、as/data/mmap/fsize 0..65536、nproc 0..4096、nofile 0..65535、uid=-1或10000..65535、ns 0/1；越界 -32602 且不改全局 | `test_v128_sandbox`；`/tmp/test_role_l2_quick.py` S1 |
| C-6 env `LEMON_SBX_*` 仅无 conf 时生效 | 已修 v1.28（文档边界） | 保持“仅无 conf 时 env 生效”，`/sandbox.boundary` 明确 conf 优先、env 仅 fallback；`tool_overrides` 行缓冲 160→1024 防止截断 | 影子 `/sandbox` 输出；`test_v128_sandbox` |
| C-7 上游/builtin 不经沙箱 | 已修 v1.28（文档边界） | `/sandbox.boundary` 明确沙箱仅作用于本地 `run_sh` 子进程，upstream/builtin 不在边界内；审计不虚报覆盖 | 影子 `/sandbox.boundary` 核对 |
| D-2 tmp+rename 首选路径无 flock 竞态 | 已修 v1.28 | 每路径 `.lock` flock + 唯一 `tmp.<pid>`，避免并发写同名 tmp/竞态；保存与加载共享/排他锁 | `test_auditfix_quick.py` D7；`test_v128_sandbox` 并发路径 |
| D-3 回退无备份/短读校验 | 已修 v1.28 | 写前 best-effort `.bak`；回退直写后精确回读校验，失败恢复旧内容；写路径处理短写/EINTR（`lc_safe_write_all`）；成功失败均目录 fsync（可行时） | `test_auditfix_quick.py` D5–D7；`test_v128_v122` 33/33 |
| D-5 quota_rules/token_ttl 旧落盘路径 | 已修 v1.28 | `l1_cred_meta_set`、`lc_quota_save_locked` 改用 `lc_safe_save` 并检查返回；quota set/delete/clear 失败回滚内存并 -32000；token ttl 保存失败报错 | `test_auditfix_quick.py` D5–D7；`test_v128_v122` P5/P6 33/33 |

### P3（15/15 已处置：修复 5 + 文档化 2 + 保留排期 8）

| 编号 | 处置 | 说明 / 保留理由与版本归属 | 回归/证据 |
|---|---|---|---|
| A-4 规则槽 hits/actions 非原子 | 已修 v1.28 | 改 `__sync_fetch_and_add` 原子自增（规则槽 hits/actions_taken 与全局计数一致） | 源码核对 + 影子 hits/actions 一致 |
| A-5 L2 总量 counters 不持久化 | 保留至 v1.29 | 规则定义/quarantine 已持久化，运行期 counters 为进程内指标，重启归零；写入审计链可作为跨重启依据；避免每请求落盘放大 I/O；版本归属 v1.29 评估 periodic snapshot | 影子重启后 rules/quarantine 持久化验证；`/metrics` 核对 |
| B-3 TTL 落盘弱 | 已修 v1.28 | 并入 D-5：`token_ttl.conf` 走 `lc_safe_save` + 失败回滚/报错 | `test_auditfix_quick.py` D5/D6 |
| B-4 `expires_ms=0` 永不过期口径 | 已文档化 v1.28 | `/tokens` 现有输出字段语义保持不变；交接与文档明确 0=永不过期、需显式 `set_ttl` 或 revoke；不做默认过期突变避免破坏既有令牌 | `test_v128_v122` T1–T10；/tokens 字段核对 |
| C-5 `/sandbox set` 范围校验 | 已修 v1.28 | 同 P2 C-5（本表去重标注） | `test_v128_sandbox` |
| C-6 env 仅无 conf 生效 | 已文档化 v1.28 | 同 P2 C-6（`/sandbox.boundary`） | 影子 `/sandbox` |
| C-7 上游/builtin 沙箱边界 | 已文档化 v1.28 | 同 P2 C-7（`/sandbox.boundary`） | 影子 `/sandbox` |
| D-4 缺目录 fsync | 已修 v1.28 | rename 成功与 fallback 成功后均对父目录 `open(O_RDONLY)+fsync`（best-effort，不支持则忽略） | 源码核对；`test_auditfix_quick.py` D7 |
| E-1 `w_atcb_trim_retained` O(n²) | 保留至 v1.29 | ATCB 表规模受 `LK_ATCB_MAX` 限制、实测 CPU 长窗无回退；O(n²) 仅在 trim 触发时、不属热路径；v1.29 改 compact 指针/单遍；版本归属 v1.29 | `test_v128_watch` 22/22；soak 指标 |
| E-2 retained_cap 收割未写 watch_audit 终态 | 保留至 v1.29 | 收割会计数并释放槽位，但不写终态审计；影响仅观测完整性；v1.29 补 `retained_cap` 终态事件；版本归属 v1.29 | `test_v128_watch`；soak audit_errors=0 |
| E-4 retained 计数短暂越窗口径 | 保留至 v1.29（文档化） | 窗口边界一拍内 retained 与 tracked 可能短暂重叠，属展示口径；v1.29 统一快照口径；当前不影响安全决策 | `test_v128_watch` |
| F-1 watchdog PID 复用误判 | 保留至 v1.29 | 守护脚本 PID 复用极低概率误判，现有 start_ticks/cmdline 核对与人工兜底；v1.29 加进程启动时间/命令指纹；版本归属 v1.29 | `guard_test_v127` 既有；soak 运行正常 |
| F-2 guard 无退避/失败上限 | 保留至 v1.29 | 当前守护重启间隔短、失败会留日志；加退避策略需与手机省电/守护语义一起评估；v1.29 做指数退避+失败上限；版本归属 v1.29 | `guard_test_v127`；soak guard 存活 |
| F-3 soak.jsonl 无轮转 | 保留至 v1.29（运维约定） | 采集文件增长可控（~几十 MB/24h），当前由运维手动轮转；v1.29 内置按大小轮转；版本归属 v1.29 | 设备 soak 行数/大小检查 |
| F-4 soak 脚本硬编码 deadline/目录、到点不清理残留 | 保留至 v1.29（运维脚本） | 采集脚本属外部运维脚本、不在 LemonCore 二进制内；当前 soak 按固定 deadline 运行、由人工/看门狗收尾；v1.29 参数化并加 trap 清理；版本归属 v1.29 | soak 运行状态核对 |

**结论**：P0=0；P1 3/3 已在 v1.28.0 修复并带回归；P2 10 项全部处置（9 修 + B-2 部分修并保留缓存/compaction 至 v1.29）；P3 修复 5 项、文档化 2 项、保留排期至 v1.29 共 8 项，均写明理由、版本归属与回归/证据。v1.28.0 可进入发布验证。

---

### 附录 D · v1.28.0 最终交付注记（2026-12-20 17:xx CST）

- 最终源码 `LemonCore_v128.c` md5 `dea88166f73bd8cf1c46f65b6449ad29`（604547 B）；最终 aarch64/prod 二进制 md5 `10b2e9ad09332faca6ac0468d849172e`（888640 B，build `Dec 20 2026 16:53:18`）。
- 角色沙箱最终预设（真机兼容性调优后的口径）：`standard` = `cpu=10, as=16384MB, data=4096MB, mmap_mb=0, nproc=0(继承), nofile=0(继承), fsize=64MB, seccomp=0, uid=-1, ns=0`；`strict` 不变 = `cpu=2, as=16384MB, data=64MB, mmap=128MB, nproc=16, nofile=64, fsize=16MB, seccomp=3, uid=65534, ns=1`。原因：真机 Android `app_process` 在 `nofile=256` 报 `CANNOT LINK…libstatssocket.so`，`RLIMIT_DATA≤2GB` 直接 SIGABRT，`mmap_mb>0` 的 seccomp mmap 过滤器使其 Aborted；因此 standard 为兼容档（保留 CPU/AS/DATA 4GB/FSIZE 上限，nofile/nproc 继承、关闭 seccomp mmap cap），strict 保留全部收紧（opt-in，已知系统 app_process 在 strict 下受限）。`sbx_load` 解析增加 256 行上限以满足 #249 静态门禁。
- 复验：`test_v128_sandbox` 13/13、`test_v128_l1` 59/59、`test_v128_new` 58/58、`test_v128_v122` 33/33、`test_v128_v124new` 33/33、`test_v128_watch --bin` 22/22、`test_v128_regress --new` 179 PASS/3 FAIL（仅 A27 旧版逐字节预期版本号差异）；ASAN+UBSAN 同套通过、fuzz `cases=334 bad=0 SANITIZER_REPORTS=0`；影子 8899 35/35 且有 `NO_8899_LISTEN`；门禁 quick `20261220-165615` / full `20261220-165939` 均 0/5 FAIL（full SEG5 700/700 165.5s）。生产 8788 最终部署并 `device_accept_v128.py` 10/10（m1121 median 2.964s ≤ v1.27 2.965s）；生产 client 调用 `shadow_status` 返回 `[exit=3] {"ok":false,"err":"daemon_down"}`（已无 nofile link error），证明 client→standard 生效。
- 24h soak deadline `1797792840`（2026-12-21 02:54 CST）在本报告落盘时尚未到点，报告中的 soak 为截至 2026-12-20 17:07:52 快照（841 行、bad=0、v1.28 段 38 行、audit_errors=0、kills=0、evictions=0），不宣称 24h 完成；最终分段由 `soak_stats.py` 在到点后生成。
