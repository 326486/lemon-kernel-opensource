# LemonCore v1.32.0 发布说明（2026-12-20）

v1.32.0 是 **P0 安全热修版**：修复本地 8788 MCP HTTP 未鉴权默认映射为 client/readonly 角色读取凭据/配置的漏洞；新增非 admin 敏感路径统一防线、admin 确认流程、匿名只读显式 opt-in 与未认证审计/指标；复查 `/` `/mcp`、resources/prompts/tasks/kernel 入口、Origin/CSRF、`/watch` 等 GET 泄漏面。另附 **BADFRIEND / CVE-2026-51936** 对照检查：手机微信 8.0.80 已修复；内核无 SQL/SQLCipher、无远程好友申请/头像输入面、无自动下载替换内置组件路径，与 BADFRIEND 非同链；唯一真实暴露面即本次修复的 localhost 未鉴权读。

## 修复要点
- **fail-closed**：`g_l1_role` 默认 -1；无/无效/吊销 Bearer → HTTP 401 + JSON-RPC -32005 `unauthorized: bearer token required`；写审计并计 `anon_calls/anon_denied`；`tools/list` 默认要求认证。
- **显式匿名只读 opt-in**：仅 `LEMON_ALLOW_ANON_RO=1` 时允许无害发现方法、受限 `tools/list`（`tools:[]` + restricted meta + tool_count）与合成 `health/version`；任意其它 `tools/call` 仍 401。
- **敏感路径防线**：统一 `l1_sensitive_path_gate` 覆盖 `tools/call` + `kernel/batch`；归一化编码/穿越；匿名/client/readonly 拒绝凭据、配置、源码、审计/状态文件；admin 需 `confirm=true` 并写 `admin_confirmed` 审计；计数 `sensitive_path_denied`。
- **入口与 GET 硬化**：所有方法匿名拒绝；全部 `kernel/*` 需 admin 通道；保护型 GET 仅 admin；`/sandbox` `/l2` 加入保护；`/watch` 非 admin 仅 status 且路径/样本脱敏，详情 403；`/metrics` `/healthz` 保持开放且无凭据/秘密。
- **Origin/CSRF**：外部/`null` Origin 的 POST/OPTIONS 403；token 每请求重新加载、轮换/吊销生效，role 不沿用默认。
- **门禁适配**：7 个门禁脚本（`.bak_v132` 备份）与 `fuzz_args.py` 运行时从本机 0600 client token 文件添加 Authorization，保持原 client 语义；服务端不放宽匿名。

## 对照检查 BADFRIEND / CVE-2026-51936
- 手机微信版本 8.0.80（修复版 ≥8.0.80；视频称影响 8.0.77/8.0.79）。
- 内核源码 sqlite/sqlcipher/SQLite3 0 命中；无好友申请/头像 URL 远程输入；无自动下载并替换内置组件（XWeb 等）的路径；无同型 SQL→路径穿越→RCE 链。
- 唯一真实暴露面为 localhost:8788 未鉴权只读读取，已修复；既有 L3 内核态强制 NO-GO 不变。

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

## 验证摘要
- 本机 x86：`test_v132_local.py` **PASS=72 FAIL=0**；ASAN+UBSAN **72/0** 无 sanitizer 报告；fuzz **334 用例 bad=0 alive=True SANITIZER_REPORTS=0**；旧 v1.31 回归 22/22（除版本断言）。
- 影子 8899：`shadow_security_test_v132.py` **PASS=55 FAIL=0**；三档角色×6 读工具×8 敏感路径 **144 用例**全过；编码/穿越变体拒；`tx_exec/file_write_text` 匿名/client/readonly 拒；admin confirm 通过；审计链 31/31 valid、无明文 secret；测后 `NO_8899`。
- 真机验收：`device_accept_v132.py` **PASS=60 FAIL=0**；修复前越权复现（无 token 200/leak=True）→ 修复后 401/-32005/leak=False；生产 2 角色×6 工具×8 敏感路径 96 用例全拒/需确认；`anon_calls 23→46`、`anon_denied 23→46`、`sensitive_path_denied 48→96`；`/readyz` 1322/417；审计 valid。
- 生产 L2：`probe_l2_prod_v132.py` **PASS=9 FAIL=0**；counters `hits=4 applied=4 denied=4 quarantined=1 unquarantined=1 kills=0`；审计链 `10590/10590 valid broken_at=0`。
- 门禁 quick：**0/5 FAIL 全绿**（报告 `20261220-202602-内核门禁.txt`；logs <20MB；未删审计链）。
- 门禁 full：**0/5 FAIL 全绿**（SEG1 21/21；SEG2 防空转 790/0 + 固定 1032/1032 + 变体 1000/1000；SEG3 130/130 + 6/6 + 35/35 + 21/21；SEG4 插件 1316 在位/0 FAIL + 真调 12；SEG4B issues 0；SEG4C 30/0；SEG4D 179/0；SEG4E SECFAIL 0；SEG5 700/700 127.2s 收尾存活；RC=0）（报告 `20261220-202731-内核门禁.txt`）。
- 部署：`DEPLOY_OK`；`protect_self=Y`；源码 md5 `84eec59969c722ad02b6ede2857e4bff`（626211 B）；aarch64 二进制 md5 `8d3fce0c065b32751322a0f2289f1062`（470616 B，build `Dec 20 2026 20:19:21`）；备份 `pre_v132f` 全；旧 v1.31.0 可回滚。
- 遗留：24h soak deadline `1797792840` 未到点；L3 NO-GO 不变；admin 确认为 `confirm=true` 单步显式确认；敏感路径为防御性匹配而非完整 MAC。
