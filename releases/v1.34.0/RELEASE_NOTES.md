# LemonCore v1.34.0 发布说明（2026-12-20）

v1.34.0 = A 路线剩余 20% 收口：token 热轮换、门禁/运维固化、沙箱与内存记账增强、端口/只读入口收尾、conformance/审计尾项、soak 连续衔接。

## 主要变更
- **token 热轮换**：env admin/client `kernel/token rotate_admin`/`rotate` 写 0600 `token_override.conf`（override>env，重启仍生效）；`/tokens`+`/metrics` lifecycle `env_rotate=hot env_rotate_scope=all_credentials`；file admin 原子写 `.l1_admin_token`；token value 缓冲扩到 96 修复 64-hex 截断；revoke/TTL 对新令牌全入口一致；审计仅 fp 无明文。真机 old fp `48a3159b0339`→new fp `38d3c9603055`，8788/8791/8792/8798/8796/MCP/kernel/L2 旧 401 新 200（18/0）。
- **门禁与运维固化**：`lc_log_rotate.sh` >20MB 自动归档非哈希链日志，l1_audit md5 前后不变（实测 `db3dca7458bbf623fff242701a4f13c0` 不变，toolout 196 文件/truncated 2）；supervisor 探针回归 `lc_super_probe_check.sh` 进门禁 preflight 与验收（接受 `-32005/unauthorized`，3 次重试，unset LD_LIBRARY_PATH）；`deploy_v1340.sh` 同步安装校验 super/gate/helpers。
- **沙箱/内存记账**：`total_rss_peak_kb` 新增；活跃 spawn 树 RSS 刷新（>80ms/<=0 重算）；total_mem_mb 软限对所有活跃 spawn 生效并拒绝新 spawn；多并发/多级子孙验证 28/0；kills=0；strict 生产合法工具面 13/0、验收 65/0；seccomp/uid 进一步收紧评估后保持现有 strict 预设（避免误伤）。
- **端口/只读入口**：端口基线 28/0（8788/8791/8792/8798/8796 负例 401 + 正例 200）；8790 listener pid 28568 `lemon-kernel-ma` `/system/bin/app_process64` 无鉴权 200，独立手机侧 manager，仅记录不改；8794 pid 19409 未动；只读面 26/0（resources/read、tasks/*、Origin/CSRF evil/null 403、loopback 策略允许、/watch /metrics 无泄漏）。
- **conformance**：156 passed / 29 failed（与 v1.33 持平；29 全 unscored：24 draft tasks extension + 5 pending x-mcp-header；6 skipped/1 info），scored 0 失败，0 未知失败，不称全绿。
- **soak**：24h deadline 1797792840 未到点不宣称完成；phase-aware guard/watchdog 配置就绪（到点统计 v1.32 分段写文档后切 72h 1798052040）；v1.34 部署未重启 collector，22:21:47 v1.33→22:22:47 v1.34 采样连续无缺口，audit_errors=0 kills=0。

## 验证数字
- 本地 `test_v134_local.py` **128/0**、`test_v134_sandbox.py` **28/0**；ASAN+UBSAN 同两套 128/0 + 28/0、报告 0；fuzz 334/0/0/alive。
- conformance **156/29**（29 unscored）；影子 8899 **49/0**；真机验收 **65/0**；token 热轮换 **18/0**；端口 **28/0**；只读面 **26/0**；灰度 **13/0**。
- 门禁 quick/full 灰度前 RC=0（`20261220-222534` / `20261220-222617`）、灰度后 RC=0（`20261220-222812` / `20261220-222857`），均 0/5 FAIL。
- 部署 `DEPLOY_OK`，build `Dec 20 2026 22:16:52`；源码 md5 `491bf244b8df522a526dfd007ec433b7`（637324 B）；aarch64 md5 `16c84cf0a52a41c0be2935a897b2001e`（478840 B）；双备份 tag `261220_pre_v134`；protect_self=Y；pid 3498 readyz 1322/417。
