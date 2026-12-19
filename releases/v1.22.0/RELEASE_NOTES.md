# LemonCore v1.22.0

- **L2 事件驱动策略引擎（observe-only）**：exec/connect/kill/unlink/opencap 五类 eBPF 事件关联 ATCB 与 capability 决策；`kernel/watch action=set_policy` 运行时可配策略位；命中写 `l2_policy` 审计；enforce 仅输出 `would_freeze`，不杀进程（kills=0）。
- **ATCB 长稳收敛**：`LEMON_ATCB_FLAGGED_MS` flagged 阈值 + `flagged_stale`、僵尸/孤儿回收计数、每轮 `start_ticks` 对账 `atcb_recon_checks/recon_mismatch`。
- **token 生命周期/只读分离**：`GET /tokens`、`kernel/token` 仅返回脱敏元数据与 SHA-256 指纹（不输出明文）；readonly 可读 `/quota/panel`、`/tokens`、`kernel/quota panel`、`kernel/token status`，client token 401，旧令牌轮换即时 401 并计 `auth_revoked_denied`。
- **配额/调度只读面板**：`GET /quota/panel`、`kernel/quota action=panel` 输出规则、namespace、活跃租约与利用率。
- **验证**：本地 L1 59 / NEW 58 / WATCH 22 / REGRESS 168 / v1.22 NEW 33 全过；ASAN+UBSAN 同套全过；fuzz 334 bad=0；conformance 148 passed/31 failed（37/37 计分场景全绿）；影子 8899 L2 matched=678、kills=0；门禁 quick `20261220-035636` 0/5 段 FAIL、full `20261220-035952` 0/5 段 FAIL；生产部署 8788 `/version=1.22.0`。
- **生产二进制 md5**：`a8789c00389d23678fd02e6067c5568a`（lemoncore_v122_aarch64 / prod，841104 B）；源码 md5：`d801e575524c3b813b984af42afefebb`（525952 B）。
- **未完成/如实说明**：24h 只读 soak 未满（v1.21 约 17min 后切到 v1.22，采集进程自动跟随并按 version 分段）；不宣称已是系统内核；不做 L3/B。
