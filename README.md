# 小柠檬内核源码仓库

## 🚀 最新发布：LemonCore v1.10.0（2026-12-18）

- 发布页：[Releases · v1.10.0](https://github.com/326486/lemon-kernel-opensource/releases/tag/v1.10.0)
- 发布目录：[releases/v1.10.0](https://github.com/326486/lemon-kernel-opensource/tree/main/releases/v1.10.0)
- 源码：[`LemonCore_v110.c`](https://github.com/326486/lemon-kernel-opensource/blob/main/releases/v1.10.0/LemonCore_v110.c) ｜ aarch64 二进制：[`lemoncore_v110`](https://github.com/326486/lemon-kernel-opensource/blob/main/releases/v1.10.0/lemoncore_v110) ｜ 完整包：[`lemon_full_v261218_public_v110.zip`](https://github.com/326486/lemon-kernel-opensource/releases/download/v1.10.0/lemon_full_v261218_public_v110.zip)
- 本次更新（P0 五项）：共享内存上游工具缓存（60 s TTL + seqlock）、注册表哈希索引 + lean 哈希集、`errors_by_class` 11 类错误计数、`latency` 延迟分位、`kernel/search` 服务端工具检索
- 实测：`/readyz` 约 47 ms → **1.5–2.4 ms**；全量 `tools/list` 约 32 ms → **5.4–6.8 ms**；精简 `tools/list` 约 37 ms → **3.2 ms**
- 验证：门禁 quick / full 全链通过（0/5 段 FAIL，随机模糊 700/700 PASS）；既有方法/字段语义不变，仅新增字段与新方法
- 校验：`lemoncore_v110` md5 `b57d351fd74b9f06d2e52544d9a3d1aa` ｜ `LemonCore_v110.c` md5 `c0d395ef90870701294820509fa62ff4` ｜ 完整包 md5 `71289d20e1760e90af5ac4840b1941bf`

> 说明：下方为 2026-11-23 校正的历史仓库说明；最新内核以 `releases/v1.10.0` 与 Releases 页为准。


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
