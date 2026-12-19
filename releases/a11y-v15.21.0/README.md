# lemon-a11y v15.21.0-sock · 无障碍 AI 操控服务

发布日期：2026-12-19 ｜ versionCode 93 ｜ versionName 15.21.0 ｜ 包名 `com.lemon.a11y` ｜ minSdk 26 / targetSdk 28
基线：15.20-flow（vc92，含 15.19-vision）｜ 合并 15.18-sock 改动 ｜ 纯 Java、无第三方库、单 APK 自包含 AccessibilityService

## 这是什么

lemon-a11y 是小柠檬内核（LemonKernel）的手机无障碍操控服务，为 MCP 工具面提供 **104 项能力（caps=104）**：
读屏（`entities/brief/windows/sig/pagesig`）、找点（`find/aim/tapfind/tapidx/tapnode`）、动作（`tap/swipe/type/...`）、
视觉（`visfind/visclick/visloop/vismap`，SSD → orient → ZNCC 候选复判 → ORB 兜底）、等待（`waitstable/waituntil/waitquiet`）、
脚本编排（`do/batch/task`）、Android 16 语义（`sem`）等。配合内核插件层 102 个 `a11y_*.json` 与 `a11y_p1.py` 公共桥使用。

## 本版做了什么（相对 15.20-flow / vc92）

- **常驻 LocalSocket 只读旁路（白名单 + 令牌鉴权）**：`ReaderService` 在 `onServiceConnected` 启动线程监听 abstract AF_UNIX `lemon.a11y`（JSON line 请求/响应）；`ping` 免鉴权，其余 op 需 `token` 与 `files/sock.token`（0600，服务重连刷新）一致；白名单只读 op：`sock/find/entities/brief/windows/pagesig/screen/doctor/stats/probe/waitquiet/observe/at/visinfo/sem/waituntil`；写操作与未知 op 一律 `{"ok":0,"err":"readonly op not allowed"}`；`onDestroy` 关闭监听；广播 + 文件兜底仍保留。
- **Android 16 新无障碍语义只读读取 `sem`**：反射读取 API 36 的 `getChecked()`（三态）、`isFieldRequired()`、`getExpandedState()`、`getSupplementalDescription()`、`getLabeledByList()`，旧系统静默降级；输出 sdk、各 API 可用性、节点数/各语义计数及命中节点行（最多 400 节点，行输出 1800 字节封顶）。
- **事件驱动等待 `waitquiet`**：`waitquiet quiet=120 timeout=3000`，用 `eventCount` 事件静默窗判定，不轮询树/截图；与 15.20 `waituntil`（事件门 `evGate`）互补。
- **选择器等待与活动窗口优先（tapnode/tapfind 偶发 node not found 修复）**：
  - `matchesLocked` 改为**活动窗口优先遍历**（先 active roots 再其他窗口），避免 launcher/后台窗口占满 80 条上限/index=0；
  - 新增 `pickAny`（text→desc→id 兜底）与 `pickWait`（deadline 轮询 50–60ms）；
  - `tapnode` 默认 `waitms=420`、`tapfind` 首轮默认 `waitms=320`（`waitms=0` 可关）；`find` 支持可选 `waitms` 只读等待；
  - 修复 `tapfind`/`scrollfind` 在 `max=0` 且未命中时仍执行一次滑动的手势副作用（未命中立即返回，不再误滑用户页面）。
- **调研驱动**：基于 `research3`（46 条全网来源，2025–2026）落地 persist-channel + Android 16 语义 + 事件等待三项；借鉴 Playwright MCP（Apache-2.0）／uiautomator2（MIT）／minitouch（Apache-2.0）／UI Automator 与 Android 16 官方文档，未拷任何 GPL/AGPL/非商用代码。

## 真机实测（一加 Ace 6 / Android 16，用户前台 MainActivity 保持不动）

| 项目 | 结果 |
|---|---|
| 构建 | vc93 `a11y93.apk` 148004 B，md5 `353b495e81fb424e327f5d5c093776e1`，BUILD93_OK |
| 安装 / 心跳 | `pm install -r` Success；heartbeat `ver=15.21.0-sock pid=12261`；`versionCode=93 versionName=15.21.0` |
| selftest | `ver=15.21.0-sock connected=1 screenshot=1 gesture=1 caps=104`（CAPS 101→104 追加 waitquiet, sock, sem） |
| LocalSocket | `ping` 30 次 p50 0.05ms / p95 0.06ms；`sock alive=1`；`entities max=10` 17.2ms；`find desc=返回 waitms=300` 16.7ms；无/错 token → unauthorized；`tap` → readonly op not allowed；对照广播+文件 find avg ~93ms |
| Android 16 语义 `sem` | sdk=36，五项 API 全=1；豆包 MainActivity `nodes=153 checked=0 required=0 expanded=0 supp=0 multiLabel=0`；分支 Alipay 页 nodes=220、supp=9 |
| 等待 | `waitquiet quiet=80 timeout=500` → `OK quiet 81ms ev=0`；`waituntil desc=返回 timeout=800` hit 79ms；缺失 `waituntil timeout=250` → 302ms `ERR: timeout` |
| 负向 / 超时 | `tapnode text=NO_SUCH_1521 waitms=240 verify=0` 外层 342ms；`tapfind max=0 waitms=240` 323ms `ERR: not found after 0 scrolls`（不再误滑）；`find waitms=240` 345ms NO_MATCH |
| 回归 | **RESULT 64/64 PASS, 0 FAIL PERF=OK**（只读执行；前台保持 `com.larus.nova/com.larus.home.impl.MainActivity`） |

## 文件与校验

| 文件 | 说明 |
|---|---|
| `a11y93.apk` | 装机包（148004 B，md5 `353b495e81fb424e327f5d5c093776e1`） |
| `ReaderService-15.21-sock.java` | 主源码（342139 B，`VERSION="15.21.0-sock"`） |
| `src/` / `a11y-src-15.21.0.zip` | 全量 Java 源码 13 个文件 + AndroidManifest + build.sh |
| `AndroidManifest-15.21.xml` | versionCode 93 / versionName 15.21.0 |
| `build.sh` | 构建脚本（仓库脱敏版：`KS=keystore路径 KS_PASS=口令` 环境变量传入） |
| `CHANGELOG-15.21.md` | 本版完整 CHANGELOG 条目 |
| `regress_v1521_run.log` / `socket_probe_v1521.log` | 回归与 LocalSocket 探针原始输出 |

完整 md5 见 `MD5SUMS.txt`。

## 安装

```sh
pm install -r -d a11y93.apk
```

## 已知限制

- LocalSocket 目前仅手机侧 IPC；云端仍走 kernel 隧道，桥侧常驻只读客户端待接。
- `sem` 尚未接入 `find/expect` 过滤；`CONTENT_CHANGE_TYPE_EXPANDED` 未监听。
- 统一元素 schema / 0–1000 归一化字段（`entities`/`visfind`）还有遗留项。
- `visself` / `sig` 的 perf 对前台页面动画敏感，建议在静态页或豆包工作位跑 perf。
- 端侧 3B VLM（UI-TARS / ShowUI / UGround 等）在 Ace 6 上每步秒级，本轮不引入模型依赖。