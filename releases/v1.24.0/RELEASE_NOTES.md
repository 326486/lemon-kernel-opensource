## v1.24.0
- token 生命周期补全：文件凭据显式 `created_ms/expires_ms/ttl_ms` 与 `token_ttl.conf` 0600 持久化；过期即时 401、计 `auth_expired_denied` 与审计 `token_expired`；`kernel/token action=set_ttl|rotate_admin`（管理员轮换即时生效、旧 token 立即 401、新 token 立即 200）；`env` token 不覆盖 revoke/TTL，`/tokens` 与 `/metrics` 显式暴露 `lifecycle` 模式字段。
- client/readonly 全量只读方法白名单：默认拒绝，仅放行工具分级判定为 readonly 的 441/1322 个工具；拒绝计 `auth_client_tool_denied` 并写审计；真机负例 `tx_exec`、`file_write_text` 均拒绝。
- watchd CPU 再收敛：稳态 stride 20→64（内核/用户均 1/64，新进程 young/已 flagged 每 tick），默认间隔 1500→1600ms，长窗实测见报告（目标 ≤0.9% 单核）；m1121 10/10 召回、时延保持。
- soak 稳健性：新增 `soak_v124.py` 空读保护（health 错误/pid<=0 跳过不写）+ `soak_guard_v124.sh` 固定 deadline 自动重启守护；采集继续追加原 `soak.jsonl`。
- 测试：V124 33/33、L1 59/59、NEW 58/58、WATCH 22/22、REGRESS 168/168、V122 33/33；ASAN+UBSAN 同套通过；fuzz 334 bad=0；conformance 37/37 计分场景通过。
- 已知边界：24h soak 未到点如实标注；env token 不纳入 revoke/TTL；L2 仍 observe-only。
