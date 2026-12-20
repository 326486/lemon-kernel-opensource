# LemonCore v1.25.0

LemonCore 是运行在 Android 上的单文件 C 内核观测/受控执行服务（8788）。本版本重点：**L2 策略执行闭环**（仅在 agent/工具调用层强制，不操作进程）、shadow 服务化闭环验证（supervisor 崩溃自拉、重启持久化、审计链续接）、watchd 维持 v1.24 的 0.892% CPU 余量（未改动扫描参数以避免召回退化）。

附件：`LemonCore_v125.c` 源码（md5 `17292bb049e916822a9e7e5e65ebe48e`，562993 B）、`lemoncore_v125_aarch64`/`lemoncore_v125_prod`（同一生产字节，md5 `f482f6b89b726d028ec45385ba5faf08`，866992 B）、`lemon_full_v261218_public_v125.zip`、`MD5SUMS.txt`、本说明、`RELEASE_NOTES.md`、`UPGRADE_REPORT.md`。

边界与不夸大：默认仍 observe-only；仅显式 `kernel/l2 set_enforce enabled=1` 才执行动作；kills 恒 0；不触碰 boot/AVB/dm-verity/SELinux/lemonbpf loader/pinned maps；是用户态内核服务而非系统内核。24h soak 到点约 2026-12-21 02:54，本版发布时未到点，如实标注。
