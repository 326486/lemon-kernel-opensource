# LemonCore v1.32.0

LemonCore 是运行在 Android 上的纯 C 单文件内核观测/受控执行服务（本机 8788）。v1.32.0 是 **P0 安全热修版**：修复本地 MCP HTTP 面「无凭据默认落为 client/readonly 角色」的问题，并加入非 admin 敏感路径统一防线；同时给出对 Citizen Lab 披露的 WeChat Android 零点击漏洞 **BADFRIEND / CVE-2026-51936** 的对照检查，并补充 **BadUSB/U 盘木马** 对照及 127.0.0.1 其它端口只读归属审计（8791/8798 内核生态旁路列为下一热修 P0 待办，本轮未扩大范围修改）。

附件（8 件）：`LemonCore_v132.c`（md5 `84eec59969c722ad02b6ede2857e4bff`，626211 B，0600）、`lemoncore_v132_aarch64` 与 `lemoncore_v132_prod`（同一生产字节，md5 `8d3fce0c065b32751322a0f2289f1062`，470616 B，build `Dec 20 2026 20:19:21`，NDK r28c aarch64-linux-android28-clang -O2）、`lemon_full_v261220_public_v132.zip`、`MD5SUMS.txt`、`README.md`、`RELEASE_NOTES.md`、`UPGRADE_REPORT.md`。

## 安全性修复（P0）
- **漏洞复现（修复前）**：对 `127.0.0.1:8788` 的 `/` 与 `/mcp` 不带任何 `Authorization` 调 `tools/list` 返回 **200 + 69 个工具**；无鉴权 `tools/call` 调 `file_cat` 读凭据文件（admin token / client tokens）返回 **200、isError=false、内容含 token 明文**（`leak_token=True`）；读 `l2_exec.conf`、`sandbox.conf` 同样 200。本机任意有 INTERNET 权限的 App 均可访问 127.0.0.1:8788，无需用户交互；拿到 admin token 后可再调管理面/管理工具形成完整 root RCE 链。
- **根因**：认证解析把无凭据请求的 `g_l1_role` 留为默认 `0`（client），而 `tools/call` 的未认证分支只在 `g_l1_role<0` 时拒绝；因此匿名请求被当作 client/readonly 角色走 441 个工具的只读白名单。
- **修复 1：fail-closed 认证**：角色默认值改为 **-1（匿名/无效）**，仅合法 Bearer token 才赋值。无凭据或无效/吊销 token 的 JSON-RPC 请求一律 **HTTP 401 + JSON-RPC -32005 `unauthorized: bearer token required`**，不执行 `tools/call`，写审计并计数（`anon_calls / anon_denied / auth_denied`）。`tools/list` 默认同样要求认证。
- **修复 2：显式匿名只读模式（opt-in）**：仅当管理员显式设置 `LEMON_ALLOW_ANON_RO=1` 时开启，且只允许 `initialize`/`ping`/`server/discover`/`notifications/initialized`、受限 `tools/list`（`tools:[]` + `_meta.restricted=true` 仅给工具总数）以及合成的 `tools/call health|version`；任意其它 `tools/call`（含 `file_cat`）仍 401。默认关闭。
- **修复 3：非 admin 敏感路径统一防线**：在 `tools/call` 与 `kernel/batch` 执行前统一检查参数（归一化 JSON 转义、`\u002f`、`%2f`、路径穿越变体）；命中凭据/配置/审计路径（admin/client token 文件、token_revoked、token_ttl.conf、l2_exec.conf、sandbox.conf、LemonCore.c、内部 core 目录、审计日志/状态文件等）时：匿名/client/readonly **一律拒绝** `[denied] sensitive path access denied for non-admin role`，并计数 `sensitive_path_denied`、写审计；**admin 也必须显式 `confirm=true`**（否则 `[confirm required] sensitive path access requires admin confirm=true`），确认后写 `sensitive_path/admin_confirmed` 审计。覆盖 `file_cat/file_read/file_head/file_find/text_search_regex/fs_file_grep` 等读/搜/列工具及 `kernel/batch`。
- **修复 4：其它入口复查**：`/` 与 `/mcp` 共用统一匿名拒绝；`resources/read`、`prompts/get`、`tasks/get|update|cancel`、所有 `kernel/*`（`diag/health/upstream/search/watch/tool_info/batch/reload` 等）未认证一律 401；`kernel/*` 管理面要求 admin 通道（只读角色仅保留原 `l1_ro_action_allowed` 名单）；保护型 GET（`/tokens /sandbox /l2/enforce /audit/verify /l1 /capabilities /namespaces /audit /atcb /quota` 等）统一要求 **admin Bearer**（readonly/client 401），并把 `/sandbox`、`/l2` 纳入保护。
- **开放 GET 检查**：`/healthz`、`/metrics`、`/watch` 保持开放但不含明文凭据；`/watch` 对非 admin 仅允许 `action=status`（`processes/events/l2` 等详情返回 403），且 `audit.path`/`maps[].sample` 脱敏为 `[redacted]`；`/metrics` 新增 `anon_calls/anon_denied/sensitive_path_denied/anon_ro_allowed` 计数但无 token/路径敏感内容。
- **CSRF / Origin**：保留 Origin 校验：非回环 `Origin`（含 `null`、外部域）的 POST 与 OPTIONS 预检均 403；任意浏览器跨站页面无法 POST 触发本地服务。CORS 仍返回 `Access-Control-Allow-Origin: *` 但受 Origin 校验拦截；非浏览器本机进程现在也必须持 Bearer token。token 每请求重新装载，吊销/轮换立即生效，role 不再沿用默认值。

## 对 BADFRIEND / CVE-2026-51936 的对照检查
- **视频要点（用户提供）**：恶意好友申请 → 头像 URL 注入 → WeChat 与 SQLCipher 两处 SQL 注入 → 本地库植入下载任务 → 路径穿越 + 哈希校验缺失替换 XWeb → 微信切前台触发 RCE；影响 8.0.77/8.0.79，修复版 8.0.80+。
- **手机微信版本**：实查为 **8.0.80（已修复版）**，不在受影响版本范围。
- **小柠檬内核对照**：源码 `grep` 无 `sqlite`/`sqlcipher`/`SQLite3`（0 命中），无好友申请/头像 URL 远程输入面，无自动下载并替换内置组件（XWeb 等）的路径，亦无 SQLite 本地库下载任务逻辑；不存在与 BADFRIEND 相同的漏洞链。
- **唯一真实暴露面**：本轮攻击面检查发现并修复的 **localhost:8788 未鉴权只读读取凭据/配置**（详见上节）；修复后匿名请求 401 且不泄漏任何 token/配置内容。
- **既有审计结论**：L3 内核态强制 **NO-GO** 不变；无内态强制；红线不变（不碰 boot/AVB/dm-verity/SELinux/lemonbpf loader/内核模块/pinned maps；kills 恒 0）。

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

## 验证摘要（2026-12-20）
- **本机 x86 单测/负例**：`test_v132_local.py` **PASS=72 FAIL=0**；
  ASAN+UBSAN 同套件 **PASS=72 FAIL=0**、sanitizer 报告 0；fuzz **334 用例 bad=0 alive=True SANITIZER_REPORTS=0**；v1.31 旧回归 22/22 通过（仅版本断言按预期更新为 1.32.0）。
- **影子 8899（负例）**：`shadow_security_test_v132.py` **PASS=55 FAIL=0**：匿名 `tools/list` 与 `file_cat` 令牌文件均 **401 -32005**、无明文泄漏；**三档角色（匿名/client/readonly/admin）× 6 读工具 × 8 敏感路径 = 144 用例**全部按预期拒绝/要求确认；编码与路径穿越变体拒绝；`tx_exec/file_write_text` 匿名/client/readonly 全拒；admin `confirm=true` 可控读测试夹具；审计含 `anonymous_denied 
    sensitive_path_denied 
    admin_confirm_required 
    admin_confirmed`、链 31/31 valid、无明文 secret；测后按 pid 清理并确认 **NO_8899**。
- **真机验收 8788**：`device_accept_v132.py` **PASS=60 FAIL=0**：版本 1.32.0；`/readyz` 1322/417；匿名 GET 保护面全 401、admin 200；开源 GET 无 token/secret；`/watch` 非 admin status 脱敏、详情 403、admin 详情正常；生产 **2 角色（client/admin）× 6 读工具 × 8 敏感路径 = 96 用例**全拒/需确认、`leak=False`；admin `confirm=true` 读受控配置成功；`tx_exec`/`file_write_text` client/anon 拒绝；7 个 `kernel/*` client 全拒；Origin/OPTIONS 外部/`null` 全 403；审计链 valid。
- **修复前后复现实测**：修复前无 token `tools/list` `/` 与 `/mcp` 均 200/69 工具；`file_cat` 读 `.l1_admin_token`、`.l1_client_tokens` 均 200/isError=False/`leak_token=True`，读 `l2_exec.conf`、`sandbox.conf` 200；修复后同请求均 **401、tools=0、error.code=-32005、`len=0`、`leak_token=False`**。指标 `anon_calls 23→46`、`anon_denied 23→46`、`sensitive_path_denied 48→96`（均由验收探测产生并计数）。
- **生产 L2 端到端**：`probe_l2_prod_v132.py` **PASS=9 FAIL=0**（cap_deny `quarantine_session` → 拦截 → 列表 → unquarantine 恢复）；本轮 counters `hits=4 observe=0 applied=4 denied=4 quarantined=1 unquarantined=1 kills=0`；审计链 **10590/10590 verified broken_at=0**。
- **门禁 quick**：**0/5 FAIL 全绿**（报告 `20261220-202602-内核门禁.txt`；SEG1 体检 21/21；SEG2 防空转 790 PASS/0 FAIL、固定 1032/1032、变体 100/100；SEG3 自测 130/130 + stress 6/6 + invariant 35/35 + e2e 21/21；SEG4 插件 1316 在位 0 FAIL、真调只读 12、SEG4B issues 0、SEG4C 30/0、SEG4D 179/0、SEG4E SECFAIL 0、SEG5 100/100；收尾存活）。门禁前 `/data/lemonbrain/logs` 总量 <20MB（约 16.8MB，无需再归档；未删审计链）。
- **门禁 full**：**0/5 FAIL 全绿**（SEG1 21/21；SEG2 防空转 790/0 + 固定 1032/1032 + 变体 1000/1000；SEG3 130/130 + 6/6 + 35/35 + 21/21；SEG4 插件 1316 在位/0 FAIL + 真调 12；SEG4B issues 0；SEG4C 30/0；SEG4D 179/0；SEG4E SECFAIL 0；SEG5 700/700 127.2s 收尾存活；RC=0）（报告 `20261220-202731-内核门禁.txt`）。
- **门禁脚本适配（诚实披露）**：因 v1.32 默认拒绝匿名 `tools/list`/`tools/call`，按「不降低服务安全」原则，对设备 `/data/lemonbrain/bin` 下 7 个门禁脚本（`lb_kernel_health/lb_e2e/lb_plugin_smoke/lb_fuzz/lb_selftest/lb_stress/lb_invariant`，均留 `.bak_v132` 备份）增加了 `Authorization` 头（运行时从本机 0600 client token 文件读取，不打印、不写入日志/发布物），`fuzz_args.py` 的 curl 同样增加请求头；保持门禁原有的 client/readonly 有效权限语义。服务端默认匿名拒绝规则未因此放宽。
- **部署**：`DEPLOY_OK`；备份 `lemoncore.bak.261220_pre_v132f`、`backup_bin_history/261220_pre_v132f`、`LemonCore.c.bak_261220_pre_v132f`、`l2_exec.conf.bak_261220_pre_v132f`、`sandbox.conf.bak_261220_pre_v132f`；supervisor 已拉起；`protect_self=Y`；源码回写 md5 `84eec59969c722ad02b6ede2857e4bff`；生产 `/version`=1.32.0（build `Dec 20 2026 20:19:21`）、`/readyz` 1322/417 ready=true；旧 v1.31.0 可回滚。
- **构建**：aarch64 二进制 md5 `8d3fce0c065b32751322a0f2289f1062`（470616 B，build `Dec 20 2026 20:19:21`，NDK r28c `-O2`，ELF 64-bit LSB pie；纯 C 单文件）。

## 边界与遗留（不夸大）
- admin 的「确认流程」是显式 `confirm=true` 参数（仍必须先有 admin Bearer）；属于单步确认而非独立审批通道；admin token 仍应仅 root 0600 保存。
- 敏感路径防线是参数归一化 + 关键字/范围匹配的深度防御，不是完整 MAC/沙箱；非 admin 角色还受原有只读白名单与 L2 策略约束。
- 匿名只读模式默认关闭；若管理员显式设 `LEMON_ALLOW_ANON_RO=1`，仅放行无害发现/健康/版本方法与受限工具摘要，任意工具调用仍拒。
- L3 内核态强制 **NO-GO** 不变；无内核态强制。
- 24h soak deadline `1797792840`（2026-12-21 02:54 CST）仍未到点，不宣称完成；72h soak 仅计划中。
- 红线不变：不碰 boot/AVB/dm-verity/SELinux/lemonbpf loader/内核模块/pinned maps；kills 恒 0；纯 C 单文件、无外部依赖；脱敏发布（不含任何明文 token、内部隧道、手机号等）。
