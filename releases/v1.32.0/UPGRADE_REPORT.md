# LemonCore v1.32.0 升级报告（2026-12-20）

## 0. 触发与结论
用户发来 Citizen Lab 披露的 WeChat Android 零点击漏洞 BADFRIEND / CVE-2026-51936 视频要求检测小柠檬内核是否受影响。对照结论：手机微信 **8.0.80（修复版+）**；内核源码 **无 sqlite/SQLCipher（0 命中）、无远程好友申请/头像 URL 输入面、无自动下载替换内置组件路径**，不存在同型漏洞链。但按请求做攻击面复查时实测发现 **P0：本地 8788 MCP HTTP 未鉴权即可读 0600 令牌/配置文件**，随即作为 v1.32.0 安全热修完成修复、验证、部署与发布。

## 1. 漏洞复现与根因
- 修复前（生产 8788，无 Authorization）：
  - `POST /`、`POST /mcp` 调 `tools/list` → **200，69 工具**；
  - `tools/call` `file_cat` 读 admin token 文件 → **200、isError=False、len=123、`leak_token=True`**；读 client tokens 文件 → 200、len=114、`leak_token=True`；读 `l2_exec.conf`/`sandbox.conf` → 200、len=200/207；
  - 本机任意有 INTERNET 权限的 App 可访问 127.0.0.1:8788；匿名请求被当 client/readonly 走只读白名单；拿到 admin token 后可调管理面/管理工具 → 完整 root RCE。
- 根因：`g_l1_role` 默认 0（client），`l1_set_request_sources()` 无 Bearer 时仅清空 client/session/token_fp 而不改默认 role；`jsonrpc_handle()` 的 `if(g_l1_auth_required && g_l1_role<0)` 未触发；`tools/call` 随后按 `l1_client_tool_allowed`（441 个只读白名单）放行。
- 修复后同请求：`/` 与 `/mcp` 的 `tools/list`/`file_cat` 均 **HTTP 401 + error.code -32005 `unauthorized: bearer token required`、tools=0、len=0、leak_token=False**。

## 2. 实现
1. **默认拒绝认证**：`g_l1_role=-1`；`l1_load_credentials`/`l1_set_request_sources` 重置 -1；新增 `g_l1_allow_anon_ro`（默认 0，仅 env `LEMON_ALLOW_ANON_RO=1/true/on` 显式开启）。`jsonrpc_handle` 最前部对 `g_l1_role<0` 计数 `anon_calls` 并默认拒绝（审计 `anonymous_denied` 或 `invalid_or_revoked_token`，HTTP 401，`anon_denied++`、`auth_denied++`）。匿名 opt-in 仅允许 `initialize/ping/server/discover/notifications/initialized`、受限 `tools/list`（`tools:[]` + `_meta.restricted=true/reason=anonymous_readonly/tool_count`）、以及合成 `tools/call health|version`（不执行插件）；其它 `tools/call` 仍 401。
2. **敏感路径防线**：`l1_args_sensitive` 对参数 JSON 归一化（反斜杠转义、`\u002f`、`%2f`、大小写）并匹配凭据/配置/审计标记（`.l1_admin_token`、`.l1_client_tokens`、`.l1_*`、token_revoked/token_ttl.conf、l2_exec.conf、sandbox.conf、LemonCore.c、`/data/adb`、lemon_core、`/data/lemonbrain`/lemonbrain、watch_audit/l1_audit/audit.jsonl、quota_rules.conf、l2_state/l1_state 等）；`l1_args_confirm` 支持 `confirm`/`confirmed` 的 true/1/yes 或字符串；`l1_sensitive_path_gate` 对 role==2 要求 confirm 并审计 `admin_confirmed`（未确认 `[confirm required] ...`，审计 `admin_confirm_required`），对 role<2 拒绝 `[denied] sensitive path access denied for non-admin role`、`sensitive_path_denied++`、`auth_role_denied++`、审计 `sensitive_path_denied`；接入 `tools/call` 与 `kernel/batch` 每个子调用。参数中不含明文凭据写入审计。
3. **入口与角色边界**：所有 `kernel/*` 纳入 `l1_method_needs_admin`（去掉 `l1_admin_auth_enabled() &&` 前置，无 admin 配置时也 fail-closed；role<1 拒；role1 仅 `l1_ro_action_allowed`）；保护型 GET 统一 `l1_auth_role_of(...) == 2`（`/capabilities /namespaces /audit /atcb /l1 /quota /tokens` 并新增 `/l2` `/sandbox`）；`/watch` 在 `g_l1_role!=2` 时仅允许 action=status（其它 action 403），`audit.path` 与 `maps[].sample` 输出 `[redacted]`；`/metrics` 新增计数器 `anon_calls/anon_denied/sensitive_path_denied/anon_ro_allowed`，`/tokens` counters 同步。
4. **Origin/CSRF 与 token 生命周期**：保留非回环/`null` Origin 的 403（POST/OPTIONS 均在 origin check 之后），回环允许；token 每请求重读，吊销/无效/匿名同走 401；client/readonly 写/执行类仍被白名单或 L2 拒绝。
5. **门禁适配**：v1.32 默认拒绝匿名 `tools/list` 后，设备门禁 `SEG1/3/4/5` 的匿名调用会 401；因此对 `/data/lemonbrain/bin` 7 个脚本（均备份 `.bak_v132`）运行时添加 `Authorization` 头读取本机 0600 client token（保持原 client 角色语义、不打印/不写日志），`fuzz_args.py` curl 同样加头。服务端不放宽匿名策略。

## 对 BadUSB / U 盘木马（USB 投毒）的对照检查
- **系统侧初查**：`adb_enabled=0`、`adb_wifi_enabled=0`、`development_settings=0`、`sys.usb.config=mtp`；未开放 ADB/无线调试/USB 调试；USB 默认仅 MTP。
- **内核源码对照**：`usb`、`otg`、`vold`、`media_rw`、`/mnt`、`inotify`、`hotplug`、`dlopen`、`autorun` 全为 0 命中；无 USB 插入自动运行/热插拔脚本/动态加载逻辑。`/sdcard` 仅 1 处，位于 ATCB `write_file` 的敏感写入判定（仅作路径敏感性标记，不涉及加载/执行）。
- **插件加载面**：插件仅在启动/`kernel reload` 时从内部目录（默认 `/data/adb/lemon_kernel/plugins` 与 `/data/adb/modules/LemonMCPRoot/lemon/tools`，root 0600/受保护）读取，不从 `/sdcard` 或 USB 挂载加载/执行；无 U 盘可投毒目录到内核的可达链路。
- **结论**：未发现与 BadUSB/U 盘木马同型的自动执行/加载面。开放注：任何需要先拿到 root 或能调用管理工具的攻击者已越过 U 盘投毒前置条件；本轮修复的 localhost 未鉴权面（8788）与待办的本地桥接服务是更现实的本地暴露面。

## 本机 127.0.0.1 其它端口归属复查（只读探测，避免扩大范围）
| 端口 | 归属/进程 | 无鉴权表现 | 是否属小柠檬内核生态/风险 | 处理 |
|---|---|---|---|---|
| 8788 | `lemoncore` 核心（本次修复目标） | 修复前 tools/list 200 + `file_cat` 读 token 200；修复后统一 401 -32005 | 内核核心 / 已修复 | v1.32.0 修复并验收 |
| 8790 | 未监听（探针根路径 404；`ss` 无监听项） | 404，无敏感能力 | 上游/卫星槽位，当前未暴露 | 不改动 |
| 8791 | `slim_proxy_v190.py` 本机口（pid 27320） | `/mcp` tools/list **200**，工具列表含 `sh`（root 描述）；源码 `_auth_scope` 对 8791 恒 root，上游注入 token | **内核生态 / P0 风险（仅本机口，但本机任意 App 可访问）** | **未在 v1.32.0 改动，明确列为下一热修 P0 待办**（强制 Bearer + 梳理本机调用方；不动非内核服务） |
| 8792 | 同一 `slim_proxy_v190.py`（`HandlerPub` 公网口） | `/mcp` 无 token → **401** | 内核生态 / 已强制 token | 无需改动（已鉴权） |
| 8794 | wallpaper_rotate `rotate.py --loop` Web 控制台（pid 19409） | `GET /` 200 HTML | **非内核生态**（壁纸轮换模块） | 按约束不动，仅记录归属 |
| 8795 | `slimproxy/maint_server.py`（pid 26894） | 无 token `/` → 404（恒强制 token） | 内核生态备用维护通道 / 已强制 token | 无需改动（已鉴权） |
| 8796 | `mcp_gate_8787.py`（pid 27567） | 无 token `/mcp`、`/rest/health` → 401 | 内核生态入口闸 / 已强制 token | 无需改动（已鉴权） |
| 8798 | `slimproxy/rest_bridge_8798.py`（pid 27575） | 无鉴权 `/rest/health` 200、`/rest/tools` **200（28 门面工具，含 `sh`）**；源码 `_handle` 未做任何鉴权且自动注入 root token，`/rest/call` 可无鉴权调用工具 | **内核生态 / P0 风险（仅本机口）** | **未在 v1.32.0 改动，明确列为下一热修 P0 待办**（强制 Bearer 且 8796 `/rest` 透传真实 token；不动非内核服务） |
- 说明：仅对 8791/8798 做了只读枚举探测（未调用 `sh`/工具执行/写入）；风险结论基于源码复核。8794 属壁纸模块，按「不扩大范围、不动非内核服务」未改。8791/8798 与 8788 同属本机回环信任边界，建议下一轮按同一 Bearer 原则统一硬化，并检查本机调用方兼容性。

## 3. 验证结果
| 项目 | 结果 |
|---|---|
| 本机 x86 单测 | `test_v132_local.py` PASS=72 FAIL=0；ASAN+UBSAN PASS=72 FAIL=0、sanitizer 报告 0；fuzz 334 用例 bad=0 alive=True SANITIZER_REPORTS=0；v1.31 回归 22/22（除版本断言） |
| 影子 8899 负例 | `shadow_security_test_v132.py` PASS=55 FAIL=0；三档角色×6 读工具×8 敏感路径=144 用例；编码/穿越变体拒；tx_exec/file_write_text 匿名/client/readonly 拒；admin confirm 通过；审计链 31/31 valid；无明文 secret；测后 NO_8899 |
| 真机验收 8788 | `device_accept_v132.py` PASS=60 FAIL=0；修复前无 token 200/leak=True → 修复后 401/-32005/leak=False；生产 2 角色×6 工具×8 路径=96 用例全过；anon_calls 23→46、anon_denied 23→46、sensitive_path_denied 48→96；readyz 1322/417；audit valid |
| 生产 L2 端到端 | `probe_l2_prod_v132.py` PASS=9 FAIL=0；hits=4 applied=4 denied=4 quarantined=1 unquarantined=1 kills=0；审计链 10590/10590 valid broken_at=0 |
| 门禁 quick | 0/5 FAIL 全绿（报告 `20261220-202602-内核门禁.txt`；SEG1 21/21；SEG2 790/0+1032+100；SEG3 130+6+35+21；SEG4 1316 在位/12 真调/0 FAIL、issues 0、30/0、179/0、SECFAIL 0；SEG5 100/100+存活；logs ~16.8MB<20MB） |
| 门禁 full | **0/5 FAIL 全绿**（SEG1 21/21；SEG2 防空转 790/0 + 固定 1032/1032 + 变体 1000/1000；SEG3 130/130 + 6/6 + 35/35 + 21/21；SEG4 插件 1316 在位/0 FAIL + 真调 12；SEG4B issues 0；SEG4C 30/0；SEG4D 179/0；SEG4E SECFAIL 0；SEG5 700/700 127.2s 收尾存活；RC=0）（报告 `20261220-202731-内核门禁.txt`） |
| 部署 | `DEPLOY_OK`；备份 `pre_v132f` 全；supervisor relaunched；protect_self=Y；源码/二进制 md5 一致；生产 1.32.0；readyz 1322/417 ready=true；旧 v1.31.0 可回滚 |

## 4. 构建与边界
- 源码 `LemonCore_v132.c` md5 `84eec59969c722ad02b6ede2857e4bff`（626211 B）；aarch64 二进制 `lemoncore_v132` md5 `8d3fce0c065b32751322a0f2289f1062`（470616 B，build `Dec 20 2026 20:19:21`，NDK r28c aarch64-linux-android28-clang `-O2`，ELF 64-bit LSB pie）。
- 不夸大：admin 确认是 `confirm=true` 单步显式确认（不是独立双人审批）；敏感路径为参数归一化匹配防御（不是 MAC/沙箱）；匿名 opt-in 默认关闭；L3 内核态强制 NO-GO 不变；L3 未做；24h soak 未到点不宣称完成。
- 红线不变：不碰 boot/AVB/dm-verity/SELinux/lemonbpf loader/内核模块/pinned maps；kills 恒 0；纯 C 单文件；发布脱敏（无 token/内部隧道/手机号）。
