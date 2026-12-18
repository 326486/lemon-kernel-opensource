# 小柠檬内核 LemonCore v1.10.0

> 发布日期：2026-12-18 ｜ 主题：P0 五项性能与可观测性优化

本次发布把原生内核 **LemonCore 1.9.0 → 1.10.0**。只更内核本体，门面与上游组件保持兼容。

## 下载与文件

| 文件 | 说明 |
|---|---|
| [`LemonCore_v110.c`](./LemonCore_v110.c) | v1.10.0 完整 C 源码（UTF-8，3145 行） |
| [`lemoncore_v110`](./lemoncore_v110) | aarch64 静态二进制（clang 编译，115488 字节） |
| [`发布说明.md`](./发布说明.md) | 变更说明与兼容性 |
| [`升级报告.md`](./升级报告.md) | 背景、改动、验证与回滚 |
| [`MD5SUMS.txt`](./MD5SUMS.txt) | 校验清单 |

发布包压缩档见仓库 Releases 页面：`lemon_full_v261218_public_v110.zip`。

## 五项优化

1. **共享内存上游工具缓存**：768 KB 共享缓冲 + seqlock 代际 + 自旋锁，60 s TTL；任一工作进程刷新，全局复用；过期刷新失败沿用旧快照。
2. **注册表哈希索引 + 精简白名单哈希集**：`reg_find` / `lean_match` 从线性扫描变 O(1)。
3. **错误分类计数 `errors_by_class`**：请求级 8 类 + 工具级 3 类，`/metrics` 与诊断接口可见。
4. **调用延迟分位**：`latency:{n,p50_ms,p95_ms,p99_ms,max_ms}`，另增 `upstream_cache:{ok,age_ms,bytes,gen}`。
5. **新方法 `kernel/search`**：服务端工具检索，按名称/分类/描述打分，本地优先，支持 `query|q` 与 `limit`（1–50）。

## 实测提升

| 指标 | v1.9.0 | v1.10.0 |
|---|---|---|
| `/readyz` | ~47 ms | **~1.5–2.4 ms** |
| `tools/list` 全量（约 473 KB / 1706 工具） | ~32 ms | **~5.4–6.8 ms** |
| `tools/list` 精简 | ~37 ms | **~3.2 ms** |
| 上游清单拉取 | 每请求 | 60 s 一次（20 并发只触发 1 次刷新） |

## 验证

- 门禁 quick / full 全链通过（0/5 段 FAIL，随机模糊 700/700 PASS）。
- 既有 JSON-RPC 方法、HTTP 路由与响应字段语义不变，仅新增字段与新方法。
- 保留上一版二进制即可原位回滚。

## 校验（md5）

```
b57d351fd74b9f06d2e52544d9a3d1aa  lemoncore_v110
c0d395ef90870701294820509fa62ff4  LemonCore_v110.c
71289d20e1760e90af5ac4840b1941bf  lemon_full_v261218_public_v110.zip
```

> 仅限自有设备运维与安全研究；源码与二进制均不含凭据、内部地址或令牌。
