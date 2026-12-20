# LemonCore v1.29.0

LemonCore 是运行在 Android 上的单文件 C 内核观测/受控执行服务（8788）。v1.29.0 是 **「全面检测 bug」纯缺陷修复轮（不新增功能）**：对 v1.28.0 全源码做编译告警、路径敏感静态分析与重点模块人工复核，定位并修复 1 个 P1 配置不一致缺陷 + 1 组 P2 健壮性缺陷，完成构建、影子、真机验收与生产部署。

附件：`LemonCore_v129.c`（md5 `76a3ac5c2bb944283b7a52872fa152aa`，604769 B）、`lemoncore_v129_aarch64`/`lemoncore_v129_prod`（同一生产字节，md5 `cbd59f993b55bff54597aaee2952b41d`，888896 B，build `Dec 20 2026 18:14:01`）、`lemon_full_v261220_public_v129.zip`、`MD5SUMS.txt`、本说明、`RELEASE_NOTES.md`、`UPGRADE_REPORT.md`。

核心结果与边界：
- **检测手段**：`clang -Wall -Wextra -Wshadow -Wformat=2` 17 条告警逐条定性；`clang --analyze` 28 条诊断归为 3 类；人工复核 v1.27→v1.28 diff（约 850 行）、认证/角色、L2 执行、沙箱、配额持久化、HTTP/JSON 解析、原子写；本机 x86 畸形请求冒烟 130+ 条（随机字节、超长 header/URL、非法 CL、chunked、非法 JSON-RPC 等）后进程存活、无崩溃。
- **P1 修复**：沙箱 standard 档 `nproc` 不一致——`sbx_fill_mode(1)` 已为 `nproc=0`，但 `sbx_apply_mode_defaults(1)`（`LEMON_SBX_MODE` 环境变量）与 `kernel/sandbox set mode=standard` 仍写 `nproc=64`；root 已有 700+ 进程，`RLIMIT_NPROC=64` 会让所有 run_shell fork 失败。三处已统一为 `nproc=0`。
- **P2 修复**：`LEMON_SBX_*` 环境变量解析 13 处 `getenv` 二次调用改为单次读取，`atoi` 结果加 `>=0` 钳制（防负值转为超大 rlim_t）。
- **P3 修复**：`w_l2_sensitive_path` 的 `/proc/`+`mem` 组合加括号（语义不变）；`l1_pre_tool_gate` 删除 3 处未使用 `ns_deny` 死赋值；`kernel/execd` 纳入 `l1_method_needs_admin`（只读/客户端 token 不再可读 execd 状态）；首行注释嵌套修正。
- **影子 8899**：`shadow_role_l2_test_v129.py` **PASS=35 FAIL=0**（standard/strict 沙箱、角色 token、L2 observe/enforce/quarantine、审计链 23/23 verified、rollback）；测试后 8899 无监听。
- **真机验收 `device_accept_v129.py` 10/10 PASS**：版本 1.29.0；`/readyz` 1322/417；m1121 召回 10/10，median **2.958s**，max 3.001s；`/watch` observe interval 1600ms kills=0；7 pinned eBPF maps 只读；审计与 L2 enforce 2 条保守规则正常。
- **本机 x86 冒烟**：env standard 与 `kernel/sandbox set standard` 均实测 `nproc=0`；130+ 畸形请求后 `/healthz` 200。
- **门禁 quick**：**0/5 FAIL，全绿**（报告 `20261220-181703-内核门禁.txt`：SEG1 健康、SEG2 静态 1032/1032、SEG3 自测 130/130 + stress 6/6 + invariant 35/35 + e2e 21/21、SEG4 插件 1316 在位 0 FAIL、SEG4C 30/30、SEG4D 128/128、SEG4E SECFAIL 0、SEG5 100/100，收尾存活）。
- **部署**：备份 `lemoncore.bak.261220_pre_v129f` 等；`DEPLOY_OK`，supervisor 自动拉起，`protect_self=Y` 恢复，源码回写 md5 一致，8788 `/version`=1.29.0、`/readyz` ready=true；旧版本 1.28.0 可回滚。
- **遗留（v1.30 候选）**：`sb_init()` malloc 失败理论空指针；`l2exec_quar_add()` 表满静默失败；`lc_safe_save` fallback 锁并发复核；沙箱总内存记账仍缺。
- **soak**：deadline `1797792840`（2026-12-21 02:54 CST）**未到点**，不宣称 24h 完成；到点后用 `soak_stats.py` 出最终分段统计。
- **红线**：不碰 boot/AVB/dm-verity/SELinux/lemonbpf loader/内核模块/pinned maps；不自动杀进程（kills=0）；纯 C 单文件，无外部依赖；不夸大。
