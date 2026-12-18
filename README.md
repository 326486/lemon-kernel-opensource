# 小柠檬内核源码仓库

## 🚀 最新发布：LemonCore v1.13.1（2026-12-18）

- 发布页：[Releases · v1.13.1](https://github.com/326486/lemon-kernel-opensource/releases/tag/v1.13.1)
- 发布目录：[releases/v1.13.1](https://github.com/326486/lemon-kernel-opensource/tree/main/releases/v1.13.1)
- 源码：[`LemonCore_v1131.c`](https://github.com/326486/lemon-kernel-opensource/blob/main/releases/v1.13.1/LemonCore_v1131.c) ｜ 生产构建：[`lemoncore_v1131_prod`](https://github.com/326486/lemon-kernel-opensource/blob/main/releases/v1.13.1/lemoncore_v1131_prod) ｜ 静态构建：[`lemoncore_v1131_aarch64`](https://github.com/326486/lemon-kernel-opensource/blob/main/releases/v1.13.1/lemoncore_v1131_aarch64) ｜ 完整包：[`lemon_full_v261218_public_v1131.zip`](https://github.com/326486/lemon-kernel-opensource/raw/main/releases/v1.13.1/lemon_full_v261218_public_v1131.zip)
- 本次更新（v1.13.0 只读审计修复版，必修 5 项 + 顺手 7 项全部落地）：①**A-P1-01** 直通区分「非普通文件」与「open 失败」——非普通文件交回 shell、不置 dud，只留必然无输出的 errno → 真机 `kmsg_dump` 直通 **0 B → 10238 B / 81 行**，与纯 shell 逐字节相同；②**A-P1-02** `mem_stat` `h[512]` 栈越界 —— 库名 >200 B 整份回落 shell + `snprintf` 返回值钳到 `sizeof(h)-1`，旧版 ASAN 复现 `stack-buffer-overflow`、新版 **0 报告**；③**A-P2-01** UpIdx 发布顺序 —— `up_gen` 置奇挪到 POST 成功后 / 写 `UI->e[]` 之前，读侧拒奇 + 双读校验 + 快照回滚 → 旧版 race 10 s `torn=29`、新版 25 s / 真机 20 s **torn=0**；④**A-P2-02** `do_kernel_search` 索引分支前补 TTL 检查并触发 `up_tools_refresh_shared()` → 真机 `age_ms 66948 → 2`；⑤**A-P2-03** `mem_stat` 输出封顶 `MAX_OUT`（4 MB，同 `run_sh` 口径）→ 200 万缺号夹具 text 3656048 B / JSON 4463480 B ≤ 4.4 MB；顺手：`Content-Length` >20 字符直接 400（堵 39 字符绕过）、`cat --version` 回退 shell、`/proc/self` 前缀回退、编号前导零回退、`errors_by_class` 新增 `method_too_long` / `cl_too_large` / `bad_request_line`、4 处 `bad_requests++` 改原子、4022/4039 改长度版 `sb_result_textn`（输出含 NUL 完整回传）
- 兼容性：协议 / 路由 / 字段语义 / 工具注册不变，性能不回退；唯一新增是 `errors_by_class` 三个分类字段
- 验证：本地回归 **77/77**；`test_v1131_regress.py` native **48 PASS** / ASAN **46 PASS**；`test_v1131_ttl.py` refresh 9 / race 6；ASAN+UBSAN 报告 **0 条**；真机三影子 8899（直通）/ 8887（`LEMON_BLTIN=0`）/ 8886（TTL30 + mock）同机对照；门禁 quick/full 全绿（`EXIT=0`）；生产 8788 已部署并复核
- 校验（**生产构建与静态构建分列**）：`lemoncore_v1131_prod` = **线上那份** md5 `84a41c809034bdacef681b6095e6998e`（156128 B，设备 clang -O2 / bionic）｜ `lemoncore_v1131_aarch64` = 静态构建 md5 `0f9751ac617ff9880f6464c9204133c4`（256872 B，zig aarch64-musl，已在同一台设备验证启动/readyz/tools call）｜ `LemonCore_v1131.c` md5 `de01008a988a2d6ed80b14491c0dd029` ｜ 完整包 md5 `8bdf4037e235f3a2d9dd3ec51fa0fe76`（308405 B）
- 上一版：v1.13.0（`kernel/search` 索引化 4.0→1.9 ms；只读工具纯 C 直通 13–14→1.2–1.8 ms、`mem_stat` 139→3.5 ms；4 个协议健壮性修复）—— 见 [releases/v1.13.0](https://github.com/326486/lemon-kernel-opensource/tree/main/releases/v1.13.0)

> 说明：下方为 2026-11-23 校正的历史仓库说明；最新内核以 `releases/v1.13.1` 与 Releases 页为准。


> 备份起始 2026-11-15 ｜ 文档最近校正 2026-11-23（计数与闭源声明按仓库实际核对）

## 这是什么

**小柠檬内核**是一个跑在已 Root 安卓手机上的**端侧 MCP 工具内核**：把设备能力（shell、文件、App 控制、网络、逆向分析、审计）统一封装成 MCP 工具，供任意支持 MCP 的客户端（豆包 / Claude / 自建 Agent）直接调用，不依赖云端。

- 协议：MCP 2025-06-18（自动回退 2025-03-26）
- 常驻端口：LemonCore `8788`、Java 桥 `8790`、slim 门面 `8791`+`8792`、safe 门面 `8793`（可选）、控制面板 `8794`、维护通道 `8795`（可选）、令牌闸 `8796`、MT 桥 `8787`（可选）
- 工具规模：薄壳 JSON 合计 **879** 个（公开 358 + 私有 521）；核心侧注册数以设备实测为准

## 组成

| 层 | 目录 | 说明 |
| --- | --- | --- |
| C 核心 | `01-lemoncore` | LemonCore.c，监听 8788，注册工具数以设备实测为准 |
| MCP 门面 | `02-mcp-server` | slim 门面 8791/8792（生产）+ safe 门面 8793（确认门 / 路径保护 / 审计）+ 令牌闸 8796 + 维护通道 8795 |
| 工具薄壳 | `06-plugins` / `06-plugins-private` | 358 公开 + 521 私有 = 879 个 JSON |
| 实现层 | `04-nettools` | 181 个脚本：内核挂钩、逆向分析、审计留痕、探测扫描、联网底座 |
| 控制面板 | `05-panel` | 8794 后端 + Web UI + WebView 壳 APK 源码 + Magisk 模块 |
| 用户态加固 | `08-guard-userspace` | 检测 + 恢复 + 开机自启 |
| 雪莉模块 | `03-sherry_keeper` | 清理 / 归类 / 深扫 / AI 判断 |

## 调用链路

```
客户端 → 隧道（可选）→ 令牌闸 8796 → slim 门面 8792 → LemonCore 8788 / Java 8790 / 插件
                                    ↘ safe 门面 8793（可选前置）
```

safe 门面叠加三件事：destructive 工具需 `confirm=1`、保护前缀需解锁令牌、全程 JSONL 审计。令牌从环境变量 `LEMON_MCP_TOKEN` 或 `/data/lemonbrain/.mcp_token` 注入，源码不含任何硬编码密钥。

## 快速开始

1. `git clone` 本仓库。
2. 把各 `*.example` 复制为真实配置并填入密钥，`chmod 600`。
3. C 核心必须按本机真内核重新编译（不可直接套用他机二进制）。
4. 门面用 `switch.sh` 金丝雀切换；雪莉模块与联网工具为纯 shell + python3，落位即用。

## 合规声明

- 本项目仅用于**自有设备**的运维、调试与安全研究。
- `04-nettools` 含逆向与探测类脚本，请自行评估所在地法律与授权范围，**不要用于未授权目标**。
- 仓库内凭据、私有路径、隧道地址均已脱敏；运行时令牌需自行注入并妥善保管。

## 目录结构

| 目录 | 内容 | 文件数 |
| --- | --- | --- |
| 01-lemoncore | C 核心 | 14 |
| 02-mcp-server | MCP 服务器 / 门面 | 24 |
| 03-sherry_keeper | 雪莉模块 | 16 |
| 04-nettools | 联网与逆向实现层总库 | 181 |
| 05-panel | 控制面板后端 / UI / APK 壳 | 11 |
| 06-plugins | 公开工具薄壳 JSON | 358 |
| 06-plugins-private | 私有工具薄壳 JSON | 522（521 JSON + 1 说明） |
| 08-guard-userspace | 用户态加固 | 4 |
| docs | 文档 | 4 |
| 根目录散件 | LICENSE / README / SECURITY 等 | 7 |
| **合计**（`git ls-files`） | | **1141** |

> 以上数字为 2026-11-23 按仓库实际文件核对（`find <dir> -type f | wc -l`），此前 README 的 19 / 15 / 5 与实际不符，已修正。

### 01-lemoncore（C 核心）
LemonCore.c 主源码 + conf/lemoncore.conf（端口配置，无密钥）+ tests 审计脚本 + 构建/启动脚本。
监听 8788。注册工具数随版本变化，以设备实测 `tools/list` 为准。

### 02-mcp-server（MCP 服务器 / slim 门面）
slim_proxy_v150.py 当前生产版（含异步长任务接口 task_submit/status/result）+ lemon_res.py 输出脱敏 + maint_server.py 备用维护通道 + 令牌闸 mcp_gate_8787.py + switch.sh 金丝雀切换 + 启动/看门狗脚本 + 测试。
当前版本：v1.5.0。

### 03-sherry_keeper（雪莉模块）
sherry_agent.sh 入口 + lib/ 功能库（安全/清理/归类/深扫/AI判断/ReAct/15类分类）+ tests/test_sherry.sh（34项）+ sherry_autoclean.sh 定时管线。
当前版本：v9.3.1-retention。

### 04-nettools（联网与逆向实现层总库）
**181 个文件**，不是"联网工具 5 文件"。这里放的是整个仓库的实现层：核心 C 外壳之外，绝大部分可执行能力都在这个目录。

- 内核/注入挂钩：`dynhook.sh`（212 行）、`khook.sh`（354 行）、`ko_mgr.sh`（KO 模块装卸）
- 逆向与静态分析：`gnaw` 系列（guard / guard2 / hetui / censor / inject2）、`binary_scan.py`、`binary_analyze.py`、`binary_quick.py`、`dexdump` 辅助
- 审计与留痕：`audit_auto.py`、`audit_java.py`、`audit_python.py`、`audit_web.py`、`audit_learn.py`、`incident_check.py`、`compliance_checker.py`
- 探测与扫描：`http_probe.py`、`cloud_scan.py`、`waf_detect.py`、`xxe_scanner.py`、`url_phish_check.py`、`hash_id.py` 等
- 旁路与提权辅助：`cmd_bypass.py`、`adaptive_bypass.py`、`appops_*` / `appmem.sh` / `clip_*` 系列
- 算法助手对接：`algo_call.sh`
- 联网底座：`web_search.py`（小浣熊 AI 搜索 + 四源回退）、`web_fetch.py`（SSRF 防护正文抓取）、`ai_call.py` / `llm_route.py` / `intent_router.py`

> 该目录内容仅用于自有设备的运维与安全研究；对外分发时请自行评估合规性。

## ⚠️ 已排除的敏感文件（切勿上传真实凭据）

以下文件含密钥/令牌，**未备份**，仓库中仅保留 `.example` 脱敏模板：

- `slimproxy/.token` `.token_maint` `.tokens.json` `.cmdguard.json`（MCP 令牌与护栏规则）
- `sherry_keeper/files/ai.conf`（小浣熊网关密钥）
- `nettools/search.conf`（小浣熊网关密钥）

同时排除：所有 `*.bak*` 历史备份、`*.pyc`/`__pycache__`、`*.log`、运行时目录（tasks/logs/recycle/status）、编译二进制（lemoncore/full.cpio）。

## 恢复部署要点

1. 将各 `.example` 模板复制为真实配置文件，填入密钥，`chmod 600`。
2. C 核心需按设备真内核重新编译（参见 #274 QEMU 测试线），不可直接套用他机二进制。
3. 门面经 switch.sh 金丝雀部署；雪莉/联网工具为纯 shell+python3，落位即用。
4. `.gitignore` 已防止凭据与运行时被误提交。


## 发布版补充（本次刷新）
- 02-mcp-server: slim_proxy_v154(当前生产)+safe_proxy_v160(安全门面)+mcp_gate 当前版
- 05-panel: 控制面板后端+UI+WebView壳APK源码+Magisk模块
- 06-plugins: **358** 个公开工具薄壳 JSON；`06-plugins-private` 另有 **521** 个私有 JSON，合计 **879**（原写 881 / 356+516 已过期，已修正）
- 08-guard-userspace: 用户态 guard（检测 + 恢复 + 开机自启，4 文件）
- 07-lemonguard: **内核模块源码不在本仓库**，详见 CLOSED_SOURCE.md / GUARD_STATUS.md
- 04-nettools: **181** 个联网与逆向实现脚本（实现层总库，非"5 文件联网工具"）
- 02-mcp-server: `safe_proxy_v160.py` 源码**已收录在本仓库**（186 行，令牌已改为环境变量/文件注入），CLOSED_SOURCE.md 的旧声明已同步更正
- 所有凭据/私有路径/隧道地址已脱敏为占位符, 见 MANIFEST.json
