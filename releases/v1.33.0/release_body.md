# LemonCore v1.33.0 发布说明（2026-12-20）

v1.33.0 = **A 计划彻底完善 + 安全闭环**：P0 收口 8791/8798 无鉴权 root 工具面；conformance 失败项清理到仅剩 unscored extension/pending（0 未知失败）；client/readonly 生产沙箱 strict 灰度 + 一键回退；生产启用 512MB 内存软限；env token revoke/TTL 全入口一致；L2 observe=0 复核 + bpf_stale_events 来源解释；完成部署、双门禁与发布。

## 主要变更
- **8791 slimproxy（实际生效 v190）**：Bearer-only 鉴权（热读 `.tokens.json`/SLIM_TOKEN/revoked/unlimited）；`do_GET/do_POST` 统一 401 + `AUTH_DENY(401)`；SSE 已鉴权回退；scope 回退 `none`；工具列表 scope 过滤 fail-closed。临时端口自测 8/0；生产 pid 17001。
- **8798 rest_bridge**：全部 `/rest/*` 强制 Bearer（noauth 4 路径 + wrong token 401），合法 token health/tools/find 200；不再无鉴权自动注入 root token；pid 32295。
- **live 端口回归**：`test_ports_live.py` **26/0**；8796/8788 不回归，8794 未动，8790 新监听仅记录。
- **conformance**：`148 passed/31 failed` → **`156 passed/29 failed`**（+8/−2）。修绿 JSON Schema 2020-12（8/8）与 tasks extension 广告；剩余 29 = 24 draft tasks extension + 5 pending x-mcp-header，全为 **Not scored for 2026-07-28**，计分核心 0 失败（0 未知失败，不称全绿）。
- **严格沙箱**：影子 8899 `32/0`；生产灰度 `13/0`：client/readonly=strict（seccomp=3、uid=65534、ns=1、cpu=2、as=16384、data=64、mmap=128、nproc=16、nofile=64、fsize=16）；合法 `file_cat /system/etc/hosts` 通过、敏感路径/写/执行仍拒；回退脚本实测 OK 后重新应用。
- **内存软限**：`total_mem_mb` 0 → **512 MB**；live `rss_peak_kb=38848`；软限只拒新 spawn、不杀进程（`kills=0`、`spawns_exceeded=0`）；影子以 8MB/1MB 验证拒绝行为、`spawns_exceeded>=1`、退出恢复。
- **env token**：revoke/TTL 全入口（GET/MCP/kernel/L2）一致；`/tokens` lifecycle `revoke_scope=all_credentials ttl_scope=all_credentials env_revoke=true env_ttl=true env_rotate=restart_required`；L2 revoke 支持 env token；不输出明文。边界：轮换需重启换 env；env admin rotate API 仍拒。
- **L2/指标**：需复核 observe 余项=0，enforce 2 规则、kills=0；`bpf_stale_events` 来自 sbx/watch 的 PID start_ticks/ktime 对账（`bpf_pid_mismatch` + `bpf_ktime_stale_events`），旧基线 244 全为 pid_mismatch，非内核异常/丢事件。

## 验证数字
- 本地：`test_v133_local.py` **93/0**；`test_v133_sandbox.py` **17/0**；ASAN+UBSAN 同两套 **93/0、17/0**，报告 0；fuzz **334 cases / bad 0 / alive True / SANITIZER_REPORTS 0**。
- conformance：**156/29**（unscored 29；scored 0 fail）。
- 影子 8899：**32/0**；真机 `device_accept_v133.py`：**61/0**；P0 live：**26/0**；生产灰度：**13/0**。
- 门禁 quick：**0/5 FAIL，RC=0**（`20261220-210430-内核门禁.txt`）；full：**0/5 FAIL，RC=0**（`20261220-210619-内核门禁.txt`；SEG5 700/700 131.9s 收尾存活）。
- 部署：`DEPLOY_OK`；v1.33.0 build `Dec 20 2026 21:00:06`；源码 md5 `3624f455846dfefa33692d38f2c0e3d9`（630603 B）；aarch64 生产 md5 `248dce4ffc460e55090c219d799ac6b5`（474424 B）；双备份 `pre_v133f`；`protect_self=Y`；旧 v1.32.0 可回滚。
- 灰度生产参数：client/readonly strict；`total_mem_mb=512`；`soft_limit_enabled=true`；`kills=0`。

## soak
- 24h deadline `1797792840`（2026-12-21 02:54 CST）本报告时未到点，**不宣称完成**；已就绪 `soak_guard_v133.sh`/`soak_watchdog_v133.sh`/`soak_on_24h.sh`：到点生成 v1.32 分段统计并追加手机交接文档后自动切 72h，新截止 **1798052040**（2026-12-24 02:54:00 CST）。

## 边界
- 29 个 conformance 失败均为 unscored extension/pending；L3 内核态强制 NO-GO；不碰 boot/AVB/dm-verity/SELinux/lemonbpf loader/模块/pinned maps；不自动杀进程；纯 C 单文件；发布脱敏。
