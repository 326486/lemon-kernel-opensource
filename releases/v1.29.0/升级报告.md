# LemonCore v1.29.0 升级报告（2026-12-20）

## 版本定位
「全面检测 bug」纯缺陷修复轮（不新增功能）。以 v1.28.0 全源码为基线，覆盖编译告警、clang 静态分析、人工代码复核与 x86 畸形请求冒烟。

## 1. 检测
- 编译告警：`clang -Wall -Wextra -Wshadow -Wformat=2` 共 17 条（format-nonliteral 1、注释嵌套 1、&& 优先级 1、未用赋值 4、未用参数 1、shadow 3、未用函数 4 等），逐条定性。
- 静态分析：`clang --analyze` 28 条诊断 → getenv 二次读取可空 11 处、`sb_put` 参数 rv 恒非空 2 处（误报）、`out->p` 理论 OOM 空指针 1 处，其余 dead store。
- 人工复核：v1.27→v1.28 diff（约 850 行）、认证/角色、L2 执行、沙箱、配额持久化、HTTP/JSON 解析、原子写。
- 畸形请求：本机 x86 130+ 条（随机字节、超长 header/URL、非法 CL、chunked、非法 JSON-RPC 等），进程存活、无崩溃。

## 2. 修复
- **P1 沙箱 standard 档 nproc 不一致**：`sbx_fill_mode(1)` 已为 `nproc=0`，但 `sbx_apply_mode_defaults(1)`（`LEMON_SBX_MODE` 环境变量）与 `kernel/sandbox set mode=standard` 仍写 `nproc=64`；root 已有 700+ 进程，`RLIMIT_NPROC=64` 会让所有 run_shell fork 失败。三处统一为 `nproc=0`。
- **P2 `LEMON_SBX_*` 环境变量解析**：13 处 `getenv` 二次调用改为单次读取，`atoi` 结果加 `>=0` 钳制。
- **P3 `w_l2_sensitive_path`**：`/proc/`+`mem` 组合加括号，语义不变。
- **P3 `l1_pre_tool_gate`**：删除未使用 `ns_deny` 死赋值 3 处。
- **P3 `kernel/execd`**：纳入 `l1_method_needs_admin`，只读/客户端 token 不再可读 execd 状态。
- **P3 注释**：首行注释嵌套 `/*` 修正。

## 3. 验证
| 项目 | 结果 |
|---|---|
| 本机 x86 冒烟 | env standard 与 `kernel/sandbox set standard` 均 `nproc=0`；130+ 畸形请求后 `/healthz` 200 |
| 影子 8899 | `shadow_role_l2_test_v129.py` PASS=35 FAIL=0；审计链 23/23 valid；rollback 通过；测试后无 8899 监听 |
| 真机验收 | `device_accept_v129.py` PASS=10 FAIL=0；m1121 10/10 median 2.958s max 3.001s；watchd observe 1600ms kills=0；7 pinned maps；readyz 1322/417 |
| 门禁 quick | 0/5 FAIL 全绿（报告 20261220-181703；SEG2 1032/1032；SEG3 自测 130/130 + stress 6/6 + invariant 35/35 + e2e 21/21；SEG4 1316 在位 0 FAIL；SEG4C 30/30；SEG4D 128/128；SEG4E SECFAIL 0；SEG5 100/100；收尾存活） |
| 部署 | `DEPLOY_OK`；备份 `lemoncore.bak.261220_pre_v129f` 等；supervisor 自动拉起；`protect_self=Y`；版本 1.29.0；`/readyz` ready=true |

## 4. 构建与未决
- 源码 `LemonCore_v129.c` md5 `76a3ac5c2bb944283b7a52872fa152aa`（604769 B，0600）；aarch64 静态二进制 md5 `cbd59f993b55bff54597aaee2952b41d`（888896 B，build `Dec 20 2026 18:14:01`，NDK r28c `-O2 -static -s`）。
- 遗留（v1.30 候选）：`sb_init()` malloc 失败理论空指针；`l2exec_quar_add()` 表满静默失败；`lc_safe_save` fallback 路径并发复核；沙箱总内存记账仍缺。
- 24h soak deadline `1797792840` 未到点，不宣称完成。红线不变：不碰 boot/AVB/dm-verity/SELinux/lemonbpf loader/内核模块/pinned maps；kills=0；纯 C 单文件。
