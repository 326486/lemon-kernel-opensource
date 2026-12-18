# LemonCore v1.11.0 · 稳定修正版

发布日期：2026-12-18 ｜ 基线：v1.10.0 ｜ 发布页：<https://github.com/326486/lemon-kernel-opensource/releases/tag/v1.11.0>

## 本版修了什么（3 个真问题）

| 编号 | 问题 | 影响 | 修法 |
| --- | --- | --- | --- |
| P0-1 | 工具统计表 512 槽、单槽映射 | 1706 个工具只有 490 个不同桶、430 桶碰撞、1646 个工具共用槽位，指标串味 | 4096 槽开放寻址 + 名字长度/前缀校验 + CAS 抢槽 |
| P0-2 | 上游缓存刷新锁不可自愈 | 刷新者崩溃 → 锁永久占用；共享代际停在奇数 → 上游能力整体失效 | 30 s 租约锁（可接管）+ `up_gen_repair()` 奇数代际自愈 + 读路径自旋兜底 |
| P0-3 | chunked 请求体跨 read 重复拼接 | 慢速大包被拼坏（428 B 慢发实测返回 `method not found`） | 增量推进 + 未提交即回滚（`out->len` 退回 base） |

顺带修正：`/metrics` 的 `rss_kb` / `fds` 原本测的是临时子进程（报 1028 KB / 4），改为测主进程（真实 6016 KB / 5）；`/readyz` 不再整包拷贝 523 KB 上游清单，1.5–2.4 ms → **1.0–1.1 ms**；新增每工具 `recent_p50/p95`、`errors_recent`、`upstream_cache.refresh_*`、`conns_peak`、`reloads`。

## 文件

| 文件 | 大小 | md5 |
| --- | --- | --- |
| `LemonCore_v111.c` | 145916 B | `1c7e0df3f10434d8f91aa11c326be130` |
| `lemoncore_v111`（aarch64，PIE） | 119968 B | `9642e7879bf8ab8b86d2e1441b3e9d1b` |
| `lemon_full_v261218_public_v111.zip` | 106339 B | `83f17f57c4f3aa570cdad8321d002ec7` |
| `MD5SUMS.txt` | — | 汇总校验 |
| `发布说明.md` / `升级报告.md` | — | 对外脱敏版 |

## 验证

- 单元测试 24/24 通过（含逐字节喂 chunked、哈希碰撞、锁接管、代际自愈）
- 200 并发 ping：200/200 成功、0.68 s、峰值 19 连接、rss/fd 无泄漏
- 影子实例 8899：`/readyz` 1.0–1.1 ms、精简 `tools/list` 5.6 ms / 17 KB、全量 7.1 ms / 473 KB
- 生产 8788 部署成功（`protect_self=Y`，本地工具 1288 + 上游独有 418）
- 门禁 quick 全绿（21/21 段、790 文件 + 1000 变体、130 用例）；full 五段全 PASS、随机模糊 700/700、退出码 0

## 部署与回滚

```sh
# 部署（健康检查失败自动回滚）
sh deploy_v111.sh
# 回滚
cp /data/adb/lemon_core/lemoncore.bak.261218_v110 /data/adb/lemon_core/lemoncore
```

二进制不可跨设备直接套用，需按本机内核重新编译：`clang -O2 -o lemoncore_v111 LemonCore_v111.c`（aarch64，PIE）。

## 已知未解（留 v1.12）

去掉 10 ms 回收轮询对延迟无可测改善：真机 `fork+exec sh -c true` 已 7.0 ms、`sh -c cat /proc/partitions` 12.3 ms，瓶颈在 shell 启动本身，不是轮询。真正的杠杆是常驻执行器。
