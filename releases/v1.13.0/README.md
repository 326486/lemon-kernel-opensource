# LemonCore v1.13.0 · 索引 / 内建直通 / 协议健壮性

发布日期：2026-12-18 ｜ 基线：v1.12.0 ｜ 发布页：<https://github.com/326486/lemon-kernel-opensource/releases/tag/v1.13.0>

## 本版做了什么

四个靶点，全部先量后改，**不划算的方向如实否决**（见文末"被数据否决的方向"）。

| # | 靶点 | 改动 | 真机效果 |
| --- | --- | --- | --- |
| 1 | `kernel/search` 全表线性扫 | 大小写不敏感匹配先走 `memmem`（SIMD）+ 上游工具检索索引（刷新时一次性解析进共享内存，代际与 `up_gen` 对齐） | P50 **4.0–4.2 ms → 1.9–2.4 ms**（-52%） |
| 2 | 只读命令每次 `fork + sh` | 新增"纯 C 直通"：极窄形态 `cat FILE [2>&1\|2>/dev/null] [| head -N]`、外加 `mem_stat` 的纯 C 实现；**形态不认识就打不开就一律回退 shell** | `sys_partitions` 13.4→**1.79**、`mem_stat` 139→**3.50**、`dbg_task_info` 13.8→**1.24**（ms） |
| 3 | 4 个健壮性缺陷 | 请求行超长 → 414；method 超 15 B → 400；`Content-Length` 严格校验（非数字/重复冲突/超上限/与 `Transfer-Encoding` 并存）→ 400/413；工具输出内嵌 NUL 不再截断 | 见"健壮性"表 |
| 4 | 上游连接复用 | 量了：`connect` 0.27 ms，一次上游工具调用 181 ms | **否决**，收益 0.15% |

## 一、kernel/search 索引化（1288 本地 + 418 上游，同机同语料）

| 查询 | v1.12.0 P50 | v1.13.0 P50 | 变化 |
| --- | --- | --- | --- |
| `截屏` | 4.16 ms | **1.96 ms** | -53% |
| `内存` | 4.17 ms | **1.93 ms** | -54% |
| `net` | 3.99 ms | **2.33 ms** | -42% |
| `文件` | 4.09 ms | **2.04 ms** | -50% |
| `adb` | 3.91 ms | **2.35 ms** | -40% |
| `分区` | 3.98 ms | **1.89 ms** | -53% |

两处改动：

1. **匹配层**：`ci_find_pos` 先 `memmem`（对非 ASCII 查询而言，大小写折叠与原文等价，命中即最终结论），只有在"串里含 ASCII 字母且原文没命中"时才回退逐字节 `tolower` 比较 —— 语义与旧版逐字节一致，只是把绝大多数未命中变成 SIMD 扫描。
2. **上游层**：`tools/list` 快照刷新时顺手把 418 个上游工具的 `name/description` 解析进一块共享内存索引（`upidx_n=418`），代际与已有的 `up_gen` seqlock 对齐；检索时直接扫紧凑数组，**不再每次请求 malloc + memcpy 473 KB 上游 JSON 再重解析**。索引装不下 / 代际不匹配 / 刷新失败时自动回退老的 JSON 解析路径，结果一致。`kernel/diag` 里 `search.upidx_hit/upidx_miss/upidx_n` 可观测（实测 120 次检索 119 hit + 1 miss(冷启动) + 0 回退）。

## 二、纯 C 直通：把"读一个文件"从 fork 里拿出来

真机的 `/proc` 类只读工具此前每次 `fork + exec /system/bin/sh`，地板 13–14 ms。本版加了一条**语法上极窄**的直通路径：

```
[set +o pipefail 2>/dev/null;] cat PATH [2>&1|2>/dev/null] [| head -N | head -${var:-N}]
```

命中条件全部可证等价：路径不含任何 shell 元字符/未展开变量；`head -${var:-N}` 只接受"变量未设置时取默认值"的形态（本内核的入参只经 `$name` 注入，从不设成 shell 变量，所以恒等于 `N`）；**打不开文件、是目录、超过 4 MB、读出错、形态不认识 —— 一律 return 0 交回 shell**，错误文案与退出码仍由真实 `cat` 产生。

真机同机对照（一加 Ace 6 / Android 16 / aarch64，n=15，p50 ms）：

| 工具 | v1.12.0 | v1.13.0（shell 路径） | v1.13.0（内建） | 倍数 |
| --- | --- | --- | --- | --- |
| `sys_partitions` | 13.41 | 13.79 | **1.79** | 7.5× |
| `sys_devices_tree` | 13.09 | 13.18 | **1.30** | 10× |
| `dbg_crash_cause` | 14.21 | 13.81 | **1.21** | 12× |
| `dbg_task_info` | 13.76 | 13.88 | **1.24** | 11× |
| `dbg_locks` | 15.21 | 14.81 | **1.26** | 12× |
| `net_iface_stats` | 13.47 | 13.90 | **1.50** | 9× |
| `kernel_cmdline` | 12.98 | 13.33 | **1.27** | 10× |
| `sys_filesystems` | 13.48 | 13.17 | **1.29** | 10× |
| `mem_stat` | 139.13 | 138.32 | **3.50** | 40× |
| `kernel_info`（本来就是 C） | 2.02 | 1.97 | 1.89 | — |

`mem_stat` 单独说明：它原来是 `wc/awk×3/sort×2/uniq/grep` 一串 13 次 fork（真机 139 ms）。本版用纯 C 一遍扫完索引文件（各库分布、库内缺号、库内重号、映射表行数、B 索引），并在任何异常（字段不足、编号非数字、末行无换行、文件缺失、库数超限）时**整体放弃改走原脚本**。

**逐字节对拍**（同一台设备、同一份 1283 插件，内建 vs 关掉内建的纯 shell 路径）：

| 工具 | 结果 |
| --- | --- |
| `sys_partitions` / `sys_devices_tree` / `dbg_crash_cause` / `dbg_task_info` / `dbg_locks` / `kernel_cmdline` / `sys_filesystems` / `mem_stat` | **完全一致**（`mem_stat` 12730 B 逐字节相同） |
| `dbg_schedstat` / `dbg_uid_io` / `dbg_uid_cputime` / `net_iface_stats` / `softirq_stat` / `buddyinfo` | 行数/格式全等，仅计数漂移（这些文件本身就是活计数器，跨请求必然变） |

本轮内建覆盖 1283 个插件里的只读文件类形态；`LEMON_BLTIN=0` 可一键关掉全部直通（关掉后行为与 v1.12 完全一致）。

## 三、四个健壮性缺陷（修前/修后实测）

| 请求 | v1.12.0 | v1.13.0 |
| --- | --- | --- |
| 请求行 1100 B | `404 Not Found`（被静默截断成另一条路由） | **`414 URI Too Long`** |
| `method` 20 B | `404 Not Found`（被 `snprintf` 截到 15 B） | **`400 Bad Request`** |
| `Content-Length: abc` | `200 OK` + `parse error`（被 `strtoul` 当 0） | **`400 bad content-length`** |
| `Content-Length: 44x` | **空响应**（卡住不回包） | **`400 bad content-length`** |
| 重复且冲突的 `Content-Length` | **空响应** | **`400 bad content-length`** |
| `Transfer-Encoding: chunked` + `Content-Length`（走私形态） | `200 OK` 且执行 | **`400`** 拒收 |
| `Content-Length: 40 MB` | 读到一半才 `413` | 读体前就 `413` |
| 工具输出含 `\0`（如 `cat` 二进制） | 在首个 NUL 处**静默截断** | 按字节长度输出，`\u0000` 保留（`[exit=0]\nA\0B\0C\n` 完整回传） |

另外：客户端连接与上游 POST 都设了 `TCP_NODELAY`，上游请求头+请求体合并成一次 `write`（避免两次小包触发 Nagle / delayed-ACK）。

## 四、被数据否决的方向：上游 TCP 连接复用

| 观测 | 数值 |
| --- | --- |
| `connect(127.0.0.1:8790)` P50 | **0.27 ms** |
| 一次上游 `tools/call`（`port_list`）P50 | **181 ms**（裸 `curl` 直连上游同样 178–181 ms） |
| 上游 `/version`（不调工具） | 0.8–1.5 ms |

耗时几乎全在 Java 门面自身的工具调用路径上，**连接复用最多省 0.27 ms ≈ 0.15%**，还要引入长连接状态、超时与 fd 生命周期管理。**不做**。同一份代码下 v1.13.0 的 `port_list` 实测仍是 181 ms（与 v1.12.0 一致，未劣化）。

## 文件

| 文件 | 大小 | md5 | 说明 |
| --- | --- | --- | --- |
| `LemonCore_v113.c` | 220024 B | `d03010774ddf98f791be8b75eca1647b` | 源码 |
| `lemoncore_v113_prod` | 153704 B | `6566aba85e1b0c7c51f27e8efe28ee7d` | **生产构建**：设备系统 `clang -O2`，bionic 动态链接，即 8788 上正在跑的那份字节 |
| `lemoncore_v113_aarch64` | 254528 B | `d1f5e36fbc42452e8da42f98db32a5fd` | **静态构建**：同源码 zig 0.17.1 `-target aarch64-linux-musl -O2`，静态链接 |
| `lemon_full_v261218_public_v113.zip` | 见 `MD5SUMS.txt` | — | 源码 + 二进制 + 文档打包 |
| `MD5SUMS.txt` | — | — | 汇总校验（生产构建/静态构建分列） |
| `发布说明.md` / `升级报告.md` | — | — | 对外脱敏版 |

> 两份二进制同源码不同字节：`_prod` 是你线上那份（可直接替换回滚），`_aarch64` 是可复现的静态构建（换设备更好移植）。**要和生产完全一致就用 `_prod`，两者不可混用。**

## 验证

- 本地回归 **60/60 全绿**（v1.12 的 43 项语义用例全保留 + 新增 17 项：内建直通 10 项、HTTP 健壮性 5 项、检索观测 2 项）
- 内建直通 A/B 对拍 20 种形态逐字节相同（含缺文件、目录、glob 回退、无尾换行、`head -0`、`${var:-N}`、含 NUL 文件、带后续命令必须回退）
- 真机影子：8899（内建开）/ 8887（`LEMON_BLTIN=0`）/ 8886（v1.12.0）三实例同机同语料对照，见上表
- 生产部署 `DEPLOY_OK`：`ready:true`（1288 本地 + 418 上游）、`healthz ok`、`protect_self=Y`，`rss_kb 6432 / fds 5`（v1.12.0 为 6528 / 5，无增长）
- 门禁 quick：SEG1–SEG5 全 PASS，`EXIT=0`
- 门禁 full：五段全 PASS，`EXIT=0`

## 部署与回滚

```sh
# 部署（健康检查失败自动回滚）
sh deploy_v113.sh
# 回滚到 v1.12.0
cp /data/adb/lemon_core/lemoncore.bak.261218_v112 /data/adb/lemon_core/lemoncore
```

## 已知限制

1. 未命中直通形态的命令仍是 `fork + /system/bin/sh`（真机地板 13–14 ms）；`sys_report`（4.8 s）、`sys_health`（2.3 s）这类重脚本没有动
2. `mem_stat` 的纯 C 实现绑定本机记忆库目录结构，目录结构变化会整体回退原脚本（正确但慢）
3. 上游工具调用 181 ms 属上游门面自身开销，本版未优化
4. `pilot_*` 交互仍只带内确认
5. `/proc` 只读直通只覆盖 `cat`/`head` 这一族，`grep`/`awk`/多段组合仍在 shell 里