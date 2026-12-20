# LemonCore v1.26.0

LemonCore 是运行在 Android 上的单文件 C 内核观测/受控执行服务（8788）。本版本重点：**工具子进程内核原语沙箱**（rlimit / seccomp-bpf / 降权 / mount namespace，默认关闭，影子 strict 16/16 负例通过）、**生产 8788 保守 enforce 试点**（2 条 client 规则 + admin 豁免，持久化重启生效）、**watchd CPU 收敛**（600.1s 长窗 0.895%）与**开机自启实测**。

附件：`LemonCore_v126.c` 源码（md5 `f0f3d847cf90f8735154162940211219`，579318 B）、`lemoncore_v126_aarch64`/`lemoncore_v126_prod`（同一生产字节，md5 `98e153d8aad5f52b513172e0544c3845`，876208 B）、`lemon_full_v261218_public_v126.zip`、`MD5SUMS.txt`、本说明、`RELEASE_NOTES.md`、`UPGRADE_REPORT.md`。

边界与不夸大：沙箱生产默认 off（只在影子 8899 做 strict 负例实测）；L2 生产仅 2 条保守规则、仅作用 client token（admin 豁免），当前 hits=0（client 写类先被只读白名单拦截）；watchd 长窗综合 0.895% ≤0.9% 但单分钟最高 0.983%，m1121 10/10 中位 4.582–4.607s 略高于 4.5s；24h soak 到 2026-12-21 02:54 CST 未到点，不宣称完成；不触碰 boot/AVB/dm-verity/SELinux/lemonbpf loader/内核模块/pinned maps，kills 恒 0。
