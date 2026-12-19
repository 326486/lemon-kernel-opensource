# LemonCore v1.15.0 · 双线合并版（MCP 2026-07-28 现代全特性 + 基础设施强化）

发布日期：2026-12-19 ｜ 基线：v1.14.0（我方主线）＋ 线上 v1.9.0 维护线能力 ｜ 发布页：<https://github.com/326486/lemon-kernel-opensource/releases/tag/v1.15.0>

## 本版做了什么

生产 8788 曾于 2026-12-19 17:04 被另一条维护线换成了 v1.9.0（含 `resources` / `tasks` / MRTR / `kernel_info` 等 2026-07-28 新特性）。本版把两条血统并到**同一份源码**：以功能更全的 v1.14.0 为基底，逐项移植 v1.9.0 的 11 项独有能力（M1–M11），再按第二轮全网调研补 5 项规范对齐（R2–R6），真机影子对拍又抓修 3 处（M12-a/b/c），最后按设备门禁修补 2 处（M13/M14）。仍纯 C 自包含、无联网依赖、无新增线程模型。

| # | 能力 | 一句话 | 来源 |
| --- | --- | --- | --- |
| M1–M3 | **Tasks 扩展**（`io.modelcontextprotocol/tasks`） | 客户端声明扩展 + `arguments.async==1` → `resultType:"task"` 句柄 + detached worker；`tasks/get` 轮询终态（completed/failed/cancelled）、`tasks/update` 落 `.input`、`tasks/cancel` 落 `.cancel`；`LEMON_TASKS_DIR` 可覆盖目录 | 线上 v1.9.0 |
| M2 | **MRTR-lite**（`Mcp-Accept-Input-Required`） | 带该头时，本地工具缺必填参数 → `resultType:"input_required"` + `inputRequests`(elicitation) + `requestState`（v1.9.0 既有简化语义，不续跑） | 线上 v1.9.0 |
| M4 | **`tools/list` 游标分页** | `params.cursor`（数字串）/ `params.limit`（0–500）；`nextCursor = cursor+limit`；`total` = 本次视图可见条目数（lean 默认 69 / `all` 1729）；越界返回空数组无 nextCursor | 线上 v1.9.0 + M12 修正 |
| M5 | **`resources/list` / `resources/read`** | 资源 `ui://kernel/status`：text/html MCP App 状态面板（fetch `/healthz` `/metrics` 渲染）；未知 uri：legacy `-32002`、modern `-32602`+`data.uri` | 线上 v1.9.0 + R2/R3/R4 |
| M6 | **legacy `Mcp-Name` 一致性** | 请求头 `Mcp-Name` 存在且与 body `params.name` 不符 → 400 `-32020`（支持 `=?base64?…?=` 哨兵） | 线上 v1.9.0 |
| M7 | **`initialize`** | 协议协商回显表加入 `2026-07-28`；`capabilities` = `{tools:{}, resources:{}, extensions:{"io.modelcontextprotocol/tasks":{}}}` | 线上 v1.9.0 |
| M8 | **`server/discover`** | 字段并集：`resultType` + `supportedVersions` + `protocolVersion` + `protocolVersions` + `serverInfo` + `capabilities{tools,resources,tasks,extensions}` + `_meta.serverInfo` + `ttlMs/cacheScope` | 两线并集 |
| M9 | **`kernel_info` 内建工具** | `@builtin:` 新工具：版本/协议/工具总数/本地数/uptime/tasks/pagination 等（内建工具 5 → 6，本地工具 1311 → 1312） | 线上 v1.9.0 |
| M10 | **现代响应头** | 仅现代模式响应附 `MCP-Protocol-Version: 2026-07-28`（legacy 响应不谎称，见取舍 T5） | 线上 v1.9.0（收紧） |
| OTel-free | 无 | 不改指标/线程/依赖 | — |
| R2 | **`cacheScope` 合法化** | `resources/list` `300000`、`resources/read` `60000` 的 `cacheScope` 由 v1.9.0 的非法 `"server"` 改为规范合法值 `"public"` | 2026-07-28 规范 N1 |
| R3 | **modern 资源不存在错误码** | `resources/read` 未知 uri：现代 `-32602` + `data.uri`；legacy 仍 `-32002` | SEP-2164（N2） |
| R4 | **modern `resources/read` 强制 `Mcp-Name`** | 现代请求 `Mcp-Name` 必须等于 `params.uri`（含 base64 哨兵），缺/错 → 400 `-32020` | 2026-07-28 规范 N3 |
| R5 | **现代 result `_meta.serverInfo`** | 现代模式每个 result 的 `_meta` 带 `io.modelcontextprotocol/serverInfo{name,version}`（已有则跳过） | 规范 SHOULD（N5） |
| R6 | **modern MRTR 能力校验** | 现代模式触发 elicitation 前检查 `_meta.clientCapabilities.elicitation`，未声明 → 400 `-32021` + `data.requiredCapabilities:["elicitation"]` | 规范 MUST（N4/N6） |
| M12-a | **分页 total / nextCursor 修正** | `total` 从 `TN+remote`（1325）改为「本视图可见条目数」（默认 69 / all 1729），`nextCursor` 以可见数为界，不再越界空转 | 影子对拍抓 bug |
| M12-b | **分页切片 remote 区逗号修复** | `cursor ≥ 本地条目数` 时首条 remote 前多逗号 → 非法 JSON `"tools":[,{…}]`；改 `first = (emitted == 0)` | 影子对拍抓 bug |
| M12-c | **顶层 `required` 并集** | 每工具顶层 `"required":"a,b"` 字符串（与 v1.9.0 同值）＋ 保留标准 `inputSchema.required` 数组（v1.9.0 反而删了它，实测 B 仅 274 条有 vs 我方 819 条——判为倒退，不跟随） | 双线并集 |
| M13 | **缺参回包前缀** | legacy `tools/call` 缺必填参数的回包文本加 `[exit=1] ` 前缀（与工具输出 `[exit=N]` 约定一致，冒烟据此归为 USAGE）；`isError:true`、不执行工具、错误码/计数全不变 | 门禁 SEG4D 修复 |
| M14 | **params 解析循环加固** | `sb_params_schema` 的 `strtok_r` 循环加防御性上限 4096 段（正常远达不到） | 门禁 SEG4B 修复 |

不改：legacy（2025-06-18）既有 JSON-RPC 方法、HTTP 路由、响应字段语义、工具注册顺序；工具 1729（本地 1312 + 上游 417）与 v1.9.0 `tools/list all` 数量一致。

## 双线取舍（如实记录，未擅自替用户裁决语义方向）

| 项 | 取舍 |
| --- | --- |
| T1 legacy `tools/list` | 不加 v1.9.0 无条件附带的 `ttlMs:300000/cacheScope:"server"`（保持「legacy 输出逐字节同 v1.13.1」回归契约） |
| T3 `/version.protocol` 与 legacy 默认 `initialize` | 保持 `2025-06-18`（legacy 默认协商版本），另有 `supportedProtocols[5]` 与 `modernProtocol:"2026-07-28"`；v1.9.0 为 `2026-07-28` |
| T4 `resources/*` `cacheScope` | 由 `"server"` 纠正为规范合法 `"public"`（R2） |
| T5 响应头 `MCP-Protocol-Version` | 仅现代模式响应附带；legacy 响应不带 |
| T6 MRTR | 沿用 v1.9.0 简化版语义（elicitation 只作缺参提示；`requestState` 不被续跑消费；`tasks/update` 只落盘 `.input` 不唤醒任务） |
| T7 | 现代请求下 `tasks/get` 结果同样由 F3 注入 `resultType:"complete"`；legacy 下为 v1.9.0 原样 JSON |
| T8 | `g_client_tasks` 沿用 v1.9.0 判定（body 出现 `io.modelcontextprotocol/tasks` 即视为声明扩展），未收紧 |
| F3 现代严格校验 | 沿用 v1.14：缺版本头 / `_meta` / `Mcp-Method` / `Mcp-Name` → 400 `-32020`/`-32022`，modern `ping`/`initialize` → 404 `-32601`（比 v1.9.0 宽松实现更严） |

## 真机对拍（影子 8899 = v1.15.0 最终版 vs 8788 当时线上 v1.9.0；同 upstream `8790` on：本地 1312 + 上游 417 = 1729）

| 项 | 结果 |
| --- | --- |
| legacy 公共表面（24 项） | **14 项逐字节相等**；10 项差异可解释：tools/list 5 变体（我方多顶层 required + 保留 inputSchema.required，18012 vs 17457 B）、`sys_partitions`/`sys_mountinfo` 仅 toolout 临时文件名时戳+pid 不同、`initialize {}` 版本（2025-06-18 vs 2026-07-28）、`/healthz` 多 uptime/pid/rss、`/readyz` 404 vs 200 |
| 共有新能力语义（49 项） | **13 项完全一致**，36 项差异全部归 6 类预期（v1.9.0 legacy 多 ttlMs/cacheScope、cacheScope server vs public、modern -32602 vs -32002、modern resources/read 强制 Mcp-Name、resultType+_meta.serverInfo、modern ping/initialize 404、头严格校验 -32020/-32022、MRTR -32021、Origin 403、base64 哨兵 200 vs 400、discover 并集） |
| 新增能力自检（37 项） | **34 OK**；3 项为对拍脚本自身期望写错（`all` 页数 700→夹 500 需 4 页；all 视图 required 计数实为 545/819；cancel 后立即 get 仍 working、稍后 `.cancel` 落盘且 status cancelled），已逐一手工核实 |
| soak（8899，500 轮混合流量） | 450×200 / 25×403 / 25×400 全部符合预期；rss_kb **3584→3584**、fds 5→5；`errors_by_class` 对账 `bad_origin +25`、`bad_protocol_version +25` |

## 本地回归与 sanitizer（最终 M14 源码）

| 套件 | 结果 |
| --- | --- |
| `test_v1150_regress.py --new _fix1140/lemoncore_v115 --old _fix1140/lemoncore_v114`（A 基础+legacy 对拍 … J M12 专项 J1–J8） | **174 / 174 PASS** |
| 同套件 ASAN+UBSAN（`--tag asan --no-old`） | **160 / 160 PASS**，sanitizer 报告 0 条 |
| `test_v1150_fuzz.py --bin …_asan --asan` | **334 cases，bad=0，alive=True，SANITIZER_REPORTS=0** |

## 真机部署与门禁（8788）

- **已部署**生产 8788：`/data/adb/lemon_core/lemoncore` md5 `01898e388e0b4511711497f050c386cc`（179624 B，设备 clang -O2，构建时间 Dec 19 2026 19:50:02），`/data/adb/lemon_core/LemonCore.c` md5 `d52c88896714e3d9aaef5000bed279a2`（已回写）；`/readyz` ready、`local_tools 1312`、`upstream_tools 417`。
- 部署后复核 **29/29 PASS**（`/version` 1.15.0 + protocol 2025-06-18 + supportedProtocols 含 2026-07-28；`/readyz`；`/healthz`；legacy tools/list 默认 69 项 total 69 无 ttl/cacheScope、顶层 required＋inputSchema.required 并集、all 1729、分页、越界；ping；sys_devices_tree；kernel_info 1.15.0/2026-07-28；initialize；resources/list 300000 public；resources/read 面板 60000 public；未知 uri legacy -32002；tasks/get 不存在 -32004；MRTR legacy input_required+name+requestState；legacy Mcp-Name 不符 400 -32020；Origin evil 403；tasks async 提交→终态 completed；modern discover/tools/list/tools/call/ping 404/resources/read -32602 等全部）。
- 设备 `kernel_gate.sh` **quick**：`rc=0`，5/5 段全绿（SEG1 21/21；SEG2 防空转 PASS 790 FAIL 0 WARN 52、run_1000_scan 1032 PASS、vary1000 100 PASS；SEG3 selftest 130/130、stress 6/6、invariant 35/35、e2e 21/21；SEG4 插件 1306/1306 FAIL 0、kb_audit issues:0、regress_absorb pass:30 fail:0、只读冒烟 PASS 128 FAIL 0、参数注入 SECFAIL 0；SEG5 lb_fuzz 100/100 收尾存活）。
- 设备 `kernel_gate.sh` **full**：`rc=0`，**5/5 段全绿「全链通过 ✅ (0/5段FAIL)」**（SEG1 21/21；SEG2 防空转 PASS 790 FAIL 0 WARN 52、run_1000_scan 1032 PASS、vary1000 1000 PASS；SEG3 selftest 130/130、stress 6/6、invariant 35/35、e2e 21/21；SEG4 插件 1306/1306 FAIL 0、kb_audit issues:0、regress_absorb pass 30 fail 0、只读冒烟 PASS 128 FAIL 0、参数注入 SECFAIL 0；SEG5 lb_fuzz 三种子 ×700 **700/700 PASS** 378.0s 收尾存活）。
- 影子实例 8899 与影子任务目录已清理；生产 Supervisor 守护 (`lemoncore_super.sh daemon`) 在跑；`protect_self=Y`。

## 文件

| 文件 | 大小 | md5 | 说明 |
| --- | --- | --- | --- |
| `LemonCore_v115.c` | 263495 B | `d52c88896714e3d9aaef5000bed279a2` | 源码（`CORE_VER="1.15.0"`） |
| `lemoncore_v115_prod` | 179624 B | `01898e388e0b4511711497f050c386cc` | **生产构建**：设备系统 `clang -O2`（aarch64 bionic 动态链接），即 8788 在生产的那份字节 |
| `lemoncore_v115_aarch64` | 279272 B | `be0270e2f4758cd8a7d949caca92634e` | **静态构建**：zig 0.17.1 `-target aarch64-linux-musl -O2 -static -s`，静态链接 stripped（影子对拍/soak 用这份） |
| `lemon_full_v261218_public_v115.zip` | 见 `MD5SUMS.txt` | — | 完整包（src / bin / docs / deploy / 测试脚本） |
| `MD5SUMS.txt` | — | — | 汇总校验（**生产构建 / 静态构建分列**） |
| `发布说明.md` / `升级报告.md` | — | — | 对外脱敏版 |

> 两份二进制同源码不同字节：`_prod` 是设备 clang 构建（部署用），`_aarch64` 是 zig 静态构建（内嵌 `__DATE__/__TIME__` md5 每次构建不同）。**二者不可混用。**

## 部署与回滚

```sh
# 演练（默认，待部署二进制先在 /data/local/tmp/lc_build_261218/lemoncore_v115）
sh deploy_v1150.sh
# 真正覆盖（自动双备份当前字节 → 健康检查期望 1.15.0 → 失败自动回滚）
FORCE=1 sh deploy_v1150.sh
# 手动回滚到 v1.9.0（另一条维护线原始字节，已双备份）
cp /data/adb/lemon_core/lemoncore.bak.261219_v190_orig /data/adb/lemon_core/lemoncore
```

## 已知限制

1. MRTR 为 v1.9.0 简化版语义（elicitation 只作缺参提示，不续跑原调用）。
2. `tools/list` 的 `total` 为「本视图可见条目数」；`all=true` 仍受 `limit ≤ 500` 夹取，1729 条全量需 4 页。
3. legacy `tools/list` 不返回 `ttlMs/cacheScope`（现代返回 `ttlMs:60000, cacheScope:"public"`）。
4. 现代模式头严格校验沿用 v1.14（比 v1.9.0 宽松实现更严）；如现网存在只发「类现代」请求的宽松调用方，可能看到 400/404。
5. 头缓冲上限：Origin 256 B、MCP-Protocol-Version 40 B、Mcp-Method 160 B、Mcp-Name 768 B。