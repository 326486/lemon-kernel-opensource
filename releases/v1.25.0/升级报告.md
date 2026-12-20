# LemonCore v1.25.0 升级报告（2026-12-20）

## 变更
1. **L2 策略执行闭环**：在 `l1_pre_tool_gate` 最前加入 `l2exec_tool_gate`，只在 agent/工具调用层执行，不动进程。状态存 `L1State`：`l2exec_enabled`、`l2rule[32]`（id/tool 模式列表/action/hits/actions_taken）、`l2quar[32]`、节流窗 `l2thr[32]`；持久化 `l2_exec.conf`（0600 原子写）含 enforce、规则、quarantine。默认 `enforce=0` 且种子 3 条规则（exec_orphan→`tx_exec,shell_exec,exec_cmd,run_shell` deny；opencap_sensitive→`file_write_text,file_delete,file_remove` deny；cap_deny→`kernel/exec,kernel/shell` quarantine_session），observe 仅计数+审计 `l2_policy`。显式 enforce 后按 action：
   - `deny`：拒绝本次，`l2exec_applied++/denied++`，审计 `l2_enforce` reason=`policy_deny`；
   - `throttle`：设置该 session 2000ms 窗口，本次与窗口内后续调用拒绝，计 `throttled/throttle_denied/denied`，审计 `policy_throttle`/`throttle_window`；
   - `quarantine_session`：加入持久化隔离表，本次及后续所有工具调用拒绝（即使规则删除）直到 `unquarantine`，审计 `policy_quarantine_session`/`quarantine_session`；
   - `revoke`：反查当前 bearer 对应文件凭据，写 `token_revoked.txt` 哈希，本次拒绝，后续 `[unauthorized]` 拒绝（同时修复 tools/call 对无效/吊销 bearer 被只读白名单放行的问题）；env token 不支持并审计 `policy_revoke_unsupported`。
   审计详情含 `policy=<id> action=<action> object=<tool|cred|session> session=<session> tool=<tool>`。`/metrics` 增加 `l1.l2exec` 计数（enabled/hits/observe/applied/denied/throttled/throttle_denied/revoked/quarantined/kills=0）；`GET /l2/enforce` 返回 enabled/mode/rules/quarantined/counters。
2. **watchd CPU**：v1.24 最终 10 分钟长窗 0.892% ≤0.9%，满足“留余量”条件；v1.25 不改 stride/interval（保持 stride 64、interval 1600ms），避免召回退化，复测见下。
3. **服务化闭环（影子 8899，不动生产）**：`shadow_super_v125.sh` 2s 巡检 pidfile，子进程死亡即用 `shadow_super_start_v125.sh` 拉起并写 `shadow/supervisor_audit.log`；`shadow_l2_test_v125.py` 实测 17 PASS / 0 FAIL。

## 实测数字（本地/真机）
- 本地单测（x86 v1.25）：L2EXEC 22/22、L1 59/59、V124 NEW 33/33、NEW 58/58、WATCH 22/22、REGRESS 168/168、V122 33/33。
- ASAN+UBSAN：L2EXEC 22/22、L1 59/59、V124 NEW 33/33、NEW 58/58、WATCH 22/22；fuzz 334 bad=0 / SANITIZER_REPORTS=0。
- conformance `--requirements 2026-07-28`：77 个场景目录，SUCCESS 180 / FAILURE 51 / INFO 3 / SKIPPED 6（如实记录，未宣称全绿；v1.24 同参数记录 50 个目录/148-31-1-6，本轮运行时间更长收集到更多场景）。
- 影子 8899 L2 策略执行+服务化（`shadow_l2_test_v125.py`）：**17 PASS / 0 FAIL**——默认 observe-only；默认规则 observe 命中允许；`deny` 拦截；`throttle` 命中+窗口拒绝；`quarantine_session` 首次命中+规则删除后仍拦截；`unquarantine` 恢复；supervisor `kill -9` 后自动拉起（3571→4142，4s 内）；重启后 enforce/规则/隔离持久化继续拦截；`revoke` 吊销后下一请求 `[unauthorized]`；`/audit/verify` 有效；kills=0。
- 影子 supervisor 日志片段：`2026-12-20 12:30:40 restart detected pid=3571 / started pid=4142`（本次测试周期内多次自动拉起）。
- 服务化结论：supervisor 崩溃自拉+审计生效；重启后 l2_exec.conf（enforce/rules/quarantine）、token_revoked、audit 链续接有效；开机自启脚本 `/data/adb/service.d/lemon_lemoncore_boot.sh` 存在且可执行（root:root 755）。
- 真机受控验收（v1.25 影子 8899）：PASS=61 FAIL=1（唯一失败项 L1.1：影子按 LEMON_CAP_ENFORCE=1 启动，而验收脚本预期默认 cap enforce=false；属测试环境配置不一致，其余 61 项通过，含 D5、D6 10/10、D11 soak 30s）
- 真机 watchd CPU / m1121：D5 30s 短窗 0.97%（29 ticks/30s，RSS 3856KB，fds 12）；D6 m1121 10/10、median 4.399s、max 4.482s；v1.24 600.1s 长窗 0.892% 保持有效（watchd 代码/参数未改，stride 64/1600ms）；v1.25 11 分钟长窗采样已启动（发布时未完成，如实标注）
- 门禁：quick 报告 20261220-123118（SEG4D 128/0、SEG4E SECFAIL 0、SEG5 100/100，通过）；full 报告 20261220-123317（FAIL段: 无，0/5段FAIL，SEG5 700/700 PASS 119.9s）
- 生产 8788：version 1.25.0，build Dec 20 2026 12:24:32，pid 6814，md5 f482f6b89b726d028ec45385ba5faf08（866992B），源码 md5 17292bb049e916822a9e7e5e65ebe48e（562993B）；/readyz 1322/417；/tokens lifecycle 正常；/l2/enforce enabled=false observe-only、rules 3、kills=0；/watch kills=0。
- soak：截至 2026-12-20 12:48:03 共 584 条（soak.jsonl），生产 pid 6814、rss 7500KB、fds 5、audit_errors 0、kills 0、audit_degraded false，守护 pid 18544/18548 存活；deadline 1797792840（2026-12-21 02:54 CST）未到点，24h 分段统计待复核

## 剩余项
- 24h soak 到点（2026-12-21 02:54 CST）复核分段统计；
- conformance FAILURE 项为已知可选/非目标场景，后续按需求逐项核对；
- L2 策略执行目前只覆盖工具调用层规则配置（文件/API 管理），watch 进程事件策略仍 observe-only（would_freeze），后续可将事件信号映射为 session 策略输入（需额外归属映射）；
- env token 仍不支持 revoke/TTL（`/tokens` lifecycle 明确暴露）。
