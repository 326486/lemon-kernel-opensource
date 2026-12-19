## 15.21.0-sock（2026-12-19）— 基于 15.20-flow 合并：LocalSocket 只读旁路 + Android 16 语义 + 事件静默等待 + 选择器等待/活动窗口优先

> 版本说明：并行线 15.19-vision（vc91）/ 15.20-flow（vc92）为实际最新主线（含 OrbFeat/GestureCurve/GroundSide/Watchdog、waituntil/wd/vg、ORB 兜底、看门狗、winshot 等）。本轮 15.18.0-sock（vc90）最初基于旧 15.17 构建并短暂覆盖安装，发现后已立即恢复 vc92，并将 15.18-sock 特性完整移植到 15.20-flow 源码，版本升级为 **15.21.0-sock / vc93**；15.19/15.20 功能全部保留。旧 v15.18-sock 归档为分支件（`a11y90-sock-branch.apk`、`ReaderService-15.18-sock.java`），不再部署。

### 新增与修复（相对 15.20-flow / vc92）
- **常驻 LocalSocket 只读旁路（白名单 + 令牌鉴权）**：`ReaderService` 在 `onServiceConnected` 启动 thread 监听 abstract AF_UNIX `lemon.a11y`（JSON line 请求/响应）；`ping` 免鉴权，其余 op 需 `token` 与 `files/sock.token`（0600，每次服务重连刷新）一致；白名单只读 op：`sock/find/entities/brief/windows/pagesig/screen/doctor/stats/probe/waitquiet/observe/at/visinfo/sem/waituntil`，写操作及未知 op 一律 `{"ok":0,"err":"readonly op not allowed"}`；`onDestroy` 关闭监听；广播+文件链路保留兜底；`sock` op 可查监听状态/请求计数。
- **Android 16 新无障碍语义只读读取**：新增 `sem` op，反射读取 API 36 的 `getChecked()`（三态 checked）、`isFieldRequired()`、`getExpandedState()`、`getSupplementalDescription()`、`getLabeledByList()`，旧系统静默降级；输出 sdk、api 可用性、节点数/各语义计数及命中节点行（最多 400 节点，行输出 1800 字节封顶）。
- **事件驱动等待**：新增 `waitquiet quiet=120 timeout=3000`，用 `eventCount` 事件静默窗判定，不轮询树/截图；与 15.20 `waituntil`（事件门 `evGate`）互补。
- **选择器等待与活动窗口优先（tapnode/tapfind 偶发 node not found 修复）**：
  - 根因排查：`matches` 过滤逻辑本身正常；真机复现确认是**页面转场/用户切页瞬间目标节点不在当前窗口树**（同一 desc 在 Alipay/QQ/豆包切换瞬间会消失），以及多窗口时非活动窗口节点可能抢占 80 条上限/index=0。
  - `matchesLocked` 改为**活动窗口优先遍历**（先 active roots 再其他窗口），避免 launcher/后台窗口占满上限。
  - 新增 `pickAny`（text→desc→id 兜底）与 `pickWait`（deadline 轮询 50–60ms）；`tapnode` 默认 `waitms=420`、`tapfind` 首轮默认 `waitms=320`（`waitms=0` 可关）；`find` 支持可选 `waitms` 只读等待。
  - 修复 `tapfind`/`scrollfind` 在 `max=0` 且未命中时仍执行一次滑动的手势副作用：循环末尾 `if (k >= mx) break;`，未命中立即返回且不再误滑用户页面。
- **调研驱动**：基于 `research3/00-report.md` 与 `research3/notes_web.md`（46 条全网来源，2025–2026），落地 persist-channel + Android 16 语义 + 事件等待三项；借鉴 Playwright MCP（Apache-2.0）/ uiautomator2（MIT）/ minitouch（Apache-2.0）/ UI Automator 官方文档与 Android 16 官方文档，未拷任何 GPL/AGPL/非商用代码。

### 真机实测（一加 Ace 6 / Android 16，用户前台 MainActivity 保持不动）
| 项目 | 结果 |
|---|---|
| 构建 | vc93 `a11y93.apk` 148004B，md5 `353b495e81fb424e327f5d5c093776e1`，BUILD93_OK |
| 安装/心跳 | `pm install -r` Success；heartbeat `ver=15.21.0-sock pid=12261`；`versionCode=93 versionName=15.21.0` |
| selftest | `ver=15.21.0-sock connected=1 screenshot=1 gesture=1 caps=104`（CAPS 101→104 追加 waitquiet,sock,sem） |
| LocalSocket | `ping` 30 次 p50 0.05ms / p95 0.06ms；`sock alive=1`；`entities max=10` 17.2ms；`find desc=返回 waitms=300` 16.7ms；无/错 token → unauthorized；`tap` → readonly op not allowed；对照广播+文件 find avg ~93ms |
| Android 16 语义 `sem` | sdk=36，五项 API 全=1；豆包 MainActivity `nodes=153 checked=0 required=0 expanded=0 supp=0 multiLabel=0`；分支 Alipay 页 nodes=220、supp=9（`账户总览`、`图标: left`） |
| 等待 | `waitquiet quiet=80 timeout=500` → `OK quiet 81ms ev=0`；`waituntil desc=返回 timeout=800` hit 79ms；缺失 `waituntil timeout=250` → 302ms `ERR: timeout` |
| 负向/超时 | `tapnode text=NO_SUCH_1521 waitms=240 verify=0` 外层 342ms；`tapfind max=0 waitms=240` 323ms `ERR: not found after 0 scrolls`（不再误滑）；`find waitms=240` 345ms NO_MATCH |
| 回归 | **RESULT 64/64 PASS, 0 FAIL PERF=OK**（只读执行；前台保持 `com.larus.nova/com.larus.home.impl.MainActivity`，Awake；未切换用户界面、未点击） |
| 用户占用保护 | 测试全程未切前台、未动用户页面；测试前后同为 MainActivity；stayon/timeout 未改；a11y_base 回位未触发（未离开工作界面） |

### 归档
- `/data/adb/lemon_kernel/lemon/a11yapp/{CHANGELOG.md, ReaderService-15.21-sock.java, a11y93.apk, build93.sh, AndroidManifest-15.21.xml, src-15.21-sock/, regress_v1521_run.log, research3-20261219/{00-report.md,notes_web.md}}`；`a11y90.apk` 分支件改名 `a11y90-sock-branch.apk`；`CHANGELOG.md.bak_1521` 保留合并前 15.20-flow 版本。
- `/data/local/tmp/a11y7/build_vc93/` 构建目录保留（基线与 15.20 的 `build_vc92/` 均未改）。
- `CHANGELOG.md` 已恢复自 `CHANGELOG.md.bak_1518`（顶部 15.20-flow）并 prepend 本条 15.21 条目；旧 15.18.0-sock 误插条目不再作为主线记录。

### 遗留 / 下一轮
- LocalSocket 目前仅**手机侧** IPC；云端仍走 kernel 隧道，下一步可在 kernel/桥侧加常驻只读客户端复用该 socket。
- `sem` 尚未接入 `find/expect` 过滤；`CONTENT_CHANGE_TYPE_EXPANDED` 未监听。
- Top4 统一元素 schema / 0–1000 归一化字段（`entities`/`visfind`）未落地；端侧 3B VLM 评估不落地。
- 许可 unknown 项（OS-Atlas、AMEX、UI-R1 系列、LiteCUA、OS-Nav 等）引用前复核 LICENSE。
- `visself`/sig perf 对前台页面动画敏感（Alipay 分支首跑 63/64），建议静态页或 base 工作位跑 perf；本次 MainActivity 64/64 通过。

