# LemonCore v1.13.1 · 只读审计修复版

发布日期：2026-12-18 ｜ 基线：v1.13.0 ｜ 发布页：<https://github.com/326486/lemon-kernel-opensource/releases/tag/v1.13.1>

## 本版做了什么

v1.13.0 的只读审计共提 5 项必修（P1×2、P2×3）与 7 项 P3，**本版全部落地**。不改协议、不加字段语义、不降性能；每个修复都配了先能复现旧版、修后能回归的用例。

| # | 编号 | 位置 | 一句话 | 真机 / 本地复测 |
| --- | --- | --- | --- | --- |
| 1 | A-P1-01 | `blt_read_file` / `blt_cat` | 非普通文件不再被当成"必然无输出"，交回 shell；只有 open 失败且必然无输出的 errno 才留 dud | 真机 `kmsg_dump` 内建直通 **0 B → 10238 B / 81 行**，与纯 shell 逐字节相同 |
| 2 | A-P1-02 | `blt_mem_stat` | 库名 >200 B 整份回落 shell；`snprintf` 返回值钳到 `sizeof(h)-1` 再补 NUL，堵死 `h[512]` 栈越界 | 旧版 ASAN 复现 `stack-buffer-overflow WRITE … blt_mem_stat`（lib510 夹具）；新版 ASAN **0 报告** |
| 3 | A-P2-01 | UpIdx 发布顺序 | `up_gen` 置奇挪到 POST 成功后、写 `UI->e[]` 之前；读侧拒奇 + 双读校验 + 快照回滚重试 | 旧版 TTL30 race 10 s **torn=29 / 18674**；新版 25 s **search=54089 readyz=15577 torn=0**；真机 20 s **search=22211 readyz=6634 torn=0** |
| 4 | A-P2-02 | `do_kernel_search` | 索引分支前补 TTL 过期检查并触发 `up_tools_refresh_shared()` | 真机 TTL=60 s：`age_ms=66948` 后只发一次 search → `refresh_ok 1→2`、`age_ms=2` |
| 5 | A-P2-03 | `blt_mem_stat` 输出上限 | 统一走 `BLT_OUT` 封顶助手（`MAX_OUT`=4 MB，同 `run_sh` 口径） | 200 万缺号夹具：直通 text **3656048 B**（≤4 MiB）/ JSON **4463480 B**（≤4.4 MB），0.04 s |
| 6 | A-P3-01 | `Content-Length` | `>20` 字符直接判非法（堵 39 字符截断绕过） | 45 / 44 字符 → **400**；18 个 0 + 合法 → 200 |
| 7 | A-P3-02 | `blt_cat` | 拒 `-` 开头 token，回退 shell | `cat --version` 回 toybox/GNU 版本串 |
| 8 | A-P3-03/04/05/06/07 | 顺手项 | `/proc/self` 前缀回退、编号前导零回退、新增 3 个原子错误计数、4 处 `bad_requests++` 改原子、4022/4039 改长度版 `sb_result_textn` | 见发布说明 |

## 一、真机对照（一加 Ace 6 / Android 16 / aarch64，同机三影子实例）

- **8899**：v1.13.1，直通开（上游 8790）
- **8887**：同二进制，`LEMON_BLTIN=0` 纯 shell
- **8886**：TTL 30 ms 变体 + 本地 mock 上游（竞态复现）

| 项 | v1.13.0 | v1.13.1 |
| --- | --- | --- |
| `kmsg_dump`（直通 vs 纯 shell） | 空 `[exit=0]\n`（0 B） | **10238 B / 81 行，逐字节相同** |
| `mem_stat`（直通 vs 纯 shell） | 12730 B 相同 | **12730 B 相同**，`bltin.mem=2` |
| 只读 `cat` 形态逐字节对拍 | 4 条差异 | 26 个候选：同字节 18、活计数器 8、**真实差异 0** |
| A-P2-01 竞态（8 搜 + 2 readyz） | 本地 10 s torn=29 | 本地 25 s **torn=0**；真机 20 s **torn=0**，`gen_repair=0` |
| A-P2-02 只发 search 刷新 | 索引不刷新 | `age_ms 66948 → 2`，`refresh_ok 1→2` **PASS** |
| `Content-Length` 45 字符 | 200（绕过） | **400** |
| 边界探针 `errors_by_class` | 无 method/cl/reqline 细分 | `{line_too_long:2, bad_content_length:7, method_too_long:2, cl_too_large:1, bad_request_line:1, route_404:1}` |
| 资源 | fds 5 / rss 6432 KB | fds 5 / rss **6528 KB** / conns_peak 5 |

## 二、本地回归（native + ASAN/UBSAN）

| 套件 | 结果 |
| --- | --- |
| `test_v1131_local.sh`（基线 60 + Q 段 13 + R 段 4） | **77 PASS / 0 FAIL** |
| `test_v1131_regress.py`（mem_stat 夹具对拍 + 封顶 + HTTP 分类 + 上游 NUL） | native **48 PASS**；ASAN **46 PASS** |
| `test_v1131_ttl.py`（refresh / race） | **9 PASS** / **6 PASS** |
| ASAN + UBSAN 全量（local 77 + regress 46） | 报告 **0 条** |
| 旧版 v1.13.0 复现（对照） | ASAN `stack-buffer-overflow WRITE … blt_mem_stat`；race 10 s `torn=29` |

## 三、门禁

- `kernel_gate.sh quick`：SEG1–SEG5 全绿，`EXIT=0`（静态 401 文件 790 PASS、固定 1032 PASS、变体 100/100、插件 1283 在位、模糊 100/100）
- `kernel_gate.sh full`：五段全 PASS，`EXIT=0`（变体 1000/1000、模糊 700/700）

## 四、文件

| 文件 | 大小 | md5 | 说明 |
| --- | --- | --- | --- |
| `LemonCore_v1131.c` | 225338 B | `de01008a988a2d6ed80b14491c0dd029` | 源码（`CORE_VER="1.13.1"`） |
| `lemoncore_v1131_prod` | 156128 B | `84a41c809034bdacef681b6095e6998e` | **生产构建**：设备系统 `clang -O2`，bionic 动态链接，即 8788 上正在跑的那份字节 |
| `lemoncore_v1131_aarch64` | 256872 B | `0f9751ac617ff9880f6464c9204133c4` | **静态构建**：同源码 zig 0.17.1 `-target aarch64-linux-musl -O2`，静态链接、stripped；已在同一台设备验证启动 / readyz / tools call |
| `lemon_full_v261218_public_v1131.zip` | 见 `MD5SUMS.txt` | — | 完整包（src / bin / docs / 部署与测试脚本） |
| `MD5SUMS.txt` | — | — | 汇总校验（生产构建 / 静态构建分列） |
| `发布说明.md` / `升级报告.md` | — | — | 对外脱敏版 |

> 两份二进制同源码不同字节：`_prod` 是线上那份（可直接替换回滚），`_aarch64` 是可复现的静态构建。**要和生产一致就用 `_prod`，两者不可混用。**

## 五、部署与回滚

```sh
# 部署（备份 → 暂停保护 → 覆盖 → 健康检查期望 1.13.1 → 恢复 protect_self=Y → 失败自动回滚）
sh deploy_v1131.sh
# 回滚到 v1.13.0
cp /data/adb/lemon_core/lemoncore.bak.261218_v113 /data/adb/lemon_core/lemoncore
```

## 六、已知限制

1. 直通仍只覆盖可识别的 `cat` / `mem_stat` 形态，其余走 shell（设计边界）。
2. `mem_stat` 的纯 C 实现绑定本机记忆库目录结构，结构变化会整体回落原脚本（正确但慢）。
3. A-P3-07 的 4022 分支（本地 `code<0` 兜底）无确定性端到端夹具，仅代码审阅；4039 上游分支有 NUL 端到端用例。
4. 上游工具调用耗时（~181 ms）属上游门面开销，本版未动。