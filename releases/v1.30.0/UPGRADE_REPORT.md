# LemonCore v1.30.0 升级报告（2026-12-20）

## 版本定位
遗留缺陷清零 + 生产 L2 端到端实战验证轮：把 v1.29 理论项做成代码与实测数据，并首次在生产 8788 上跑通 L2 策略真实命中。

## 1. 修复
- **P2 L2 会话表并发竞态**：`l2quar[]`/`l2thr[]` 是 fork 后共享 mmap 状态，v1.29 及以前 `quar_n++`、memmove、`thr_until[]` 全无锁，多连接并发可丢条目/覆盖。新增 `l2sess_lock()/unlock()`（复用 `ns_lock` 自旋锁）保护 find/add/del/thr_find/thr_set 全部读写。
- **P2 quarantine 表满不再静默 fail-open**：原 `l2exec_quar_add` 表满返回 -1、无任何记录，审计却写 `policy_quarantine_session`，后续请求放行。现改为淘汰最旧会话（下标 0 前移，保持 32 条），追加新会话，并写审计 `quarantine_evicted_oldest`；add 异常另记 `quarantine_table_error`。
- **P3 SB 动态缓冲 OOM 守卫**：`sb_init` malloc 失败直接 `p[0]=0` 空指针崩溃；`sb_grow` 在 cap=0 时 `cap*=2` 死循环、size_t 溢出无检查。统一改为 fail-stop（写 stderr 并 `_exit(70)`）+ 溢出检查 + cap 下限 8192。
- **复核不改**：`lc_safe_save` fallback 路径全程持有 `lfd=lc_lock_open(p,LOCK_EX)` 独占锁，与读者同一把锁文件，确认无并发窗口，从遗留单删除。

## 2. 验证
| 项目 | 结果 |
|---|---|
| 本机 x86 单测 | 33 会话触发 cap_deny → 隔离表 32 条，最旧 s0 淘汰、s32 在表，`quarantine_evicted_oldest` 审计 1 条，unquarantine 后 31 条；hits=33 applied=33 denied=33 quarantined=33；130+ 畸形请求后 `/healthz` 200，进程存活 |
| 影子 8899 | `shadow_role_l2_test_v130.py` PASS=35 FAIL=0；测试后无 8899 监听 |
| 真机验收 | `device_accept_v130.py` PASS=10 FAIL=0；m1121 10/10 median 2.960s max 2.988s；watchd observe 1600ms kills=0；7 pinned maps；readyz 1322/417 |
| 生产 L2 端到端 | `probe_l2_prod_v130.py` PASS=9 FAIL=0；触发 cap_deny action=quarantine_session（-32003）；同会话再调 get_status_ro 被 quarantine_session active 拦截；管理面 kernel/l2 status 见该会话在表；unquarantine 后同会话调用恢复（unknown tool 而非隔离拒绝）；counters hits=2 observe=0 applied=2 denied=2 quarantined=1 unquarantined=1 kills=0；审计链 8389/8389 verified broken_at=0 |
| 生产累计 | hits=4 applied=4 denied=4 quarantined=1 unquarantined=1 kills=0；隔离表空 |
| 门禁 quick | 最终复跑 0/5 FAIL 全绿（报告 20261220-183243；SEG1 21/21、SEG2 1032/1032、SEG3 自测 130/130 + stress 6/6 + invariant 35/35 + e2e 21/21、SEG4 1316 在位 0 FAIL、SEG4D 128/128、SEG4E SECFAIL 0、SEG5 100/100，收尾存活）；首次 20261220-182719 因 logs 23.4MB 触发 1 项未达标，归档旧日志/临时 toolout（未删审计链）后复跑全绿 |
| 部署 | `DEPLOY_OK`；备份 `lemoncore.bak.261220_pre_v130f` 等；supervisor 自动拉起；`protect_self=Y`；版本 1.30.0；`/readyz` ready=true；旧版本 1.29.0 可回滚 |

## 3. 构建与遗留
- 源码 `LemonCore_v130.c` md5 `4dbc39c543dea83b77998238399bd7a3`（606631 B，0600）；aarch64 静态二进制 md5 `6959cb1771e07eb6309aee2e1982fe90`（932736 B，build `Dec 20 2026 18:22:44`，NDK r28c `-O2 -static -s`）。
- 遗留（v1.31 候选）：沙箱总内存记账（smaps_rollup / 子进程树 RSS 看门狗）仍缺；无内核态强制（L3 NO-GO 不变）；`lc_safe_save` 已复核关闭。
- 24h soak deadline `1797792840`（2026-12-21 02:54 CST）未到点，不宣称完成。红线不变：不碰 boot/AVB/dm-verity/SELinux/lemonbpf loader/内核模块/pinned maps；kills=0；纯 C 单文件。
