# 小柠檬内核源码仓库

## 🚀 最新发布：LemonCore v1.16.0（2026-12-19）

- 发布页：[Releases · v1.16.0](https://github.com/326486/lemon-kernel-opensource/releases/tag/v1.16.0)
- 发布目录：[releases/v1.16.0](https://github.com/326486/lemon-kernel-opensource/tree/main/releases/v1.16.0)
- 源码：[`LemonCore_v116.c`](https://github.com/326486/lemon-kernel-opensource/blob/main/releases/v1.16.0/LemonCore_v116.c) ｜ 生产构建：[`lemoncore_v116_prod`](https://github.com/326486/lemon-kernel-opensource/blob/main/releases/v1.16.0/lemoncore_v116_prod) ｜ 静态构建：[`lemoncore_v116_aarch64`](https://github.com/326486/lemon-kernel-opensource/blob/main/releases/v1.16.0/lemoncore_v116_aarch64)
- 本次更新（**官方 conformance 实跑对齐版**）：把 `@modelcontextprotocol/conformance@0.2.0` 的 2026-07-28 冻结需求集（37 场景 / 104 计分检查）拉到本地实跑：v1.15 基线 71/104 → **v1.16 76/104**（+5 真修；11/37 场景全绿；剩余 28 项全部为套件夹具/可选能力**端侧豁免，0 项真不合法**）。修复项：① 现代 2026-07-28 请求缺 `_meta`/缺 `protocolVersion`/缺 `clientCapabilities` → 400 **-32602**（B2/B3；原 -32020/未校验；`LEMON_STRICT_META=0` 可关）；② POST 不支持协议版本头 → 400 **-32022 保留请求 id**（原 `id:null`）；③ -32021 `requiredCapabilities` 数组→对象 `{"elicitation":{}}`（wire schema 修正）；④ **B4** tasks 增补墙钟 ISO 8601 `createdAt/lastUpdatedAt` + `statusMessage`（保留旧 `*Ms`）；⑤ `/metrics.errors_by_class` 新增 `invalid_meta`。不采纳本轮：B5 MRTR 真续跑（T6 维持简化）、B6 logLevel、B7 subscriptions/listen、B8 Mcp-Param-*、B9 OTel、B10 Registry（列入 roadmap_v117plus.md）；T1/T3/T6/T8 维持用户裁决（legacy 默认 2025-06-18、legacy tools/list 不加 ttlMs/cacheScope、g_client_tasks 现状）
- 兼容性：legacy 既有 JSON-RPC 方法 / HTTP 路由 / 响应字段语义 / 工具注册不变；纯 C 自包含、无联网依赖；工具 1729（本地 1312 + 上游 417）
- 验证：本地回归 **182/182**；ASAN+UBSAN **168/168**、报告 0 条；ASAN fuzz **334 cases、bad=0、SANITIZER_REPORTS=0**；真机影子 8899 A/B（vs 生产 v1.15.0）LEGACY_EQ 21/24、SHARED_SAME 40/49、NEW_OK 39/42（3 项已知脚本期望错）；部署后复核 **34/34 PASS**；设备门禁 **quick rc=0（5/5 段全绿，SEG4D PASS 128 FAIL 0，与 v1.15 基线一致）**、**full rc=0（5/5 段全绿，SEG4D PASS 128 FAIL 0，SEG5 700/700 PASS；报告 `20261219-203650-内核门禁.txt`）**
- 校验（**生产构建与静态构建分列**）：`lemoncore_v116_prod` = 生产构建 md5 `9ae9c9d61e7a51ace4162fbb2f9aa49b`（183264 B，设备 clang -O2 / bionic，即 8788 在生产字节）｜ `lemoncore_v116_aarch64` = 静态构建 md5 `0c9e0f51448f4d9acdca1067ea555b76`（282672 B，zig aarch64-musl stripped）｜ `LemonCore_v116.c` md5 `f512b4c405b2d38346117d6fedb5a42f`
- 路线图：`roadmap_v117plus.md`（自研 S1–S5 与最新技术 L1–L3 分列；含 bltin 2.058% 覆盖率与同机 22× 延迟锚点；v1.17 候选：S1 bltin 扩容、L1-a conformance 夹具 profile、S4 检索加速）
- 上一版：v1.15.0（双线合并版）—— 见 [releases/v1.15.0](https://github.com/326486/lemon-kernel-opensource/tree/main/releases/v1.15.0)；v1.14.0 见 [releases/v1.14.0](https://github.com/326486/lemon-kernel-opensource/tree/main/releases/v1.14.0)

> 说明：下方为 2026-11-23 校正的历史仓库说明；最新内核以 `releases/v1.16.0` 与 Releases 页为准。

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
# LemonCore v1.16.0 · 官方 conformance 实跑对齐版（MCP 2026-07-28 `_meta` 严格化 + Tasks ISO 8601）

发布日期：2026-12-19 ｜ 基线：v1.15.0 ｜ 发布页：<https://github.com/326486/lemon-kernel-opensource/releases/tag/v1.16.0>

## 一句话

在 v1.15.0 基础上把**官方 `@modelcontextprotocol/conformance@0.2.0`** 的 2026-07-28 需求集拉到本地实跑（37 场景 / 104 计分检查），按失败清单修掉所有**真不合法**的协议项（5 个计分检查 + 1 个主动 JSON Schema 修正），并对其余 28 项逐条给出「端侧豁免」证据；同时采纳 B2/B3/B4 规范对齐（`_meta` 错误码口径、`clientCapabilities` 必填校验、Tasks ISO 8601 时间字段），B5/B6/B7/B8/B9/B10 按成本风险不纳入本轮。**生产 8788 已部署并通过门禁 quick/full**。

## 本版做了什么

| # | 能力 | 行为 |
| --- | --- | --- |
| B1 | **官方 conformance 实跑** | 安装 `@modelcontextprotocol/conformance@0.2.0`，对本地 LemonCore（12 工具测试面）跑 `--requirements 2026-07-28`：v1.15 基线 71/104（11/37 场景全绿）→ v1.16 **76/104**；修 5 个计分失败（见下） |
| B2 | **现代 `_meta` 错误码口径** | 2026-07-28 现代请求缺 `params._meta` / 缺 `_meta.io.modelcontextprotocol/protocolVersion` → **400 + -32602 Invalid params**（v1.15 误归 -32020）；头-体版本不一致仍 -32020；错误回包含 `id` |
| B3 | **`_meta.clientCapabilities` 必填校验** | 现代请求 `_meta.io.modelcontextprotocol/clientCapabilities` 必须为对象，缺失/非对象 → **400 + -32602**；新增 `LEMON_STRICT_META=0` 逃生阀（默认严格开启） |
| B1-fix | **POST -32022 保留请求 id** | 不支持/畸形 `MCP-Protocol-Version` 头：POST 回包延迟到读完 body，回显 JSON-RPC `id`（原 `id:null`）；GET 保持原行为 |
| R6-fix | **-32021 `requiredCapabilities` 改为对象** | 按 conformance 2026-07-28 wire schema，`data.requiredCapabilities` 由数组 `["elicitation"]` 改为 ClientCapabilities 对象 `{"elicitation":{}}` |
| B4 | **Tasks ISO 8601 时间字段（增量）** | tasks 对象新增墙钟 ISO `createdAt` / `lastUpdatedAt`（`YYYY-MM-DDTHH:MM:SS.mmmZ`）与 `statusMessage`；旧 `createdAtMs/updatedAtMs` 原样保留。注意 `now_ms()` 是单调钟，新增 `wall_ms()`（CLOCK_REALTIME）专供 ISO，避免 1970 日期 |
| 观测 | **`invalid_meta` 错误分类** | `/metrics.errors_by_class` 新增 `invalid_meta`（纯新增） |

不改：legacy 既有方法 / 路由 / 字段语义 / 工具注册顺序；默认协议仍 `2025-06-18`（T3），legacy `tools/list` 仍不加 `ttlMs/cacheScope`（T1），MRTR 简化语义（T6）与 `g_client_tasks`（T8）维持现状；纯 C 自包含、无联网依赖、无新增线程模型；工具 1729（本地 1312 + 上游 417）。

## conformance 结果（官方 2026-07-28 计分口径）

| 版本 | SUCCESS / 104 | FAILURE | 全绿场景 / 37 |
| --- | ---: | ---: | ---: |
| v1.15.0 | 71 | 33 | 11 |
| **v1.16.0** | **76** | **28** | 11 |
| 净变化 | **+5 真修** | **-5** | — |

剩余 28 项失败**全部为端侧豁免（0 项真不合法）**：

- **17 项**：套件参考夹具专属工具名（`test_missing_capability`、`test_image/audio/...`、`test_input_required_result_*`）本端不提供；本内核不使用 sampling/roots，真实 MRTR-lite 与 R6 由本地回归/verify 覆盖。
- **8 项**：未声明的可选能力（prompts 4+1、completion 1、caching 中 prompts/templates 2；`caching` 的 tools/resources 6 项均通过）。
- **3 项**：资源夹具 URI（text/binary/template）非本端真实资源面（本端 `ui://kernel/status` 与 SEP-2164 检查通过）。

非计分项：`http-header-validation` 14/14、`dns-rebinding-protection` 2/2、`resources-list` 2/2、`sep-2164-resource-not-found` 4/4、`tools-list` 4/4、`tools-call-simple-text` 2/2、`tools-call-error` 2/2、`server-sse-multiple-streams` 1/1 通过；`tasks-*` 扩展场景未计分，按 T8 维持 legacy 简化语义，进入 v1.17+ 路线图。

## 规范取舍（backlog）

| 编号 | 决策 | 说明 |
| --- | --- | --- |
| B1/B2/B3/B4 | **采纳** | 见上表；均有新增回归/verify 用例 |
| B5 MRTR 真续跑 | 不采纳 | T6 维持简化语义；conformance 计分项无该骨架失败；列入路线图 |
| B6 请求级 logLevel | 不采纳 | 单 JSON 响应模型不建 SSE 流；规范允许不发；`ServerNoLogWithoutLogLevel` 已 PASS |
| B7 subscriptions/listen | 不采纳 | 需连接模型重构/事件循环；未声明订阅能力的 5 项为 SKIPPED |
| B8 `Mcp-Param-*` | 不采纳 | 需工具声明 x-mcp-header，强加会破坏现有 1312 工具客户端；列入路线图 |
| B9 OTel trace | 不采纳 | 本轮无真实消费者/收益数据；列入路线图轻量可观测 |
| B10 Registry | 不采纳 | 列入路线图 M2（文档/元数据准备） |
| T1/T3/T6/T8 | 维持 | 用户既定裁决：不改默认 2025-06-18、legacy tools/list 不加 ttl、MRTR 简化、g_client_tasks 现状 |

## 验证

- 本地回归：`test_v1160_regress.py --new _fix1140/lemoncore_v116 --old _fix1140/lemoncore_v115` → **182 / 182 PASS**（含新增 A7/D22、D34a0/a/b/c/d/e、G27b、R10 对象形态等）。
- ASAN+UBSAN 回归：`--new _fix1140/lemoncore_v116_asan --tag asan --no-old` → **168 / 168 PASS**。
- ASAN fuzz：`test_v1160_fuzz.py --bin _fix1140/lemoncore_v116_asan --asan` → **334 cases，bad=0，alive=True，SANITIZER_REPORTS=0**。
- 真机影子 8899 A/B（v1.16.0 vs 生产 v1.15.0）：`LEGACY_EQ 21/24`（3 项差异均为 `sys_partitions`/`sys_mountinfo` 动态输出文件名等，非协议字段）；`SHARED_SAME 40/49`（9 项全为预期差异：version 1.16.0、-32021 对象、`modern 无_meta` -32602、-32022 id 长度等）；`NEW_OK 39/42`（5 项 v1.16 新自检全过；3 项 FAIL 为上一轮已核实脚本期望错：limit=700 夹 500 需 4 页、M12 全量计数 545/819、cancel 后立即 query 仍 working）。
- 部署后 8788 复核：`verify1160_dev.py` → **34 / 34 PASS**。
- 设备门禁：`quick rc=0`（5/5 段绿，SEG4D PASS 128 FAIL 0、SEG4E SECFAIL 0、报告 `20261219-203349-内核门禁.txt`）；`full rc=0（5/5 段全绿，SEG4D PASS 128 FAIL 0、SEG4E SECFAIL 0、SEG5 lb_fuzz 700/700 PASS；报告 `20261219-203650-内核门禁.txt`）`。
- 基线对照：v1.15.0 生产 quick `rc=0`，SEG4D **PASS 128 FAIL 0**（报告 `20261219-202934-内核门禁.txt`）→ v1.16 的 SEG4D 无 42 项预存/新失败。
- 自研性能锚点（写入 roadmap）：同设备同工具 `sys_partitions`，bltin=on p50 0.831ms vs `LEMON_BLTIN=0` p50 18.253ms（≈22×）；当前 bltin 直通覆盖 27/1312=2.058%。

## 文件与校验（生产 / 静态分列）

| 文件 | 大小 | md5 | 说明 |
| --- | ---: | --- | --- |
| `LemonCore_v116.c` | 269402 B | `f512b4c405b2d38346117d6fedb5a42f` | 源码（`CORE_VER="1.16.0"`） |
| `lemoncore_v116_prod` | 183264 B | `9ae9c9d61e7a51ace4162fbb2f9aa49b` | **生产构建**：设备 clang -O2（aarch64 bionic 动态链接），即 8788 在跑的字节 |
| `lemoncore_v116_aarch64` | 282672 B | `0c9e0f51448f4d9acdca1067ea555b76` | **静态构建**：zig `-target aarch64-linux-musl -O2 -static -s`（影子对拍/soak 用） |
| `lemon_full_v261218_public_v116.zip` | — | 见 `MD5SUMS.txt` | 完整包（src / bin / docs / deploy / 测试脚本） |
| `MD5SUMS.txt` | — | 见 `MD5SUMS.txt` | 汇总校验（生产/静态分列） |
| `README.md` / `升级报告.md` / `发布说明.md` | — | — | 文档 |

> 两份二进制同源码不同字节：`_prod` 是设备 clang 构建（部署用），`_aarch64` 是 zig 静态构建（内嵌 `__DATE__/__TIME__` 每次构建 md5 不同）；不可混用。

## 部署与回滚

- 已部署 `/data/adb/lemon_core/lemoncore`（md5 `9ae9c9d61e7a51ace4162fbb2f9aa49b`，183264 B）+ 源码回写 `/data/adb/lemon_core/LemonCore.c`（md5 `f512b4c405b2d38346117d6fedb5a42f`）；`.core.pid`=27173；`protect_self=Y`；Supervisor daemon 已恢复运行。
- 回滚点（部署时自动双备份）：`lemoncore.bak.261219_pre_v116`、`backup_bin_history/261219_pre_v116/lemoncore.bak`、`LemonCore.c.bak_261219_pre_v116`（均为 v1.15.0 字节 md5 `01898e388e0b4511711497f050c386cc`）。

## 已知限制

1. 现代模式下缺 `_meta`/缺 `clientCapabilities` 由 v1.15 的 -32020 改为 -32602（符合 2026-07-28 规范）；宽松调用方可设 `LEMON_STRICT_META=0` 关闭该校验。
2. conformance 剩余 28 项为端侧夹具/可选能力豁免（非协议不合法）；完整 37/37 将通过 v1.17 路线图的 `LEMON_CONFORMANCE_PROFILE=1` 测试专用面验证。
3. Tasks 仍为 legacy 简化语义（T8），仅新增 ISO 8601 墙钟字段与 statusMessage；不提供完整 SEP-2663 续跑/订阅。
4. `LEMON_STRICT_META` 仅影响现代 2026-07-28 模式请求；legacy 2025-06-18 路径无强制 `_meta` 要求。
