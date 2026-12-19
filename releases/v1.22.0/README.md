# LemonCore v1.22.0

> 定位：L1 系统服务层原语 + L2 事件策略观测（observe-only）；**不是系统内核**，不改名，不做 L3/B。

## 发布物
| 文件 | 说明 | md5 |
|---|---|---|
| `LemonCore_v122.c` | 源码（纯 C 单文件） | `d801e575524c3b813b984af42afefebb` |
| `lemoncore_v122_aarch64` / `lemoncore_v122_prod` | NDK r28 android28 aarch64 静态，已部署生产 8788 | `a8789c00389d23678fd02e6067c5568a` |
| `lemon_full_v261218_public_v122.zip` | 源码+二进制+测试脚本+文档 | 见 MD5SUMS.txt |

## 新增能力
- L2 事件驱动策略引擎（observe-only，可配置策略开关，enforce 仅 would_freeze，不杀进程）
- ATCB 长稳收敛（flagged 阈值、EXITED 到期回收、zombie_reaped/orphan_cleaned、start_ticks 对账）
- 多客户端 token 元数据接口/只读角色分离/轮换立即吊销计数（/tokens、kernel/token，无明文）
- 配额/调度只读观测面板（GET /quota/panel、kernel/quota action=panel）

## 验证摘要
本地 L1 59/59、NEW 58/58、WATCH 22/22、REGRESS 168/168、V122 NEW 33/33；ASAN+UBSAN 同套全过；fuzz 334 bad=0；conformance 148 passed/31 failed（37/37 计分全绿）；影子 8899 L2 matched=678 / kills=0；门禁 quick 20261220-035636 与 full 20261220-035952 均 0/5 段 FAIL；生产 8788 `/version=1.22.0` pid 6819、1322 local+417 upstream、审计 633/633 valid、`/capabilities` 401/200、`/quota/panel` 401/200、`/tokens` 200 无明文；soak 24h 未完成（v1.22 自 2026-12-20 03:55 起继续采集，按 version 分段）。

## 合规
不碰 boot.img/AVB/dm-verity；SELinux Enforcing；不改 lemonbpf loader/内核模块/pinned maps；不自动杀进程；纯 C 单文件无外部依赖。
