## v1.23.0
- 修复 ATCB recon_mismatch 将合法 PID 复用误计的问题（分离 atcb_pid_reuse），线上长窗 recon_mismatch=0，新增回归用例；orphan≈383 为 ATCB 观测口径非泄漏。
- watchd 自适应扫描 stride（内核 1/32、稳态用户 1/20），生产 CPU 0.95% 单核（40.01s/38 ticks），scan_ms 23.5→12.1ms，RSS≈5.7MB；m1121 10/10，中位 4.136s，L2 处理量持续，kills=0。
- L2 policy / quota rules / token revoke 表持久化（0600 原子写）；set_policy 与 revoke 即时生效并审计；readonly 不能 revoke。
- 测试：V123 17/17、L1 59、NEW 58、WATCH 22、REGRESS 168、V122 33；ASAN+UBSAN 同套通过；fuzz 334 bad=0；conformance 37/37；readyz 1322+417；audit 2390/2390。
- 已知边界：token TTL 显式字段、客户端全量只读白名单未扩展；24h soak 未到点。
