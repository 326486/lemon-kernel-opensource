# LemonCore v1.25.0 发布说明（2026-12-20）

- **L2 策略执行闭环**：新增 `kernel/l2`（管理员）与 `GET /l2/enforce` 查询接口；默认 observe-only（`enabled=false`，命中只计 `l2exec.observe` 并审计 `l2_policy`）。显式 `set_enforce enabled=1` 后，工具调用命中规则按 `policy action` 执行：`deny`（拒绝本次调用）、`throttle`（该 session 进入 2000ms 节流窗，后续拒绝并计 `throttle_denied`）、`revoke`（吊销该请求所用文件凭据：写入 token_revoked 哈希、后续请求拒绝）、`quarantine_session`（该 session 后续所有工具调用拒绝直到 `unquarantine`）。每次动作写审计 `l2_enforce`（含 policy id / action / object / session / tool），/metrics 增加 `l1.l2exec` 计数；**仅在 agent/工具调用层强制，不操作/不杀进程，kills 恒 0**。
- **持久化**：规则、enforce 开关、隔离 session 原子写入 0600 `l2_exec.conf`，重启加载；重启后规则/隔离继续生效。吊销仍持久化 `token_revoked.txt`；`revoke` 仅支持文件凭据，env token 返回不支持并审计，不冒充成功。
- **吊销即时拒绝修复**：`tools/call` 在鉴权启用且当前 bearer 为无效/已吊销/过期时，先返回 `[unauthorized]` 拒绝，不再被只读白名单放行。
- **服务化闭环（影子 8899 实测）**：shadow supervisor 检测子进程退出自动拉起（kill -9 后 4s 内新 pid），写 `supervisor_audit.log`；重启后加载 enforce/rules/quarantine 并继续拦截，审计链 `/audit/verify` 续接有效；开机自启脚本 `/data/adb/service.d/lemon_lemoncore_boot.sh` 存在可执行。
- **watchd CPU**：v1.24 实测 0.892% 已 ≤0.9%，v1.25 不改扫描参数，维持该余量与 m1121 召回；新版本复测数字见升级报告。
- 红线不变：不碰 boot/AVB/SELinux/lemonbpf/pinned maps、不杀进程（kills=0）、默认 observe-only、纯 C 单文件。
