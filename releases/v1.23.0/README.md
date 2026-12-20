# LemonCore v1.23.0

LemonCore 是运行在 Android 上的单文件 C 内核观测/受控执行服务（8788）。本版本重点：稳定性（ATCB recon_mismatch 根因修复与 PID 复用分离）、watchd CPU 收敛（生产实测 0.95% 单核）、策略/配额/吊销状态 0600 持久化、显式 token revoke 与只读约束。

附件：`LemonCore_v123.c` 源码、`lemoncore_v123_aarch64`/`lemoncore_v123_prod`（同一生产字节，md5 `2b11369d8c567cf25e1b03d870260010`，845296B）、`lemon_full_v261218_public_v123.zip`、`MD5SUMS.txt`、本说明、`RELEASE_NOTES.md`、`UPGRADE_REPORT.md`。

边界与不夸大：observe-only（不自动杀进程，kills=0）；不触碰 boot/AVB/dm-verity/SELinux/lemonbpf loader/pinned maps；是用户态内核服务而非系统内核。未完成项：24h soak 未到点；token TTL 字段与客户端全量只读方法白名单为后续项；revoke 仅文件凭据。
