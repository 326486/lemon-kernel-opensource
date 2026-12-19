# LemonCore v1.14.0 · MCP 2026-07-28 双时代兼容 + Origin 校验版

发布日期：2026-12-19 ｜ 基线：v1.13.1 ｜ 发布页：<https://github.com/326486/lemon-kernel-opensource/releases/tag/v1.14.0>

## 本版做了什么

按 MCP 最新正式规范 **2026-07-28** 补齐 4 项协议层能力（F1–F4）。不改既有 JSON-RPC 方法 / HTTP 路由 / 响应字段语义 / 工具注册；legacy（2025-06-18）路径逐字节不变；仍纯 C 自包含、无联网依赖。

| # | 能力 | 一句话 | 真机实测（一加 Ace 6 / Android 16 / aarch64） |
| --- | --- | --- | --- |
| F1 | `Origin` 校验 | 无 Origin / 回环 Origin 放行；其余一律 **403** + `-32600 forbidden: origin not allowed`（GET/POST/OPTIONS 全查）；`LEMON_ALLOWED_ORIGINS` 精确白名单 | 6 种恶意 Origin → 403（含 `null`、`localhost.evil.com`、`file://`、`127.0.0.1.evil.com`）；6 种回环 → 200；恶意 GET/OPTIONS → 403 |
| F2 | `MCP-Protocol-Version` 头校验 + 2025-11-25 | 未知/畸形/冲突 → **400 + `-32022`**（`data.supported`/`requested`）；`initialize` 协商新增回显 `2025-11-25` | 3 种畸形头 → 400 `-32022`；`2025-11-25` 头 + initialize → 回显 `2025-11-25` |
| F3 | 2026-07-28 现代模式最小闭环（dual-era 同端口） | 现代判定（头或 body `_meta`）；强制 版本头 / `_meta` / `Mcp-Method` / `Mcp-Name`（base64 哨兵）一致，否则 **400 `-32020`**；`server/discover`；结果注入 `"resultType":"complete"`；现代下 `ping`/`initialize`/未知方法 → **404 + `-32601`**；通知 202 | **41 / 41 PASS**：discover 全字段、现代 tools/list+tools/call、base64 哨兵成功、`-32020` 8 场景、404+-32601、现代后 legacy 仍逐字节同基线 |
| F4 | 现代 `tools/list` 元数据 + CORS/版本/指标 | 现代 `tools/list` 追加 `ttlMs:60000`·`cacheScope:"public"`；`Access-Control-Allow-Headers` 扩为 6 项；`/version` 追加 `supportedProtocols`/`modernProtocol`；`errors_by_class` 追加 `bad_origin`/`bad_protocol_version`/`header_mismatch` | 现代 tools 数组 == legacy；`/metrics` 旧键全保留（`a_only=[] b_only=[]`）；soak 400 次计数逐项对账 |

**看了但不做**（`docs/调研报告.md` 有完整来源与理由）：`subscriptions/listen`、MRTR / elicitation / sampling / SSE / progress / 取消、`Mcp-Param-*`、`tools/list` 游标分页、`structuredContent`/`outputSchema`/`resource_link`、resources/prompts/logging、OTel 透传、MCP Registry `server.json` / A2A Agent Card、大模型侧 tool search（`kernel/search` 已对齐）、JSON Schema 校验、企业网关治理等 —— 与端侧无状态短连接 C 内核模型不符，或需联网/长连接/外部依赖，或会破坏既有语义。

## 一、真机对照（影子 8899 = v1.14.0 vs 8887 = v1.13.1 基线；同插件目录 1311 本地 + 418 上游）

| 项 | 结果 |
| --- | --- |
| legacy 表面对拍（归一化：版本号 / sessionId / slim 临时文件名 pid / 数值指标 / 新增 3 键） | **28 / 28 一致**：`tools/list` 17420 B md5 `236a5795e80f54a53cb115ab5316ccb4`；`{"all":true}` 485002 B；`initialize` ×3；`ping`；未知方法；通知 202；`tools/call` ×6；batch；`2025-06-18` 头；`_meta.progressToken`；`/healthz` `/readyz` `/metrics`；`OPTIONS` |
| 新特性真机实测 | **41 / 41 PASS** |
| 混合流量 soak（400 次） | 200×320 / 403×40 / 400×40 全部符合预期；增量 `bad_origin +40`、`bad_protocol_version +20`、`header_mismatch +20`；rss 6572→6572 KB、fds 5→5 |
| 资源 | 8899 rss 6572 KB vs 8887 rss 6336 KB（+236 KB，约 +3.7%） |
| 静态构建 smoke（8888） | `/version` 1.14.0、`/readyz` 1311+418、`tools/call sys_partitions`、`server/discover` resultType、恶意 Origin 403 全部正常 |

## 二、本地回归（native + ASAN/UBSAN）

| 套件 | 结果 |
| --- | --- |
| `test_v1140_regress.py`（gcc -O2；A 基础+legacy 对拍 / B Origin / C 版本头 / D 现代模式 / E 现代后 legacy 不变） | **116 / 116 PASS**（legacy 28 项对旧二进制逐字节一致） |
| 同套件 ASAN + UBSAN 构建 | **102 / 102 PASS**，sanitizer 报告 **0 条** |
| `test_v1140_fuzz.py --asan` | **109 cases，bad=0，alive=True，SANITIZER_REPORTS=0** |

## 三、⚠️ 门禁与生产部署状态

- **本版未覆盖生产 8788**：部署前核查发现 8788 当前运行的是**另一条维护线**的内核 **v1.9.0**（2026-12-19 17:04 部署，含 `resources`/`tasks`/MRTR/`apps` 扩展）。直接覆盖会破坏该线既有方法面（违反「不破坏既有方法」约束），故本轮只做到「源码 + 构建 + 影子验证」，生产零改动。
- 设备 `kernel_gate.sh` 硬编码 8788，只能测当前占位实例，故**未对本版跑门禁 quick/full**。
- `deploy_v1140.sh` 已备好：默认 **DRY_RUN**，`FORCE=1` 才覆盖；自动双备份当前字节 → 暂停 supervisor / 临时关 protect_self → 覆盖 → 健康检查期望 `1.14.0` → 恢复 `protect_self=Y` + resume → 失败自动回滚。
- 待裁决：**(A)** `FORCE=1 sh deploy_v1140.sh` 替换 v1.9.0（会失去 v1.9.0 的 resources/tasks/MRTR/apps）；**(B)** 把 F1–F4 移植到 v1.9.0 谱系（两边能力都保留）。

## 四、文件

| 文件 | 大小 | md5 | 说明 |
| --- | --- | --- | --- |
| `LemonCore_v114.c` | 239190 B | `391f904c8d8893b171e0e465416bf8af` | 源码（`CORE_VER="1.14.0"`） |
| `lemoncore_v114_prod` | 163056 B | `9e6b1bcc290ada562e4f3b7af66bcd69` | **生产构建**：设备系统 `clang -O2`（aarch64 bionic 动态链接），即部署时使用的那份字节 |
| `lemoncore_v114_aarch64` | 263568 B | `2d1be9ec6a1caf30236bbe3a817158dc` | **静态构建**：zig 0.17.1 `-target aarch64-linux-musl -O2 -Wl,-s`，静态链接、stripped；已在同一台设备验证启动 / readyz / discover / Origin 403 / tools call |
| `lemon_full_v261218_public_v114.zip` | 见 `MD5SUMS.txt` | — | 完整包（src / bin / docs / deploy / 测试脚本，含调研报告） |
| `MD5SUMS.txt` | — | — | 汇总校验（**生产构建 / 静态构建分列**） |
| `发布说明.md` / `升级报告.md` | — | — | 对外脱敏版 |

> 两份二进制同源码不同字节：`_prod` 是设备 clang 构建（部署用它），`_aarch64` 是可复现静态构建。**二者不可混用。**

## 五、部署与回滚（待裁决后执行）

```sh
# 演练（默认，不覆盖）
sh deploy_v1140.sh
# 真正覆盖（自动备份当前字节 → 覆盖 → 健康检查期望 1.14.0 → 失败自动回滚）
FORCE=1 sh deploy_v1140.sh
# 手动回滚到部署前版本
cp /data/adb/lemon_core/lemoncore.bak.261219_pre_v114 /data/adb/lemon_core/lemoncore
```

## 六、已知限制

1. 现代模式只覆盖 `server/discover` / `tools/list` / `tools/call` / `kernel/*` 最小闭环与头校验；不做 `subscriptions/listen`、MRTR、tasks、resources、prompts。
2. `tools/list` 不做游标分页（规范以 `ttlMs`+`cacheScope` 取代列表分页语义）；`params.all` 仍全量。
3. 现代 `tools/list` 的 `cacheScope` 固定 `"public"`。
4. `LEMON_ALLOWED_ORIGINS` 为精确 origin 字符串匹配，不支持通配符/子域通配。
5. 头缓冲上限：Origin 256 B、MCP-Protocol-Version 40 B、Mcp-Method 160 B、Mcp-Name 768 B，超长按非法处理（403 / 400）。