# 小柠檬内核 LemonCore（开源发布）

**最新发布：LemonCore v1.30.0**（2026-12-20）— 遗留缺陷清零 + 生产 L2 端到端实战验证版；同时补发 v1.29.0（全面检测 bug 纯缺陷修复轮）。

## 最新版本（v1.30.0）
- 生产二进制 md5 `6959cb1771e07eb6309aee2e1982fe90`（932736 B，aarch64 静态，build `Dec 20 2026 18:22:44`），源码 md5 `4dbc39c543dea83b77998238399bd7a3`（606631 B，纯 C 单文件，生产权限 0600）。
- Release：https://github.com/326486/lemon-kernel-opensource/releases/tag/v1.30.0
- 发布目录：`releases/v1.30.0/`
- 修复：L2 会话表并发竞态（`l2sess_lock()` 复用 `ns_lock` 自旋锁保护 find/add/del/thr_find/thr_set）；quarantine 表满不再静默 fail-open（淘汰最旧会话保持 32 条 + 审计 `quarantine_evicted_oldest` / `quarantine_table_error`）；SB 动态缓冲 OOM 守卫改为 fail-stop `_exit(70)` + 溢出检查 + cap 下限 8192；`lc_safe_save` fallback 并发复核确认无窗口。
- 验证：本机 x86 单测 33 会话→隔离表 32 条（s0 淘汰、s32 在表、审计 1 条、unquarantine 后 31 条；counters hits=33 applied=33 denied=33 quarantined=33），130+ 畸形请求后健康；影子 8899 `shadow_role_l2_test_v130.py` **35/35 PASS**；真机 `device_accept_v130.py` **10/10 PASS**（m1121 10/10 median **2.960s** max 2.988s；watchd observe 1600ms kills=0；7 pinned maps；readyz 1322/417）。
- 生产 L2 端到端：`probe_l2_prod_v130.py` **PASS=9 FAIL=0**（cap_deny quarantine_session → 同会话拦截 → 管理面见表 → unquarantine 恢复）；本轮 counters `hits=2 observe=0 applied=2 denied=2 quarantined=1 unquarantined=1 kills=0`，审计链 8389/8389 verified broken_at=0；生产累计 `hits=4 applied=4 denied=4 quarantined=1 unquarantined=1 kills=0`，隔离表空。
- 门禁 quick：最终复跑 **0/5 FAIL 全绿**（报告 `20261220-183243-内核门禁.txt`；首次 `20261220-182719` 因 logs 23.4MB 触发 1 项，归档旧日志/临时 toolout 后复跑全绿）；部署 `DEPLOY_OK`，`protect_self=Y`，旧版本 1.29.0 可回滚。
- 遗留（v1.31 候选）：沙箱总内存记账（smaps_rollup / 进程树 RSS）；无内核态强制（L3 NO-GO 不变）。

## v1.29.0（补发）
- Release：https://github.com/326486/lemon-kernel-opensource/releases/tag/v1.29.0
- 发布目录：`releases/v1.29.0/`
- 源码 md5 `76a3ac5c2bb944283b7a52872fa152aa`（604769 B）；二进制 md5 `cbd59f993b55bff54597aaee2952b41d`（888896 B，build `Dec 20 2026 18:14:01`）。
- 定位：全面检测 bug 纯缺陷修复轮。clang 告警 17 条定性；clang --analyze 28 条诊断归 3 类；人工复核约 850 行 diff；x86 畸形请求 130+ 条存活。
- 修复：**P1** standard 档 nproc 不一致（`sbx_fill_mode(1)` 已 `nproc=0`，`sbx_apply_mode_defaults(1)` 与 `kernel/sandbox set mode=standard` 仍写 `nproc=64`，三处统一 `nproc=0`）；**P2** `LEMON_SBX_*` 13 处 getenv 二次读取改单次 + `>=0` 钳制；**P3** `/proc/`+`mem` 括号、删除 3 处死赋值、`kernel/execd` 纳入_admin 校验、注释嵌套修正。
- 验证：影子 8899 35/35；`device_accept_v129.py` 10/10（m1121 median **2.958s** max 3.001s；watchd observe kills=0）；门禁 quick 0/5 FAIL 全绿（`20261220-181703`）；部署 `DEPLOY_OK`。

## 版本历史
- v1.28.0：审计闭环 + 角色化沙箱 + L2 enforce 端到端；Release https://github.com/326486/lemon-kernel-opensource/releases/tag/v1.28.0
- v1.27.0：m1121 延迟优化（2.965s）、watchd 0.767%、沙箱 mmap 单次 length 上限、守卫感知持久化、ATCB retained cap 256、soak 双层守护。
- v1.26.0：工具子进程内核原语沙箱（默认 off、影子 strict）、生产保守 L2 enforce 试点、watchd 0.895%、开机自启实测。
- v1.25.0：L2 策略执行闭环（observe-only 默认，显式 enforce deny/throttle/revoke/quarantine_session）。
- v1.24.0：token 生命周期、只读白名单 441/1322、watchd CPU 0.892%、soak 守护。
- v1.23.0：ATCB PID 复用修正、持久化 l2_policy/quota_rules/token_revoked。
- v1.22.0：L2-mini 事件策略 observe-only、配额。
- v1.21.0：token 文件、角色、supervisor、软件配额并发闸门。

## 红线
不碰 boot/AVB/dm-verity/SELinux/lemonbpf loader/内核模块/pinned maps；不自动杀进程（kills=0）；纯 C 单文件、无外部依赖；24h soak deadline `1797792840`（2026-12-21 02:54 CST）未到点前不宣称完成。
