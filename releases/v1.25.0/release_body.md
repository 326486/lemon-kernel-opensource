# LemonCore v1.25.0（2026-12-20）

纯 C 单文件 Android MCP 内核增量发布：**L2 策略执行闭环**（仅 agent/工具调用层强制，不操作进程）+ shadow 服务化闭环验证 + watchd 维持 0.892% CPU 余量。

## 变更
- **L2 策略执行闭环**：新增管理员方法 `kernel/l2`（status / set_enforce / set_rule / del_rule / unquarantine / unthrottle，`set_rule` 的动作字段为 `rule_action`）与 `GET /l2/enforce`。默认 `enforce=0` observe-only（命中计 `l2exec.observe` 并审计 `l2_policy`）。显式 enforce 后按 action 执行：`deny`、`throttle`（session 2000ms 窗口）、`revoke`（吊销当前文件凭据并拒绝后续）、`quarantine_session`（该 session 后续工具调用一律拒绝直到 `unquarantine`）。每次动作写审计 `l2_enforce`（policy id/action/object/session/tool），`/metrics` 增加 `l1.l2exec`；**不操作进程，kills 恒 0**。
- **持久化**：规则/enforce/隔离表原子写入 0600 `l2_exec.conf`，重启加载继续生效；吊销持久化 `token_revoked.txt`；env token 不支持 revoke 且如实审计不冒充成功。
- **吊销即时拒绝**：tools/call 对无效/吊销/过期 bearer 先返回 `[unauthorized]`，不再被只读白名单放行。
- **服务化闭环（影子 8899）**：supervisor 巡检自动拉起（kill -9 后 4s 内新 pid）+ `supervisor_audit.log`；重启后规则/隔离/吊销持久化，审计链续接 `/audit/verify` 有效；开机自启脚本存在可执行。
- **watchd CPU**：v1.24 长窗 0.892% 已 ≤0.9%，本版不改扫描参数以保召回；复测数字见报告。

## 实测
- 本地：L2EXEC 22/22、L1 59/59、V124 NEW 33/33、NEW 58/58、WATCH 22/22、REGRESS 168/168、V122 33/33；ASAN+UBSAN 同套通过；fuzz 334 bad=0/SANITIZER_REPORTS=0；conformance `--requirements 2026-07-28`：77 场景，SUCCESS 180 / FAILURE 51 / INFO 3 / SKIPPED 6。
- 影子 8899：L2 策略执行+服务化 17 PASS / 0 FAIL；受控验收 PASS=61 FAIL=1（唯一失败项 L1.1：影子按 LEMON_CAP_ENFORCE=1 启动，而验收脚本预期默认 cap enforce=false；属测试环境配置不一致，其余 61 项通过，含 D5、D6 10/10、D11 soak 30s）；watchd D5 30s 短窗 0.97%（29 ticks/30s，RSS 3856KB，fds 12）；D6 m1121 10/10、median 4.399s、max 4.482s；v1.24 600.1s 长窗 0.892% 保持有效（watchd 代码/参数未改，stride 64/1600ms）；v1.25 11 分钟长窗采样已启动（发布时未完成，如实标注）。
- 门禁：quick 报告 20261220-123118（SEG4D 128/0、SEG4E SECFAIL 0、SEG5 100/100，通过）；full 报告 20261220-123317（FAIL段: 无，0/5段FAIL，SEG5 700/700 PASS 119.9s）
- 生产 8788：version 1.25.0，pid 6814，md5 `f482f6b89b726d028ec45385ba5faf08`（866992B），源码 md5 `17292bb049e916822a9e7e5e65ebe48e`（562993B），/readyz 1322/417，/l2/enforce observe-only rules 3，/watch kills=0。
- soak：截至 2026-12-20 12:48:03 共 584 条（soak.jsonl），生产 pid 6814、rss 7500KB、fds 5、audit_errors 0、kills 0、audit_degraded false，守护 pid 18544/18548 存活；deadline 1797792840（2026-12-21 02:54 CST）未到点，24h 分段统计待复核

红线不变：不碰 boot/AVB/SELinux/lemonbpf/pinned maps、不杀进程（kills 恒 0）、默认 observe-only。
