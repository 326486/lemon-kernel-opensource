# LemonCore v1.12.0 · 常驻执行器评估版

发布日期：2026-12-18 ｜ 基线：v1.11.0 ｜ 发布页：<https://github.com/326486/lemon-kernel-opensource/releases/tag/v1.12.0>

## 一句话

v1.11.0 报告承诺的"下一版评估常驻执行器"做完了，**实测不划算，默认关闭**；真正落地的是 `tools/list` 预构建、`kernel/batch`、`kernel/bench`、`/stats?sort=`，外加上一轮审计的九项修复与对抗测试的 5 项修复。

## 常驻执行器：做了，量了，关掉

| 命令 | execd p50 | run_sh p50 | 比值 |
| --- | --- | --- | --- |
| `true` | 7.76 ms | 5.40 ms | 0.69× |
| `cat /proc/uptime` | 14.13 ms | 11.54 ms | 0.81× |
| `ls /proc/self` | 14.60 ms | 11.44 ms | 0.78× |

拆解：协议本身 0.10 ms、跨进程唤醒 0.03 ms，**常驻 sh 从管道读一条命令并执行内置命令就要 6.75 ms**，而同机 `fork+exec sh -c true` 只要 4.95 ms。省下的启动成本被"喂命令给常驻 shell"的开销吃掉了，是平台特性不是实现缺陷（同一份代码在 Linux x86_64 上 execd 是赢的）。

- 默认关闭、不拉起 daemon：`kernel/execd` 回 `running:false` 并带提示
- `LEMON_EXECD=1` 可手动开启，`LEMON_NO_EXEC=1` 强制关
- sock/锁名带版本（`execd_v1.12.0.sock`），换二进制不会连到老 daemon
- socket 自愈：外部 `unlink` 后 5 秒内重建监听（实测 6 秒恢复）

## 真正落地的三项

| 能力 | 效果 |
| --- | --- |
| `tools/list` 本地段预构建 | 全量 473381 B：**5.11 ms → 3.35 ms** |
| `kernel/batch` | 一次 HTTP 跑 ≤64 个工具，逐项 `tool/ok/exit/ms/truncated/text`；超 `max` 回 `dropped` |
| `kernel/bench` | `n` 次采样回 min/p50/p95/max/avg（µs），`mode=execd\|sh\|both`，非零退出单列 `nonzero_exit` |
| `/stats?sort=` | `calls\|slow\|errors` 排序 |

## 修复

- 审计九项：HTTP 状态码/半包/未闭合 chunked 判定、统计槽三态就绪、环形计数原子性、`run_sh` 进程组与回收预算、注册表扩容保表、上游自旋 350→60 ms、上游未知工具按 `-32601` 判定
- 对抗测试五项：冷 worker 超时宽限 2000 ms 导致超时逃逸（500 ms 预算跑完 `sleep 1` 回 `exit=0`）→ 统一 300 ms；`&` 扫描误伤 `2>&1`/`&&` → 引号与转义感知；负超时拒收；bench 非零退出不再算 ok；batch 超限不再静默丢弃

## 文件

| 文件 | 大小 | md5 |
| --- | --- | --- |
| `LemonCore_v112.c` | 194999 B | `5b95ee5d186c1ed5f82254892e2bac86` |
| `lemoncore_v112_aarch64`（静态） | 249232 B | `77ec734e27986f30c4e2deb06ac87746` |
| `MD5SUMS.txt` | — | 汇总校验 |
| `发布说明.md` / `升级报告.md` | — | 对外脱敏版 |

> 生产 8788 实际部署的是设备系统 `clang -O2` 构建（147272 B，md5 `5ca3d7d3b0afd385985c400c3467f5eb`）；仓库内 `lemoncore_v112_aarch64` 为同源码的 zig 0.17.1 静态构建，已在同一台设备上验证启动、`/readyz`、`tools/call`、`kernel/batch`。

## 验证

- 本地 43/43 全绿（执行器开/关两种模式各一遍）
- 真机影子 8899：`ready:true`（1288 本地 + 418 上游）、40 并发 ping 74 ms、rss/fd 与真实值一致、socket 自愈
- 生产部署 `DEPLOY_OK`，`ready:true`，`protect_self=Y`
- 门禁 quick 全绿（790 文件 / 1032 检查 / 100 变体 / 130 用例）
- 门禁 full 五段全 PASS、随机模糊 700/700、退出码 0
- 对抗测试：30 项探针全过、3000 次长稳无泄漏、ASAN/UBSAN 0 报告

## 部署与回滚

```sh
# 部署（健康检查失败自动回滚）
sh deploy_v112.sh
# 回滚
cp /data/adb/lemon_core/lemoncore.bak.261218_v111 /data/adb/lemon_core/lemoncore
```

## 已知限制

1. 本地 shell 工具每次仍是 `fork + /system/bin/sh`（真机地板约 5 ms）
2. 执行器默认关闭；开启后短命令反而慢 2.4–2.6 ms
3. 工具若 `kill $PPID` 会带走自己的连接子进程，客户端收到空响应（病理用法，未防护）
4. `sb_json_str` 内嵌 NUL 截断、`pilot_*` 仅带内确认、请求行/method 截断、`Content-Length` 非法不拒
5. `kernel/search` 全表线性扫；上游调用每请求新建 TCP