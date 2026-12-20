# LemonCore v1.24.0 升级报告（2026-12-20）

## 1. 新增与修复
1. **token 生命周期补全**：
   - 文件凭据新增显式元数据 `created_ms/expires_ms/ttl_ms`，由 `token_ttl.conf`（0600 原子写）持久化；凭据文件行内也支持 `|c=<ms>|e=<ms>|ttl=<ms>` 解析。
   - `kernel/token action=set_ttl`（`name` + `ttl_ms` 或 `expires_ms`）即时设置；过期后在 `l1_auth_role_of` 即时返回 401，计 `auth_expired_denied`，写审计 `token_expired`（detail 含 `name/expires_ms`）。
   - `kernel/token action=rotate_admin`：读 `/dev/urandom` 32B 生成 64 hex 新管理员令牌，0600 原子写回 `.l1_admin_token`；旧 token 立即 401，新 token 立即 200；审计只记录 old/new 指纹前 16 位，不含明文；若 admin 来源为 env 则拒绝（`-32005`）。
   - **env token 作用域**：`revoke/unrevoke` 仅覆盖文件凭据（不含 env/admin），TTL 覆盖文件凭据 + 管理员文件令牌；env token 不支持 revoke/TTL。`/tokens` 与 `/metrics` 显式暴露 `lifecycle:{file_ttl:true,file_created_expires:true,admin_rotate:true,revoke_scope:"file_creds",ttl_scope:"file_creds+admin",env_revoke:false,env_ttl:false}`。
2. **client/readonly 全量只读方法白名单**：`tools/call` 在鉴权启用且角色为 client/readonly 时，先查 `l1_client_tool_allowed(name)`——仅当工具分级为 `LK_CAP_RO` 才放行：分级优先采用插件 `annotations.readOnlyHint=true`（须通过硬危险动词/危险命令串保守校验），否则回退原有名称/分类/描述分级；漏判/未知/写工具一律拒绝。真机 1322 工具中只读白名单 **441** 个；拒绝时 `auth_client_tool_denied++`、`auth_role_denied++`，审计 `client_tool_not_in_readonly_whitelist`，返回 `isError=true`。真机负例 2 个：`tx_exec`、`file_write_text` 均拒绝，/tokens 计数 `auth_client_tool_denied=2`；本地另 1 个负例 `t_echo` 拒绝。
3. **watchd CPU 再收敛**：稳态 stride 64（原 20/32；新进程 young 与已 flagged 每 tick 采样保召回）。生产 8788 长窗 600.1s 连续采样 10 个 60s 区间（11:35:57–11:45:58 CST）：watch 线程 535 ticks / 600.1s = **0.892% 单核**（逐区间均值 0.892%，最大单区间 1.033%，末段 0.816%），RSS 3780–5444KB、fds 12、watch samples +372、scan_ms_avg≈14.5ms；v1.23 基线 0.95%（40s）。影子 8899 30s D5 0.83%（25 ticks，RSS 3856KB，fds 12），m1121 10/10（最大 4.479s）。
4. **soak 稳健性**：新增 `soak_v124.py`（health `_err` 或 pid<=0 时空读保护，跳过记录并 sleep 重试，不再写脏行）与 `soak_guard_v124.sh`（固定 deadline、子进程退出后 sleep 5 自动重启、不忙等）；替换原 pid 3792，guard pid 18544 运行，继续追加 `/data/小柠檬资源/_tmp_lc/soak_v121/soak.jsonl`；24h 到点约 2026-12-21 02:54 CST，未到点。
5. **部署**：`deploy_v1240.sh` 修正 health 期望版本为 1.24.0（修复 v1.23 脚本遗留的 1.22.0 判定导致假回滚日志）；双备份旧 v1.23 字节到 `lemoncore.bak.261230_pre_v124`、`backup_bin_history/261230_pre_v124/lemoncore.bak`、`LemonCore.c.bak_261230_pre_v124`；线上 `/version` 1.24.0 build Dec 20 2026 11:09:04，pid 28343，readyz local 1322/upstream 417。
6. **红线**：不触碰 boot/AVB/dm-verity/SELinux/lemonbpf loader/pinned maps；observe-only 不自动杀进程（kills=0）；纯 C 单文件。

## 2. 验证
- 本地单测：V124 NEW 33/33（新增 TTL/rotate/白名单 WL1/WL2、TTL0–TTL8、RA1–RA4）、L1 59/59、NEW 58/58、WATCH 22/22、REGRESS 168/168（--no-old）、V122 33/33。
- ASAN+UBSAN：同套全部 PASS，零 sanitizer 报告；fuzz 334 bad=0、SANITIZER_REPORTS=0。
- conformance：148 SUCCESS / 31 FAILURE / 1 INFO / 6 SKIPPED（`results_v124_profile`，37/37 计分场景同前）。
- 真机影子 8899：影子 8899 受控验收 62 PASS / 0 FAIL；D5 30s CPU 0.83%（25 ticks，RSS 3856KB，fds 12）；m1121 10/10，时延 [4.317,4.467,4.408,4.394,4.479,4.373,4.476,4.400,4.434,4.413]s，中位 4.4105s，最大 4.479s。
- 生产 8788：生产长窗 600.1s/10 区间：0.892% 单核（max 1.033%，末段 0.816%），ticks 535，RSS 3780–5444KB，fds 12，watch samples +372；pid 28029，build Dec 20 2026 12:14:51，md5 619c649bbe7c08f97aba05e1734ba686，源码 md5 f844bd33abdd1d07529f2c6cc3df2af2，/readyz 1322/417；white list 441；/tokens lifecycle 字段正常；/watch kills=0、would_actions=0、scan_ms_last≈13–14ms、scan_ms_avg≈11.6ms。
- soak：soak 守护 pid 18544/子 18548 存活；截至 12:11 共 552 条（版本切换含 1.20–1.24），24h 到点 deadline=2026-12-21 02:54 CST，尚未到点，空读保护/守护持续生效，audit_errors=0、kills=0（未到点如实标注）。
- 门禁 quick/full、Release 打包、curl 复核与交接文档见交接记录。
