# LemonCore v1.24.0

LemonCore 是运行在 Android 上的单文件 C 内核观测/受控执行服务（8788）。本版本重点：token 生命周期补全（显式 TTL/管理员轮换/作用域声明）、client/readonly 全量只读工具白名单、watchd 稳态 CPU 再收敛、soak 采集空读保护与自动重启守护。

附件：`LemonCore_v124.c` 源码（md5 `f844bd33abdd1d07529f2c6cc3df2af2`，543984 B）、`lemoncore_v124_aarch64`/`lemoncore_v124_prod`（同一生产字节，md5 `619c649bbe7c08f97aba05e1734ba686`，853360 B）、`lemon_full_v261218_public_v124.zip`、`MD5SUMS.txt`、本说明、`RELEASE_NOTES.md`、`UPGRADE_REPORT.md`。

边界与不夸大：observe-only（不自动杀进程，kills=0）；不触碰 boot/AVB/dm-verity/SELinux/lemonbpf loader/pinned maps；是用户态内核服务而非系统内核。24h soak 到点约 2026-12-21 02:54，本版发布时如实标注是否到点；env token 不覆盖 revoke/TTL（`/tokens` lifecycle 显式暴露 `env_revoke:false, env_ttl:false`）。
