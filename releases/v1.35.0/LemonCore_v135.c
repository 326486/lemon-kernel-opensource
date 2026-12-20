/* v1.6.0: dead macro LEMON_VERSION removed, single version source = CORE_VER */
/* v1.35.0 261220: file client hot rotation (rotate_client, atomic .l1_client_tokens + slim write sync), role/soft-limit observability.
 *   sandbox multi-spawn RSS refresh/total peak metrics, supervisor probe/log-rotate ops integration. */
/* v1.33.0 261220: A-plan closure: env-token revoke/TTL across all entry points, conformance fixtures/cleanup,
 *   sandbox strict + total_mem_mb soft-limit rollout options (defaults unchanged). */
/* v1.31.0 261220: sandbox tree RSS accounting + optional total_mem_mb soft spawn quota (no kill; not cgroup hard limit) */
/* v1.19.0 261220 L1.0 最小内核原语版: 完整 ATCB(生命周期/来源/祖先链/资源记账) + capability 策略
 *   + 审计哈希链 l1_audit.jsonl(/audit/verify) + 逻辑 namespace 工具视图/配额 + kernel 管理方法 与 GET /capabilities /namespaces /atcb /l1；默认 cap enforce=0 兼容现状 */
/* v1.18.0 261219 L2-mini 只读观测版: watchd 只读消费 7 个 eBPF pinned maps + /proc 采样
 *   + 最小 L1.0 ATCB 进程表 + 空转/异常进程检测(observe-only, kills 恒 0) + kernel/watch + GET /watch + watch_audit.jsonl */
/* v1.8.0 261218 完整版: bad_requests 计数 + /readyz 就绪探针 + /stats 无参全量 + kernel/diag + /healthz uptime_s */
/* v1.9.0 261218 终版: 工具时效统计(last_ago_s) + 未知工具相似推荐(did-you-mean) + kernel/tool_info 内省
 *   + /metrics 增 rss_kb/fds/tools_called/tool_errors + /healthz·/readyz 增 pid/rss_kb + kernel/diag 增 fds/tools_called
 *   + kernel/reload 增 before/removed/added 差量 */
/* v1.10.0 261218 夜间版 P0 五项: 共享内存上游工具缓存(seqlock/60s TTL) + 注册表哈希索引/lean 哈希集
 *   + 错误分类计数 errors_by_class + 调用延迟分位环形统计 p50/p95/p99 + 新方法 kernel/search */
/* v1.11.0 261218 稳定版: 计数表开放寻址(修 430 桶碰撞统计串味) + 上游刷新租约/残缺代际自愈
 *   + chunked 请求体增量解码(修重复拼接) + rss/fds 改测主进程 + readyz 零拷贝
 *   + run_sh 回收短退避 + 每工具延迟环/错误样本环/刷新与 reload 计数 + 路由严格匹配 */
/* v1.16.0 261219 官方 conformance 对齐版: 现代 _meta 结构校验(-32602)/400 + 不支持版本回包保留 id
 *   + tasks 对象增补 ISO 8601 createdAt/lastUpdatedAt/statusMessage（保留旧 *Ms 字段）*/
/* v1.12.0 261218 常驻执行器版: execd 常驻 sh worker 池(unix socket, 省掉每次 fork+exec 的 7ms)
 *   + tools/list 本地段开机预构建(COW 跨 fork 零成本) + kernel/batch 批量调用
 *   + kernel/bench 在线基准 + /stats?sort= 排序 + 执行器观测指标 */
/* ============================================================
 * LemonCore v1.0 · 原生 MCP 内核核心（🅒 去 Java 化第一步）
 * 2026-09-27 小柠檬本体 · 授权：小良
 * ------------------------------------------------------------
 * 纯 C，clang/NDK r30/aarch64 android24。
 * - fork-per-connection：崩溃隔离，单连接崩溃不拖垮内核
 * - 注册表：plugins 目录(*.json) + legacy tools 目录（薄壳模板，与 Java 内核同源）
 * - 上游桥：本地没有的工具（Java 编译内建类）转发 8788 Java 内核
 * - 共享内存指标：跨进程真实计数
 * - 协议：JSON-RPC 2.0 / MCP（protocolVersion 2025-06-18）
 * 编译：clang LemonCore.c -O2 -o lemoncore
 * 运行：./lemoncore 8791
 * ============================================================ */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE          /* v1.13.0: memmem 声明（glibc 需要，bionic 本来就导出） */
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <ctype.h>
#include <time.h>
#include <dirent.h>
#include <stdint.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <sys/un.h>
#include <sys/file.h>
#include <stdarg.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <poll.h>
#include <regex.h>
#include <sched.h>
#include <glob.h>
#include <sys/utsname.h>
#include <sys/prctl.h>
#include <sys/mount.h>
#include <sys/syscall.h>
#include <sys/resource.h>
#include <grp.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <linux/audit.h>
#include <stddef.h>

/* ---------- 配置 ---------- */
static int  PORT        = 8791;
static const char *PLUGIN_DIR = "/data/adb/lemon_kernel/plugins";
static const char *LEGACY_DIR = "/data/adb/modules/LemonMCPRoot/lemon/tools";
static const char *UP_HOST    = "127.0.0.1";
static int  UP_PORT     = 8788;
static int  UP_ENABLED  = 1;
static int  UP_TIMEOUT  = 180000;   /* 上游桥超时：须大于 Java 侧工具超时(60~120s)，靠过载阀兜并发 */
static const char *PROTOCOL_VERSION = "2025-06-18";
static const char *PROTOCOL_VERSION_MODERN = "2026-07-28";   /* v1.14.0: 现代无状态协议版本（dual-era） */
#define SUPPORTED_PROTOCOLS_JSON "\"2026-07-28\",\"2025-11-25\",\"2025-06-18\",\"2025-03-26\",\"2024-11-05\""
#define TL_TTL_MS 60000L     /* v1.14.0 (F4): 现代结果的可缓存提示 ttlMs */
/* v1.15.0: 并入 2026-07-28 维护线（线上 v1.9.0）的 Tasks 扩展 / MRTR / resources / 分页 */
#define TASKS_DIR   "/data/adb/lemon_core/tasks"
#define TASK_TTL_MS  86400000L   /* 24h */
#define TASK_POLL_MS 1500
static const char *CORE_NAME  = "小柠檬内核";
#define CORE_BUILD __DATE__ " " __TIME__
static const char *CORE_VER   = "1.35.0";
static int g_l1_role;   /* forward declaration (defined with auth state below) */
#define RELOAD_FLAG "/data/adb/lemon_core/.reload_req"
#define MAX_CHILDREN 128
#define MAX_BODY  (32u*1024*1024)
#define MAX_OUT   (4u*1024*1024)

/* ---------- 共享内存指标 ---------- */
#define TSTAT_N 4096        /* v1.11.0: 512→4096 槽（1706 工具下 512 槽有 430 桶碰撞） */
#define TSTAT_RING 16       /* v1.11.0: 每工具最近 N 次耗时环 */
#define LAT_N   256
#define UPT_CAP (768*1024)
/* v1.13.0: 上游工具「检索索引」——刷新时一次性解析出 name/desc 并放进共享内存，
 * 之后每次 kernel/search 只扫这段紧凑数组，不再每次 malloc+memcpy 上游 JSON（473KB）
 * 再重解析 418 个对象。gen 与 up_gen 同代际（偶数=稳定），对不上就退回老路解析 JSON。 */
#define UPIDX_MAX 640
typedef struct { char name[96]; char desc[192]; } UpIdxEnt;
typedef struct { volatile long gen; volatile int n; UpIdxEnt e[UPIDX_MAX]; } UpIdx;
static UpIdx *UI = NULL;
/* v1.11.0: used/h 支持开放寻址 + 线性探测；rn 记录环内已写样本数 */
typedef struct { char name[64]; unsigned int h; volatile int used;
                 volatile long calls, errors, timeouts, total_ms, max_ms, last_ms_at, last_err_at;
                 volatile unsigned int ring[TSTAT_RING]; volatile int rhead, rn; } ToolStat;
/* v1.11.0: 最近错误样本（工具名/错误码/时间/耗时） */
typedef struct { char tool[40]; int code; long ts, ms; } ErrSamp;
typedef struct {
    volatile long conns, requests, calls, failures, upstream, timeouts, bad_requests, start_ms, main_pid;
    /* v1.10.0: 错误分类计数 + 延迟分位环 + 上游工具共享缓存（seqlock: up_gen 偶数=稳定） */
    volatile long err_body_too_large, err_empty_body, err_not_json, err_invalid_name,
                 err_missing_required, err_unknown_method, err_route_404, err_overload_503,
                 err_unknown_tool, err_upstream, err_exec;
    /* v1.13.0: 新增两类"以前被静默吞掉"的畸形请求 */
    volatile long err_line_too_long, err_bad_cl;
    /* v1.13.1 (A-P3-05): 口径细分——method 超长不再记进 line_too_long，413 超限不再记进 bad_content_length */
    volatile long err_method_too_long, err_cl_too_large, err_bad_reqline;
    /* v1.14.0: 协议安全/一致性（Origin 拒止 / 版本头不支持 / Mcp-* 头-体不一致） */
    volatile long err_bad_origin, err_bad_protover, err_header_mismatch;
    volatile long err_invalid_meta;   /* v1.16.0: 现代 _meta 结构校验失败 */
    volatile long lat_idx;
    volatile unsigned int lat_ms[LAT_N];
    volatile long up_gen, up_ts, up_len, up_ok, up_uniq, up_uniq_tn;
    /* v1.11.0: 刷新租约（owner=pid，ts=最近心跳）取代裸锁，刷新者崩溃可被接管 */
    volatile long up_ref_owner, up_ref_ts;
    volatile long up_refresh_ok, up_refresh_fail, up_refresh_ms, up_gen_repair;
    volatile long conns_peak, reloads, last_reload_ms, last_reload_at;
    /* v1.12.0: 常驻执行器（请求侧口径，由各连接子进程累加） */
    volatile long ex_hit, ex_fb, ex_err, ex_busy, ex_spawned;
    /* v1.13.0: 内建直通 / 检索索引命中（请求侧口径） */
    volatile long bt_cat, bt_mem, bt_seq, sr_calls, sr_upidx_hit, sr_upidx_miss;
    ErrSamp esamp[8]; volatile long esamp_i;
    char up_buf[UPT_CAP];
    ToolStat ts[TSTAT_N];
} Metrics;
static Metrics *M = NULL;
static long now_ms(void);
/* v1.12.0: 注册表代际（tools/list 预构建缓存的失效依据） */
static long g_reg_gen = 0;
static inline unsigned stat_hash(const char *name){
    unsigned h = 2166136261u;
    for(const unsigned char *p=(const unsigned char*)name; *p; p++){ h ^= *p; h *= 16777619u; }
    return h;
}
/* v1.11.0: 开放寻址 + 线性探测。v1.10.0 是 h%512 单槽直接映射且不校验工具名，
 * 1706 个工具实测只有 490 个不同桶、430 桶碰撞，碰撞工具的调用会记到先占槽的工具头上。
 * 现在：CAS 抢占空槽写名字+全量哈希，查不到同名字符串不累加；空槽 = 探测链结束。 */
static ToolStat *stat_slot(const char *name, int create){
    if(!M || !name || !*name) return NULL;
    unsigned full = stat_hash(name);
    size_t nl = strlen(name);
    if(nl > sizeof M->ts[0].name - 1) nl = sizeof M->ts[0].name - 1;
    unsigned h = full & (unsigned)(TSTAT_N-1);
    /* v1.12.0 (审计 F-P2-05): used 三态 —— 0=空 2=登记中 1=就绪。
     * 名字与全量哈希写完并 barrier 之后才置 1，读侧不会看到"用了但名字还是空"的槽。 */
    for(unsigned probe=0; probe<(unsigned)TSTAT_N; probe++){
        ToolStat *s = &M->ts[h];
        for(int spin=0; spin<200; spin++){
            int u = s->used;
            if(u == 1){
                if(s->h == full && s->name[nl] == 0 && strncmp(s->name,name,nl) == 0) return s;
                break;
            }
            if(u == 0){
                if(!create) return NULL;
                if(__sync_bool_compare_and_swap(&s->used, 0, 2)){
                    memcpy(s->name, name, nl); s->name[nl] = 0; s->h = full;
                    __sync_synchronize();
                    __sync_lock_test_and_set(&s->used, 1);
                    return s;
                }
                break;
            }
            sched_yield();
        }
        h = (h+1) & (unsigned)(TSTAT_N-1);
    }
    return NULL;
}
static ToolStat *stat_find(const char *name){ return stat_slot(name, 0); }
static void stat_bump(const char *name, long ms, int err, int tmo){
    if(!M || !name || !*name) return;
    ToolStat *s = stat_slot(name, 1);
    if(!s) return;
    __sync_fetch_and_add(&s->calls,1);
    if(err) __sync_fetch_and_add(&s->errors,1);
    if(tmo){ __sync_fetch_and_add(&s->timeouts,1); __sync_fetch_and_add(&M->timeouts,1); }
    __sync_fetch_and_add(&s->total_ms,ms);
    if(ms > s->max_ms) s->max_ms = ms;
    s->last_ms_at = now_ms();
    if(err) s->last_err_at = s->last_ms_at;
    {   /* v1.11.0: 每工具最近 16 次耗时（单工具分位，避免被慢工具拉平） */
        int i = __sync_fetch_and_add(&s->rhead, 1) & (TSTAT_RING-1);
        s->ring[i] = (unsigned int)(ms < 0 ? 0 : (ms > 60000 ? 60000 : ms));
        __sync_synchronize();
        if(s->rn < TSTAT_RING) __sync_fetch_and_add(&s->rn, 1);   /* 原子累加，读侧再钳位 */
    }
}
/* v1.11.0: 单工具最近环分位（p50/p95/max），n=样本数 */
static void stat_pct(ToolStat *s, long *o50, long *o95, long *omax, int *on){
    unsigned int tmp[TSTAT_RING];
    int n = s ? s->rn : 0;
    if(n > TSTAT_RING) n = TSTAT_RING;
    if(n < 0) n = 0;
    for(int i=0;i<n;i++) tmp[i] = s->ring[i];
    for(int i=1;i<n;i++){ unsigned int k=tmp[i]; int j=i-1; while(j>=0 && tmp[j]>k){ tmp[j+1]=tmp[j]; j--; } tmp[j+1]=k; }
    long p50=0,p95=0,mx=0;
    if(n>0){
        int k50=(int)(((long)n*50+99)/100)-1; if(k50<0)k50=0; if(k50>=n)k50=n-1; p50=tmp[k50];
        int k95=(int)(((long)n*95+99)/100)-1; if(k95>=n)k95=n-1; p95=tmp[k95];
        mx=(long)tmp[n-1];
    }
    if(o50)*o50=p50; if(o95)*o95=p95; if(omax)*omax=mx; if(on)*on=n;
}
/* v1.12.0: /stats?sort= 的排序键：0=调用次数 1=平均耗时 2=错误数 */
static long stats_key(ToolStat *s, int mode){
    if(!s) return 0;
    if(mode == 1) return s->calls ? s->total_ms/s->calls : 0;
    if(mode == 2) return s->errors;
    return s->calls;
}
/* v1.11.0: 最近错误样本环（跨进程共享，便于事后定位是谁、什么错、多久） */
static void err_sample(const char *tool, int code, long ms){
    if(!M) return;
    long i = __sync_fetch_and_add(&M->esamp_i,1) & 7;
    ErrSamp *e = &M->esamp[i];
    /* v1.12.0 (审计 F-P2-06): 先把内容写全，最后写 ts 作为"本条就绪"标志 */
    snprintf(e->tool,sizeof e->tool,"%s",tool?tool:"-");
    e->code = code; e->ms = ms;
    __sync_synchronize();
    e->ts = now_ms();
}

/* v1.10.0: 错误分类计数（同时累加 bad_requests 总口径） */
static void err_bump(volatile long *cls){
    if(!M) return;
    __sync_fetch_and_add(cls,1);
    __sync_fetch_and_add(&M->bad_requests,1);
}
/* ============================================================
 * v1.14.0 协议安全 / 一致性辅助（纯 C、零外部依赖）
 *  · protover_known    : MCP-Protocol-Version 白名单（2026-07-28 … 2024-11-05）
 *  · origin_allowed    : Origin 校验（DNS rebinding 防护）—— 回环主机 + LEMON_ALLOWED_ORIGINS
 *  · mcp_name_hdr_match: Mcp-Name 头值比较，支持 =?base64?...?= 哨兵（2026-07-28）
 * ============================================================ */
static int g_modern = 0;    /* 当前请求走 2026-07-28 现代（无状态）语义 */
static int g_k404   = 0;    /* 现代模式下未实现方法 → HTTP 404 + -32601 */
/* v1.15.0: 并入线上 v1.9.0 线的请求级上下文（fork-per-conn 天然隔离） */
static char g_mcp_name[768] = "";   /* 请求头 Mcp-Name（legacy 下也用于不一致校验） */
static int  g_accept_mrtr = 0;      /* 请求头 Mcp-Accept-Input-Required 含 "1" */
static int  g_client_tasks = 0;     /* 请求体声明 io.modelcontextprotocol/tasks 扩展 */
static int  g_http_code = 0;        /* 非 0 时覆盖响应 HTTP 状态码（如 -32020 → 400） */

static int protover_known(const char *v){
    if(!v || !*v) return 0;
    return !strcmp(v,"2026-07-28") || !strcmp(v,"2025-11-25") || !strcmp(v,"2025-06-18")
        || !strcmp(v,"2025-03-26") || !strcmp(v,"2024-11-05");
}
static int origin_host_loopback(const char *o){
    const char *p;
    if(strncasecmp(o,"http://",7)==0) p = o+7;
    else if(strncasecmp(o,"https://",8)==0) p = o+8;
    else return 0;
    const char *h = p; size_t hl = 0;
    if(*h=='['){ const char *rb = strchr(h,']'); if(!rb) return 0; hl = (size_t)(rb-h+1); }
    else { while(h[hl] && h[hl]!=':' && h[hl]!='/' && h[hl]!='?' && h[hl]!='#') hl++; }
    if(hl==9 && strncasecmp(h,"localhost",9)==0) return 1;
    if(hl==9 && strncmp(h,"127.0.0.1",9)==0) return 1;
    if(hl==5 && strncmp(h,"[::1]",5)==0) return 1;
    return 0;
}
static int origin_allowed(const char *o){
    if(!o || !*o) return 0;
    if(strcasecmp(o,"null")==0) return 0;      /* 沙箱 iframe / file:// 的 Origin: null 不放行 */
    if(origin_host_loopback(o)) return 1;
    const char *env = getenv("LEMON_ALLOWED_ORIGINS");
    if(env && *env){
        const char *p = env;
        while(*p){
            while(*p==',' || *p==' ' || *p=='\t') p++;
            const char *s = p;
            while(*p && *p!=',') p++;
            const char *e2 = p;
            while(e2>s && (e2[-1]==' '||e2[-1]=='\t')) e2--;
            size_t tl = (size_t)(e2-s);
            if(tl==1 && s[0]=='*') return 1;
            if(tl && tl==strlen(o) && strncasecmp(s,o,tl)==0) return 1;
        }
    }
    return 0;
}
static int b64val(int c){
    if(c>='A'&&c<='Z') return c-'A';
    if(c>='a'&&c<='z') return c-'a'+26;
    if(c>='0'&&c<='9') return c-'0'+52;
    if(c=='+') return 62;
    if(c=='/') return 63;
    return -1;
}
/* 标准 Base64 解码；成功返回 0（out 以 NUL 结尾；遇内嵌 NUL 视为不合法名字返回 -1） */
static int b64_decode(const char *s, size_t n, char *out, size_t on){
    size_t o = 0; unsigned acc = 0; int bits = 0;
    if(on < 1) return -1;
    for(size_t i=0;i<n;i++){
        int c = (unsigned char)s[i];
        if(c=='=') break;
        int v = b64val(c); if(v<0) return -1;
        acc = (acc<<6) | (unsigned)v; bits += 6;
        if(bits>=8){ bits -= 8; if(o+1>=on) return -1; unsigned ch=(acc>>bits)&0xFFu; if(ch==0) return -1; out[o++]=(char)ch; }
    }
    if(bits>=6) return -1;
    out[o]=0; return 0;
}
/* Mcp-Name 头值比较：明文直接比；=?base64?...?= 先解码再比（2026-07-28 value-encoding） */
static int mcp_name_hdr_match(const char *hdr, const char *want){
    size_t hl = hdr ? strlen(hdr) : 0;
    if(hl>=11 && strncmp(hdr,"=?base64?",9)==0 && hdr[hl-2]=='?' && hdr[hl-1]=='='){
        char dec[512];
        if(b64_decode(hdr+9, hl-11, dec, sizeof dec)!=0) return 0;
        return strcmp(dec,want)==0;
    }
    return hdr && strcmp(hdr,want)==0;
}
/* v1.10.0: 调用耗时写入共享环形缓冲（最近 LAT_N 次） */
static void lat_record(long ms){
    if(!M) return;
    if(ms<0) ms=0;
    if(ms>600000) ms=600000;
    long i = __sync_fetch_and_add(&M->lat_idx,1);
    M->lat_ms[(unsigned long)i % LAT_N] = (unsigned int)ms;
}
/* SIGCHLD：不能设 SIG_IGN（否则 waitpid 拿不到状态、无法回收计数） */
static volatile sig_atomic_t g_chld = 0;
static void on_sigchld(int s){ (void)s; g_chld = 1; }

static long now_ms(void){
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC,&ts);
    return ts.tv_sec*1000L + ts.tv_nsec/1000000L;
}
/* v1.16.0 (B4): 墙钟 epoch 毫秒，专供 ISO 8601 时间字段（now_ms 是单调钟，不能当 Unix 时间） */
static long wall_ms(void){
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME,&ts);
    return ts.tv_sec*1000L + ts.tv_nsec/1000000L;
}

/* ---------- 动态字符串缓冲 ---------- */
typedef struct { char *p; size_t len, cap; } SB;

static void sb_init(SB *s){
    s->cap=8192; s->len=0; s->p=(char*)malloc(s->cap);
    if(!s->p){ static const char m[]="[小柠檬内核] OOM\n"; write(2,m,sizeof m-1); _exit(70); }
    s->p[0]=0;
}
static void sb_grow(SB *s, size_t need){
    /* v1.30: 防 size_t 溢出与 cap 非 2 的幂/为 0 时死循环（OOM 时 fail-stop 退 70） */
    if(need > (size_t)-1 - s->len - 2){ static const char m[]="[小柠檬内核] OOM\n"; write(2,m,sizeof m-1); _exit(70); }
    if(s->len+need+1 > s->cap){
        size_t want = s->len+need+1;
        if(s->cap < 8192) s->cap = 8192;
        while(s->cap < want){ if(s->cap > ((size_t)-1)/2){ s->cap = want; break; } s->cap *= 2; }
        char *np = (char*)realloc(s->p, s->cap);
        if(!np){ static const char m[]="[小柠檬内核] OOM\n"; write(2,m,sizeof m-1); _exit(70); }
        s->p = np;
    }
}
static void sb_putn(SB *s, const char *d, size_t n){
    sb_grow(s,n); memcpy(s->p+s->len,d,n); s->len+=n; s->p[s->len]=0;
}
static void sb_put(SB *s, const char *d){ if(d) sb_putn(s,d,strlen(d)); }
static void sb_putc(SB *s, char c){ sb_grow(s,1); s->p[s->len]=c; s->len++; s->p[s->len]=0; }
static void sb_puti(SB *s, long v){ char b[32]; snprintf(b,sizeof b,"%ld",v); sb_put(s,b); }
static void sb_free(SB *s){ if(s->p) free(s->p); s->p=NULL; s->len=s->cap=0; }

/* JSON 字符串字面量输出（转义）。v1.13.0: 增加 len 版本，工具输出里带 NUL 时不再被截断 */
static void sb_json_strn(SB *s, const char *v, size_t n){
    sb_putc(s,'"');
    if(v) for(size_t i=0;i<n;i++){
        unsigned char c = (unsigned char)v[i];
        switch(c){
            case '"':  sb_put(s,"\\\"");  break;
            case '\\': sb_put(s,"\\\\");  break;
            case '\n': sb_put(s,"\\n");   break;
            case '\r': sb_put(s,"\\r");   break;
            case '\t': sb_put(s,"\\t");   break;
            case '\b': sb_put(s,"\\b");   break;
            case '\f': sb_put(s,"\\f");   break;
            default:
                if(c < 0x20){ char b[8]; snprintf(b,sizeof b,"\\u%04x",c); sb_put(s,b); }
                else sb_putc(s,(char)c);
        }
    }
    sb_putc(s,'"');
}
static void sb_json_str(SB *s, const char *v){
    /* 单遍走指针，不先 strlen —— tools/list 全量要转义 470KB，双遍历实测会拖慢 3 倍 */
    sb_putc(s,'"');
    if(v) for(; *v; v++){
        unsigned char c = (unsigned char)*v;
        switch(c){
            case '"':  sb_put(s,"\\\"");  break;
            case '\\': sb_put(s,"\\\\");  break;
            case '\n': sb_put(s,"\\n");   break;
            case '\r': sb_put(s,"\\r");   break;
            case '\t': sb_put(s,"\\t");   break;
            case '\b': sb_put(s,"\\b");   break;
            case '\f': sb_put(s,"\\f");   break;
            default:
                if(c < 0x20){ char b[8]; snprintf(b,sizeof b,"\\u%04x",c); sb_put(s,b); }
                else sb_putc(s,(char)c);
        }
    }
    sb_putc(s,'"');
}

static void sb_errors_by_class(SB *o){
    sb_put(o,"{\"body_too_large\":"); sb_puti(o,M?M->err_body_too_large:0);
    sb_put(o,",\"line_too_long\":"); sb_puti(o,M?M->err_line_too_long:0);
    sb_put(o,",\"bad_content_length\":"); sb_puti(o,M?M->err_bad_cl:0);
    sb_put(o,",\"method_too_long\":"); sb_puti(o,M?M->err_method_too_long:0);
    sb_put(o,",\"cl_too_large\":"); sb_puti(o,M?M->err_cl_too_large:0);
    sb_put(o,",\"bad_request_line\":"); sb_puti(o,M?M->err_bad_reqline:0);
    sb_put(o,",\"bad_origin\":"); sb_puti(o,M?M->err_bad_origin:0);
    sb_put(o,",\"bad_protocol_version\":"); sb_puti(o,M?M->err_bad_protover:0);
    sb_put(o,",\"header_mismatch\":"); sb_puti(o,M?M->err_header_mismatch:0);
    sb_put(o,",\"invalid_meta\":"); sb_puti(o,M?M->err_invalid_meta:0);
    sb_put(o,",\"empty_body\":"); sb_puti(o,M?M->err_empty_body:0);
    sb_put(o,",\"not_json\":"); sb_puti(o,M?M->err_not_json:0);
    sb_put(o,",\"invalid_name\":"); sb_puti(o,M?M->err_invalid_name:0);
    sb_put(o,",\"missing_required\":"); sb_puti(o,M?M->err_missing_required:0);
    sb_put(o,",\"unknown_method\":"); sb_puti(o,M?M->err_unknown_method:0);
    sb_put(o,",\"route_404\":"); sb_puti(o,M?M->err_route_404:0);
    sb_put(o,",\"overload_503\":"); sb_puti(o,M?M->err_overload_503:0);
    sb_put(o,",\"unknown_tool\":"); sb_puti(o,M?M->err_unknown_tool:0);
    sb_put(o,",\"upstream\":"); sb_puti(o,M?M->err_upstream:0);
    sb_put(o,",\"exec\":"); sb_puti(o,M?M->err_exec:0);
    sb_put(o,"}");
}
static void sb_latency(SB *o){
    unsigned int tmp[LAT_N];
    long tot = M ? M->lat_idx : 0;
    int n = tot < LAT_N ? (int)tot : LAT_N;
    for(int i=0;i<n;i++) tmp[i] = M->lat_ms[i];
    for(int i=1;i<n;i++){ unsigned int k=tmp[i]; int j=i-1; while(j>=0 && tmp[j]>k){ tmp[j+1]=tmp[j]; j--; } tmp[j+1]=k; }
    long p50=0,p95=0,p99=0,mx=0;
    if(n>0){
        int k50=(int)(((long)n*50+99)/100)-1; if(k50<0)k50=0; if(k50>=n)k50=n-1; p50=tmp[k50];
        int k95=(int)(((long)n*95+99)/100)-1; if(k95>=n)k95=n-1; p95=tmp[k95];
        int k99=(int)(((long)n*99+99)/100)-1; if(k99>=n)k99=n-1; p99=tmp[k99];
        mx=(long)tmp[n-1];
    }
    sb_put(o,"{\"n\":"); sb_puti(o,n);
    sb_put(o,",\"p50_ms\":"); sb_puti(o,p50);
    sb_put(o,",\"p95_ms\":"); sb_puti(o,p95);
    sb_put(o,",\"p99_ms\":"); sb_puti(o,p99);
    sb_put(o,",\"max_ms\":"); sb_puti(o,mx);
    sb_put(o,"}");
}

/* ============================================================
 * JSON 扫描器（嵌套感知的最小实现）
 * ============================================================ */
static const char *skip_ws(const char *p, const char *e){
    while(p<e && (*p==' '||*p=='\t'||*p=='\n'||*p=='\r')) p++;
    return p;
}

/* 跳过一个 JSON 值，返回值末尾之后的位置 */
static const char *skip_value(const char *p, const char *e){
    p = skip_ws(p,e);
    if(p>=e) return p;
    if(*p=='"'){
        p++;
        while(p<e){
            if(*p=='\\'){ p+=2; continue; }
            if(*p=='"'){ return p+1; }
            p++;
        }
        return p;
    }
    if(*p=='{' || *p=='['){
        char open=*p, close=(open=='{')?'}':']';
        int d=0;
        while(p<e){
            if(*p=='"'){
                p++;
                while(p<e){ if(*p=='\\'){p+=2;continue;} if(*p=='"')break; p++; }
                if(p<e) p++;
                continue;
            }
            if(*p==open) d++;
            else if(*p==close){ d--; p++; if(d==0) return p; continue; }
            p++;
        }
        return p;
    }
    /* 数字 / true / false / null */
    while(p<e && *p!=',' && *p!='}' && *p!=']' && *p!=' ' && *p!='\t' && *p!='\n' && *p!='\r') p++;
    return p;
}

/* 在对象第一层成员中找 key 的原始值（逐成员整值跳过，绝不误中嵌套键） */
static int json_find(const char *obj, const char *e, const char *key, const char **vs, size_t *vl){
    size_t kl = strlen(key);
    const char *p = skip_ws(obj,e);
    if(p<e && *p=='{') p++;
    while(p < e){
        p = skip_ws(p,e);
        if(p>=e || *p=='}') return 0;
        if(*p=='"'){
            const char *ks = ++p;
            while(p<e){ if(*p=='\\'){p+=2;continue;} if(*p=='"')break; p++; }
            size_t kl2 = (size_t)(p-ks);
            if(p<e) p++;
            p = skip_ws(p,e);
            if(p<e && *p==':'){
                p++;
                const char *v = skip_ws(p,e);
                p = skip_value(p,e);
                if(kl2==kl && strncmp(ks,key,kl)==0){ *vs=v; *vl=(size_t)(p-v); return 1; }
                p = skip_ws(p,e);
                if(p<e && *p==',') p++;
            } else {
                p = skip_value(p,e);
                p = skip_ws(p,e);
                if(p<e && *p==',') p++;
            }
        } else {
            p = skip_value(p,e);
            p = skip_ws(p,e);
            if(p<e && *p==',') p++;
        }
    }
    return 0;
}

/* 把带引号的 JSON 字符串 token 解码为 C 字符串（malloc，调用方 free） */
static char *json_unescape_n(const char *v, size_t vl, size_t *outlen){
    const char *e = v + vl;
    v = skip_ws(v,e);
    if(v>=e || *v!='"') return NULL;
    v++;
    SB s; sb_init(&s);
    while(v<e && *v!='"'){
        if(*v=='\\' && v+1<e){
            v++;
            switch(*v){
                case 'n': sb_putc(&s,'\n'); break;
                case 'r': sb_putc(&s,'\r'); break;
                case 't': sb_putc(&s,'\t'); break;
                case 'b': sb_putc(&s,'\b'); break;
                case 'f': sb_putc(&s,'\f'); break;
                case '/': sb_putc(&s,'/');  break;
                case '"': sb_putc(&s,'"');  break;
                case '\\': sb_putc(&s,'\\'); break;
                case 'u': {
                    if(v+4<e){
                        char h[5]; memcpy(h,v+1,4); h[4]=0;
                        unsigned cp = (unsigned)strtoul(h,NULL,16);
                        v += 4;
                        if(cp<0x80){ sb_putc(&s,(char)cp); }
                        else if(cp<0x800){
                            sb_putc(&s,(char)(0xC0|(cp>>6)));
                            sb_putc(&s,(char)(0x80|(cp&0x3F)));
                        } else {
                            sb_putc(&s,(char)(0xE0|(cp>>12)));
                            sb_putc(&s,(char)(0x80|((cp>>6)&0x3F)));
                            sb_putc(&s,(char)(0x80|(cp&0x3F)));
                        }
                    }
                    break;
                }
                default: sb_putc(&s,*v);
            }
            v++;
        } else { sb_putc(&s,*v); v++; }
    }
    if(outlen) *outlen = s.len;          /* v1.13.1 (A-P3-07): 解码结果可含内嵌 NUL，长度从这里取，不能 strlen */
    return s.p;
}
static char *json_unescape(const char *v, size_t vl){ size_t n=0; return json_unescape_n(v,vl,&n); }

/* 顶层 key → 解码后的 C 字符串 */
static int json_str(const char *obj, const char *e, const char *key, char *out, size_t n){
    const char *v; size_t vl;
    if(!json_find(obj,e,key,&v,&vl)) return 0;
    char *s = json_unescape(v,vl);
    if(!s) return 0;
    snprintf(out,n,"%s",s);
    free(s);
    return 1;
}

/* 顶层 key → 原始 token（不转义，用于回显 id / 原样转发） */
static int json_raw(const char *obj, const char *e, const char *key, char *out, size_t n){
    const char *v; size_t vl;
    if(!json_find(obj,e,key,&v,&vl)) return 0;
    if(vl>=n) vl = n-1;
    memcpy(out,v,vl); out[vl]=0;
    return 1;
}

static int json_int(const char *obj, const char *e, const char *key, int def){
    const char *v; size_t vl;
    if(!json_find(obj,e,key,&v,&vl)) return def;
    char b[32]; size_t n = vl<31?vl:31;
    memcpy(b,v,n); b[n]=0;
    return atoi(b);
}/* ============================================================
 * 工具注册表（与 Java 内核同源：JSON 薄壳 + legacy 目录）
 * ============================================================ */
typedef struct { char *name, *cat, *desc, *params, *required, *cmd; int timeout; int ro_hint;
                 unsigned long long mk_name[4], mk_cat[4], mk_desc[4]; } Tool;
/* v1.17.0 (S4): 字节存在性位图（256 bit）——用于 kernel/search 保守预滤，不改变评分语义 */
static void sr_mask_build(unsigned long long mk[4], const char *s){
    mk[0]=mk[1]=mk[2]=mk[3]=0;
    if(!s) return;
    for(const unsigned char *p=(const unsigned char*)s; *p; p++){
        unsigned char c=*p, l=(unsigned char)tolower(c);
        mk[c>>6] |= 1ULL<<(c&63);
        mk[l>>6] |= 1ULL<<(l&63);
    }
}
static void sr_mask_need(unsigned long long need[4], const char *s, size_t n){
    need[0]=need[1]=need[2]=need[3]=0;
    for(size_t i=0;i<n;i++){ unsigned char c=(unsigned char)s[i]; need[c>>6] |= 1ULL<<(c&63); }
}
static int sr_mask_sub(const unsigned long long need[4], const unsigned long long a[4], const unsigned long long b[4], const unsigned long long c[4]){
    for(int w=0;w<4;w++){ unsigned long long uni=a[w]|b[w]|c[w]; if((uni & need[w]) != need[w]) return 0; }
    return 1;
}
static Tool *TL = NULL; static int TN = 0, TCAP = 0;

/* 261128修: 工具名合法性校验 —— 防止畸形 name(超长/穿越/空白/非ASCII)被转发上游
 * 8790 对畸形 name 无响应会挂起 UP_TIMEOUT(180s)，把 8788 拖死(selftest 超时根因) */
static int name_valid(const char *name){
    if(!name || !*name) return 0;
    size_t n = 0;
    for(const char *p = name; *p; p++){
        n++;
        if(n > 128) return 0;                      /* 超长(插件最长43字节, 128够用) */
        unsigned char c = (unsigned char)*p;
        if((c>='a'&&c<='z') || (c>='A'&&c<='Z') || (c>='0'&&c<='9') || c=='_' || c=='-') continue;
        return 0;                                   /* 含 / . 空格 或非ASCII 等非法字符 */
    }
    return n > 0 && n <= 128;
}

/* v1.10.0: 注册表哈希索引（开放寻址，FNV-1a），reg_find O(1) */
static int *RH = NULL; static int RH_CAP = 0;
static unsigned hash_str(const char *s){
    unsigned h = 2166136261u;
    for(const unsigned char *p=(const unsigned char*)s; p && *p; p++){ h ^= *p; h *= 16777619u; }
    return h;
}
static void rh_rehash(int newcap){
    if(newcap < 64) newcap = 64;
    int *nrh = (int*)malloc(sizeof(int)*(size_t)newcap);
    if(!nrh) return;
    for(int i=0;i<newcap;i++) nrh[i] = -1;
    unsigned mask = (unsigned)(newcap-1);
    for(int i=0;i<TN;i++){
        unsigned h = hash_str(TL[i].name) & mask;
        while(nrh[h]!=-1) h = (h+1) & mask;
        nrh[h] = i;
    }
    free(RH); RH = nrh; RH_CAP = newcap;
}
static void rh_insert(int idx){
    if(!TL || idx<0 || idx>=TN) return;
    if(!RH || RH_CAP==0 || TN*2 >= RH_CAP){
        int nc = RH_CAP ? RH_CAP*2 : 1024;
        while(nc < TN*3) nc *= 2;
        rh_rehash(nc);
        return;
    }
    unsigned mask = (unsigned)(RH_CAP-1);
    unsigned h = hash_str(TL[idx].name) & mask;
    while(RH[h]!=-1) h = (h+1) & mask;
    RH[h] = idx;
}
static Tool *reg_find(const char *name){
    if(!name) return NULL;
    if(!RH || RH_CAP==0){
        for(int i=0;i<TN;i++) if(strcmp(TL[i].name,name)==0) return &TL[i];
        return NULL;
    }
    unsigned mask = (unsigned)(RH_CAP-1);
    unsigned h = hash_str(name) & mask;
    for(int probe=0; probe<RH_CAP; probe++){
        int i = RH[h];
        if(i<0) return NULL;
        if(i<TN && strcmp(TL[i].name,name)==0) return &TL[i];
        h = (h+1) & mask;
    }
    return NULL;
}

/* v1.7.0: 必填参数「存在性」校验（只看 key 在不在，空串算给了） */
static int req_missing(const char *ar, size_t al, const char *required, char *miss, size_t msz){
    if(!required || !*required || msz < 2) return 0;
    char *rt = strdup(required);
    if(!rt) return 0;
    char *sp = NULL; int n = 0;
    miss[0] = 0;
    for(char *k = strtok_r(rt, ", ", &sp); k; k = strtok_r(NULL, ", ", &sp)){
        const char *vs = NULL; size_t vl = 0;
        int have = (ar && al > 1) ? json_find(ar, ar + al, k, &vs, &vl) : 0;
        if(!have){
            size_t m = strlen(miss);
            if(n && m < msz - 1){ miss[m] = ','; miss[m+1] = 0; m++; }
            if(m < msz - 1) snprintf(miss + m, msz - m, "%s", k);
            n++;
        }
    }
    free(rt);
    return n;
}

static void reg_add_ex(const char *name,const char *cat,const char *desc,
                    const char *params,const char *required,const char *cmd,int timeout,int ro_hint);
static void reg_add(const char *name,const char *cat,const char *desc,
                    const char *params,const char *cmd,int timeout){
    reg_add_ex(name,cat,desc,params,"",cmd,timeout,0);
}

static void reg_add_ex(const char *name,const char *cat,const char *desc,
                    const char *params,const char *required,const char *cmd,int timeout,int ro_hint){
    if(!name || !*name || !cmd || !*cmd) return;
    if(reg_find(name)) return;                /* 先到先得，与 Java Registry.register 同语义 */
    if(TN==TCAP){
        TCAP = TCAP ? TCAP*2 : 256;
        Tool *ntl = (Tool*)realloc(TL,(size_t)TCAP*sizeof(Tool));
        if(!ntl) return;               /* v1.12.0 (审计 F-P2-09): 失败保留原表，不泄漏 */
        TL = ntl;
    }
    Tool *t = &TL[TN++];
    t->name   = strdup(name);
    t->cat    = strdup(cat && *cat ? cat : "Legacy");
    t->desc   = strdup(desc ? desc : "");
    t->params = strdup(params ? params : "");
    t->required = strdup(required ? required : "");
    t->cmd    = strdup(cmd);
    t->timeout= timeout>0 ? timeout : 60000;
    t->ro_hint= ro_hint?1:0;
    sr_mask_build(t->mk_name, t->name); sr_mask_build(t->mk_cat, t->cat); sr_mask_build(t->mk_desc, t->desc);
    rh_insert(TN-1);
}

static void reg_clear(void){
    for(int i=0;i<TN;i++){
        free(TL[i].name); free(TL[i].cat); free(TL[i].desc); free(TL[i].params); free(TL[i].required); free(TL[i].cmd);
    }
    TN = 0;
    if(RH) for(int i=0;i<RH_CAP;i++) RH[i] = -1;
}

static char *read_file(const char *path, size_t *len){
    int fd = open(path,O_RDONLY);
    if(fd<0) return NULL;
    struct stat st;
    if(fstat(fd,&st)<0 || st.st_size<=0 || st.st_size>(4u*1024*1024)){ close(fd); return NULL; }
    char *b = (char*)malloc((size_t)st.st_size+1);
    if(!b){ close(fd); return NULL; }
    ssize_t rd=0, n;
    while(rd<st.st_size && (n=read(fd,b+rd,st.st_size-rd))>0) rd+=n;
    close(fd);
    b[rd]=0;
    if(len) *len=(size_t)rd;
    return b;
}

/* 载入单个 JSON 薄壳工具；返回 1=成功 */
static int load_tool_json(const char *path){
    size_t l; char *j = read_file(path,&l);
    if(!j) return 0;
    const char *e = j+l;
    static char name[512], cat[256], desc[8192], params[16384], cmd[131072];
    int ok = 0;
    if(json_str(j,e,"name",name,sizeof name) && json_str(j,e,"cmd",cmd,sizeof cmd)){
        if(!json_str(j,e,"cat",cat,sizeof cat))    cat[0]=0;
        if(!json_str(j,e,"desc",desc,sizeof desc)) snprintf(desc,sizeof desc,"动态工具");
        if(!json_str(j,e,"params",params,sizeof params)) params[0]=0;
        static char required[1024];
        if(!json_str(j,e,"required",required,sizeof required)) required[0]=0;
        int ro_hint=0; { const char *av=NULL; size_t al=0; const char *v=NULL; size_t vl=0;
            if(json_find(j,e,"annotations",&av,&al) && al>1 && json_find(av,av+al,"readOnlyHint",&v,&vl) && vl==4 && !strncmp(v,"true",4)) ro_hint=1; }
        reg_add_ex(name,cat,desc,params,required,cmd,json_int(j,e,"timeoutMs",60000),ro_hint);
        ok = 1;
    }
    free(j);
    return ok;
}

/* 目录扫描载入（按文件名排序，保证加载顺序稳定可复现） */
static int load_dir(const char *dir){
    DIR *d = opendir(dir);
    if(!d) return 0;
    struct dirent *de;
    char **names = NULL; int nn = 0, cap = 0;
    while((de = readdir(d))){
        size_t l = strlen(de->d_name);
        if(l<6 || strcmp(de->d_name+l-5,".json")!=0) continue;
        if(nn==cap){ cap = cap? cap*2 : 64; names=(char**)realloc(names,(size_t)cap*sizeof(char*)); }
        names[nn++] = strdup(de->d_name);
    }
    closedir(d);
    for(int i=1;i<nn;i++){                       /* 插入排序 */
        char *k = names[i]; int j = i-1;
        while(j>=0 && strcmp(names[j],k)>0){ names[j+1]=names[j]; j--; }
        names[j+1] = k;
    }
    char path[1024];
    int n = 0;
    for(int i=0;i<nn;i++){
        snprintf(path,sizeof path,"%s/%s",dir,names[i]);
        n += load_tool_json(path);
        free(names[i]);
    }
    free(names);
    return n;
}

static void pilot_register(void);   /* LemonPilot 内建原生工具（定义见后） */
static void registry_load(void){
    int a = load_dir(PLUGIN_DIR);
    int b = load_dir(LEGACY_DIR);
    pilot_register();
    g_reg_gen++;                     /* v1.12.0: 让 tools/list 缓存重建 */
    fprintf(stderr,"[lemoncore] registry: plugins=%d legacy=%d total=%d\n",a,b,TN);
}/* ============================================================
 * 参数收集 / 命令构造 / 执行器
 * ============================================================ */
typedef struct { char *k; char *v; } Arg;
#define MAXARGS 64
static Arg g_args[MAXARGS];
static int  g_nargs = 0;

static void args_reset(void){
    for(int i=0;i<g_nargs;i++){ free(g_args[i].k); free(g_args[i].v); }
    g_nargs = 0;
}

/* 收集 arguments 对象的第一层成员（值统一转 C 字符串） */
static void args_collect(const char *aobj, size_t alen){
    args_reset();
    const char *e = aobj + alen;
    const char *p = skip_ws(aobj,e);
    if(p<e && *p=='{') p++;
    while(p<e && g_nargs<MAXARGS){
        p = skip_ws(p,e);
        if(p>=e || *p=='}') break;
        if(*p!='"'){
            p = skip_value(p,e);
            p = skip_ws(p,e);
            if(p<e && *p==',') p++;
            continue;
        }
        const char *ks = ++p;
        while(p<e){ if(*p=='\\'){p+=2;continue;} if(*p=='"')break; p++; }
        size_t kl = (size_t)(p-ks);
        if(p<e) p++;
        p = skip_ws(p,e);
        if(p<e && *p==':'){
            p++;
            const char *vs = skip_ws(p,e);
            p = skip_value(p,e);
            Arg *a = &g_args[g_nargs++];
            a->k = (char*)malloc(kl+1);
            memcpy(a->k,ks,kl); a->k[kl]=0;
            if(vs<p && *vs=='"'){
                char *u = json_unescape(vs,(size_t)(p-vs));
                a->v = u ? u : strdup("");
            } else {
                size_t vl = (size_t)(p-vs);
                if(vl>65536) vl=65536;
                a->v = (char*)malloc(vl+1);
                memcpy(a->v,vs,vl); a->v[vl]=0;
            }
            p = skip_ws(p,e);
            if(p<e && *p==',') p++;
        } else {
            p = skip_value(p,e);
            p = skip_ws(p,e);
            if(p<e && *p==',') p++;
        }
    }
}

/* 模板 $param 替换（最长 key 优先 + 词边界检查，值按 Shell.q 单引号转义） */
static void subst_cmd(const char *tpl, SB *out){
    const char *p = tpl;
    while(*p){
        if(*p=='$'){
            int best = -1; size_t bestlen = 0;
            for(int i=0;i<g_nargs;i++){
                size_t kl = strlen(g_args[i].k);
                if(kl<=bestlen) continue;
                if(strncmp(p+1,g_args[i].k,kl)!=0) continue;
                char nx = p[1+kl];
                if(nx==0 || !(isalnum((unsigned char)nx)||nx=='_')){ best=i; bestlen=kl; }
            }
            if(best>=0){
                sb_putc(out,'\'');
                for(const char *q=g_args[best].v; *q; q++){
                    if(*q=='\'') sb_put(out,"'\\''");
                    else sb_putc(out,*q);
                }
                sb_putc(out,'\'');
                p += 1+bestlen;
            } else { sb_putc(out,*p); p++; }
        } else { sb_putc(out,*p); p++; }
    }
}

/* ============================================================
 * v1.12.0 · 常驻执行器 execd（本轮主线的结构性改造）
 * ------------------------------------------------------------
 * 起因（v1.11.0 实测）：本地工具每次调用都要 fork + exec /system/bin/sh，
 *   `sh -c true`            = 7.0 ms
 *   `sh -c cat /proc/...`   = 12.3 ms
 * 也就是 7 ms 花在 toybox sh 的加载与启动上，业务命令只占剩下的部分。
 * 唯一能把这块彻底省掉的办法：让 sh 一直活着。
 *
 * 形态：本二进制多一种运行模式 `lemoncore --execd`，独立进程（双 fork 脱离父进程，
 *       flock 单实例），持有一个 unix socket + N 个长期存活的 sh worker。
 *      fork-per-connection 的连接子进程只需 connect + write + read，
 *      命令交给常驻 sh 执行 —— 每次调用省掉 exec 与动态链接。
 *
 * 协议（二进制安全，长度前缀，不用分隔符，输出里出现什么都不影响）：
 *      C→S : "<timeout_ms> <cmdlen>\n" + cmdlen 字节
 *            cmdlen == 0 → 只查池状态（回 JSON）
 *      S→C : "<exit> <flags> <outlen>\n" + outlen 字节
 *            exit : 命令退出码 | 124=超时 | 125=无法回收 | -9=worker 死亡
 *                   | -999=池忙（请回退） | -998=协议错（请回退）
 *            flags: bit0=输出被截断(>1MB)  bit1=超时
 *
 * 隔离（三条硬保证）：
 *   1) 每条命令在 sh 里以子 shell 执行：`( eval '<cmd>' )`，不污染常驻 shell 的状态
 *      （cd / set / trap / exit 都只影响子 shell，语义与 sh -c 一致）。
 *   2) stdout+stderr 重定向到本次请求专属的临时文件，命令遗留的后台进程
 *      再写也只会写进这个（已 unlink 的）文件，绝不污染后续请求的输出。
 *   3) 超时 / worker 异常一律 kill 整个 worker 进程组并原地重生，
 *      调用方拿到 124 或回退，绝不会被挂住。
 *
 * 回退：socket 不存在 / 池忙 / 协议异常 → 立刻返回失败，调用方退回 v1.11 的
 *      run_sh。所以 execd 只是"加速层"，关掉它也必须是完全正确的内核
 *      （环境变量 LEMON_NO_EXEC=1 即全局禁用，用于对比与排障）。
 * ============================================================ */
static int write_all(int fd, const char *b, size_t n);
static long now_us(void){ struct timespec ts; clock_gettime(CLOCK_MONOTONIC,&ts); return ts.tv_sec*1000000L + ts.tv_nsec/1000L; }

#define EXECD_MAXW      8
#define EXECD_DEFW      4
#define EXECD_IDLE_MS   900000L      /* 空闲 15 分钟自退，第一次调用自动拉起 */
#define EXECD_MAXCMD    65536        /* 单条命令上限，超过直接走 run_sh */
#define EXECD_MAXOUT    (1024*1024)  /* 执行器返回上限，超过标记截断（工具层还会再裁到 4096） */
#define EXECD_MAXCONN   64
#define EXECD_GRACE_MS  300          /* 命令截止后的收发/回收余量，冷热 worker 一致 */
#define EXECD_BUSY      (-999L)
#define EXECD_BADPROTO  (-998L)
#define EXECD_DEAD      (-9L)

static char g_exdir[160] = "";
static char g_exsock[192] = "";

static const char *execd_dir(void){
    if(g_exdir[0]) return g_exdir;
    const char *ev = getenv("LEMON_EXECD_DIR");
    if(ev && *ev) snprintf(g_exdir,sizeof g_exdir,"%s",ev);
    else if(access("/data/lemonbrain",F_OK)==0) snprintf(g_exdir,sizeof g_exdir,"/data/lemonbrain/run");
    else if(access("/data/local/tmp",F_OK)==0) snprintf(g_exdir,sizeof g_exdir,"/data/local/tmp/lemon_run");
    else snprintf(g_exdir,sizeof g_exdir,"/tmp/lemon_run");
    return g_exdir;
}
/* 套接字名带内核版本：换二进制后绝不会连到上一版残留的 daemon（旧 daemon 自己空闲退出） */
static const char *execd_sock_path(void){
    execd_dir();
    if(!g_exsock[0]) snprintf(g_exsock,sizeof g_exsock,"%s/execd_v%s.sock",g_exdir,CORE_VER);
    return g_exsock;
}
/* 真机是 /system/bin/sh；本地 Linux 跑测试时用 /bin/sh（换的是同一个 toybox/bash 逻辑） */
static const char *sh_path(void){
    static const char *p = NULL;
    if(!p){
        const char *ev = getenv("LEMON_SH");
        if(ev && *ev && access(ev,X_OK)==0) p = ev;
        else if(access("/system/bin/sh",X_OK)==0) p = "/system/bin/sh";
        else if(access("/bin/sh",X_OK)==0) p = "/bin/sh";
        else p = "/system/bin/sh";
    }
    return p;
}
static void ex_log(const char *fmt, ...){
    const char *p = getenv("LEMON_EXECD_LOG");
    if(!p || !*p) return;
    FILE *f = fopen(p,"a");
    if(!f) return;
    va_list ap; va_start(ap,fmt); vfprintf(f,fmt,ap); va_end(ap);
    fputc('\n',f); fclose(f);
}

/* ---------------- 服务端：worker 池 ---------------- */
/* v1.12.0 修订：输出不再落临时文件。
 * 真机实测 /data（FBE f2fs）上 create+write+read 一个文件要 7 ms、touch+unlink 要 13 ms，
 * 光这一项就把省下的 sh 启动成本全吃光（首版实测 execd 15.3ms 反而慢于 run_sh 11.6ms）。
 * 现在每个 worker 开三条管道：
 *   ctl（daemon→worker stdin） / out（worker fd1+fd2 输出） / res（worker fd3 只回退出码）
 * 退出码单独走 res 管道，输出走 out 管道，两者天然定界，不需要分隔符，
 * 也不会像"文件"方案那样把后台残留进程的输出写进后续请求。 */
typedef struct { pid_t pid; int ctl; int rfd; int res; int busy; int conn; long born_ms; long uses; } ExW;
static ExW  g_exw[EXECD_MAXW];
static int  g_exn = 0, g_ex_target = EXECD_DEFW;
static long g_ex_hits=0, g_ex_fb=0, g_ex_tmo=0, g_ex_restart=0, g_ex_start=0;

static void ex_cloexec(int fd){ int f=fcntl(fd,F_GETFD,0); if(f>=0) fcntl(fd,F_SETFD,f|FD_CLOEXEC); }
static void ex_nonblock(int fd){ int f=fcntl(fd,F_GETFL,0); if(f>=0) fcntl(fd,F_SETFL,f|O_NONBLOCK); }

static int ex_spawn_into(int slot){
    if(slot<0 || slot>=EXECD_MAXW) return -1;
    int c[2], o[2], r[2];
    if(pipe(c)<0) return -1;
    if(pipe(o)<0){ close(c[0]); close(c[1]); return -1; }
    if(pipe(r)<0){ close(c[0]); close(c[1]); close(o[0]); close(o[1]); return -1; }
    pid_t pid = fork();
    if(pid<0){ close(c[0]);close(c[1]);close(o[0]);close(o[1]);close(r[0]);close(r[1]); return -1; }
    if(pid==0){
        /* 先把要留的源 fd 搬到 20 号以上，避免 dup2 之间互相踩 */
        int c0 = fcntl(c[0],F_DUPFD,20);
        int o1 = fcntl(o[1],F_DUPFD,20);
        int r1 = fcntl(r[1],F_DUPFD,20);
        close(c[0]); close(c[1]); close(o[0]); close(o[1]); close(r[0]); close(r[1]);
        if(c0<0 || o1<0 || r1<0) _exit(127);
        dup2(c0,0); dup2(o1,1); dup2(o1,2); dup2(r1,3);
        close(c0); close(o1); close(r1);
        setsid();
        execl(sh_path(),"sh",(char*)NULL);
        _exit(127);
    }
    setpgid(pid,pid);              /* 与子进程 setsid 双保险：kill(-pid) 一定能收干净 */
    close(c[0]); close(o[1]); close(r[1]);
    ex_cloexec(c[1]); ex_cloexec(o[0]); ex_cloexec(r[0]);
    ex_nonblock(o[0]);             /* 读端一律非阻塞：daemon 单线程状态机，绝不阻塞在某个 worker 上 */
    ex_nonblock(r[0]);
    ExW *w = &g_exw[slot];
    w->pid=pid; w->ctl=c[1]; w->rfd=o[0]; w->res=r[0];
    w->busy=0; w->conn=-1; w->born_ms=now_ms(); w->uses=0;
    return slot;
}
static void ex_slot_kill(int i){
    if(i<0 || i>=g_exn) return;
    ExW *w = &g_exw[i];
    if(w->pid > 0){
        kill(-w->pid, SIGKILL);
        kill(w->pid, SIGKILL);
        for(int k=0;k<50;k++){
            int st; pid_t r = waitpid(w->pid,&st,WNOHANG);
            if(r==w->pid || (r<0 && errno==ECHILD)) break;
            usleep(2000);
        }
    }
    if(w->ctl>=0) close(w->ctl);
    if(w->rfd>=0) close(w->rfd);
    if(w->res>=0) close(w->res);
    w->pid=0; w->ctl=-1; w->rfd=-1; w->res=-1; w->busy=0; w->conn=-1;
}
static void ex_pool_ensure(void){
    while(g_exn < g_ex_target){
        if(ex_spawn_into(g_exn) < 0) break;
        g_exn++;
    }
}
static void ex_stats(SB *o){
    int busy=0;
    for(int i=0;i<g_exn;i++) if(g_exw[i].busy) busy++;
    sb_put(o,"{\"running\":true,\"workers\":");   sb_puti(o,g_exn);
    sb_put(o,",\"target\":");                    sb_puti(o,g_ex_target);
    sb_put(o,",\"busy\":");                      sb_puti(o,busy);
    sb_put(o,",\"hits\":");                      sb_puti(o,g_ex_hits);
    sb_put(o,",\"fallback\":");                  sb_puti(o,g_ex_fb);
    sb_put(o,",\"timeouts\":");                  sb_puti(o,g_ex_tmo);
    sb_put(o,",\"restarts\":");                  sb_puti(o,g_ex_restart);
    sb_put(o,",\"uptime_s\":");                  sb_puti(o, g_ex_start ? (now_ms()-g_ex_start)/1000 : 0);
    sb_put(o,",\"sh\":");                        sb_json_str(o, sh_path());
    sb_put(o,",\"io\":\"pipe3\"");
    sb_put(o,",\"mode\":\"resident\"}");
}

/* ---------------- 服务端：连接状态机（异步，长命令不阻塞别人） ---------------- */
enum { EXC_FREE=0, EXC_REQ=1, EXC_RUN=2 };
typedef struct {
    int fd, state, wid;
    long tmo, deadline;
    char *rb; size_t rlen, rcap;      /* 请求缓冲 */
    size_t clen, hv;                  /* 命令长度 / 头长度 */
    SB ob;                            /* 命令输出（≤ EXECD_MAXOUT） */
    int obtrunc, code;
} ExC;
static ExC g_exc[EXECD_MAXCONN];

static int ex_send(int fd, long code, int flags, const char *body, size_t blen){
    /* 连接在读请求阶段是非阻塞的；写响应（可能到 1MB）必须切回阻塞，
     * 否则 send buffer 一满就 EAGAIN，客户端只收到半个响应体。 */
    int fl = fcntl(fd,F_GETFL,0);
    if(fl >= 0 && (fl & O_NONBLOCK)) fcntl(fd,F_SETFL, fl & ~O_NONBLOCK);
    char h[80];
    int hl = snprintf(h,sizeof h,"%ld %d %zu\n", code, flags, blen);
    if(write_all(fd,h,(size_t)hl) < 0) return -1;
    if(blen && write_all(fd,body,blen) < 0) return -1;
    return 0;
}
static void exc_reset(int i){
    ExC *c = &g_exc[i];
    if(c->fd >= 0){ shutdown(c->fd,SHUT_RDWR); close(c->fd); }
    free(c->rb);
    sb_free(&c->ob);
    if(c->wid>=0 && c->wid<g_exn){ g_exw[c->wid].busy=0; g_exw[c->wid].conn=-1; }
    memset(c,0,sizeof *c);
    c->fd=-1; c->wid=-1; c->state=EXC_FREE;
}
static void exc_abort(int i, long code){
    ExC *c = &g_exc[i];
    if(c->fd >= 0) ex_send(c->fd, code, 0, "", 0);
    exc_reset(i);
}
static void exc_timeout(int i){
    ExC *c = &g_exc[i];
    int w = c->wid;
    if(w>=0 && w<g_exn){
        ex_slot_kill(w); ex_spawn_into(w);
        g_ex_restart++; g_ex_tmo++;
        ex_log("timeout: worker %d killed+respawned", w);
    }
    if(c->fd>=0) ex_send(c->fd, 124, 2, "", 0);
    exc_reset(i);
}

/* 把 worker 输出管道里现成的数据全部读进 c->ob（非阻塞，读到 EAGAIN 为止） */
static void exc_suck(int i){
    ExC *c = &g_exc[i];
    if(c->wid<0 || c->wid>=g_exn) return;
    ExW *w = &g_exw[c->wid];
    char buf[16384];
    for(int guard=0; guard<4096; guard++){
        ssize_t n = read(w->rfd, buf, sizeof buf);
        if(n > 0){
            size_t cap = EXECD_MAXOUT;
            size_t take = (size_t)n;
            if(c->ob.len >= cap){ c->obtrunc = 1; continue; }
            if(c->ob.len + take > cap){ take = cap - c->ob.len; c->obtrunc = 1; }
            sb_putn(&c->ob, buf, take);
            continue;
        }
        if(n < 0 && errno==EINTR) continue;
        break;                          /* EAGAIN 或 EOF */
    }
}

/* 解析请求头/命令体；返回 1=已处理完（发响应或中止），0=还需更多数据 */
static int exc_parse(int i){
    ExC *c = &g_exc[i];
    size_t scan = c->rlen < 96 ? c->rlen : 96;
    char *nl = (char*)memchr(c->rb,'\n',scan);
    if(!nl){
        if(c->rlen >= 96){ exc_abort(i, EXECD_BADPROTO); return 1; }
        return 0;
    }
    long tmo = 0, cl = -1;
    char keep = *nl; *nl = 0;
    int got = sscanf(c->rb,"%ld %ld",&tmo,&cl);
    *nl = keep;
    if(got != 2 || cl < 0){ exc_abort(i, EXECD_BADPROTO); return 1; }
    c->hv   = (size_t)(nl - c->rb) + 1;
    c->clen = (size_t)cl;
    if(c->clen > EXECD_MAXCMD){ exc_abort(i, EXECD_BADPROTO); return 1; }
    if(c->rlen < c->hv + c->clen) return 0;

    if(tmo < 0){ exc_abort(i, EXECD_BADPROTO); return 1; }   /* 负数超时直接拒 */
    c->tmo = tmo < 100 ? 100 : (tmo > 3600000 ? 3600000 : tmo);

    /* 池状态查询 */
    if(c->clen == 0){
        SB js; sb_init(&js);
        ex_stats(&js);
        ex_send(c->fd, 0, 0, js.p, js.len);
        sb_free(&js);
        exc_reset(i);
        return 1;
    }
    /* 后台符（& / nohup / setsid / disown）会让输出在命令结束后继续冒出来，
     * 污染同一 worker 的下一条请求 —— 这类命令直接让调用方走 run_sh。 */
    {
        /* 只认真正把命令丢到后台的 `&`：`&&`、`>&`、`<&`、`&>`、引号内、转义后的都不算。
         * v1.12.0 修正：以前见到任何 & 就回退，导致 `... 2>&1` / `a && b` 全部走 run_sh。 */
        const char *q = c->rb + c->hv, *qe = q + c->clen;
        int bg = 0;
        for(const char *p=q; p<qe && !bg; p++){
            char ch = *p;
            if(ch=='\\'){ p++; continue; }
            if(ch=='\''){ for(p++; p<qe && *p!='\''; p++){} continue; }
            if(ch=='"'){ for(p++; p<qe && *p!='"'; p++){ if(*p=='\\') p++; } continue; }
            if(ch=='&'){
                char nx = (p+1<qe) ? p[1] : 0;
                char pv = (p>q) ? p[-1] : 0;
                if(nx=='&'){ p++; continue; }            /* && 逻辑与 */
                if(pv=='>' || pv=='<'){ continue; }       /* >& / <& 重定向 */
                if(nx=='>'){ continue; }                  /* &> 重定向 */
                bg = 1;
            }
        }
        if(bg){ g_ex_fb++; ex_send(c->fd, EXECD_BUSY, 0, "", 0); exc_reset(i); return 1; }
    }
    int w = -1;
    for(int k=0;k<g_exn;k++){
        if(g_exw[k].pid>0 && !g_exw[k].busy && g_exw[k].ctl>=0){ w = k; break; }
    }
    if(w < 0){
        g_ex_fb++;
        ex_send(c->fd, EXECD_BUSY, 0, "", 0);
        exc_reset(i);
        return 1;
    }
    /* 命令：子 shell 里 eval（状态不污染常驻 shell），输出→fd1，退出码→fd3 */
    SB cm; sb_init(&cm);
    sb_put(&cm,"( eval '");
    for(size_t k=0;k<c->clen;k++){
        char ch = c->rb[c->hv + k];
        if(ch=='\'') sb_put(&cm,"'\\''");
        else if(ch) sb_putc(&cm,ch);
    }
    sb_put(&cm,"' ) </dev/null 2>&1; printf '%d\\n' \"$?\" >&3\n");

    if(write_all(g_exw[w].ctl, cm.p, cm.len) < 0){
        sb_free(&cm);
        ex_slot_kill(w); ex_spawn_into(w); g_ex_restart++;
        ex_log("write to worker %d failed, respawned", w);
        ex_send(c->fd, EXECD_DEAD, 0, "", 0);
        exc_reset(i);
        return 1;
    }
    sb_free(&cm);
    c->wid = w;
    c->state = EXC_RUN;
    {   /* 宽限：冷 worker 要算上 sh 预热，热 worker 只留一点余量 */
        /* 只留一点收发余量：以前冷 worker 给 2000ms 宽限，会把 500ms 预算的命令
         * 拖到 2s 才回，超时语义被打破（对抗测试 13/20 逃逸）。*/
        c->deadline = now_ms() + c->tmo + EXECD_GRACE_MS;
    }
    g_exw[w].busy = 1; g_exw[w].conn = i; g_exw[w].uses++;
    g_ex_hits++;
    return 1;
}

static void exc_progress(int i){
    ExC *c = &g_exc[i];
    for(;;){
        if(c->rlen + 1 >= c->rcap){
            if(c->rcap >= EXECD_MAXCMD + 256){ exc_abort(i, EXECD_BADPROTO); return; }
            size_t nc = c->rcap ? c->rcap*2 : 8192;
            if(nc > EXECD_MAXCMD + 256) nc = EXECD_MAXCMD + 256;
            char *np = (char*)realloc(c->rb, nc);
            if(!np){ exc_abort(i, EXECD_BADPROTO); return; }
            c->rb = np; c->rcap = nc;
        }
        ssize_t n = read(c->fd, c->rb + c->rlen, c->rcap - c->rlen - 1);
        if(n < 0){
            if(errno==EINTR) continue;
            if(errno==EAGAIN || errno==EWOULDBLOCK) return;
            exc_abort(i, EXECD_BADPROTO); return;
        }
        if(n == 0){ exc_abort(i, EXECD_BADPROTO); return; }   /* 客户端半途跑了 */
        c->rlen += (size_t)n;
        c->rb[c->rlen] = 0;
        if(exc_parse(i)) return;
    }
}

/* res 管道可读：拿退出码，排空输出，回包 */
static void exc_worker_res(int wid){
    if(wid<0 || wid>=g_exn) return;
    ExW *w = &g_exw[wid];
    int i = w->conn;
    if(i<0 || i>=EXECD_MAXCONN) return;
    ExC *c = &g_exc[i];
    if(c->state != EXC_RUN) return;
    char b[32]; int n=0; char *nl=NULL;
    for(;;){
        ssize_t r = read(w->res, b+n, (size_t)(sizeof b - 1 - n));
        if(r > 0){
            n += (int)r;
            nl = (char*)memchr(b,'\n',(size_t)n);
            if(nl || n >= (int)sizeof b - 1) break;
            continue;
        }
        if(r < 0 && errno==EINTR) continue;
        break;                            /* EAGAIN 或 EOF(0) */
    }
    if(!nl){
        if(n > 0) return;                 /* 退出码还没收全，等下一次 */
        /* 一个字节都没有且可读 → EOF：worker 死了 */
        ex_slot_kill(wid); ex_spawn_into(wid); g_ex_restart++;
        ex_log("worker %d died mid-request, respawned", wid);
        if(c->fd>=0) ex_send(c->fd, EXECD_DEAD, 0, "", 0);
        exc_reset(i);
        return;
    }
    b[n] = 0;
    c->code = atoi(b);
    exc_suck(i);                          /* 命令已退出，剩余输出都已在管道里 */
    if(c->ob.len){
        void *z = memchr(c->ob.p,0,c->ob.len);
        if(z){ c->ob.len = (size_t)((char*)z - c->ob.p); c->ob.p[c->ob.len] = 0; }
    }
    w->busy = 0; w->conn = -1;
    if(c->fd >= 0) ex_send(c->fd, c->code, c->obtrunc?1:0, c->ob.p?c->ob.p:"", c->ob.len);
    exc_reset(i);
}

static int execd_main(void){
    int want = EXECD_DEFW;
    { const char *ev=getenv("LEMON_EXECD_WORKERS"); if(ev){ int v=atoi(ev); if(v>0 && v<=EXECD_MAXW) want=v; } }
    long idle_ms = EXECD_IDLE_MS;
    { const char *ev=getenv("LEMON_EXECD_IDLE_MS"); if(ev) idle_ms = atol(ev); }

    signal(SIGPIPE,SIG_IGN);
    signal(SIGCHLD,SIG_DFL);
    /* 双 fork 脱离：父进程（连接子进程）立刻返回，daemon 由 init 收尸，
     * 内核的 waitpid(-1) 永远不会误收它 */
    if(getppid() != 1){
        pid_t mid = fork();
        if(mid < 0) return 1;
        if(mid > 0) _exit(0);
    }
    mkdir(execd_dir(),0700);
    char lk[220]; snprintf(lk,sizeof lk,"%s/execd_v%s.lock",execd_dir(),CORE_VER);
    int lockfd = open(lk,O_CREAT|O_RDWR|O_CLOEXEC,0600);
    if(lockfd < 0) return 1;
    if(flock(lockfd,LOCK_EX|LOCK_NB) < 0) return 0;      /* 已有实例在跑 */
    /* v1.12.0: 只信 flock 不够 —— sock 文件被外部删掉（清 /tmp、清 /data/lemonbrain）
     * 时老实例仍持锁，新实例永远起不来，客户端就一直连不上。这里以"能否连上"为准。 */
    {
        int alive = 0;
        int pr = socket(AF_UNIX,SOCK_STREAM,0);
        if(pr >= 0){
            struct sockaddr_un s0; memset(&s0,0,sizeof s0);
            s0.sun_family = AF_UNIX;
            memcpy(s0.sun_path, execd_sock_path(), strlen(execd_sock_path())+1);
            if(connect(pr,(struct sockaddr*)&s0,(socklen_t)sizeof s0)==0) alive = 1;
            close(pr);
        }
        if(alive) return 0;
    }
    unlink(execd_sock_path());
    int sfd = socket(AF_UNIX,SOCK_STREAM,0);
    if(sfd < 0) return 1;
    struct sockaddr_un sa; memset(&sa,0,sizeof sa);
    sa.sun_family = AF_UNIX;
    if(strlen(execd_sock_path()) >= sizeof sa.sun_path){ close(sfd); return 1; }
    memcpy(sa.sun_path, execd_sock_path(), strlen(execd_sock_path())+1);
    if(bind(sfd,(struct sockaddr*)&sa,(socklen_t)sizeof sa) < 0){ close(sfd); return 1; }
    chmod(execd_sock_path(),0600);
    if(listen(sfd,128) < 0){ close(sfd); unlink(execd_sock_path()); return 1; }
    ex_cloexec(sfd);

    for(int i=0;i<EXECD_MAXCONN;i++){ g_exc[i].fd=-1; g_exc[i].wid=-1; g_exc[i].state=EXC_FREE; }
    g_ex_target = want;
    ex_pool_ensure();
    g_ex_start = now_ms();
    ex_log("execd up pid=%d workers=%d sh=%s io=pipe3", (int)getpid(), g_exn, sh_path());

    long last_act = now_ms();
    long last_sock_chk = last_act;
    for(;;){
        ex_pool_ensure();
        {   /* v1.12.0: 套接字自愈 —— 外部把 sock 文件删了（清理 /data/lemonbrain 等），
             * 本进程仍活着就要把监听重新建回来，否则客户端永久连不上。 */
            long t = now_ms();
            if(t - last_sock_chk > 5000){
                last_sock_chk = t;
                struct stat stb;
                if(stat(execd_sock_path(),&stb) < 0){
                    int nfd = socket(AF_UNIX,SOCK_STREAM,0);
                    if(nfd >= 0){
                        struct sockaddr_un s2; memset(&s2,0,sizeof s2);
                        s2.sun_family = AF_UNIX;
                        memcpy(s2.sun_path, execd_sock_path(), strlen(execd_sock_path())+1);
                        unlink(execd_sock_path());
                        if(bind(nfd,(struct sockaddr*)&s2,(socklen_t)sizeof s2)==0 && listen(nfd,128)==0){
                            chmod(execd_sock_path(),0600);
                            ex_cloexec(nfd);
                            if(sfd>=0) close(sfd);
                            sfd = nfd;
                            ex_log("socket re-bound after external unlink");
                        } else { close(nfd); }
                    }
                }
            }
        }
        /* 空闲 worker 意外退出 → 原地重生，保持池温度 */
        for(int i=0;i<g_exn;i++){
            if(g_exw[i].pid>0 && !g_exw[i].busy){
                int st; pid_t r = waitpid(g_exw[i].pid,&st,WNOHANG);
                if(r==g_exw[i].pid || (r<0 && errno==ECHILD)){
                    ex_slot_kill(i); ex_spawn_into(i); g_ex_restart++;
                    ex_log("idle worker %d respawned", i);
                }
            }
        }
        struct pollfd pf[1 + EXECD_MAXCONN + EXECD_MAXW*2];
        int kind[1 + EXECD_MAXCONN + EXECD_MAXW*2];
        int arg[1 + EXECD_MAXCONN + EXECD_MAXW*2];
        int nf = 0;
        pf[nf].fd=sfd; pf[nf].events=POLLIN; pf[nf].revents=0; kind[nf]=0; arg[nf]=0; nf++;
        long now = now_ms();
        int wait = 500;
        for(int i=0;i<EXECD_MAXCONN;i++){
            ExC *c = &g_exc[i];
            if(c->state != EXC_REQ) continue;
            long rem = c->deadline - now;
            if(rem < 0) rem = 0;
            if(rem < wait) wait = (int)rem;
            pf[nf].fd=c->fd; pf[nf].events=POLLIN; pf[nf].revents=0; kind[nf]=1; arg[nf]=i; nf++;
        }
        for(int i=0;i<g_exn;i++){
            if(!g_exw[i].busy) continue;
            if(g_exw[i].rfd>=0){ pf[nf].fd=g_exw[i].rfd; pf[nf].events=POLLIN; pf[nf].revents=0; kind[nf]=2; arg[nf]=i; nf++; }
            if(g_exw[i].res>=0){ pf[nf].fd=g_exw[i].res; pf[nf].events=POLLIN; pf[nf].revents=0; kind[nf]=3; arg[nf]=i; nf++; }
        }
        int pr = poll(pf,(nfds_t)nf,wait);
        if(pr < 0){ if(errno==EINTR) continue; break; }
        for(int k=0;k<nf && pr>0;k++){
            if(!pf[k].revents) continue;
            if(kind[k]==0){
                int cfd = accept(sfd,NULL,NULL);
                if(cfd < 0) continue;
                ex_cloexec(cfd);
                int slot = -1;
                for(int i=0;i<EXECD_MAXCONN;i++){ if(g_exc[i].state==EXC_FREE){ slot=i; break; } }
                if(slot < 0){ ex_send(cfd,EXECD_BUSY,0,"",0); close(cfd); continue; }
                struct timeval tv; tv.tv_sec=5; tv.tv_usec=0;
                setsockopt(cfd,SOL_SOCKET,SO_SNDTIMEO,&tv,sizeof tv);
                int fl = fcntl(cfd,F_GETFL,0); fcntl(cfd,F_SETFL,fl|O_NONBLOCK);
                ExC *c = &g_exc[slot];
                memset(c,0,sizeof *c);
                c->fd=cfd; c->state=EXC_REQ; c->wid=-1;
                sb_init(&c->ob);
                c->deadline = now_ms() + 3000;
                last_act = now_ms();
            } else if(kind[k]==1){
                exc_progress(arg[k]);
                last_act = now_ms();
            } else if(kind[k]==2){
                int i = arg[k];
                if(i>=0 && i<g_exn && g_exw[i].conn>=0 && g_exw[i].conn<EXECD_MAXCONN
                   && g_exc[g_exw[i].conn].state==EXC_RUN){
                    exc_suck(g_exw[i].conn);
                }
                last_act = now_ms();
            } else {
                exc_worker_res(arg[k]);
                last_act = now_ms();
            }
        }
        now = now_ms();
        for(int i=0;i<EXECD_MAXCONN;i++){
            ExC *c = &g_exc[i];
            if(c->state==EXC_RUN && c->deadline <= now) exc_timeout(i);
            else if(c->state==EXC_REQ && c->deadline <= now) exc_abort(i, EXECD_BADPROTO);
        }
        if(pr == 0 && now - last_act > idle_ms){
            int busy=0;
            for(int i=0;i<EXECD_MAXCONN;i++) if(g_exc[i].state!=EXC_FREE) busy=1;
            if(!busy){ ex_log("idle %lds, exit", (now-last_act)/1000); break; }
        }
    }
    for(int i=0;i<g_exn;i++) ex_slot_kill(i);
    close(sfd);
    unlink(execd_sock_path());
    return 0;
}
/* ---------------- 客户端（连接子进程侧） ---------------- */
static int g_exd_spawn_tried = 0;
static int g_exd_off = -1;
/* 执行器开关（进程内缓存一次）。默认关闭：真机实测常驻 sh 从管道读一条命令
 * 自身约 6.7ms，比 fork+exec /system/bin/sh 的约 5.0ms 还贵，无净收益。
 * 开启：LEMON_EXECD=1；强制关闭：LEMON_NO_EXEC=1 或 LEMON_EXECD=0。 */
static int sbx_active(void);
static int exd_enabled(void){
    if(sbx_active()) return 0;   /* v1.26: 沙箱启用时每个工具命令独立 fork/run_sh，使 rlimit/seccomp/降权/ns 逐命令生效 */
    if(g_exd_off < 0){
        const char *on = getenv("LEMON_EXECD");
        int en = (on && *on && *on != '0');
        const char *off = getenv("LEMON_NO_EXEC");
        if(off && *off && *off != '0') en = 0;
        g_exd_off = en ? 0 : 1;
    }
    return !g_exd_off;
}

static int execd_connect(int timeout_ms){
    int fd = socket(AF_UNIX,SOCK_STREAM,0);
    if(fd < 0) return -1;
    struct sockaddr_un sa; memset(&sa,0,sizeof sa);
    sa.sun_family = AF_UNIX;
    const char *sp = execd_sock_path();
    if(strlen(sp) >= sizeof sa.sun_path){ close(fd); return -1; }
    memcpy(sa.sun_path, sp, strlen(sp)+1);
    if(connect(fd,(struct sockaddr*)&sa,(socklen_t)sizeof sa) < 0){ close(fd); return -1; }
    int sec = timeout_ms/1000 + 5;
    if(sec > 400) sec = 400;
    struct timeval tv; tv.tv_sec=sec; tv.tv_usec=0;
    setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof tv);
    setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&tv,sizeof tv);
    ex_cloexec(fd);
    return fd;
}
static void execd_spawn_daemon(void){
    if(g_exd_spawn_tried) return;
    g_exd_spawn_tried = 1;
    pid_t pid = fork();
    if(pid == 0){
        setsid();
        signal(SIGCHLD,SIG_DFL);
        signal(SIGPIPE,SIG_IGN);
        int nul = open("/dev/null",O_RDWR);
        if(nul >= 0){ dup2(nul,0); dup2(nul,1); dup2(nul,2); if(nul>2) close(nul); }
        char self[512];
        ssize_t n = readlink("/proc/self/exe",self,sizeof self-1);
        if(n > 0){ self[n]=0; execl(self,"lemoncore","--execd",(char*)NULL); }
        execl("/data/adb/lemon_core/lemoncore","lemoncore","--execd",(char*)NULL);
        _exit(127);
    }
    if(pid > 0){
        for(int i=0;i<60;i++){
            if(access(execd_sock_path(),F_OK)==0){ usleep(15000); break; }
            usleep(8000);
        }
        if(M) __sync_fetch_and_add(&M->ex_spawned,1);
    }
}
/* 返回 1=执行器给出结果（out/exit 已填）
 *      0=不可用且命令肯定没跑（调用方安全回退 run_sh）
 *     -1=命令可能已执行（worker 中途死亡/响应残破），绝不重跑，直接报错 */
static int execd_run(const char *cmd, int timeout_ms, SB *out, int *exit_code){
    if(!exd_enabled()) return 0;
    size_t cl = strlen(cmd);
    if(cl == 0 || cl > EXECD_MAXCMD){ if(M) __sync_fetch_and_add(&M->ex_fb,1); return 0; }

    int fd = execd_connect(timeout_ms);
    if(fd < 0){
        execd_spawn_daemon();
        for(int i=0;i<15;i++){
            fd = execd_connect(timeout_ms);
            if(fd >= 0) break;
            usleep(15000);
        }
    }
    if(fd < 0){ if(M) __sync_fetch_and_add(&M->ex_fb,1); return 0; }

    char h[48];
    int hl = snprintf(h,sizeof h,"%d %zu\n", timeout_ms, cl);
    if(write_all(fd,h,(size_t)hl) < 0 || write_all(fd,cmd,cl) < 0){
        close(fd); if(M) __sync_fetch_and_add(&M->ex_err,1); return 0;
    }
    char buf[8192]; int have = 0; char *nl = NULL;
    for(;;){
        if(have >= (int)sizeof buf){ break; }
        ssize_t r = read(fd, buf+have, sizeof buf - (size_t)have);
        if(r < 0){ if(errno==EINTR) continue; break; }
        if(r == 0) break;
        have += (int)r;
        nl = (char*)memchr(buf,'\n',(size_t)have);
        if(nl) break;
    }
    if(!nl){ close(fd); if(M) __sync_fetch_and_add(&M->ex_err,1); return 0; }
    long code = 0; int flags = 0; unsigned long bl = 0;
    char keep = *nl; *nl = 0;
    int ok = sscanf(buf,"%ld %d %lu",&code,&flags,&bl);
    *nl = keep;
    if(ok != 3){ close(fd); if(M) __sync_fetch_and_add(&M->ex_err,1); return 0; }
    if(code == EXECD_BUSY || code == EXECD_BADPROTO){
        close(fd); if(M) __sync_fetch_and_add(&M->ex_fb,1); return 0;
    }
    if(code == EXECD_DEAD){
        close(fd); if(M) __sync_fetch_and_add(&M->ex_err,1);
        if(out){ out->len=0; if(out->p) out->p[0]=0; sb_put(out,"execd: worker 在命令执行中死亡，未自动重跑（命令可能已执行一半）"); }
        return -1;
    }
    size_t hb = (size_t)(nl - buf) + 1;
    size_t haveb = (size_t)have - hb;
    char *body = (char*)malloc((size_t)bl + 1);
    if(!body){ close(fd); return 0; }
    size_t got = haveb < (size_t)bl ? haveb : (size_t)bl;
    if(got) memcpy(body, buf+hb, got);
    while(got < (size_t)bl){
        ssize_t r = read(fd, body+got, (size_t)bl - got);
        if(r < 0){ if(errno==EINTR) continue; break; }
        if(r == 0) break;
        got += (size_t)r;
    }
    close(fd);
    if(got != (size_t)bl){
        free(body); if(M) __sync_fetch_and_add(&M->ex_err,1);
        if(out){ out->len=0; if(out->p) out->p[0]=0; sb_put(out,"execd: 响应体不完整（命令已执行，不重跑）"); }
        return -1;
    }
    body[bl] = 0;
    size_t use = (size_t)bl;
    { void *z = memchr(body,0,use); if(z) use = (size_t)((char*)z - body); }
    out->len = 0; if(out->p) out->p[0] = 0;
    if(use) sb_putn(out, body, use);
    free(body);
    *exit_code = (int)code;
    if(M){ __sync_fetch_and_add(&M->ex_hit,1); if(flags & 2) __sync_fetch_and_add(&M->timeouts,1); }
    return 1;
}
/* 查池状态（kernel/execd 用）：返回 1=拿到 JSON */
static int execd_stats(char *out, size_t n){
    if(!exd_enabled()) return 0;          /* 关闭时不去拉起 daemon */
    int fd = execd_connect(1500);
    if(fd < 0){
        execd_spawn_daemon();
        for(int i=0;i<15;i++){ fd = execd_connect(1500); if(fd>=0) break; usleep(15000); }
    }
    if(fd < 0) return 0;
    if(write_all(fd,"1500 0\n",7) < 0){ close(fd); return 0; }
    char buf[4096]; int have = 0; char *nl = NULL;
    for(;;){
        if(have >= (int)sizeof buf - 1) break;
        ssize_t r = read(fd, buf+have, sizeof buf - 1 - (size_t)have);
        if(r < 0){ if(errno==EINTR) continue; break; }
        if(r == 0) break;
        have += (int)r;
        nl = (char*)memchr(buf,'\n',(size_t)have);
        if(nl) break;
    }
    if(!nl){ close(fd); return 0; }
    *nl = 0;
    long code = 0; int flags = 0; unsigned long bl = 0;
    if(sscanf(buf,"%ld %d %lu",&code,&flags,&bl) != 3 || bl == 0 || bl >= n){ close(fd); return 0; }
    size_t hb = (size_t)(nl - buf) + 1;
    size_t haveb = (size_t)have - hb;
    size_t got = haveb < (size_t)bl ? haveb : (size_t)bl;
    memcpy(out, buf+hb, got);
    while(got < (size_t)bl){
        ssize_t r = read(fd, out+got, (size_t)bl - got);
        if(r < 0){ if(errno==EINTR) continue; break; }
        if(r == 0) break;
        got += (size_t)r;
    }
    close(fd);
    out[got] = 0;
    return got == (size_t)bl ? 1 : 0;
}

/* ============================================================
 * v1.26.0: 工具子进程内核原语沙箱（仅 run_sh fork 子进程，在 exec 前设置）
 * 配置：默认 off（保证既有流程完全不变）；standard/strict 可通过环境或 kernel/sandbox 配置，
 *       持久化 state/sandbox.conf。严格档：rlimit + seccomp-bpf + 降权 nobody + mount ns(auto)。
 * 失败只记录计数并降级，不阻断父进程/默认路径；仅工具调用层，kills 恒 0。
 * ============================================================ */
typedef struct {
    int mode;        /* 0 off, 1 standard, 2 strict */
    int cpu_s;       /* RLIMIT_CPU seconds, 0=off */
    int as_mb;       /* RLIMIT_AS MB */
    int data_mb;     /* RLIMIT_DATA MB (实际内存上限；Android bionic linker 要求 AS>=4GB) */
    int mmap_mb;     /* v1.27: seccomp 单次 mmap/mprotect length 上限 MB (0=off; PROT_NONE 大预留放行) */
    int nproc;       /* RLIMIT_NPROC */
    int nofile;      /* RLIMIT_NOFILE */
    int fsize_mb;    /* RLIMIT_FSIZE MB */
    int seccomp;     /* 0 off, 1 net, 2 danger, 3 all */
    int uid;         /* -1 keep, >=0 drop to gid/uid */
    int ns;          /* 0 off, 1 auto unshare(CLONE_NEWNS) */
    int total_mem_mb;/* v1.31: total tree RSS soft quota MB, 0=accounting only (no hard/cgroup limit) */
} SbxCfg;
#define SBX_MEM_SLOTS 64
typedef struct {
    volatile long spawns, execd_bypassed, prepared, rlimit_fail, uid_dropped, uid_fail;
    volatile long ns_ok, ns_fail, seccomp_ok, seccomp_fail, last_errno, hardening_failed;
    /* v1.31: shared memory accounting (cross-fork); /proc/<pid>/smaps_rollup tree RSS */
    volatile long rss_kb_last, rss_peak_kb, rss_samples, spawns_exceeded, total_rss_kb, total_rss_peak_kb;
    volatile long active_spawns_peak, soft_limit_hits, last_reject_ms, last_reject_total_kb, last_reject_limit_mb;
    volatile int mem_lock;
    volatile long mem_pid[SBX_MEM_SLOTS];
    volatile long mem_rss_kb[SBX_MEM_SLOTS];
    volatile long mem_ts[SBX_MEM_SLOTS];
    volatile long mem_role[SBX_MEM_SLOTS];
    volatile long role_active[3], role_active_peak[3], role_rss_peak_kb[3];
} SbxMetrics;
static SbxCfg g_sbx = {0, 10, 1024, 512, 128, 64, 256, 64, 0, -1, 0, 0};
/* v1.28 role-based sandbox policy: admin(role=2) -> base g_sbx (production off);
 * client(role=0)/readonly(role=1) -> optional preset mode (-1=inherit base); per-tool/group overrides. */
static SbxCfg g_sbx_req = {0, 10, 1024, 512, 128, 64, 256, 64, 0, -1, 0, 0};
static int g_sbx_client_mode = -1;
static int g_sbx_readonly_mode = -1;
static char g_sbx_overrides[512] = "";
static char g_sbx_tool[128] = "";
static int l1_pattern_match(const char *pat, const char *s);
static int l1_tool_class_name(const char *name);
static const char *l1_class_name(int c);
static int sbx_active(void){ return g_sbx_req.mode != 0; }
static SbxMetrics *SBXM = NULL;
static const char *lc_state_dir(void);
static void l1_audit_append(const char *kind, const char *tool, const char *class_s, const char *decision, const char *reason, const char *detail);
static int sbx_mode_parse(const char *s){
    if(!s || !*s) return -1;
    if(!strcasecmp(s,"off")||!strcmp(s,"0")) return 0;
    if(!strcasecmp(s,"standard")||!strcmp(s,"1")) return 1;
    if(!strcasecmp(s,"strict")||!strcmp(s,"2")) return 2;
    return -1;
}
static int sbx_seccomp_parse(const char *s){
    if(!s || !*s) return -1;
    if(!strcasecmp(s,"off")||!strcmp(s,"0")) return 0;
    if(!strcasecmp(s,"net")||!strcmp(s,"1")) return 1;
    if(!strcasecmp(s,"danger")||!strcmp(s,"2")) return 2;
    if(!strcasecmp(s,"all")||!strcasecmp(s,"strict")||!strcmp(s,"3")) return 3;
    return -1;
}
static void sbx_defaults(void){
    g_sbx.mode=0; g_sbx.cpu_s=10; g_sbx.as_mb=1024; g_sbx.data_mb=512; g_sbx.mmap_mb=128; g_sbx.nproc=64; g_sbx.nofile=256; g_sbx.fsize_mb=64; g_sbx.seccomp=0; g_sbx.uid=-1; g_sbx.ns=0; g_sbx.total_mem_mb=0;
}
static void sbx_fill_mode(SbxCfg *c, int mode){
    c->mode=mode; c->cpu_s=10; c->as_mb=1024; c->data_mb=512; c->mmap_mb=128; c->nproc=64; c->nofile=256; c->fsize_mb=64; c->seccomp=0; c->uid=-1; c->ns=0; c->total_mem_mb=0;
    /* v1.28 role standard: root is retained (no uid drop), and Android root owns hundreds of
     * processes (measured 783 on device), so RLIMIT_NPROC=64 would make every shell fail fork.
     * Keep nproc=0 for the role preset; strict still drops to nobody with nproc=16. */
    if(mode==1){ c->cpu_s=10; c->as_mb=16384; c->data_mb=4096; c->mmap_mb=0; c->nproc=0; c->nofile=0; c->fsize_mb=64; c->seccomp=0; c->uid=-1; c->ns=0; }
    else if(mode==2){ c->cpu_s=2; c->as_mb=16384; c->data_mb=64; c->mmap_mb=128; c->nproc=16; c->nofile=64; c->fsize_mb=16; c->seccomp=3; c->uid=65534; c->ns=1; }
}
static void sbx_apply_mode_defaults(int mode){
    if(mode==1){ g_sbx.cpu_s=10; g_sbx.as_mb=16384; g_sbx.data_mb=4096; g_sbx.mmap_mb=0; g_sbx.nproc=0; g_sbx.nofile=0; g_sbx.fsize_mb=64; g_sbx.seccomp=0; g_sbx.uid=-1; g_sbx.ns=0; g_sbx.total_mem_mb=0; }
    else if(mode==2){ g_sbx.cpu_s=2; g_sbx.as_mb=16384; g_sbx.data_mb=64; g_sbx.mmap_mb=128; g_sbx.nproc=16; g_sbx.nofile=64; g_sbx.fsize_mb=16; g_sbx.seccomp=3; g_sbx.uid=65534; g_sbx.ns=1; g_sbx.total_mem_mb=0; }
}
static const char *sbx_mode_name(int m){ return m==2?"strict":(m==1?"standard":"off"); }
/* select effective sandbox config for this request; admin always uses base config */
static void sbx_select(int role, const char *tool){
    SbxCfg c = g_sbx;
    snprintf(g_sbx_tool,sizeof g_sbx_tool,"%s",(tool&&*tool)?tool:"run_sh");
    if(role != 2){
        int m = (role == 1) ? g_sbx_readonly_mode : (role == 0 ? g_sbx_client_mode : -1);
        const char *ov = g_sbx_overrides;
        if(ov && *ov && tool && *tool){
            char tmp[512]; snprintf(tmp,sizeof tmp,"%s",ov);
            char *sv=NULL;
            for(char *tok=strtok_r(tmp,";,",&sv); tok; tok=strtok_r(NULL,";,",&sv)){
                char *colon=strrchr(tok,':'); if(!colon) continue;
                *colon=0; int om=sbx_mode_parse(colon+1); if(om<0) continue;
                char *pat=tok; while(*pat==' '||*pat=='\t') pat++;
                char *pe=pat+strlen(pat); while(pe>pat && (pe[-1]==' '||pe[-1]=='\t')) *--pe=0;
                int hit=0;
                if(!strncmp(pat,"class:",6)){
                    const char *cn=l1_class_name(l1_tool_class_name(tool));
                    hit = !strcmp(pat+6,cn) || !strcasecmp(pat+6,cn);
                } else hit = l1_pattern_match(pat,tool);
                if(hit){ m=om; break; }
            }
        }
        if(m>=0){ int keep_total=c.total_mem_mb; sbx_fill_mode(&c,m); c.total_mem_mb=keep_total; }
    }
    g_sbx_req = c;
}
/* v1.28: per-path advisory lock (lock file, best-effort) so concurrent connections/forked
 * request handlers serialize save/load. Unique tmp name avoids two writers clobbering *.tmp. */
static int lc_lock_open(const char *p, int op){
    char l[368]; snprintf(l,sizeof l,"%s.lock",p);
    int fd=open(l,O_RDWR|O_CREAT,0600);
    if(fd<0) return -1;
    fchmod(fd,0600);
    if(flock(fd,op)<0){ close(fd); return -1; }
    return fd;
}
/* v1.28: guard-aware durable save with backup/restore.
 * 1) lock per-path lockfile; unique tmp.<pid> + fsync + rename + dir fsync;
 * 2) if rename is blocked (lemon_guard protect_self=Y), keep .bak (best effort),
 *    fallback direct write+flock+fsync+exact readback; on mismatch restore old content.
 * Returns 0 on persisted+verified, -1 on failure (callers must check). */
static int lc_safe_write_all(int fd, const char *data, size_t len){
    size_t off=0;
    while(off<len){ ssize_t w=write(fd,data+off,len-off); if(w<0){ if(errno==EINTR) continue; return -1; } if(w==0) return -1; off+=(size_t)w; }
    return 0;
}
static int lc_safe_verify_fd(int fd, const char *data, size_t len){
    char rb[512]; size_t ro=0;
    while(ro<len){ size_t chunk=len-ro; if(chunk>sizeof rb) chunk=sizeof rb; ssize_t r=pread(fd,rb,chunk,(off_t)ro); if(r<=0) return -1; if(memcmp(rb,data+ro,(size_t)r)!=0) return -1; ro+=(size_t)r; }
    return 0;
}
static int lc_safe_save(const char *p, const char *data, size_t len){
    int lfd=lc_lock_open(p,LOCK_EX);
    /* snapshot previous content (configs are small; cap 64KiB) */
    char *old=NULL; size_t oldlen=0;
    { int ofd=open(p,O_RDONLY); if(ofd>=0){ struct stat st; if(fstat(ofd,&st)==0 && S_ISREG(st.st_mode) && st.st_size>0 && (size_t)st.st_size<=65536){ old=malloc((size_t)st.st_size); if(old){ size_t o=0; while(o<(size_t)st.st_size){ ssize_t r=read(ofd,old+o,(size_t)st.st_size-o); if(r<=0) break; o+=(size_t)r; } if(o==(size_t)st.st_size) oldlen=o; else { free(old); old=NULL; } } } close(ofd); } }
    if(old && oldlen){
        char bk[368]; snprintf(bk,sizeof bk,"%s.bak",p);
        int bfd=open(bk,O_WRONLY|O_CREAT|O_TRUNC,0600);
        if(bfd>=0){ if(lc_safe_write_all(bfd,old,oldlen)==0) fsync(bfd); fchmod(bfd,0600); close(bfd); }
    }
    char t[384]; snprintf(t,sizeof t,"%s.tmp.%d",p,(int)getpid());
    int fd=open(t,O_WRONLY|O_CREAT|O_TRUNC,0600);
    if(fd>=0){
        int werr=lc_safe_write_all(fd,data,len);
        if(!werr && fsync(fd)<0) werr=1;
        fchmod(fd,0600); close(fd);
        if(!werr && rename(t,p)==0 && chmod(p,0600)==0){
            char dir[352]; snprintf(dir,sizeof dir,"%s",p); char *sl=strrchr(dir,'/'); if(sl){ *sl=0; int df=open(dir,O_RDONLY); if(df>=0){ fsync(df); close(df); } }
            if(lfd>=0){ flock(lfd,LOCK_UN); close(lfd); } free(old); return 0;
        }
        unlink(t);
    }
    int dfd=open(p,O_RDWR|O_CREAT,0600);
    if(dfd<0){ if(lfd>=0){ flock(lfd,LOCK_UN); close(lfd); } free(old); return -1; }
    flock(dfd,LOCK_EX);
    int ok=1;
    if(ftruncate(dfd,0)<0) ok=0;
    if(ok && lc_safe_write_all(dfd,data,len)<0) ok=0;
    if(ok && fsync(dfd)<0) ok=0;
    if(ok && lc_safe_verify_fd(dfd,data,len)<0) ok=0;
    fchmod(dfd,0600);
    flock(dfd,LOCK_UN); close(dfd);
    if(!ok && old && oldlen){
        /* restore previous content so memory/disk do not silently diverge */
        int rfd=open(p,O_RDWR);
        if(rfd>=0){ ftruncate(rfd,0); if(lc_safe_write_all(rfd,old,oldlen)==0) fsync(rfd); fchmod(rfd,0600); close(rfd); }
    }
    if(ok){ char dir[352]; snprintf(dir,sizeof dir,"%s",p); char *sl=strrchr(dir,'/'); if(sl){ *sl=0; int df=open(dir,O_RDONLY); if(df>=0){ fsync(df); close(df); } } }
    if(lfd>=0){ flock(lfd,LOCK_UN); close(lfd); }
    free(old);
    return ok?0:-1;
}
static int sbx_save(void){
    const char *d=lc_state_dir(); if(!d||!*d) return -1;
    char p[320]; snprintf(p,sizeof p,"%s/sandbox.conf",d);
    char b[1200]; int n=snprintf(b,sizeof b,"mode=%d\ncpu_s=%d\nas_mb=%d\ndata_mb=%d\nmmap_mb=%d\nnproc=%d\nnofile=%d\nfsize_mb=%d\nseccomp=%d\nuid=%d\nns=%d\ntotal_mem_mb=%d\nclient_mode=%d\nreadonly_mode=%d\ntool_overrides=%s\n",g_sbx.mode,g_sbx.cpu_s,g_sbx.as_mb,g_sbx.data_mb,g_sbx.mmap_mb,g_sbx.nproc,g_sbx.nofile,g_sbx.fsize_mb,g_sbx.seccomp,g_sbx.uid,g_sbx.ns,g_sbx.total_mem_mb,g_sbx_client_mode,g_sbx_readonly_mode,g_sbx_overrides);
    if(n<=0 || n>=(int)sizeof b) return -1;
    return lc_safe_save(p,b,(size_t)n);
}
static void sbx_load(void){
    if(!SBXM){ SBXM=(SbxMetrics*)mmap(NULL,sizeof(SbxMetrics),PROT_READ|PROT_WRITE,MAP_SHARED|MAP_ANONYMOUS,-1,0); if(SBXM==MAP_FAILED) SBXM=NULL; else memset(SBXM,0,sizeof(SbxMetrics)); }
    sbx_defaults();
    g_sbx_client_mode=-1; g_sbx_readonly_mode=-1; g_sbx_overrides[0]=0;
    const char *d=lc_state_dir(); char p[320]; snprintf(p,sizeof p,"%s/sandbox.conf",d);
    int lk=lc_lock_open(p,LOCK_SH);
    FILE *f=fopen(p,"r"); int had_conf = (f!=NULL);
    if(f){ char line[1024]; int nlines=0; while(fgets(line,sizeof line,f)){ if(++nlines>256) break; char *nl=strchr(line,'\n'); if(nl) *nl=0;
        if(!strncmp(line,"mode=",5)){ int v=sbx_mode_parse(line+5); if(v>=0) g_sbx.mode=v; }
        else if(!strncmp(line,"cpu_s=",6)) g_sbx.cpu_s=atoi(line+6);
        else if(!strncmp(line,"as_mb=",6)) g_sbx.as_mb=atoi(line+6);
        else if(!strncmp(line,"data_mb=",8)) g_sbx.data_mb=atoi(line+8);
        else if(!strncmp(line,"mmap_mb=",8)) g_sbx.mmap_mb=atoi(line+8);
        else if(!strncmp(line,"nproc=",6)) g_sbx.nproc=atoi(line+6);
        else if(!strncmp(line,"nofile=",7)) g_sbx.nofile=atoi(line+7);
        else if(!strncmp(line,"fsize_mb=",9)) g_sbx.fsize_mb=atoi(line+9);
        else if(!strncmp(line,"seccomp=",8)) g_sbx.seccomp=atoi(line+8);
        else if(!strncmp(line,"uid=",4)) g_sbx.uid=atoi(line+4);
        else if(!strncmp(line,"ns=",3)) g_sbx.ns=atoi(line+3);
        else if(!strncmp(line,"total_mem_mb=",13)){ int tv=atoi(line+13); if(tv>=0) g_sbx.total_mem_mb=tv; }
        else if(!strncmp(line,"client_mode=",12)) g_sbx_client_mode=atoi(line+12);
        else if(!strncmp(line,"readonly_mode=",14)) g_sbx_readonly_mode=atoi(line+14);
        else if(!strncmp(line,"tool_overrides=",15)) snprintf(g_sbx_overrides,sizeof g_sbx_overrides,"%s",line+15);
      } fclose(f); }
    if(lk>=0){ flock(lk,LOCK_UN); close(lk); }
    if(g_sbx_client_mode < -1) g_sbx_client_mode=-1;
    if(g_sbx_client_mode > 2) g_sbx_client_mode=2;
    if(g_sbx_readonly_mode < -1) g_sbx_readonly_mode=-1;
    if(g_sbx_readonly_mode > 2) g_sbx_readonly_mode=2;
    if(!had_conf){
    const char *ev=getenv("LEMON_SBX_MODE"); if(ev&&*ev){ int v=sbx_mode_parse(ev); if(v>=0){ g_sbx.mode=v; if(v==1||v==2) sbx_apply_mode_defaults(v); } }
    #define SBX_ENVI(k,field,conv) do{ const char *e=getenv(k); if(e&&*e) g_sbx.field=conv(e); }while(0)
    { const char *ev=getenv("LEMON_SBX_CPU"); if(ev&&*ev){ int v=atoi(ev); if(v>=0) g_sbx.cpu_s=v; } }
    { const char *ev=getenv("LEMON_SBX_AS_MB"); if(ev&&*ev){ int v=atoi(ev); if(v>=0) g_sbx.as_mb=v; } }
    { const char *ev=getenv("LEMON_SBX_DATA_MB"); if(ev&&*ev){ int v=atoi(ev); if(v>=0) g_sbx.data_mb=v; } }
    { const char *ev=getenv("LEMON_SBX_MMAP_MB"); if(ev&&*ev){ int v=atoi(ev); if(v>=0) g_sbx.mmap_mb=v; } }
    { const char *ev=getenv("LEMON_SBX_NPROC"); if(ev&&*ev){ int v=atoi(ev); if(v>=0) g_sbx.nproc=v; } }
    { const char *ev=getenv("LEMON_SBX_NOFILE"); if(ev&&*ev){ int v=atoi(ev); if(v>=0) g_sbx.nofile=v; } }
    { const char *ev=getenv("LEMON_SBX_FSIZE_MB"); if(ev&&*ev){ int v=atoi(ev); if(v>=0) g_sbx.fsize_mb=v; } }
    { const char *ev=getenv("LEMON_SBX_SECCOMP"); if(ev&&*ev){ int v=sbx_seccomp_parse(ev); if(v>=0) g_sbx.seccomp=v; } }
    { const char *ev=getenv("LEMON_SBX_UID"); if(ev&&*ev){ int v=atoi(ev); if(v>=0) g_sbx.uid=v; } }
    { const char *ev=getenv("LEMON_SBX_NS"); if(ev&&*ev){ int v=atoi(ev); if(v>=0) g_sbx.ns=v; } }
    { const char *ev=getenv("LEMON_SBX_TOTAL_MEM_MB"); if(ev&&*ev){ int v=atoi(ev); if(v>=0) g_sbx.total_mem_mb=v; } }
    { const char *ev=getenv("LEMON_SBX_CLIENT_MODE"); if(ev&&*ev){ int v=sbx_mode_parse(ev); if(v>=0) g_sbx_client_mode=v; } }
    { const char *ev=getenv("LEMON_SBX_READONLY_MODE"); if(ev&&*ev){ int v=sbx_mode_parse(ev); if(v>=0) g_sbx_readonly_mode=v; } }
    { const char *ev=getenv("LEMON_SBX_TOOL_OVERRIDES"); if(ev&&*ev) snprintf(g_sbx_overrides,sizeof g_sbx_overrides,"%s",ev); }
    }
    g_sbx_req = g_sbx;
}
static int sbx_filter_add(struct sock_filter *f, int n, int nr){
    if(nr<0 || n+2>=180) return n;
    f[n++] = (struct sock_filter)BPF_JUMP(BPF_JMP|BPF_JEQ|BPF_K, (unsigned int)nr, 0, 1);
    f[n++] = (struct sock_filter)BPF_STMT(BPF_RET|BPF_K, SECCOMP_RET_ERRNO | (EPERM & SECCOMP_RET_DATA));
    return n;
}
/* v1.27: seccomp mmap/mprotect length cap helpers (classic BPF, forward jumps patched after emit) */
static int sbx_bp_ld(struct sock_filter *f, int *pn, int cap, int off){
    if(*pn>=cap) return -1; int i=(*pn)++; f[i]=(struct sock_filter)BPF_STMT(BPF_LD|BPF_W|BPF_ABS,(unsigned int)off); return i;
}
static int sbx_bp_ret(struct sock_filter *f, int *pn, int cap, int k){
    if(*pn>=cap) return -1; int i=(*pn)++; f[i]=(struct sock_filter)BPF_STMT(BPF_RET|BPF_K,(unsigned int)k); return i;
}
static int sbx_bp_jmp(struct sock_filter *f, int *pn, int cap, int op, int k){
    if(*pn>=cap) return -1; int i=(*pn)++; f[i]=(struct sock_filter)BPF_JUMP(op|BPF_JMP|BPF_K,(unsigned int)k,0,0); return i;
}
static void sbx_bp_set(struct sock_filter *f, int idx, int tgt, int is_false){
    if(idx<0 || tgt<0) return; int d=tgt-idx-1; if(d<0) d=0; if(d>255) d=255;
    if(is_false) f[idx].jf=(unsigned char)d; else f[idx].jt=(unsigned char)d;
}
static int sbx_install_seccomp(int profile){
    int mmap_cap = (g_sbx_req.mmap_mb>0);
    if(profile<=0 && !mmap_cap) return 0;
    struct sock_filter f[192]; int n=0;
    f[n++] = (struct sock_filter)BPF_STMT(BPF_LD|BPF_W|BPF_ABS, (unsigned int)offsetof(struct seccomp_data,nr));
    if(profile==1 || profile==3){
#ifdef __NR_socket
        n=sbx_filter_add(f,n,__NR_socket);
#endif
#ifdef __NR_connect
        n=sbx_filter_add(f,n,__NR_connect);
#endif
#ifdef __NR_bind
        n=sbx_filter_add(f,n,__NR_bind);
#endif
#ifdef __NR_listen
        n=sbx_filter_add(f,n,__NR_listen);
#endif
#ifdef __NR_accept
        n=sbx_filter_add(f,n,__NR_accept);
#endif
#ifdef __NR_accept4
        n=sbx_filter_add(f,n,__NR_accept4);
#endif
#ifdef __NR_sendto
        n=sbx_filter_add(f,n,__NR_sendto);
#endif
#ifdef __NR_recvfrom
        n=sbx_filter_add(f,n,__NR_recvfrom);
#endif
#ifdef __NR_sendmsg
        n=sbx_filter_add(f,n,__NR_sendmsg);
#endif
#ifdef __NR_recvmsg
        n=sbx_filter_add(f,n,__NR_recvmsg);
#endif
#ifdef __NR_socketpair
        n=sbx_filter_add(f,n,__NR_socketpair);
#endif
    }
    if(profile==2 || profile==3){
#ifdef __NR_mount
        n=sbx_filter_add(f,n,__NR_mount);
#endif
#ifdef __NR_umount2
        n=sbx_filter_add(f,n,__NR_umount2);
#endif
#ifdef __NR_ptrace
        n=sbx_filter_add(f,n,__NR_ptrace);
#endif
#ifdef __NR_reboot
        n=sbx_filter_add(f,n,__NR_reboot);
#endif
#ifdef __NR_kexec_load
        n=sbx_filter_add(f,n,__NR_kexec_load);
#endif
#ifdef __NR_init_module
        n=sbx_filter_add(f,n,__NR_init_module);
#endif
#ifdef __NR_finit_module
        n=sbx_filter_add(f,n,__NR_finit_module);
#endif
#ifdef __NR_delete_module
        n=sbx_filter_add(f,n,__NR_delete_module);
#endif
#ifdef __NR_open_by_handle_at
        n=sbx_filter_add(f,n,__NR_open_by_handle_at);
#endif
#ifdef __NR_name_to_handle_at
        n=sbx_filter_add(f,n,__NR_name_to_handle_at);
#endif
#ifdef __NR_bpf
        n=sbx_filter_add(f,n,__NR_bpf);
#endif
#ifdef __NR_perf_event_open
        n=sbx_filter_add(f,n,__NR_perf_event_open);
#endif
#ifdef __NR_process_vm_readv
        n=sbx_filter_add(f,n,__NR_process_vm_readv);
#endif
#ifdef __NR_process_vm_writev
        n=sbx_filter_add(f,n,__NR_process_vm_writev);
#endif
#ifdef __NR_keyctl
        n=sbx_filter_add(f,n,__NR_keyctl);
#endif
#ifdef __NR_add_key
        n=sbx_filter_add(f,n,__NR_add_key);
#endif
#ifdef __NR_request_key
        n=sbx_filter_add(f,n,__NR_request_key);
#endif
#ifdef __NR_swapon
        n=sbx_filter_add(f,n,__NR_swapon);
#endif
#ifdef __NR_swapoff
        n=sbx_filter_add(f,n,__NR_swapoff);
#endif
#ifdef __NR_syslog
        n=sbx_filter_add(f,n,__NR_syslog);
#endif
#ifdef __NR_acct
        n=sbx_filter_add(f,n,__NR_acct);
#endif
#ifdef __NR_pivot_root
        n=sbx_filter_add(f,n,__NR_pivot_root);
#endif
#ifdef __NR_chroot
        n=sbx_filter_add(f,n,__NR_chroot);
#endif
#ifdef __NR_unshare
        n=sbx_filter_add(f,n,__NR_unshare);
#endif
#ifdef __NR_setns
        n=sbx_filter_add(f,n,__NR_setns);
#endif
    }
    if(mmap_cap){
        int cap=188; unsigned long long lbytes=(unsigned long long)g_sbx_req.mmap_mb*1024ULL*1024ULL; unsigned int lmb=(unsigned int)(lbytes&0xffffffffULL); unsigned int lhi=(unsigned int)(lbytes>>32);
        int i_mm=sbx_bp_jmp(f,&n,cap,BPF_JEQ,__NR_mmap);
        int i_hi=sbx_bp_ld(f,&n,cap,(int)offsetof(struct seccomp_data,args[1])+4);
        int i_hgt=sbx_bp_jmp(f,&n,cap,BPF_JGT,lhi);
        int i_heq=sbx_bp_jmp(f,&n,cap,BPF_JEQ,lhi);
#ifdef __NR_mmap2
        int i_mm2=sbx_bp_jmp(f,&n,cap,BPF_JEQ,__NR_mmap2);
#endif
        int i_lo=sbx_bp_ld(f,&n,cap,(int)offsetof(struct seccomp_data,args[1]));
        int i_lgt=sbx_bp_jmp(f,&n,cap,BPF_JGT,lmb);
        int i_allow1=sbx_bp_ret(f,&n,cap,SECCOMP_RET_ALLOW);
        int i_exc=sbx_bp_ld(f,&n,cap,(int)offsetof(struct seccomp_data,args[2]));
        int i_p0=sbx_bp_jmp(f,&n,cap,BPF_JEQ,0);
        int i_deny1=sbx_bp_ret(f,&n,cap,SECCOMP_RET_ERRNO|(ENOMEM&SECCOMP_RET_DATA));
        int i_allow2=sbx_bp_ret(f,&n,cap,SECCOMP_RET_ALLOW);
        int i_mp=sbx_bp_jmp(f,&n,cap,BPF_JEQ,__NR_mprotect);
        int i_mhi=sbx_bp_ld(f,&n,cap,(int)offsetof(struct seccomp_data,args[1])+4);
        int i_mhgt=sbx_bp_jmp(f,&n,cap,BPF_JGT,lhi);
        int i_mheq=sbx_bp_jmp(f,&n,cap,BPF_JEQ,lhi);
        int i_mlo=sbx_bp_ld(f,&n,cap,(int)offsetof(struct seccomp_data,args[1]));
        int i_mlgt=sbx_bp_jmp(f,&n,cap,BPF_JGT,lmb);
        int i_mpok=sbx_bp_ret(f,&n,cap,SECCOMP_RET_ALLOW);
        int i_mexc=sbx_bp_ld(f,&n,cap,(int)offsetof(struct seccomp_data,args[2]));
        int i_mp0=sbx_bp_jmp(f,&n,cap,BPF_JEQ,0);
        int i_deny2=sbx_bp_ret(f,&n,cap,SECCOMP_RET_ERRNO|(ENOMEM&SECCOMP_RET_DATA));
        int i_final=sbx_bp_ret(f,&n,cap,SECCOMP_RET_ALLOW);
        /* mmap: eq -> length check; neq -> check mprotect (or final allow) */
#ifdef __NR_mmap2
        sbx_bp_set(f,i_mm,i_hi,0); sbx_bp_set(f,i_mm,i_mm2,1);
        sbx_bp_set(f,i_mm2,i_hi,0); sbx_bp_set(f,i_mm2,i_mp,1);
#else
        sbx_bp_set(f,i_mm,i_hi,0); sbx_bp_set(f,i_mm,i_mp,1);
#endif
        sbx_bp_set(f,i_hgt,i_exc,0);
        sbx_bp_set(f,i_heq,i_lo,0); sbx_bp_set(f,i_heq,i_allow1,1);
        sbx_bp_set(f,i_lgt,i_exc,0); sbx_bp_set(f,i_lgt,i_allow1,1);
        sbx_bp_set(f,i_p0,i_allow2,0); sbx_bp_set(f,i_p0,i_deny1,1);
        sbx_bp_set(f,i_mp,i_mhi,0); sbx_bp_set(f,i_mp,i_final,1);
        sbx_bp_set(f,i_mhgt,i_mexc,0);
        sbx_bp_set(f,i_mheq,i_mlo,0); sbx_bp_set(f,i_mheq,i_mpok,1);
        sbx_bp_set(f,i_mlgt,i_mexc,0); sbx_bp_set(f,i_mlgt,i_mpok,1);
        sbx_bp_set(f,i_mp0,i_mpok,0); sbx_bp_set(f,i_mp0,i_deny2,1);
    } else {
        f[n++] = (struct sock_filter)BPF_STMT(BPF_RET|BPF_K, SECCOMP_RET_ALLOW);
    }
    struct sock_fprog prog; memset(&prog,0,sizeof prog); prog.len=(unsigned short)n; prog.filter=f;
    if(prctl(PR_SET_NO_NEW_PRIVS,1,0,0,0)<0) return -1;
    if(prctl(PR_SET_SECCOMP,SECCOMP_MODE_FILTER,&prog)<0) return -1;
    return 0;
}
static void sbx_harden_fail(const char *what){
    if(SBXM) __sync_fetch_and_add(&SBXM->hardening_failed,1);
    char m[192]; int n=snprintf(m,sizeof m,"[sandbox] strict hardening failed: %s; refusing to exec\n",what);
    if(n>0){ ssize_t wr=write(2,m,(size_t)n); (void)wr; }
    _exit(127);
}
static void sbx_drop_caps(void){
#ifdef PR_CAP_AMBIENT
    prctl(PR_CAP_AMBIENT, PR_CAP_AMBIENT_CLEAR_ALL, 0, 0, 0);
#endif
#ifdef PR_CAPBSET_DROP
    for(int c=0;c<64;c++) prctl(PR_CAPBSET_DROP, c, 0, 0, 0);
#endif
}
static void sbx_apply_child(void){
    if(g_sbx_req.mode==0) return;
    int strict = (g_sbx_req.mode==2);
    int failed = 0;
    if(SBXM) __sync_fetch_and_add(&SBXM->spawns,1);
    if(g_sbx_req.ns){
        if(unshare(CLONE_NEWNS)==0){
#ifdef MS_REC
            mount(NULL,"/",NULL,(unsigned long)(MS_REC|MS_PRIVATE),NULL);
#endif
            if(SBXM) __sync_fetch_and_add(&SBXM->ns_ok,1);
        } else { if(SBXM){ __sync_fetch_and_add(&SBXM->ns_fail,1); __sync_fetch_and_add(&SBXM->last_errno,errno); } }
    }
    struct rlimit rl;
    if(g_sbx_req.cpu_s>0){ rl.rlim_cur=rl.rlim_max=(rlim_t)g_sbx_req.cpu_s; if(setrlimit(RLIMIT_CPU,&rl)<0){ if(SBXM) __sync_fetch_and_add(&SBXM->rlimit_fail,1); failed=1; } }
    if(g_sbx_req.as_mb>0){ rl.rlim_cur=rl.rlim_max=(rlim_t)g_sbx_req.as_mb*1024*1024; if(setrlimit(RLIMIT_AS,&rl)<0){ if(SBXM) __sync_fetch_and_add(&SBXM->rlimit_fail,1); failed=1; } }
    if(g_sbx_req.data_mb>0){ rl.rlim_cur=rl.rlim_max=(rlim_t)g_sbx_req.data_mb*1024*1024; if(setrlimit(RLIMIT_DATA,&rl)<0){ if(SBXM) __sync_fetch_and_add(&SBXM->rlimit_fail,1); failed=1; } }
    if(g_sbx_req.nproc>0){ rl.rlim_cur=rl.rlim_max=(rlim_t)g_sbx_req.nproc; if(setrlimit(RLIMIT_NPROC,&rl)<0){ if(SBXM) __sync_fetch_and_add(&SBXM->rlimit_fail,1); failed=1; } }
    if(g_sbx_req.nofile>0){ rl.rlim_cur=rl.rlim_max=(rlim_t)g_sbx_req.nofile; if(setrlimit(RLIMIT_NOFILE,&rl)<0){ if(SBXM) __sync_fetch_and_add(&SBXM->rlimit_fail,1); failed=1; } }
    if(g_sbx_req.fsize_mb>0){ rl.rlim_cur=rl.rlim_max=(rlim_t)g_sbx_req.fsize_mb*1024*1024; if(setrlimit(RLIMIT_FSIZE,&rl)<0){ if(SBXM) __sync_fetch_and_add(&SBXM->rlimit_fail,1); failed=1; } }
    if(g_sbx_req.uid>=0){
        sbx_drop_caps();
        if(setgroups(0,NULL)==0 && setgid((gid_t)g_sbx_req.uid)==0 && setuid((uid_t)g_sbx_req.uid)==0){
            if(SBXM) __sync_fetch_and_add(&SBXM->uid_dropped,1);
        } else { if(SBXM){ __sync_fetch_and_add(&SBXM->uid_fail,1); __sync_fetch_and_add(&SBXM->last_errno,errno); } failed=1; }
    }
    if(g_sbx_req.seccomp>0 || g_sbx_req.mmap_mb>0){
        if(sbx_install_seccomp(g_sbx_req.seccomp)==0){ if(SBXM) __sync_fetch_and_add(&SBXM->seccomp_ok,1); }
        else { if(SBXM){ __sync_fetch_and_add(&SBXM->seccomp_fail,1); __sync_fetch_and_add(&SBXM->last_errno,errno); } failed=1; }
    }
    if(failed){
        if(strict) sbx_harden_fail(failed?"rlimit/uid/seccomp":"unknown");
        else {
            char m[128]; int n=snprintf(m,sizeof m,"[sandbox] warning: standard hardening degraded (see /sandbox counters)\n");
            if(n>0){ ssize_t wr=write(2,m,(size_t)n); (void)wr; }
        }
    }
    if(SBXM) __sync_fetch_and_add(&SBXM->prepared,1);
}
/* ============================================================
 * v1.31.0: sandbox tree RSS accounting + optional total_mem_mb soft spawn quota
 * - sample /proc/<pid>/smaps_rollup (fallback /proc/<pid>/status VmRSS) over child tree ~100ms
 * - active spawn table and totals live in shared SBXM (cross-fork)
 * - over budget: reject NEW spawn + audit; never kill running child; kills stays 0
 * - accounting+soft limit only: not cgroup hard limit, not an exact total-memory cap
 * ============================================================ */
#define SBX_MEM_TREE_MAX 128
static void sbx_mem_lock(void){
    if(!SBXM) return;
    int spins=0;
    while(__sync_lock_test_and_set(&SBXM->mem_lock,1)){
        sched_yield();
        if(++spins>200000) break; /* bounded spin: avoid locking a dead request forever */
    }
}
static void sbx_mem_unlock(void){ if(SBXM) __sync_lock_release(&SBXM->mem_lock); }
static int sbx_mem_pid_alive(long pid){
    if(pid<=0) return 0;
    char p[48]; snprintf(p,sizeof p,"/proc/%ld",pid);
    struct stat st; return stat(p,&st)==0;
}
static long sbx_read_rss_kb(pid_t pid){
    char path[80], buf[4096]; ssize_t n;
    snprintf(path,sizeof path,"/proc/%d/smaps_rollup",(int)pid);
    int fd=open(path,O_RDONLY|O_CLOEXEC);
    if(fd>=0){
        n=read(fd,buf,sizeof(buf)-1); close(fd);
        if(n>0){ buf[n]=0; char *p=strstr(buf,"Rss:"); if(p){ char *c=strchr(p,':'); if(c){ char *q=c+1; while(*q==' '||*q=='\t') q++; char *e=NULL; long v=strtol(q,&e,10); if(e&&e>q&&v>=0) return v; } } }
    }
    snprintf(path,sizeof path,"/proc/%d/status",(int)pid);
    fd=open(path,O_RDONLY|O_CLOEXEC);
    if(fd>=0){
        n=read(fd,buf,sizeof(buf)-1); close(fd);
        if(n>0){ buf[n]=0; char *p=strstr(buf,"VmRSS:"); if(p){ char *c=strchr(p,':'); if(c){ char *q=c+1; while(*q==' '||*q=='\t') q++; char *e=NULL; long v=strtol(q,&e,10); if(e&&e>q&&v>=0) return v; } } }
    }
    return 0;
}
static void sbx_tree_sum(pid_t pid, int depth, long *sum, pid_t *seen, int *nseen){
    if(depth>8 || *nseen>=SBX_MEM_TREE_MAX || pid<=0) return;
    for(int i=0;i<*nseen;i++) if(seen[i]==pid) return;
    seen[(*nseen)++]=pid;
    long r=sbx_read_rss_kb(pid); if(r>0) *sum += r;
    char tdir[64]; snprintf(tdir,sizeof tdir,"/proc/%d/task",(int)pid);
    DIR *d=opendir(tdir); if(!d) return;
    struct dirent *de;
    while((de=readdir(d))!=NULL){
        if(de->d_name[0]<'0'||de->d_name[0]>'9') continue;
        char cp[128]; snprintf(cp,sizeof cp,"/proc/%d/task/%s/children",(int)pid,de->d_name);
        int fd=open(cp,O_RDONLY|O_CLOEXEC); if(fd<0) continue;
        char b[2048]; ssize_t n=read(fd,b,sizeof(b)-1); close(fd);
        if(n<=0) continue; b[n]=0; char *p=b;
        while(*p){
            while(*p==' '||*p=='\t'||*p=='\n'||*p=='\r') p++;
            if(!*p) break;
            char *e=NULL; long c=strtol(p,&e,10); if(e==p) break;
            if(c>0) sbx_tree_sum((pid_t)c,depth+1,sum,seen,nseen);
            p=e;
        }
    }
    closedir(d);
}
static long sbx_proc_ppid(pid_t pid){
    char path[64], buf[512];
    snprintf(path,sizeof path,"/proc/%d/stat",(int)pid);
    int fd=open(path,O_RDONLY|O_CLOEXEC); if(fd<0) return 0;
    ssize_t n=read(fd,buf,sizeof(buf)-1); close(fd);
    if(n<=0) return 0; buf[n]=0;
    char *rp=strrchr(buf,')'); if(!rp || rp[1]!=' ' || rp[2]==0 || rp[3]!=' ') return 0;
    char *e=NULL; long pp=strtol(rp+4,&e,10); if(e==rp+4 || pp<0) return 0;
    return pp;
}
/* Android kernels often lack /proc/<pid>/task/<tid>/children (CONFIG_CHECKPOINT_RESTORE);
 * fallback: scan /proc/<pid>/stat PPid and sum RSS of the transitive descendant set. */
static long sbx_tree_scan(pid_t root){
    enum { TS_MAX=1024 };
    static __thread pid_t pids[TS_MAX], ppids[TS_MAX];
    static __thread unsigned char used[TS_MAX];
    DIR *d=opendir("/proc"); if(!d) return 0;
    int n=0; struct dirent *de;
    while((de=readdir(d))!=NULL){
        if(de->d_name[0]<'0'||de->d_name[0]>'9') continue;
        if(n>=TS_MAX) break;
        pid_t p=(pid_t)atoi(de->d_name); if(p<=0) continue;
        pids[n]=p; ppids[n]=sbx_proc_ppid(p); used[n]=0; n++;
    }
    closedir(d);
    long sum=0; int count=0, changed=1; pid_t seen[SBX_MEM_TREE_MAX]; int nseen=0;
    while(changed){
        changed=0;
        for(int i=0;i<n;i++){
            if(used[i]) continue;
            int inc=(pids[i]==root);
            if(!inc){ for(int j=0;j<n;j++) if(used[j] && ppids[i]==pids[j]){ inc=1; break; } }
            if(!inc) continue;
            used[i]=1; changed=1;
            int dup=0; for(int k=0;k<nseen;k++) if(seen[k]==pids[i]){ dup=1; break; }
            if(!dup && nseen<SBX_MEM_TREE_MAX){ seen[nseen++]=pids[i]; long r=sbx_read_rss_kb(pids[i]); if(r>0) sum+=r; }
            if(nseen>=SBX_MEM_TREE_MAX){ changed=0; break; }
        }
    }
    return sum;
}
static long sbx_tree_rss_kb(pid_t pid){
    long sum=0; pid_t seen[SBX_MEM_TREE_MAX]; int nseen=0;
    sbx_tree_sum(pid,0,&sum,seen,&nseen);
    if(nseen<=1) { long s2=sbx_tree_scan(pid); if(s2>sum) sum=s2; }
    return sum;
}
static int sbx_role_idx(void){ return g_l1_role==0?0:(g_l1_role==1?1:2); }
static void sbx_mem_recompute_locked(void){
    if(!SBXM) return;
    long total=0, rt[3]={0,0,0}; long ra[3]={0,0,0}; long aa=0;
    for(int i=0;i<SBX_MEM_SLOTS;i++){
        long pid=SBXM->mem_pid[i];
        if(pid>0){
            if(!sbx_mem_pid_alive(pid)){ SBXM->mem_pid[i]=0; SBXM->mem_rss_kb[i]=0; SBXM->mem_role[i]=0; }
            else {
                long rv=SBXM->mem_rss_kb[i]; total += rv;
                int ri=(int)SBXM->mem_role[i]; if(ri<0||ri>2) ri=2;
                rt[ri]+=rv; ra[ri]++; aa++;
            }
        }
    }
    SBXM->total_rss_kb=total;
    if(total>SBXM->total_rss_peak_kb) SBXM->total_rss_peak_kb=total;
    if(aa>SBXM->active_spawns_peak) SBXM->active_spawns_peak=aa;
    for(int r=0;r<3;r++){
        SBXM->role_active[r]=ra[r];
        if(ra[r]>SBXM->role_active_peak[r]) SBXM->role_active_peak[r]=ra[r];
        if(rt[r]>SBXM->role_rss_peak_kb[r]) SBXM->role_rss_peak_kb[r]=rt[r];
    }
}
static void sbx_mem_register(pid_t pid){
    if(!SBXM || pid<=0) return;
    sbx_mem_lock();
    int slot=-1;
    for(int i=0;i<SBX_MEM_SLOTS;i++) if(SBXM->mem_pid[i]==pid){ slot=i; break; }
    if(slot<0) for(int i=0;i<SBX_MEM_SLOTS;i++) if(SBXM->mem_pid[i]==0){ slot=i; break; }
    if(slot<0){
        long best=0; for(int i=0;i<SBX_MEM_SLOTS;i++){ if(i==0||SBXM->mem_ts[i]<best){ best=SBXM->mem_ts[i]; slot=i; } }
    }
    SBXM->mem_pid[slot]=pid; SBXM->mem_rss_kb[slot]=0; SBXM->mem_ts[slot]=now_ms(); SBXM->mem_role[slot]=sbx_role_idx();
    sbx_mem_recompute_locked();
    sbx_mem_unlock();
}
static void sbx_mem_sample(pid_t pid){
    if(!sbx_active()||!SBXM||pid<=0) return;
    long rss=sbx_tree_rss_kb(pid); if(rss<0) rss=0;
    sbx_mem_lock();
    int slot=-1;
    for(int i=0;i<SBX_MEM_SLOTS;i++) if(SBXM->mem_pid[i]==pid){ slot=i; break; }
    if(slot<0) for(int i=0;i<SBX_MEM_SLOTS;i++) if(SBXM->mem_pid[i]==0){ slot=i; break; }
    if(slot>=0){ SBXM->mem_pid[slot]=pid; SBXM->mem_rss_kb[slot]=rss; SBXM->mem_ts[slot]=now_ms(); SBXM->mem_role[slot]=sbx_role_idx(); }
    SBXM->rss_kb_last=rss;
    if(rss>SBXM->rss_peak_kb) SBXM->rss_peak_kb=rss;
    __sync_fetch_and_add(&SBXM->rss_samples,1);
    sbx_mem_recompute_locked();
    if(SBXM->total_rss_kb>SBXM->total_rss_peak_kb) SBXM->total_rss_peak_kb=SBXM->total_rss_kb;
    sbx_mem_unlock();
}
static void sbx_mem_finish(pid_t pid){
    if(!SBXM||pid<=0) return;
    sbx_mem_lock();
    for(int i=0;i<SBX_MEM_SLOTS;i++) if(SBXM->mem_pid[i]==pid){ SBXM->mem_pid[i]=0; SBXM->mem_rss_kb[i]=0; SBXM->mem_role[i]=0; }
    sbx_mem_recompute_locked();
    sbx_mem_unlock();
}
static void sbx_mem_refresh_active_locked(void){
    if(!SBXM) return;
    long now=now_ms(), total=0;
    for(int i=0;i<SBX_MEM_SLOTS;i++){
        long pid=SBXM->mem_pid[i];
        if(pid<=0) continue;
        if(!sbx_mem_pid_alive(pid)){ SBXM->mem_pid[i]=0; SBXM->mem_rss_kb[i]=0; SBXM->mem_role[i]=0; continue; }
        if(SBXM->mem_role[i]<0||SBXM->mem_role[i]>2) SBXM->mem_role[i]=sbx_role_idx();
        if(SBXM->mem_rss_kb[i]<=0 || now-SBXM->mem_ts[i]>=80){
            long r=sbx_tree_rss_kb((pid_t)pid); if(r<0) r=0;
            SBXM->mem_rss_kb[i]=r; SBXM->mem_ts[i]=now;
            if(r>SBXM->rss_peak_kb) SBXM->rss_peak_kb=r;
        }
        total += SBXM->mem_rss_kb[i];
    }
    SBXM->total_rss_kb=total;
    if(total>SBXM->total_rss_peak_kb) SBXM->total_rss_peak_kb=total;
    { long rt[3]={0,0,0}, ra[3]={0,0,0}, aa=0;
      for(int i=0;i<SBX_MEM_SLOTS;i++) if(SBXM->mem_pid[i]>0){
          long rv=SBXM->mem_rss_kb[i]; int ri=(int)SBXM->mem_role[i]; if(ri<0||ri>2) ri=2;
          rt[ri]+=rv; ra[ri]++; aa++;
      }
      if(aa>SBXM->active_spawns_peak) SBXM->active_spawns_peak=aa;
      for(int r=0;r<3;r++){ SBXM->role_active[r]=ra[r]; if(ra[r]>SBXM->role_active_peak[r]) SBXM->role_active_peak[r]=ra[r]; if(rt[r]>SBXM->role_rss_peak_kb[r]) SBXM->role_rss_peak_kb[r]=rt[r]; }
    }
}
static long sbx_mem_total_now(void){
    if(!SBXM) return 0;
    sbx_mem_lock(); sbx_mem_refresh_active_locked(); long t=SBXM->total_rss_kb; sbx_mem_unlock(); return t;
}
static int sbx_mem_reject_spawn(void){
    if(!sbx_active() || !SBXM || g_sbx_req.total_mem_mb<=0) return 0;
    long total=sbx_mem_total_now();
    long limit=(long)g_sbx_req.total_mem_mb*1024L;
    if(total<limit) return 0;
    __sync_fetch_and_add(&SBXM->spawns_exceeded,1);
    __sync_fetch_and_add(&SBXM->soft_limit_hits,1);
    SBXM->last_reject_ms=now_ms(); SBXM->last_reject_total_kb=total; SBXM->last_reject_limit_mb=g_sbx_req.total_mem_mb;
    char det[240];
    snprintf(det,sizeof det,"tool=%s total_rss_kb=%ld total_rss_mb=%ld limit_mb=%d action=reject_new_spawn kills=0",
             g_sbx_tool[0]?g_sbx_tool:"run_sh",total,total/1024,g_sbx_req.total_mem_mb);
    l1_audit_append("sandbox_memory", g_sbx_tool[0]?g_sbx_tool:"run_sh", "","denied","sandbox_memory_exceeded",det);
    return 1;
}
static void sbx_mem_snapshot(long *last,long *peak,long *total_kb,long *active,long *samples,long *exceeded){
    long l=0,p=0,t=0,a=0,sm=0,ex=0;
    if(SBXM){
        sbx_mem_lock(); sbx_mem_recompute_locked();
        l=SBXM->rss_kb_last; p=SBXM->rss_peak_kb; t=SBXM->total_rss_kb;
        sm=SBXM->rss_samples; ex=SBXM->spawns_exceeded;
        for(int i=0;i<SBX_MEM_SLOTS;i++) if(SBXM->mem_pid[i]>0) a++;
        sbx_mem_unlock();
    }
    if(last)*last=l; if(peak)*peak=p; if(total_kb)*total_kb=t; if(active)*active=a; if(samples)*samples=sm; if(exceeded)*exceeded=ex;
}
static void sbx_mem_json(SB *o){
    long last=0,peak=0,total=0,active=0,samples=0,exceeded=0;
    sbx_mem_snapshot(&last,&peak,&total,&active,&samples,&exceeded);
    sb_put(o,"{\"rss_kb_last\":"); sb_puti(o,last);
    sb_put(o,",\"rss_peak_kb\":"); sb_puti(o,peak);
    sb_put(o,",\"total_rss_kb\":"); sb_puti(o,total);
    sb_put(o,",\"total_rss_mb\":"); sb_puti(o,total/1024);
    sb_put(o,",\"total_rss_peak_kb\":"); sb_puti(o,SBXM?SBXM->total_rss_peak_kb:0);
    sb_put(o,",\"active_spawns\":"); sb_puti(o,active);
    sb_put(o,",\"active_spawns_peak\":"); sb_puti(o,SBXM?SBXM->active_spawns_peak:0);
    sb_put(o,",\"rss_samples\":"); sb_puti(o,samples);
    sb_put(o,",\"spawns_exceeded\":"); sb_puti(o,exceeded);
    sb_put(o,",\"soft_limit_hits\":"); sb_puti(o,SBXM?SBXM->soft_limit_hits:0);
    sb_put(o,",\"last_soft_reject_ms\":"); sb_puti(o,SBXM?SBXM->last_reject_ms:0);
    sb_put(o,",\"last_soft_reject_total_kb\":"); sb_puti(o,SBXM?SBXM->last_reject_total_kb:0);
    sb_put(o,",\"last_soft_reject_limit_mb\":"); sb_puti(o,SBXM?SBXM->last_reject_limit_mb:0);
    sb_put(o,",\"role_memory\":{\"client\":{\"active\":"); sb_puti(o,SBXM?SBXM->role_active[0]:0);
    sb_put(o,",\"active_peak\":"); sb_puti(o,SBXM?SBXM->role_active_peak[0]:0);
    sb_put(o,",\"rss_peak_kb\":"); sb_puti(o,SBXM?SBXM->role_rss_peak_kb[0]:0);
    sb_put(o,"},\"readonly\":{\"active\":"); sb_puti(o,SBXM?SBXM->role_active[1]:0);
    sb_put(o,",\"active_peak\":"); sb_puti(o,SBXM?SBXM->role_active_peak[1]:0);
    sb_put(o,",\"rss_peak_kb\":"); sb_puti(o,SBXM?SBXM->role_rss_peak_kb[1]:0);
    sb_put(o,"},\"admin\":{\"active\":"); sb_puti(o,SBXM?SBXM->role_active[2]:0);
    sb_put(o,",\"active_peak\":"); sb_puti(o,SBXM?SBXM->role_active_peak[2]:0);
    sb_put(o,",\"rss_peak_kb\":"); sb_puti(o,SBXM?SBXM->role_rss_peak_kb[2]:0);
    sb_put(o,"}}");
    sb_put(o,",\"total_mem_mb\":"); sb_puti(o,g_sbx_req.total_mem_mb);
    sb_put(o,",\"soft_limit_enabled\":"); sb_put(o,g_sbx_req.total_mem_mb>0?"true":"false");
    sb_put(o,",\"kills\":0,\"policy\":\"accounting+soft_limit only: /proc/<pid>/smaps_rollup tree RSS sampled ~100ms via children-file + /proc PPid scan fallback; reject NEW spawn when total_rss >= total_mem_mb; never kills running processes; NOT a cgroup hard limit and NOT an exact total-memory cap\"}");
}
static void sbx_json(SB *o){
    const char *mn = g_sbx.mode==2?"strict":(g_sbx.mode==1?"standard":"off");
    const char *sn = g_sbx.seccomp==3?"all":(g_sbx.seccomp==2?"danger":(g_sbx.seccomp==1?"net":"off"));
    sb_put(o,"{\"enabled\":"); sb_put(o,g_sbx.mode?"true":"false");
    sb_put(o,",\"mode\":"); sb_json_str(o,mn);
    sb_put(o,",\"config\":{\"cpu_s\":"); sb_puti(o,g_sbx.cpu_s);
    sb_put(o,",\"as_mb\":"); sb_puti(o,g_sbx.as_mb);
    sb_put(o,",\"data_mb\":"); sb_puti(o,g_sbx.data_mb);
    sb_put(o,",\"mmap_mb\":"); sb_puti(o,g_sbx.mmap_mb);
    sb_put(o,",\"nproc\":"); sb_puti(o,g_sbx.nproc);
    sb_put(o,",\"nofile\":"); sb_puti(o,g_sbx.nofile);
    sb_put(o,",\"fsize_mb\":"); sb_puti(o,g_sbx.fsize_mb);
    sb_put(o,",\"seccomp\":"); sb_json_str(o,sn);
    sb_put(o,",\"uid\":"); sb_puti(o,g_sbx.uid);
    sb_put(o,",\"mount_ns\":"); sb_puti(o,g_sbx.ns);
    sb_put(o,",\"total_mem_mb\":"); sb_puti(o,g_sbx.total_mem_mb);
    sb_put(o,"},\"role_policy\":{\"admin\":\"base\",\"client_mode\":"); sb_json_str(o,g_sbx_client_mode<0?"inherit":sbx_mode_name(g_sbx_client_mode));
    sb_put(o,",\"readonly_mode\":"); sb_json_str(o,g_sbx_readonly_mode<0?"inherit":sbx_mode_name(g_sbx_readonly_mode));
    sb_put(o,",\"tool_overrides\":"); sb_json_str(o,g_sbx_overrides);
    sb_put(o,"},\"boundary\":\"applies only to local run_sh child processes; upstream/builtin tools excluded; mount_ns is unshared+private propagation only (no pivot_root); mmap cap is single-call length; tree RSS accounting covers local sandbox children only (children-file + /proc PPid scan fallback)\",\"memory_policy\":\"accounting+soft_limit only: RLIMIT_DATA/AS + seccomp single-call mmap length cap + /proc/<pid>/smaps_rollup tree RSS sampling ~100ms; optional total_mem_mb soft quota rejects NEW spawns and audits, never kills running processes (kills=0); NOT a cgroup/VM hard limit and NOT an exact total-memory cap\",\"memory\":"); sbx_mem_json(o); sb_put(o,",\"kills\":0,\"counters\":{\"spawns\":"); sb_puti(o,SBXM?SBXM->spawns:0);
    sb_put(o,",\"execd_bypassed\":"); sb_puti(o,SBXM?SBXM->execd_bypassed:0);
    sb_put(o,",\"prepared\":"); sb_puti(o,SBXM?SBXM->prepared:0);
    sb_put(o,",\"rlimit_fail\":"); sb_puti(o,SBXM?SBXM->rlimit_fail:0);
    sb_put(o,",\"uid_dropped\":"); sb_puti(o,SBXM?SBXM->uid_dropped:0);
    sb_put(o,",\"uid_fail\":"); sb_puti(o,SBXM?SBXM->uid_fail:0);
    sb_put(o,",\"ns_ok\":"); sb_puti(o,SBXM?SBXM->ns_ok:0);
    sb_put(o,",\"ns_fail\":"); sb_puti(o,SBXM?SBXM->ns_fail:0);
    sb_put(o,",\"seccomp_ok\":"); sb_puti(o,SBXM?SBXM->seccomp_ok:0);
    sb_put(o,",\"seccomp_fail\":"); sb_puti(o,SBXM?SBXM->seccomp_fail:0);
    sb_put(o,",\"last_errno\":"); sb_puti(o,SBXM?SBXM->last_errno:0);
    sb_put(o,",\"hardening_failed\":"); sb_puti(o,SBXM?SBXM->hardening_failed:0);
    sb_put(o,",\"rss_samples\":"); sb_puti(o,SBXM?SBXM->rss_samples:0);
    sb_put(o,",\"rss_kb_last\":"); sb_puti(o,SBXM?SBXM->rss_kb_last:0);
    sb_put(o,",\"rss_peak_kb\":"); sb_puti(o,SBXM?SBXM->rss_peak_kb:0);
    sb_put(o,",\"spawns_exceeded\":"); sb_puti(o,SBXM?SBXM->spawns_exceeded:0);
    sb_put(o,",\"soft_limit_hits\":"); sb_puti(o,SBXM?SBXM->soft_limit_hits:0);
    sb_put(o,",\"active_spawns_peak\":"); sb_puti(o,SBXM?SBXM->active_spawns_peak:0);
    sb_put(o,",\"total_rss_kb\":"); sb_puti(o,SBXM?SBXM->total_rss_kb:0);
    sb_put(o,",\"total_rss_mb\":"); sb_puti(o,SBXM?SBXM->total_rss_kb/1024:0);
    sb_put(o,",\"total_rss_peak_kb\":"); sb_puti(o,SBXM?SBXM->total_rss_peak_kb:0);
    sb_put(o,"}}");
}

/* 执行 shell：合并 stdout+stderr，超时杀进程返回 code=124（与 Java Shell.exec 同语义） */
static void run_sh(const char *cmd, int timeout_ms, SB *out, int *exit_code){
    *exit_code = -1;
    if(sbx_active() && sbx_mem_reject_spawn()){
        *exit_code = 126;
        sb_put(out,"[sandbox] spawn rejected: total memory soft budget exceeded (new spawn denied; no running process killed; kills=0)\n");
        return;
    }
    int pfd[2];
    if(pipe(pfd)<0){ sb_put(out,"exec error: pipe failed"); return; }
    pid_t pid = fork();
    if(pid<0){ close(pfd[0]); close(pfd[1]); sb_put(out,"exec error: fork failed"); return; }
    if(pid==0){
        setpgid(0,0);
        close(pfd[0]);
        dup2(pfd[1],1); dup2(pfd[1],2);
        close(pfd[1]);
        sbx_apply_child();   /* v1.26: fork 后 exec 前设置 rlimit/seccomp/降权/ns */
        execl(sh_path(),"sh","-c",cmd,(char*)NULL);
        _exit(127);
    }
    close(pfd[1]);
    setpgid(pid,pid);
    int mem_on = sbx_active() && SBXM;
    if(mem_on) sbx_mem_register(pid);
    long deadline = now_ms() + timeout_ms;
    long last_samp = 0;
    char buf[16384];
    int timeout = 0;
    size_t total = 0;
    for(;;){
        if(mem_on){ long tn=now_ms(); if(tn-last_samp>=100){ sbx_mem_sample(pid); last_samp=tn; } }
        long rem = deadline - now_ms();
        if(rem<=0){ timeout=1; break; }
        struct pollfd pf; pf.fd=pfd[0]; pf.events=POLLIN; pf.revents=0;
        int wait_ms = rem>100?100:(int)rem;
        int pr = poll(&pf,1,wait_ms);
        if(pr<0){ if(errno==EINTR) continue; timeout=1; break; }
        if(pr==0){
            if(now_ms()>=deadline){ timeout=1; break; }
            if(mem_on){ sbx_mem_sample(pid); last_samp=now_ms(); }
            continue;
        }
        ssize_t n = read(pfd[0],buf,sizeof buf);
        if(n<0){ if(errno==EINTR) continue; break; }
        if(n==0) break;
        if(total < MAX_OUT){
            size_t take = (size_t)n;
            if(total+take > MAX_OUT) take = MAX_OUT-total;
            sb_putn(out,buf,take);
            total += take;
        }
        if(mem_on){ long tn=now_ms(); if(tn-last_samp>=100){ sbx_mem_sample(pid); last_samp=tn; } }
    }
    /* v1.12.0 (审计 F-P2-07/08): 先杀进程组再关读端。
     * 反过来关读端会让仍在写管道（SIGPIPE 已全局忽略）的子进程拿到 EPIPE 后继续跑，
     * 配合回收失败就会留下逃逸的孙进程。 */
    if(timeout){ kill(-pid,SIGKILL); kill(pid,SIGKILL); }
    if(mem_on) sbx_mem_sample(pid);
    close(pfd[0]);
    /* v1.11.0: 原来每次 usleep(10ms) 轮询，简单工具（sys_partitions 等均 13~14ms）几乎都在
     * 白等这一跳。改成先 sched_yield 密集探测（子进程刚关管道通常已退出），再 1ms 退避。 */
    int st = 0, reaped = 0;
    for(int i=0;i<900;i++){            /* v1.12.0: 回收预算 276ms → 约 900ms */
        pid_t r = waitpid(pid,&st,WNOHANG);
        if(r==pid){ reaped = 1; break; }
        if(r<0 && errno==ECHILD){ reaped = 1; st = 0; break; }
        if(r<0 && errno==EINTR) continue;
        if(i<24) sched_yield(); else usleep(1000);
    }
    if(mem_on) sbx_mem_finish(pid);
    *exit_code = timeout ? 124 : (reaped && WIFEXITED(st) ? WEXITSTATUS(st) : 125);
}

/* ============================================================
 * v1.13.0: 纯 C 直通（省掉 fork + /system/bin/sh，真机单次约 5ms）
 * 原则：只认能证明语义等价的最窄形态，任何可疑一律 return 0 交回 shell 原路，
 *       所以"打不开/读出错/形态不认识"时的输出与退出码仍由真实 shell 产生，行为不变。
 * ============================================================ */
static int g_bltin_en = -1;     /* -1=未初始化；由 LEMON_BLTIN=0 关闭 */
static int bltin_on(void){
    if(g_bltin_en < 0){
        const char *e = getenv("LEMON_BLTIN");
        g_bltin_en = (e && e[0]=='0') ? 0 : 1;
    }
    return g_bltin_en;
}

/* 读一个文件到 out；head<0 表示不截断，head>=0 表示按 head -N 的行语义截断。
 * 返回 1=已处理（*code 有效），0=交回 shell（文件打不开/超限/读错）。 */
static int blt_read_file(const char *path, long maxbytes, long head, SB *out, int *code, int *dud){
    if(dud) *dud = 0;
    out->len = 0; if(out->p) out->p[0] = 0;
    int fd = open(path, O_RDONLY|O_CLOEXEC);
    if(fd < 0){
        /* v1.13.1 (A-P1-01): 只有「open 失败且 cat 必然无输出」的 errno 才置 dud(ENOENT/EACCES/ENOTDIR/ELOOP)；
         * 其余(EMFILE/ENFILE/EIO…)交回 shell 原路，不猜结果 */
        if(dud && (errno==ENOENT || errno==EACCES || errno==ENOTDIR || errno==ELOOP)) *dud = 1;
        return 0;
    }
    struct stat st;
    if(fstat(fd,&st)!=0){ close(fd); return 0; }        /* v1.13.1 (A-P1-01): fstat 失败不置 dud，交回 shell */
    if(!S_ISREG(st.st_mode)){ close(fd); return 0; }    /* v1.13.1 (A-P1-01): 目录/设备/FIFO 等一律交回 shell。
        v1.13.0 把 !S_ISREG 与 open 失败共用 dud，`cat /dev/kmsg 2>/dev/null | head` 被当「打不开」静默给空输出（kmsg_dump 回归） */
    if(head == 0){ close(fd); *code = 0; return 1; }
    char buf[16384];
    long lines = 0;
    int stop = 0;
    while(!stop){
        ssize_t n = read(fd,buf,sizeof buf);
        if(n < 0){
            if(errno == EINTR) continue;
            close(fd); out->len = 0; out->p[0] = 0; return 0;
        }
        if(n == 0) break;
        size_t take = (size_t)n;
        if(head > 0){
            for(size_t i=0;i<take;i++){
                if(buf[i]=='\n'){
                    if(++lines >= head){ take = i+1; stop = 1; break; }
                }
            }
        }
        if(out->len + take > (size_t)maxbytes){ close(fd); out->len = 0; out->p[0] = 0; return 0; }
        sb_putn(out, buf, take);
    }
    close(fd);
    *code = 0;
    return 1;
}

/* 形态： [set +o pipefail 2>/dev/null;] cat PATH [2>&1|2>/dev/null] [| head -N] */
static int blt_cat(const char *cmd, SB *out, int *code){
    if(!cmd || !bltin_on()) return 0;
    const char *p = cmd;
    while(*p==' '||*p=='\t') p++;
    static const char PF[] = "set +o pipefail 2>/dev/null;";
    if(strncmp(p,PF,sizeof PF-1)==0){ p += sizeof PF-1; while(*p==' '||*p=='\t') p++; }
    if(strncmp(p,"cat ",4)!=0) return 0;
    p += 4;
    while(*p==' '||*p=='\t') p++;
    const char *ps = p;
    while(*p && *p!=' ' && *p!='\t') p++;
    size_t pl = (size_t)(p-ps);
    if(pl == 0 || pl >= 400) return 0;
    char path[400];
    memcpy(path,ps,pl); path[pl]=0;
    for(size_t i=0;i<pl;i++){
        char c = path[i];
        if(c=='$'||c=='`'||c=='*'||c=='?'||c=='|'||c=='&'||c==';'||c=='<'||c=='>'||
           c=='('||c==')'||c=='{'||c=='}'||c=='['||c==']'||c=='\''||c=='"'||c=='\\'||
           c=='~'||c=='='||c=='!') return 0;
        if((unsigned char)c < 0x20) return 0;
    }
    if(path[0]=='-') return 0;      /* v1.13.1 (A-P3-02): `cat --version` / `cat -` 之类的选项形不是文件，交回 shell */
    if(strncmp(path,"/proc/self",10)==0 || strncmp(path,"/proc/thread-self",17)==0) return 0;
        /* v1.13.1 (A-P3-03): 直通时 self 是内核连接子进程，shell 路是 cat 子进程，语义不同 → 交回 shell */
    long head = -1;
    int seen_head = 0, err_null = 0, err_out = 0;
    for(;;){
        while(*p==' '||*p=='\t') p++;
        if(!*p) break;
        if(strncmp(p,"2>&1",4)==0){ err_out = 1; p += 4; continue; }
        if(strncmp(p,"2>/dev/null",11)==0){ err_null = 1; p += 11; continue; }
        if(*p=='|' && !seen_head){
            seen_head = 1;
            p++;
            while(*p==' '||*p=='\t') p++;
            if(strncmp(p,"head ",5)!=0) return 0;
            p += 5;
            while(*p==' '||*p=='\t') p++;
            if(*p=='-') p++;
            long v = 0;
            if(*p=='$' && p[1]=='{'){
                /* 形如 ${lines:-40}：本内核的 args 只经 subst_cmd 的 $name 注入，从不设成 shell 变量，
                 * 所以这类展开恒等于其默认值 N，直接按 N 处理与 shell 完全一致。 */
                const char *q = p+2;
                if(!((*q>='a'&&*q<='z')||(*q>='A'&&*q<='Z')||*q=='_')) return 0;
                while((*q>='a'&&*q<='z')||(*q>='A'&&*q<='Z')||(*q>='0'&&*q<='9')||*q=='_') q++;
                if(q[0]!=':' || q[1]!='-') return 0;
                q += 2;
                if(!(*q>='0'&&*q<='9')) return 0;
                while(*q>='0'&&*q<='9'){ v = v*10 + (*q-'0'); if(v > 1000000) return 0; q++; }
                if(q[0]!='}' || q[1]!=0) return 0;
                p = q+1;
            } else {
                if(!(*p>='0'&&*p<='9')) return 0;
                while(*p>='0'&&*p<='9'){ v = v*10 + (*p-'0'); if(v > 1000000) return 0; p++; }
            }
            head = v;
            continue;
        }
        return 0;                     /* 其他任何尾巴：交回 shell */
    }
    int dud = 0;
    if(blt_read_file(path, (long)MAX_OUT, head, out, code, &dud)) return 1;
    /* 文件根本不存在、且 stderr 已被丢弃：shell 侧输出必然是空的，只有退出码要算对。
     * 有管道时退出码是最后一段 head 的（0）；没有管道时是 cat 的（1）。 */
    if(err_null && !err_out && (dud || access(path, F_OK) != 0)){
        out->len = 0; if(out->p) out->p[0] = 0;
        *code = (head >= 0) ? 0 : 1;
        return 1;
    }
    return 0;
}

/* ============================================================
 * v1.17.0 (S1): 纯 C 直通扩容 —— 只读文件类工具的命令序列解释器
 * 设计原则（比 v1.13 更严格）：
 *  - 只认列出的只读模板语法；任何未知语法/打开失败/非普通文件/输出超限
 *    都整体 return 0 交回 shell 原路，绝不猜结果；
 *  - 路径经 subst_cmd 注入后先按 shell 词规则去引号，再只允许
 *    [A-Za-z0-9/._-:+@,%] 与受控的通配 '*'（仅 /proc /sys /dev 且无 ..）；
 *  - /proc/self 仍只放行 /proc/self/mountinfo（mountinfo 按命名空间一致）。
 * ============================================================ */
static int blt_add(SB *o, const char *p, size_t n){
    if(o->len + n > (size_t)MAX_OUT) return 0;
    sb_putn(o, p, n);
    return 1;
}
static int blt_addc(SB *o, char c){ return blt_add(o, &c, 1); }

/* 解析一个 shell 词（支持 '...'、"..."、反斜杠、单引号内嵌 '\''），
 * 输出到 out（NUL 结尾）。返回长度；-1=遇到不支持的形态/无词。 */
static int blt_next_word(const char **pp, char *out, int cap){
    const char *p = *pp;
    while(*p==' '||*p=='\t') p++;
    if(!*p) return -1;
    int n = 0;
    while(*p && *p!=' ' && *p!='\t'){
        if(*p=='\''){
            p++;
            while(*p && *p!='\''){
                if(n+1>=cap) return -1;
                out[n++] = *p++;
            }
            if(*p!='\'') return -1;
            p++;
        } else if(*p=='"'){
            p++;
            while(*p && *p!='"'){
                if(*p=='\\'||*p=='$'||*p=='`') return -1;
                if(n+1>=cap) return -1;
                out[n++] = *p++;
            }
            if(*p!='"') return -1;
            p++;
        } else {
            if(*p=='\\'){
                p++;
                if(!*p || *p=='\n') return -1;
                if(n+1>=cap) return -1;
                out[n++] = *p++;
            } else if(*p=='$'||*p=='`'){
                return -1;
            } else {
                if(n+1>=cap) return -1;
                out[n++] = *p++;
            }
        }
    }
    out[n] = 0;
    *pp = p;
    return n;
}
static const char *blt_skip_ws(const char *p){ while(*p==' '||*p=='\t') p++; return p; }

static int blt_path_ok(const char *s){
    if(!s || !*s || s[0] != '/') return 0;
    size_t l = strlen(s);
    if(l >= 400) return 0;
    int star = 0;
    for(size_t i=0;i<l;i++){
        unsigned char c = (unsigned char)s[i];
        if((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||
           c=='/'||c=='.'||c=='_'||c=='-'||c==':'||c=='+'||c=='@'||c==','||c=='%') continue;
        if(c=='*'){ star = 1; continue; }
        return 0;
    }
    if(star){
        if(strncmp(s,"/proc/",6)!=0 && strncmp(s,"/sys/",5)!=0 && strncmp(s,"/dev/",5)!=0) return 0;
        if(strstr(s,"..")) return 0;
    }
    if(strncmp(s,"/proc/self",10)==0 && strcmp(s,"/proc/self/mountinfo")!=0) return 0;
    if(strncmp(s,"/proc/thread-self",17)==0) return 0;
    return 1;
}
static int blt_cmp_str(const void *a, const void *b){
    return strcmp(*(const char* const*)a, *(const char* const*)b);
}
static int blt_cmp_row(const void *a, const void *b){
    return strcmp((const char*)a, (const char*)b);
}
/* 展开可能含 '*' 的路径（结果按字节序排序，与 shell glob 的 C 排序一致）。
 * 返回 1=成功（n 可为 0），0=不支持/出错（交回 shell）。 */
#define BLT_GLOB_MAX 256
static int blt_expand(const char *pat, char **arr, int *n){
    *n = 0;
    if(!strchr(pat,'*')){
        char *d = strdup(pat);
        if(!d) return 0;
        arr[0] = d; *n = 1; return 1;
    }
    glob_t g;
    memset(&g,0,sizeof g);
    int r = glob(pat, GLOB_NOSORT, NULL, &g);
    if(r == GLOB_NOMATCH){ globfree(&g); return 1; }
    if(r != 0){ globfree(&g); return 0; }
    if(g.gl_pathc > BLT_GLOB_MAX){ globfree(&g); return 0; }
    for(size_t i=0;i<g.gl_pathc;i++){
        arr[i] = strdup(g.gl_pathv[i]);
        if(!arr[i]){
            for(int j=0;j<(int)i;j++) free(arr[j]);
            globfree(&g); return 0;
        }
    }
    *n = (int)g.gl_pathc;
    globfree(&g);
    if(*n > 1) qsort(arr, (size_t)*n, sizeof(char*), blt_cmp_str);
    return 1;
}
static void blt_free_arr(char **arr, int n){ for(int i=0;i<n;i++) free(arr[i]); }

/* 追加读一个普通文件到 raw。返回 1=成功/按 err_null 跳过，0=交回 shell。
 * skipped 置 1 表示发生了被 2>/dev/null 吞掉的失败（用于退出码）。 */
static long blt_count_nl(const SB *b){
    long n = 0;
    if(b->p) for(size_t i=0;i<b->len;i++) if(b->p[i]=='\n') n++;
    return n;
}
static int blt_append_file(const char *path, SB *raw, int err_null, int *skipped, long add_lines){
    if(add_lines == 0) return 1;
    int fd = open(path, O_RDONLY|O_CLOEXEC);
    if(fd < 0){
        if(err_null){ if(skipped) *skipped = 1; return 1; }
        return 0;
    }
    struct stat st;
    if(fstat(fd,&st)!=0){ close(fd); return 0; }
    if(!S_ISREG(st.st_mode)){
        /* 目录：cat dir 必然 EISDIR，stderr 被 2>/dev/null 吞掉时输出必为空、exit 1（安全）；
         * 字符设备/FIFO/套接字等可能真有数据（如 /dev/kmsg）→ 一律交回 shell。 */
        int isdir = S_ISDIR(st.st_mode);
        close(fd);
        if(isdir && err_null){
            if(skipped) *skipped = 1;
            return 1;
        }
        return 0;
    }
    char buf[16384];
    int stop = 0;
    while(!stop){
        ssize_t n = read(fd, buf, sizeof buf);
        if(n < 0){
            if(errno == EINTR) continue;
            close(fd);
            if(err_null){ if(skipped) *skipped = 1; return 1; }
            return 0;
        }
        if(n == 0) break;
        size_t take = (size_t)n;
        if(add_lines > 0){
            long seen = 0;
            for(size_t i=0;i<take;i++){
                if(buf[i]=='\n' && ++seen >= add_lines){ take = i+1; stop = 1; break; }
            }
        }
        if(raw->len + take > (size_t)MAX_OUT){ close(fd); return 0; }
        sb_putn(raw, buf, take);
    }
    close(fd);
    return 1;
}

/* 管道尾：trmode 0=无 1=NUL->空格 2=NUL->换行；grep 非 NULL 按行包含匹配；
 * head<0 不截断。成功返回 1（*code 有效），0=交回 shell。 */
static int blt_apply_pipe(const SB *raw, SB *out, int trmode, const char *grep, long head, int *code){
    int matched = 0;
    *code = 0;
    if(grep){
        const char *p = raw->p ? raw->p : "";
        size_t len = raw->len, off = 0;
        size_t gl = strlen(grep);
        long lines = 0;
        while(off < len){
            size_t e = off;
            while(e < len && p[e] != '\n') e++;
            size_t ll = e - off + (e < len ? 1 : 0);
            if(memmem(p+off, e-off, grep, gl)){
                matched = 1;
                if(head >= 0 && lines >= head) break;
                if(!blt_add(out, p+off, ll)) return 0;
                lines++;
            }
            off = e + (e < len ? 1 : 0);
            if(head >= 0 && lines >= head && matched) {
                /* 已经输出 head 行后可直接停（下一行无需再看） */
                if(head == 0) break;
            }
        }
        *code = matched ? 0 : 1;
        return 1;
    }
    long lines = 0;
    if(head == 0){ *code = 0; return 1; }
    const char *p = raw->p ? raw->p : "";
    size_t len = raw->len;
    for(size_t i=0;i<len;i++){
        char c = p[i];
        if(trmode == 1 && c == 0) c = ' ';
        else if(trmode == 2 && c == 0) c = '\n';
        if(!blt_addc(out, c)) return 0;
        if(c == '\n'){
            lines++;
            if(head > 0 && lines >= head) break;
        }
    }
    *code = 0;
    return 1;
}

/* 解析 head 参数：-N 或 -${var:-N}（模板变量恒为默认值） */
static int blt_parse_headnum(const char **pp, long *out){
    const char *p = blt_skip_ws(*pp);
    if(*p == '-') p++;
    long v = 0;
    if(*p == '$' && p[1] == '{'){
        const char *q = p + 2;
        if(!((*q>='a'&&*q<='z')||(*q>='A'&&*q<='Z')||*q=='_')) return 0;
        while((*q>='a'&&*q<='z')||(*q>='A'&&*q<='Z')||(*q>='0'&&*q<='9')||*q=='_') q++;
        if(q[0] != ':' || q[1] != '-') return 0;
        q += 2;
        if(!(*q>='0'&&*q<='9')) return 0;
        while(*q>='0'&&*q<='9'){ v = v*10 + (*q-'0'); if(v>1000000) return 0; q++; }
        if(q[0] != '}') return 0;
        p = q + 1;
    } else {
        if(!(*p>='0'&&*p<='9')) return 0;
        while(*p>='0'&&*p<='9'){ v = v*10 + (*p-'0'); if(v>1000000) return 0; p++; }
    }
    if(*p != 0 && *p != ' ' && *p != '\t') return 0;
    *out = v; *pp = p;
    return 1;
}

/* ---------- 单条命令 ---------- */
static int blt_comp_cat(const char *buf, SB *out, int *code){
    const char *p = buf + 3; /* after "cat" */
    if(*p != ' ' && *p != '\t') return 0;
    p = blt_skip_ws(p);
    char path[420];
    int pl = blt_next_word(&p, path, sizeof path);
    if(pl <= 0) return 0;
    if(path[0] == '-') return 0;
    if(!blt_path_ok(path)) return 0;
    int err_null = 0, err_out = 0;
    int trmode = 0, have_pipe = 0;
    char grep[64] = "";
    long head = -1;
    for(;;){
        p = blt_skip_ws(p);
        if(!*p) break;
        if(strncmp(p,"2>/dev/null",11)==0 && (p[11]==0||p[11]==' '||p[11]=='\t')){
            if(err_null||err_out) return 0;
            err_null = 1; p += 11; continue;
        }
        if(strncmp(p,"2>&1",4)==0 && (p[4]==0||p[4]==' '||p[4]=='\t')){
            if(err_null||err_out) return 0;
            err_out = 1; p += 4; continue;
        }
        if(*p == '|'){
            if(have_pipe) return 0;
            have_pipe = 1; p = blt_skip_ws(p+1);
            if(strncmp(p,"head",4)==0 && (p[4]==' '||p[4]=='\t')){
                p += 4;
                if(!blt_parse_headnum(&p,&head)) return 0;
            } else if(strncmp(p,"tr",2)==0 && (p[2]==' '||p[2]=='\t')){
                p += 2; p = blt_skip_ws(p);
                if(*p!='\'') return 0;
                p++;
                if(p[0]!='\\' || p[1]!='0') return 0;
                p += 2;
                if(*p!='\'') return 0;
                p++; p = blt_skip_ws(p);
                if(*p!='\'') return 0;
                p++;
                if(p[0]==' ' && p[1]=='\''){
                    trmode = 1; p += 2;
                } else if((p[0]=='\\' && p[1]=='n' && p[2]=='\'') ||
                          (p[0]=='\\' && p[1]=='0' && p[2]=='1' && p[3]=='2' && p[4]=='\'')){
                    trmode = 2; p += (p[1]=='n') ? 3 : 5;
                } else return 0;
                p = blt_skip_ws(p);
                if(*p == '|'){
                    p = blt_skip_ws(p+1);
                    if(strncmp(p,"head",4)!=0 || (p[4]!=' '&&p[4]!='\t')) return 0;
                    p += 4;
                    if(!blt_parse_headnum(&p,&head)) return 0;
                }
            } else if(strncmp(p,"grep",4)==0 && (p[4]==' '||p[4]=='\t')){
                p += 4; p = blt_skip_ws(p);
                if(*p=='-') return 0;
                int gl = blt_next_word(&p, grep, sizeof grep);
                if(gl <= 0) return 0;
                /* 只接受字面量（无正则元字符）；grep 基本正则与子串一致 */
                for(int i=0;i<gl;i++){
                    unsigned char c = (unsigned char)grep[i];
                    if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='-')) return 0;
                }
                p = blt_skip_ws(p);
                if(*p) return 0;
            } else return 0;
            continue;
        }
        return 0;
    }
    char *arr[BLT_GLOB_MAX]; int n = 0;
    if(!blt_expand(path, arr, &n)) return 0;
    SB raw; sb_init(&raw);
    int skipped = 0, ok = 1;
    if(n == 0){
        if(!(err_null && !err_out)) ok = 0;
        else skipped = 1;
    } else {
        for(int i=0;i<n;i++){
            long rem = -1;
            if(head >= 0 && trmode == 0 && !grep[0]){
                long lc = blt_count_nl(&raw);
                if(lc >= head) break;
                rem = head - lc;
            }
            if(!blt_append_file(arr[i], &raw, err_null && !err_out, &skipped, rem)){ ok = 0; break; }
        }
    }
    blt_free_arr(arr,n);
    if(!ok){ sb_free(&raw); return 0; }
    int rc = 0;
    if(!blt_apply_pipe(&raw, out, trmode, grep[0]?grep:NULL, head, &rc)){
        sb_free(&raw); return 0;
    }
    sb_free(&raw);
    if(grep[0]) *code = rc;
    else if(have_pipe) *code = 0;
    else *code = skipped ? 1 : 0;
    return 1;
}

static int blt_comp_ls(const char *buf, SB *out, int *code){
    const char *p = buf + 2;
    if(*p != ' ' && *p != '\t') return 0;
    p = blt_skip_ws(p);
    if(*p == '-') return 0;
    char ops[8][420]; int nops = 0;
    for(;;){
        p = blt_skip_ws(p);
        if(!*p) break;
        if(strncmp(p,"2>/dev/null",11)==0 && (p[11]==0||p[11]==' '||p[11]=='\t')) break;
        if(strncmp(p,"2>&1",4)==0 && (p[4]==0||p[4]==' '||p[4]=='\t')) break;
        if(*p == '|') break;
        if(nops >= 8) return 0;
        int l = blt_next_word(&p, ops[nops], sizeof ops[nops]);
        if(l <= 0) return 0;
        if(!blt_path_ok(ops[nops])) return 0;
        nops++;
    }
    if(nops == 0) return 0;
    int err_null = 0, err_out = 0;
    long head = -1; int wc_l = 0;
    for(;;){
        p = blt_skip_ws(p);
        if(!*p) break;
        if(strncmp(p,"2>/dev/null",11)==0 && (p[11]==0||p[11]==' '||p[11]=='\t')){ err_null=1; p+=11; continue; }
        if(strncmp(p,"2>&1",4)==0 && (p[4]==0||p[4]==' '||p[4]=='\t')){ err_out=1; p+=4; continue; }
        if(*p == '|'){
            p = blt_skip_ws(p+1);
            if(strncmp(p,"head",4)==0 && (p[4]==' '||p[4]=='\t')){ p+=4; if(!blt_parse_headnum(&p,&head)) return 0; continue; }
            if(strncmp(p,"wc",2)==0 && (p[2]==' '||p[2]=='\t')){
                p = blt_skip_ws(p+2);
                if(strncmp(p,"-l",2)!=0) return 0;
                p = blt_skip_ws(p+2); if(*p) return 0;
                wc_l = 1; continue;
            }
            return 0;
        }
        return 0;
    }
    (void)err_out;
    /* 逐个展开操作数（glob 与 shell 一致按字节序） */
    char *all[BLT_GLOB_MAX*2]; int na = 0;
    int any_glob = 0;
    for(int i=0;i<nops;i++) if(strchr(ops[i],'*')) any_glob = 1;
    for(int i=0;i<nops;i++){
        char *g[BLT_GLOB_MAX]; int gn=0;
        if(!blt_expand(ops[i], g, &gn)){
            for(int k=0;k<na;k++) free(all[k]); return 0;
        }
        if(gn == 0){
            if(err_null && !err_out){
                for(int k=0;k<na;k++) free(all[k]);
                *code = (head >= 0 || wc_l) ? 0 : 1;
                return 1;             /* 无匹配且吞错：空输出；无管道 exit 1（toybox ls 实测），有管道取末段 exit 0 */
            }
            for(int k=0;k<na;k++) free(all[k]);
            return 0;
        }
        if(na + gn > BLT_GLOB_MAX*2){
            blt_free_arr(g,gn); for(int k=0;k<na;k++) free(all[k]); return 0;
        }
        for(int j=0;j<gn;j++) all[na++] = g[j];
    }
    (void)any_glob;
    if(na > 1) qsort(all,(size_t)na,sizeof(char*),blt_cmp_str);
    SB raw; sb_init(&raw);
    int ok = 1;
    /* 多操作数：全文件（排序后逐行）或全目录（toybox 非 tty：path:\nnentries + 目录间空行）；混合交回 shell */
    if(na > 1){
        int alldir = 1, allfile = 1;
        for(int i=0;i<na;i++){
            struct stat st;
            if(stat(all[i],&st)!=0){ alldir = 0; allfile = 0; break; }
            if(S_ISDIR(st.st_mode)) allfile = 0; else alldir = 0;
        }
        if(allfile){
            for(int i=0;i<na;i++){
                if(!blt_add(&raw, all[i], strlen(all[i])) || !blt_addc(&raw,'\n')){ ok=0; break; }
            }
        } else if(alldir){
            for(int k=0;k<na && ok;k++){
                if(k){
                    if(!blt_addc(&raw,'\n')){ ok=0; break; }
                }
                if(!blt_add(&raw, all[k], strlen(all[k])) || !blt_add(&raw,":\n",2)){ ok=0; break; }
                DIR *d = opendir(all[k]);
                if(!d){ ok=0; break; }
                char names[BLT_GLOB_MAX][256]; int nn = 0;
                struct dirent *de;
                while((de = readdir(d)) != NULL){
                    if(strcmp(de->d_name,".")==0 || strcmp(de->d_name,"..")==0) continue;
                    if(nn >= BLT_GLOB_MAX){ ok = 0; break; }
                    snprintf(names[nn], sizeof names[nn], "%s", de->d_name);
                    nn++;
                }
                closedir(d);
                if(!ok) break;
                if(nn > 1) qsort(names,(size_t)nn,sizeof names[0],blt_cmp_row);
                for(int i=0;i<nn;i++){
                    if(!blt_add(&raw,names[i],strlen(names[i])) || !blt_addc(&raw,'\n')){ ok=0; break; }
                }
            }
        } else ok = 0;
    } else if(na == 1){
        struct stat st;
        if(stat(all[0],&st)!=0){
            if(err_null && !err_out){
                blt_free_arr(all,na); sb_free(&raw);
                *code = (head >= 0 || wc_l) ? 0 : 1;
                return 1;
            }
            ok = 0;
        }
        else if(S_ISDIR(st.st_mode)){
            DIR *d = opendir(all[0]);
            if(!d) ok = 0;
            else {
                char names[BLT_GLOB_MAX][256]; int nn = 0;
                struct dirent *de;
                while((de = readdir(d)) != NULL){
                    if(strcmp(de->d_name,".")==0 || strcmp(de->d_name,"..")==0) continue;
                    if(nn >= BLT_GLOB_MAX){ ok = 0; break; }
                    snprintf(names[nn], sizeof names[nn], "%s", de->d_name);
                    nn++;
                }
                closedir(d);
                if(ok){
                    if(nn > 1) qsort(names, (size_t)nn, sizeof names[0], blt_cmp_row);
                    for(int i=0;i<nn;i++){
                        if(!blt_add(&raw, names[i], strlen(names[i])) || !blt_addc(&raw,'\n')){ ok=0; break; }
                    }
                }
            }
        } else {
            if(!blt_add(&raw, all[0], strlen(all[0])) || !blt_addc(&raw,'\n')) ok = 0;
        }
    }
    blt_free_arr(all,na);
    if(!ok){ sb_free(&raw); return 0; }
    if(wc_l){
        long lines = 0;
        for(size_t i=0;i<raw.len;i++) if(raw.p[i]=='\n') lines++;
        char tmp[64]; int tl = snprintf(tmp,sizeof tmp,"%ld\n",lines);
        if(!blt_add(out,tmp,(size_t)tl)){ sb_free(&raw); return 0; }
        *code = 0;
    } else {
        int rc = 0;
        if(!blt_apply_pipe(&raw, out, 0, NULL, head, &rc)){ sb_free(&raw); return 0; }
        *code = 0;
    }
    sb_free(&raw);
    return 1;
}

static int blt_comp_echo(const char *buf, SB *out, int *code){
    const char *p = buf + 4;
    if(*p && *p!=' ' && *p!='\t') return 0;
    p = blt_skip_ws(p);
    if(!*p){ *code = 0; return blt_addc(out,'\n'); }
    char w[1024];
    int l = blt_next_word(&p, w, sizeof w);
    if(l < 0) return 0;
    int nl = 1;
    if(strcmp(w,"-n")==0){
        nl = 0;
        p = blt_skip_ws(p);
        if(*p){
            l = blt_next_word(&p, w, sizeof w);
            if(l < 0) return 0;
        } else w[0] = 0;
    } else if(w[0] == '-' && w[1] && (w[1]=='n'||w[1]=='e'||w[1]=='E')) {
        int opt = 1;
        for(int i=1; w[i]; i++) if(w[i]!='n' && w[i]!='e' && w[i]!='E'){ opt = 0; break; }
        if(opt) return 0;
    }
    if(strcmp(w,"-n")==0 || strcmp(w,"-e")==0 || strcmp(w,"-E")==0) return 0;
    p = blt_skip_ws(p);
    if(strncmp(p,"2>&1",4)==0 && (p[4]==0||p[4]==' '||p[4]=='\t')) p = blt_skip_ws(p+4);
    if(*p) return 0;
    if(!blt_add(out, w, strlen(w))) return 0;
    if(nl && !blt_addc(out,'\n')) return 0;
    *code = 0;
    return 1;
}

static int blt_comp_wc(const char *buf, SB *out, int *code){
    const char *p = buf + 2;
    if(*p != ' ' && *p != '\t') return 0;
    int fc=0, fl=0, fw=0;
    for(;;){
        p = blt_skip_ws(p);
        if(!*p) return 0;
        if(strcmp(p,"2>&1")==0){ p += 4; break; }
        if(strncmp(p,"2>&1",4)==0 && (p[4]==' '||p[4]=='\t')){ p += 4; continue; }
        if(strncmp(p,"-c",2)==0 && (p[2]==' '||p[2]=='\t')){ if(fc) return 0; fc=1; p+=2; continue; }
        if(strncmp(p,"-l",2)==0 && (p[2]==' '||p[2]=='\t')){ if(fl) return 0; fl=1; p+=2; continue; }
        if(strncmp(p,"-w",2)==0 && (p[2]==' '||p[2]=='\t')){ if(fw) return 0; fw=1; p+=2; continue; }
        break;
    }
    if(!fc || !fl || !fw) return 0;
    char path[420];
    int pl = blt_next_word(&p, path, sizeof path);
    if(pl <= 0 || !blt_path_ok(path)) return 0;
    p = blt_skip_ws(p);
    if(strncmp(p,"2>&1",4)==0 && (p[4]==0||p[4]==' '||p[4]=='\t')) p = blt_skip_ws(p+4);
    if(strncmp(p,"2>/dev/null",11)==0 && (p[11]==0||p[11]==' '||p[11]=='\t')) p = blt_skip_ws(p+11);
    if(*p) return 0;
    int fd = open(path, O_RDONLY|O_CLOEXEC);
    if(fd < 0) return 0;
    struct stat st;
    if(fstat(fd,&st)!=0 || !S_ISREG(st.st_mode)){ close(fd); return 0; }
    char b[16384];
    long lines=0, words=0, bytes=0; int inword=0;
    for(;;){
        ssize_t n = read(fd, b, sizeof b);
        if(n < 0){ if(errno==EINTR) continue; close(fd); return 0; }
        if(n == 0) break;
        bytes += n;
        for(ssize_t i=0;i<n;i++){
            unsigned char c = (unsigned char)b[i];
            if(c == '\n') lines++;
            int ws = (c==' '||c=='\t'||c=='\n'||c=='\r'||c=='\v'||c=='\f');
            if(ws){ inword = 0; }
            else if(!inword){ words++; inword = 1; }
        }
    }
    close(fd);
    char tmp[512];
    int tl = snprintf(tmp,sizeof tmp,"%ld %ld %ld %s\n", lines, words, bytes, path);
    if(tl <= 0 || !blt_add(out,tmp,(size_t)tl)) return 0;
    *code = 0;
    return 1;
}

static int blt_comp_uname(const char *buf, SB *out, int *code){
    const char *p = buf + 5;
    if(*p != ' ' && *p != '\t') return 0;
    p = blt_skip_ws(p);
    if(strncmp(p,"-a",2)!=0 || (p[2] && p[2]!=' ' && p[2]!='\t')) return 0;
    p = blt_skip_ws(p+2);
    if(strncmp(p,"2>&1",4)==0 && (p[4]==0||p[4]==' '||p[4]=='\t')) p = blt_skip_ws(p+4);
    if(*p) return 0;
    struct utsname u;
    if(uname(&u)!=0) return 0;
    char tmp[1024];
    int tl = snprintf(tmp,sizeof tmp,"%s %s %s %s %s Toybox\n", u.sysname, u.nodename, u.release, u.version, u.machine);
    if(tl <= 0 || tl >= (int)sizeof tmp) return 0;
    if(!blt_add(out,tmp,(size_t)tl)) return 0;
    *code = 0;
    return 1;
}

static int blt_comp_getenforce(const char *buf, SB *out, int *code){
    const char *p = buf + 10;
    while(*p==' '||*p=='\t') p++;
    if(*p) return 0;
    int fd = open("/sys/fs/selinux/enforce", O_RDONLY|O_CLOEXEC);
    if(fd < 0) return 0;
    char c = 0; ssize_t n = read(fd,&c,1); close(fd);
    if(n != 1) return 0;
    if(c == '1'){ *code = 0; return blt_add(out,"Enforcing\n",10); }
    if(c == '0'){ *code = 0; return blt_add(out,"Permissive\n",11); }
    return 0;
}

static int blt_comp_readlink(const char *buf, SB *out, int *code){
    const char *p = buf + 8;
    if(*p != ' ' && *p != '\t') return 0;
    p = blt_skip_ws(p);
    int force = 0;
    if(strncmp(p,"-f",2)==0 && (p[2]==' '||p[2]=='\t')){
        force = 1; p = blt_skip_ws(p+2);
    }
    char path[420];
    int pl = blt_next_word(&p, path, sizeof path);
    if(pl <= 0 || !blt_path_ok(path)) return 0;
    p = blt_skip_ws(p);
    if(strncmp(p,"2>&1",4)==0 && (p[4]==0||p[4]==' '||p[4]=='\t')) p = blt_skip_ws(p+4);
    if(*p) return 0;
    if(force){
        char res[1024];
        if(!realpath(path,res)) return 0;
        if(!blt_add(out,res,strlen(res)) || !blt_addc(out,'\n')) return 0;
        *code = 0;
        return 1;
    }
    struct stat st;
    if(lstat(path,&st)!=0) return 0;
    if(S_ISLNK(st.st_mode)){
        char tgt[1024];
        ssize_t n = readlink(path,tgt,sizeof tgt-1);
        if(n < 0) return 0;
        tgt[n] = 0;
        if(!blt_add(out,tgt,(size_t)n) || !blt_addc(out,'\n')) return 0;
        *code = 0;
        return 1;
    }
    *code = 1;      /* toybox readlink 非符号链接：无输出、exit 1（实测） */
    return 1;
}

/* 解析循环体（for f in PAT; do ...; done [2>/dev/null] | head -N），只接受两种固定模板 */
static int blt_comp_loop(const char *buf, SB *out, int *code){
    const char *p = buf;
    if(strncmp(p,"for ",4)!=0) return 0;
    p += 4;
    char var = *p;
    if((var!='f' && var!='d') || p[1]!=' ' || p[2]!='i' || p[3]!='n' || p[4]!=' ') return 0;
    p += 5;
    const char *ps = p;
    while(*p && *p!=';') p++;
    if(*p != ';') return 0;
    char pat[420]; size_t pn = (size_t)(p - ps);
    while(pn && (ps[pn-1]==' '||ps[pn-1]=='\t')) pn--;
    if(pn == 0 || pn >= sizeof pat) return 0;
    memcpy(pat, ps, pn); pat[pn] = 0;
    if(!blt_path_ok(pat) || !strchr(pat,'*')) return 0;
    p++;
    p = blt_skip_ws(p);
    int loop2 = 0, catnull = 0;
    if(var == 'f'){
        static const char t1[] = "do [ -f \"$f\" ] && { echo -n \"$(basename $f)=\"; cat $f";
        size_t tl = sizeof t1 - 1;
        if(strncmp(p,t1,tl)!=0) return 0;
        p += tl;
        if(strncmp(p," 2>/dev/null",12)==0){ catnull=1; p += 12; }
        static const char te[] = "; }; done";
        size_t el = sizeof te - 1;
        if(strncmp(p,te,el)!=0) return 0;
        p += el;
    } else {
        static const char t2[] = "do echo \"== $d ==\"; cat $d/device 2>/dev/null; done";
        size_t tl = sizeof t2 - 1;
        if(strncmp(p,t2,tl)!=0) return 0;
        p += tl;
        loop2 = 1;
    }
    int post_null = 0;
    p = blt_skip_ws(p);
    if(strncmp(p,"2>/dev/null",11)==0 && (p[11]==0||p[11]==' '||p[11]=='\t')){ post_null=1; p += 11; p = blt_skip_ws(p); }
    int loop_errnull = loop2 ? 1 : (catnull || post_null);
    long head = -1;
    if(*p == '|'){
        p = blt_skip_ws(p+1);
        if(strncmp(p,"head",4)!=0 || (p[4]!=' '&&p[4]!='\t')) return 0;
        p += 4;
        if(!blt_parse_headnum(&p,&head)) return 0;
        p = blt_skip_ws(p);
    }
    if(*p) return 0;

    char *arr[BLT_GLOB_MAX]; int n = 0;
    char basepat[420], origpat[420];
    int trail_slash = 0;
    size_t pl = strlen(pat);
    snprintf(origpat,sizeof origpat,"%s",pat);
    if(pl > 1 && pat[pl-1] == '/'){ trail_slash = 1; pat[pl-1] = 0; }
    snprintf(basepat,sizeof basepat,"%s",pat);
    if(!blt_expand(basepat, arr, &n)) return 0;

    SB raw; sb_init(&raw);
    int ok = 1;
    if(loop2 && trail_slash){
        /* 只保留目录；无目录时 shell 保留字面模式执行一次 for */
        int w = 0;
        for(int i=0;i<n;i++){
            struct stat st;
            if(stat(arr[i],&st)==0 && S_ISDIR(st.st_mode)) arr[w++] = arr[i];
            else free(arr[i]);
        }
        n = w;
        if(n == 0){
            char hdr[600];
            snprintf(hdr,sizeof hdr,"== %s ==\n", origpat);
            if(!blt_add(&raw,hdr,strlen(hdr))) ok = 0;
        }
    }
    for(int i=0;i<n && ok;i++){
        long rem = -1;
        if(head >= 0){
            long lc = blt_count_nl(&raw);
            if(lc >= head) break;
            rem = head - lc;
        }
        if(loop2){
            char hdr[600];
            if(trail_slash) snprintf(hdr,sizeof hdr,"== %s/ ==\n", arr[i]);
            else            snprintf(hdr,sizeof hdr,"== %s ==\n", arr[i]);
            if(!blt_add(&raw,hdr,strlen(hdr))){ ok=0; break; }
            char dp[900];
            snprintf(dp,sizeof dp,"%s/device",arr[i]);
            int sk = 0;
            rem = -1;   /* device 内容很小；保持 header 行不计入 head 的语义由 apply_pipe 统一处理 */
            if(!blt_append_file(dp,&raw,1,&sk,-1)){ ok=0; break; }
        } else {
            struct stat st;
            if(stat(arr[i],&st)!=0 || !S_ISREG(st.st_mode)) continue;
            const char *bn = strrchr(arr[i],'/');
            bn = bn ? bn+1 : arr[i];
            if(!blt_add(&raw,bn,strlen(bn)) || !blt_addc(&raw,'=')){ ok=0; break; }
            int sk = 0;
            if(!blt_append_file(arr[i],&raw,loop_errnull,&sk,rem)){ ok=0; break; }
        }
    }
    blt_free_arr(arr,n);
    if(!ok){ sb_free(&raw); return 0; }
    int rc = 0;
    if(!blt_apply_pipe(&raw, out, 0, NULL, head, &rc)){ sb_free(&raw); return 0; }
    sb_free(&raw);
    *code = 0;
    return 1;
}

static int blt_eval_simple(const char *s, SB *out, int *code, int *stop);

static int blt_eval_component(const char *cs, const char *ce, SB *out, int *code, int *stop){
    char buf[2048];
    size_t n = (size_t)(ce - cs);
    if(n == 0 || n >= sizeof buf) return 0;
    memcpy(buf, cs, n); buf[n] = 0;
    char *b = (char*)blt_skip_ws(buf);
    /* 尾部空白去掉 */
    size_t bl = strlen(b);
    while(bl && (b[bl-1]==' '||b[bl-1]=='\t'||b[bl-1]=='\n'||b[bl-1]=='\r')) b[--bl] = 0;
    if(!*b) return 1;
    if(!strchr(b,'\'') && !strchr(b,'"')){
        const char *oo = strstr(b," || ");
        if(oo){
            char left[2048];
            size_t ll = (size_t)(oo - b);
            if(ll >= sizeof left) return 0;
            memcpy(left,b,ll); left[ll]=0;
            size_t base = out->len;
            int lc = 0, lst = 0, lr = blt_eval_simple(left,out,&lc,&lst);
            if(lr && lc == 0){ *code = 0; if(lst) *stop = 1; return 1; }
            out->len = base; if(out->p) out->p[base] = 0;
            if(!lr) return 0;
            int rr = blt_eval_simple(oo + 4, out, code, stop);
            return rr;
        }
    }
    return blt_eval_simple(b, out, code, stop);
}

static int blt_eval_simple(const char *b, SB *out, int *code, int *stop){
    if(strcmp(b,"exit 0")==0){ *code = 0; *stop = 1; return 1; }
    if(strncmp(b,"cat",3)==0 && (b[3]==' '||b[3]=='\t')) return blt_comp_cat(b,out,code);
    if(strncmp(b,"ls",2)==0 && (b[2]==' '||b[2]=='\t')) return blt_comp_ls(b,out,code);
    if(strncmp(b,"echo",4)==0 && (b[4]==' '||b[4]=='\t'||b[4]==0)) return blt_comp_echo(b,out,code);
    if(strncmp(b,"wc",2)==0 && (b[2]==' '||b[2]=='\t')) return blt_comp_wc(b,out,code);
    if(strncmp(b,"uname",5)==0 && (b[5]==' '||b[5]=='\t')) return blt_comp_uname(b,out,code);
    if(strncmp(b,"getenforce",10)==0 && (b[10]==0||b[10]==' '||b[10]=='\t')) return blt_comp_getenforce(b,out,code);
    if(strncmp(b,"readlink",8)==0 && (b[8]==' '||b[8]=='\t')) return blt_comp_readlink(b,out,code);
    return 0;
}

/* 顶层入口： [set +o pipefail 2>/dev/null;] COMP ; COMP ; ... */
static int blt_eval(const char *cmd, SB *out, int *code){
    if(!cmd || !bltin_on()) return 0;
    out->len = 0; if(out->p) out->p[0] = 0;
    const char *p = blt_skip_ws(cmd);
    static const char PF[] = "set +o pipefail 2>/dev/null;";
    if(strncmp(p,PF,sizeof PF-1)==0){ p = blt_skip_ws(p + sizeof PF-1); }
    if(!*p) return 0;
    int stop = 0;
    *code = 0;
    while(*p){
        p = blt_skip_ws(p);
        if(!*p) break;
        if(strncmp(p,"for ",4)==0){
            int r = blt_comp_loop(p, out, code);
            if(!r){ out->len = 0; if(out->p) out->p[0] = 0; return 0; }
            return 1;      /* 循环组件固定位于序列末尾 */
        }
        /* 找顶层分号（跳过引号内的 ;） */
        const char *q = p;
        int quote = 0;
        while(*q){
            char c = *q;
            if(quote){
                if(c == quote) quote = 0;
            } else {
                if(c == '\'' || c == '"') quote = c;
                else if(c == '\\' && q[1]) q++;
                else if(c == ';') break;
            }
            q++;
        }
        if(!blt_eval_component(p, q, out, code, &stop)){
            out->len = 0; if(out->p) out->p[0] = 0;
            return 0;
        }
        if(stop) return 1;
        p = *q ? q + 1 : q;
    }
    return 1;
}
/* ---------- mem_stat：13 次 fork（wc/awk×3/sort×2/uniq/grep）在真机是 141ms ---------- */
#define BLT_MEM_DIR "/data/小柠檬资源/小柠檬记忆中心"
typedef struct { const char *lib; size_t liblen; long num; } BRec;
typedef struct { const char *lib; size_t liblen; long cnt; int idx; } BLib;

static int bcmp_str(const void *a, const void *b){ return strcmp(*(const char* const*)a, *(const char* const*)b); }
static int bcmp_rec_ln(const void *a, const void *b){
    const BRec *x=(const BRec*)a, *y=(const BRec*)b;
    int c = strncmp(x->lib,y->lib, x->liblen<y->liblen?x->liblen:y->liblen);
    if(c) return c;
    if(x->liblen != y->liblen) return x->liblen < y->liblen ? -1 : 1;
    return (x->num < y->num) ? -1 : (x->num > y->num ? 1 : 0);
}
static int bcmp_lib(const void *a, const void *b){
    const BLib *x=(const BLib*)a, *y=(const BLib*)b;
    int c = strncmp(x->lib,y->lib, x->liblen<y->liblen?x->liblen:y->liblen);
    if(c) return c;
    if(x->liblen != y->liblen) return x->liblen < y->liblen ? -1 : 1;
    return 0;
}
static long blt_grep_digit_lines(const char *path, int *ok){
    *ok = 0;
    int fd = open(path,O_RDONLY|O_CLOEXEC);
    if(fd < 0) return -1;
    char buf[16384]; long cnt = 0; int at_start = 1;
    for(;;){
        ssize_t n = read(fd,buf,sizeof buf);
        if(n < 0){ if(errno==EINTR) continue; close(fd); return -1; }
        if(n == 0) break;
        for(ssize_t i=0;i<n;i++){
            if(at_start && buf[i]>='0' && buf[i]<='9') cnt++;
            at_start = (buf[i]=='\n');
        }
    }
    close(fd); *ok = 1;
    return cnt;
}
static long blt_count_lines(const char *path, int *exists){
    *exists = 0;
    int fd = open(path,O_RDONLY|O_CLOEXEC);
    if(fd < 0) return -1;
    *exists = 1;
    char buf[16384]; long cnt = 0;
    for(;;){
        ssize_t n = read(fd,buf,sizeof buf);
        if(n < 0){ if(errno==EINTR) continue; close(fd); return -1; }
        if(n == 0) break;
        for(ssize_t i=0;i<n;i++) if(buf[i]=='\n') cnt++;
    }
    close(fd);
    return cnt;
}

/* v1.13.1 (A-P2-03): 输出封顶在 MAX_OUT（4 MB），口径同 run_sh（超出部分只计不存）——
 * 缺号循环在索引数据异常（编号很大）时曾无界增长（2M 缺号 → 34.9 MB；上限 99,999,999 → ~1.7 GB） */
static void blt_put(SB *o, const char *s, size_t n){
    if(o->len >= (size_t)MAX_OUT) return;
    size_t avail = (size_t)MAX_OUT - o->len;
    sb_putn(o, s, n < avail ? n : avail);
}
static void blt_putc(SB *o, char c){ blt_put(o, &c, 1); }
#define BLT_OUT(o, lit) blt_put((o), (lit), strlen(lit))

static int blt_mem_stat(SB *out, int *code){
    char tsv[512], map[512], gmap[512], btsv[512], msh[512];
    const char *md = getenv("LEMON_MEM_DIR");      /* 仅供测试/迁移：默认就是真机路径 */
    if(!md || !*md) md = BLT_MEM_DIR;
    snprintf(tsv, sizeof tsv, "%s/_索引/编号索引.tsv", md);
    snprintf(map, sizeof map, "%s/_索引/编号映射_旧到新.tsv", md);
    snprintf(gmap,sizeof gmap,"%s/_索引/编号映射_全局到库内.tsv", md);
    snprintf(btsv,sizeof btsv,"%s/_索引/内置归档索引_B.tsv", md);
    snprintf(msh, sizeof msh, "%s/_索引/mem.sh", md);
    struct stat st;
    if(stat(msh,&st)!=0) return 0;            /* 脚本缺失：让 shell 原路报 ERR + exit 3 */
    if(stat(tsv,&st)!=0 || !S_ISREG(st.st_mode)) return 0;
    long fl = (long)st.st_size;
    if(fl <= 0 || fl > (8L*1024*1024)) return 0;
    int fd = open(tsv,O_RDONLY|O_CLOEXEC);
    if(fd < 0) return 0;
    char *buf = (char*)malloc((size_t)fl+1);
    if(!buf){ close(fd); return 0; }
    long got = 0;
    while(got < fl){
        ssize_t n = read(fd, buf+got, (size_t)(fl-got));
        if(n < 0){ if(errno==EINTR) continue; free(buf); close(fd); return 0; }
        if(n == 0) break;
        got += n;
    }
    close(fd);
    if(got != fl || fl == 0 || buf[fl-1] != '\n'){ free(buf); return 0; }  /* 末行没换行时 wc -l 口径不同，交回 shell */
    buf[fl] = 0;

    long nrec = 0, cap = 4096;
    BRec *recs = (BRec*)malloc(sizeof(BRec)*(size_t)cap);
    BLib libs[80]; int nlib = 0;
    if(!recs){ free(buf); return 0; }
    long nlines = 0;
    char *p = buf, *e = buf + fl;
    while(p < e){
        char *le = (char*)memchr(p,'\n',(size_t)(e-p));
        if(!le) break;
        nlines++;
        char *t1 = (char*)memchr(p,'\t',(size_t)(le-p));
        char *t2 = t1 ? (char*)memchr(t1+1,'\t',(size_t)(le-t1-1)) : NULL;
        if(!t1 || !t2 || t1==p){ free(recs); free(buf); return 0; }   /* 字段不够/编号空：整份放弃 */
        for(char *q=p;q<t1;q++) if(*q<'0'||*q>'9'){ free(recs); free(buf); return 0; }
        if(t1 - p > 1 && p[0]=='0'){ free(recs); free(buf); return 0; }   /* v1.13.1 (A-P3-04): 前导零编号在 shell 口径按字面比较，数值化会误判重号 → 交回 shell */
        long num = 0;
        for(char *q=p;q<t1;q++){ num = num*10 + (*q-'0'); if(num > 99999999){ free(recs); free(buf); return 0; } }
        char *ls = t2+1;
        char *lend = (char*)memchr(ls,'\t',(size_t)(le-ls));
        if(!lend) lend = le;
        if(lend == ls){ free(recs); free(buf); return 0; }
        if(nrec >= cap){
            cap *= 2;
            BRec *nr = (BRec*)realloc(recs, sizeof(BRec)*(size_t)cap);
            if(!nr){ free(recs); free(buf); return 0; }
            recs = nr;
        }
        recs[nrec].lib = ls; recs[nrec].liblen = (size_t)(lend-ls); recs[nrec].num = num; nrec++;
        int found = 0;
        for(int i=0;i<nlib;i++){
            if(libs[i].liblen==(size_t)(lend-ls) && memcmp(libs[i].lib,ls,(size_t)(lend-ls))==0){ libs[i].cnt++; found=1; break; }
        }
        if(!found){
            if(nlib >= 80){ free(recs); free(buf); return 0; }
            libs[nlib].lib = ls; libs[nlib].liblen = (size_t)(lend-ls); libs[nlib].cnt = 1; nlib++;
        }
        p = le+1;
    }
    for(int i=0;i<nlib;i++)
        if(libs[i].liblen > 200){ free(recs); free(buf); return 0; }   /* v1.13.1 (A-P1-02): 库名过长交回 shell（h[512] 摆不下完整库名，输出也无法与 printf %-26s 对齐） */
    qsort(libs,(size_t)nlib,sizeof(BLib),bcmp_lib);
    qsort(recs,(size_t)nrec,sizeof(BRec),bcmp_rec_ln);

    BLT_OUT(out,"═══ 记忆中心 · 每库独立编号 健康度 ═══\n");
    { char h[256]; snprintf(h,sizeof h,"条目: %ld 条 ｜ 索引: %ld 字节\n", nlines, fl); BLT_OUT(out,h); }
    BLT_OUT(out,"── 各库分布（每库内部 1..N 连续为健康）──\n");
    for(int i=0;i<nlib;i++){
        char h[512];
        int w = snprintf(h,sizeof h,"  %.*s", (int)libs[i].liblen, libs[i].lib);
        if(w < 0) w = 0;
        if((size_t)w > sizeof h - 1) w = (int)(sizeof h - 1);   /* v1.13.1 (A-P1-02): snprintf 返回值是「本该写入长度」，截断后必须钳位，否则 h[w]=0 越界 */
        int pad = 26 - (int)libs[i].liblen;
        while(w > 0 && pad-- > 0 && (size_t)w < sizeof h-1) h[w++] = ' ';
        h[w] = 0;
        char h2[600];
        snprintf(h2,sizeof h2,"%s %ld条\n", h, libs[i].cnt);
        BLT_OUT(out,h2);
    }
    BLT_OUT(out,"── 库内缺号（应无）──\n");
    {
        int cur = -1; long prev = 0;
        for(long i=0;i<nrec;i++){
            int li = -1;
            for(int k=0;k<nlib;k++){
                if(libs[k].liblen==recs[i].liblen && memcmp(libs[k].lib,recs[i].lib,recs[i].liblen)==0){ li=k; break; }
            }
            if(li < 0){ free(recs); free(buf); out->len=0; out->p[0]=0; return 0; }
            if(li != cur){ cur = li; prev = 0; }
            if(recs[i].num > prev+1){
                for(long g=prev+1; g<recs[i].num; g++){
                    if(out->len >= (size_t)MAX_OUT) break;      /* v1.13.1 (A-P2-03) */
                    char h[600];
                    snprintf(h,sizeof h,"  缺 %.*s #%ld\n", (int)recs[i].liblen, recs[i].lib, g);
                    blt_put(out,h,strlen(h));
                }
            }
            if(recs[i].num > prev) prev = recs[i].num;
        }
    }
    BLT_OUT(out,"── 库内重号（应无）──\n");
    {
        /* sort|uniq -d 的口径：按 "库\t号" 字节序排序后取相邻重复的第一份 */
        char **key = (char**)malloc(sizeof(char*)*(size_t)(nrec>0?nrec:1));
        if(!key){ free(recs); free(buf); out->len=0; out->p[0]=0; return 0; }
        for(long i=0;i<nrec;i++){
            size_t kl = recs[i].liblen + 24;
            char *k = (char*)malloc(kl);
            if(!k){
                for(long j=0;j<i;j++) free(key[j]);
                free(key); free(recs); free(buf); out->len=0; out->p[0]=0; return 0;
            }
            snprintf(k,kl,"%.*s\t%ld",(int)recs[i].liblen, recs[i].lib, recs[i].num);
            key[i] = k;
        }
        qsort(key,(size_t)nrec,sizeof(char*),bcmp_str);
        for(long i=1;i<nrec;i++){
            if(strcmp(key[i],key[i-1])==0){
                if(out->len >= (size_t)MAX_OUT) break;      /* v1.13.1 (A-P2-03) */
                BLT_OUT(out,key[i]);
                blt_putc(out,' ');
                while(i+1<nrec && strcmp(key[i+1],key[i])==0) i++;
            }
        }
        for(long i=0;i<nrec;i++) free(key[i]);
        free(key);
    }
    blt_putc(out,'\n');
    BLT_OUT(out,"── 映射表 ──\n");
    {
        int ok1=0, ok2=0;
        long c1 = blt_grep_digit_lines(gmap,&ok1);
        long c2 = blt_grep_digit_lines(map,&ok2);
        if(!ok1 || !ok2 || c1 < 0 || c2 < 0){ free(recs); free(buf); out->len=0; out->p[0]=0; return 0; }
        char h[256];
        snprintf(h,sizeof h,"  全局号→库内: %ld 行 ｜ 260929旧→全局: %ld 行\n", c1, c2);
        BLT_OUT(out,h);
    }
    BLT_OUT(out,"── 内置归档区（B前缀 · 独立索引）──\n");
    {
        int ex = 0;
        long bn = blt_count_lines(btsv,&ex);
        if(ex && bn >= 0){
            char h[128]; snprintf(h,sizeof h,"  内置条目: %ld 条\n", bn);
            BLT_OUT(out,h);
        } else {
            BLT_OUT(out,"  （B 索引不存在，跑 rebuild 生成）\n");
        }
    }
    free(recs); free(buf);
    *code = 0;
    return 1;
}

/* 按工具名直通（返回 1=已处理）。目前只有 mem_stat。 */
static int blt_tool(const char *name, SB *out, int *code){
    if(!name || !bltin_on()) return 0;
    if(strcmp(name,"mem_stat")==0){
        if(blt_mem_stat(out,code)){ if(M) __sync_fetch_and_add(&M->bt_mem,1); return 1; }
        return 0;
    }
    return 0;
}

/* v1.12.0: 统一的本地工具执行入口 —— 先常驻执行器，不可用再退回 run_sh。
 * 语义与 v1.11 完全一致（同 exit code、同超时 124、同输出合并），
 * 所以 execd 挂了/池忙只会让调用变慢，不会让结果变样。 */
static int exec_tpl(const char *cmd, int timeout_ms, SB *out){
    int code = -1;
    int r = execd_run(cmd, timeout_ms, out, &code);
    if(r == 1) return code;
    if(r < 0) return -1;                 /* 已执行一半：不重跑，错误码 -1 交给失败分支 */
    out->len = 0;
    if(out->p) out->p[0] = 0;
    run_sh(cmd, timeout_ms, out, &code);
    return code;
}/* ============================================================
 * 上游桥：本地没有的工具（Java 编译内建类）转发 8788 Java 内核
 * ============================================================ */
static int write_all(int fd, const char *b, size_t n){
    size_t off = 0;
    while(off < n){
        ssize_t w = write(fd, b+off, n-off);
        if(w<0){ if(errno==EINTR) continue; return -1; }
        off += (size_t)w;
    }
    return 0;
}

static int ci_contains(const char *s, size_t n, const char *needle){
    size_t nl = strlen(needle);
    if(nl==0 || nl>n) return 0;
    for(size_t i=0;i+nl<=n;i++){
        size_t j=0;
        while(j<nl && tolower((unsigned char)s[i+j])==tolower((unsigned char)needle[j])) j++;
        if(j==nl) return 1;
    }
    return 0;
}

/* 极简 HTTP POST，读响应（读至对端关闭/超时），分离出响应体 */
static int http_post(const char *host,int port,const char *path,
                     const char *body,size_t blen,long timeout_ms,SB *resp){
    int fd = socket(AF_INET,SOCK_STREAM,0);
    if(fd<0) return -1;
    struct timeval tv; tv.tv_sec=(int)(timeout_ms/1000); tv.tv_usec=(suseconds_t)((timeout_ms%1000)*1000);
    setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof tv);
    setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&tv,sizeof tv);
    struct sockaddr_in sa; memset(&sa,0,sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_port   = htons((uint16_t)port);
    if(inet_pton(AF_INET,host,&sa.sin_addr)!=1){ close(fd); return -1; }
    if(connect(fd,(struct sockaddr*)&sa,sizeof sa)<0){ close(fd); return -1; }
    { int one = 1; setsockopt(fd,IPPROTO_TCP,TCP_NODELAY,&one,sizeof one); }   /* v1.13.0 */
    char head[512];
    snprintf(head,sizeof head,
        "POST %s HTTP/1.1\r\nHost: %s:%d\r\nContent-Type: application/json\r\n"
        "Content-Length: %zu\r\nConnection: close\r\n\r\n",
        path,host,port,blen);
    /* v1.13.0: 头+体合并成一次 write，避免两次小包触发 Nagle/delayed-ACK */
    {
        size_t hl = strlen(head);
        char *one_buf = (char*)malloc(hl + blen);
        if(one_buf){
            memcpy(one_buf, head, hl);
            if(blen) memcpy(one_buf+hl, body, blen);
            int wr = write_all(fd, one_buf, hl+blen);
            free(one_buf);
            if(wr < 0){ close(fd); return -1; }
        } else {
            if(write_all(fd,head,hl)<0 || write_all(fd,body,blen)<0){ close(fd); return -1; }
        }
    }
    SB raw; sb_init(&raw);
    char rbuf[16384];
    long deadline = now_ms()+timeout_ms;
    for(;;){
        long rem = deadline-now_ms();
        if(rem<=0) break;
        struct pollfd pf; pf.fd=fd; pf.events=POLLIN; pf.revents=0;
        int pr = poll(&pf,1,(int)rem);
        if(pr<=0) break;
        ssize_t n = read(fd,rbuf,sizeof rbuf);
        if(n<0){ if(errno==EINTR) continue; break; }
        if(n==0) break;
        sb_putn(&raw,rbuf,(size_t)n);
        if(raw.len > (32u*1024*1024)) break;
    }
    close(fd);
    const char *h = raw.p;
    /* v1.12.0 (审计 F-P1-01): 状态行必须校验，非 2xx 不能把 body 当成功结果 */
    int status = 0;
    if(raw.len > 12 && h[0]=='H' && h[1]=='T' && h[2]=='T' && h[3]=='P') status = atoi(h+9);
    const char *sep = strstr(h,"\r\n\r\n");
    size_t hlen, roff;
    if(sep){ hlen=(size_t)(sep-h); roff=(size_t)(sep-h+4); }
    else { hlen=raw.len; roff=raw.len; }
    /* 解析 Content-Length / chunked，剥出响应体 */
    int has_cl=0, chunked=0; size_t cl=0;
    {
        const char *p=h, *e=h+hlen;
        while(p<e){
            const char *le = (const char*)memchr(p,'\n',(size_t)(e-p));
            if(!le) le=e;
            size_t ll=(size_t)(le-p);
            if(ll && p[ll-1]=='\r') ll--;
            if(ll>15 && strncasecmp(p,"Content-Length:",15)==0){
                char b[32]; size_t t = ll-15<31?ll-15:31;
                memcpy(b,p+15,t); b[t]=0; cl=strtoul(b,NULL,10); has_cl=1;
            }
            if(ll>17 && strncasecmp(p,"Transfer-Encoding:",18)==0 && ci_contains(p+18,ll-18,"chunked")) chunked=1;
            p = le+1;
        }
    }
    const char *rest = h+roff; size_t rest_len = raw.len-roff;
    int incomplete = 0, chunk_done = 0;
    if(chunked){
        const char *q=rest, *qe=rest+rest_len;
        for(;;){
            const char *le=(const char*)memchr(q,'\n',(size_t)(qe-q));
            if(!le) break;
            char szb[24]; size_t sl=(size_t)(le-q);
            if(sl && q[sl-1]=='\r') sl--;
            if(sl>=sizeof szb) sl=sizeof szb-1;
            memcpy(szb,q,sl); szb[sl]=0;
            unsigned long csz = strtoul(szb,NULL,16);
            q = le+1;
            if(csz==0){ chunk_done = 1; break; }
            if((size_t)(qe-q) < csz) csz = (unsigned long)(qe-q);
            sb_putn(resp,q,csz);
            q += csz;
            if(q<qe && *q=='\r') q++;
            if(q<qe && *q=='\n') q++;
        }
    } else if(has_cl){
        if(rest_len < cl) incomplete = 1;      /* 半包：绝不能当成功结果 */
        size_t take = rest_len<cl ? rest_len : cl;
        sb_putn(resp,rest,take);
    } else {
        sb_putn(resp,rest,rest_len);
    }
    sb_free(&raw);
    if(chunked && !chunk_done) incomplete = 1;
    if(status && (status < 200 || status >= 300)) return -3;
    if(incomplete) return -2;
    return 0;
}

static int up_post_json(const char *jreq, SB *resp, long timeout_ms){
    return http_post(UP_HOST,UP_PORT,"/mcp",jreq,strlen(jreq),timeout_ms,resp);
}

/* 转发 tools/call，抽出 result.content[].text 拼接 */
static int g_up_unknown = 0;   /* v1.12.0: 上游明确回 -32601（不再靠文案子串猜，审计 F-P2-17） */
static int up_call(const char *tool, const char *args_raw, size_t args_len, SB *text, long timeout_ms){
    M->upstream++;
    g_up_unknown = 0;
    SB req; sb_init(&req);
    sb_put(&req,"{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":");
    sb_json_str(&req,tool);
    sb_put(&req,",\"arguments\":");
    if(args_len && args_raw) sb_putn(&req,args_raw,args_len);
    else sb_put(&req,"{}");
    sb_put(&req,"}}");
    SB resp; sb_init(&resp);
    int rc = up_post_json(req.p,&resp,timeout_ms);
    sb_free(&req);
    if(rc == -2 || rc == -3){
        __sync_fetch_and_add(&M->err_upstream,1);
        sb_put(text, rc==-3 ? "upstream http error: " : "upstream incomplete body: ");
        if(resp.len) sb_putn(text,resp.p,resp.len>1024?1024:resp.len);
        sb_free(&resp);
        return 2;
    }
    if(rc<0){ sb_free(&resp); return -1; }
    const char *rj = resp.p, *re = resp.p+resp.len;
    int found = 0, remote_err = 0;
    const char *rv=NULL; size_t rl=0;
    if(json_find(rj,re,"result",&rv,&rl)){
        {
            const char *iv=NULL; size_t il=0;
            if(json_find(rv,rv+rl,"isError",&iv,&il) && il>=4 && strncmp(iv,"true",4)==0) remote_err = 1;
        }
        const char *cv=NULL; size_t cl=0;
        if(json_find(rv,rv+rl,"content",&cv,&cl) && cl>1 && cv[0]=='['){
            const char *p = skip_ws(cv,cv+cl);
            if(p<cv+cl && *p=='[') p++;
            for(;;){
                p = skip_ws(p,cv+cl);
                if(p>=cv+cl || *p==']') break;
                const char *ms = p;
                p = skip_value(p,cv+cl);
                size_t ml = (size_t)(p-ms);
                const char *tv=NULL; size_t tl=0;
                char *ty = NULL;
                if(json_find(ms,ms+ml,"type",&tv,&tl)) ty = json_unescape(tv,tl);
                if(!ty || strcmp(ty,"text")==0){
                    if(json_find(ms,ms+ml,"text",&tv,&tl)){
                        size_t tlen = 0;                         /* v1.13.1 (A-P3-07) */
                        char *tx = json_unescape_n(tv,tl,&tlen);
                        if(tx){ sb_putn(text,tx,tlen); free(tx); found=1; }
                    }
                }
                if(ty) free(ty);
                p = skip_ws(p,cv+cl);
                if(p<cv+cl && *p==',') p++;
            }
        } else if(rv && rl){
            sb_putn(text,rv,rl>65536?65536:rl); found=1;
        }
        if(!found && rl){
            char *raw = (char*)malloc(rl+1);
            if(raw){ memcpy(raw,rv,rl); raw[rl]=0; sb_put(text,raw); free(raw); found=1; }
        }
    } else {
        const char *ev=NULL; size_t el=0;
        remote_err = 1;
        if(json_find(rj,re,"error",&ev,&el)){
            char cb[32] = "";
            if(json_str(ev,ev+el,"code",cb,sizeof cb)) g_up_unknown = (atoi(cb) == -32601);
            const char *mv=NULL; size_t ml=0;
            if(json_find(ev,ev+el,"message",&mv,&ml)){
                char *mm = json_unescape(mv,ml);
                if(mm){ sb_put(text,mm); free(mm); found=1; }
            }
        }
        if(!found){
            sb_put(text,"upstream error: ");
            sb_putn(text,rj,resp.len>512?512:resp.len);
            found=1;
        }
    }
    sb_free(&resp);
    return found ? (remote_err?2:0) : -1;
}

/* 上游 tools/list 共享内存缓存（v1.10.0）
 * 旧实现：每进程静态 SB，fork-per-connection 下每个子进程都要重拉 523KB。
 * 新实现：任何子进程刷新后写入 M->up_buf（seqlock），全员共享，TTL 60s；
 * 过期时刷新失败仍沿用旧快照（stale-while-revalidate）。 */
#define UP_TTL_MS 60000L

/* v1.11.0: 租约式刷新锁。v1.10.0 用 up_refreshing 裸 test-and-set，刷新进程被 kill/崩溃后
 * 该标志永久为 1，之后所有请求都不再刷新；若恰好死在写 up_buf 期间，up_gen 永久为奇数，
 * up_tools_get() 会一直拿不到快照，上游 tools/list 与转发能力整体失效。
 * 现在：owner=pid + 最近心跳时间戳，30s 无心跳视为死锁可接管。 */
#define UP_LEASE_MS 30000L
static int up_lock_try(void){
    if(!M) return 0;
    long me = (long)getpid(), now = now_ms();
    for(int i=0;i<4;i++){
        long owner = M->up_ref_owner;
        if(owner && owner != me && now - M->up_ref_ts < UP_LEASE_MS) return 0;
        if(owner == me && now - M->up_ref_ts < UP_LEASE_MS / 3) return 0;
        if(!__sync_bool_compare_and_swap(&M->up_ref_owner, owner, me)) continue;
        M->up_ref_ts = now;
        return 1;
    }
    return 0;
}
static void up_lock_release(void){
    if(!M) return;
    M->up_ref_ts = 0;
    __sync_bool_compare_and_swap(&M->up_ref_owner, (long)getpid(), 0);
}
/* 残缺代际自愈：仅当没有存活刷新者时把奇数代际推回偶数 */
static void up_gen_repair(void){
    if(!M) return;
    long owner = M->up_ref_owner;
    if(owner && owner != (long)getpid() && now_ms() - M->up_ref_ts < UP_LEASE_MS) return;
    long g = M->up_gen;
    if(g & 1){
        __sync_bool_compare_and_swap(&M->up_gen, g, (g & ~1L) + 2);
        __sync_fetch_and_add(&M->up_gen_repair,1);
    }
}
static int up_tools_refresh_shared(void){
    if(!M || !UP_ENABLED) return 0;
    if(!up_lock_try()) return 0;                     /* 已有存活刷新者 */
    long _t0 = now_ms();
    up_gen_repair();                                 /* 前一个刷新者可能死在写中途 */
    int ok = 0;
    SB req; sb_init(&req);
    sb_put(&req,"{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/list\"}");
    SB resp; sb_init(&resp);
    if(http_post(UP_HOST,UP_PORT,"/mcp",req.p,req.len,10000,&resp)==0){
        const char *rj=resp.p, *re=resp.p+resp.len;
        const char *rv=NULL, *tv=NULL; size_t rl=0, tl=0;
        if(json_find(rj,re,"result",&rv,&rl) && json_find(rv,rv+rl,"tools",&tv,&tl) && tl>1 && tv[0]=='[' && tl < UPT_CAP){
            /* v1.13.1 (A-P2-01): 置 odd 必须在 http_post 成功后、写 UI->e 之前——
             * v1.13.0 是先写 UI->e 再置奇，读侧在写期间读到偶数旧代际仍会命中撕裂的索引 */
            long g = M->up_gen;
            if(g & 1) g &= ~1L;
            M->up_gen = g | 1;               /* odd: 正在写（UI->e 与 up_buf 都在 odd 窗口内） */
            __sync_synchronize();
            int uniq = 0;
            int idxn = 0;                    /* v1.13.0: 索引条目数，越界则整份索引作废 */
            {
                const char *q = tv, *qe = tv + tl;
                const char *p = skip_ws(q,qe);
                if(p<qe && *p=='[') p++;
                for(;;){
                    p = skip_ws(p,qe);
                    if(p>=qe || *p==']') break;
                    const char *ms = p;
                    p = skip_value(p,qe);
                    char nm[128];
                    if(json_str(ms,p,"name",nm,sizeof nm) && !reg_find(nm)){
                        uniq++;
                        if(UI && idxn >= 0){
                            char ds[600];
                            if(!json_str(ms,p,"description",ds,sizeof ds)) ds[0]=0;
                            /* 装不下就整份索引作废（回退 JSON 解析），保证检索结果与老路径逐条一致 */
                            if(idxn >= UPIDX_MAX || strlen(nm) >= sizeof UI->e[0].name
                               || strlen(ds) >= sizeof UI->e[0].desc) idxn = -1;
                            else {
                                snprintf(UI->e[idxn].name,sizeof UI->e[0].name,"%s",nm);
                                snprintf(UI->e[idxn].desc,sizeof UI->e[0].desc,"%s",ds);
                                idxn++;
                            }
                        }
                    }
                    p = skip_ws(p,qe);
                    if(p<qe && *p==',') p++;
                }
            }
            long ng = (g | 1) + 1;
            memcpy(M->up_buf, tv, tl);
            M->up_buf[tl] = 0;
            M->up_len = (long)tl;
            M->up_ts = now_ms();
            M->up_uniq = uniq;
            M->up_uniq_tn = TN;
            M->up_ok = 1;
            if(UI){ UI->n = idxn; __sync_synchronize(); UI->gen = ng; }   /* 先 UI->gen 后 up_gen=ng：对不上就退回老路 */
            __sync_synchronize();
            M->up_gen = ng;                  /* even: 新代际（up_buf 与 UI 同时对新代际生效） */
            ok = 1;
        }
    }
    sb_free(&req); sb_free(&resp);
    if(ok){ __sync_fetch_and_add(&M->up_refresh_ok,1); M->up_refresh_ms = now_ms()-_t0; }
    else  { __sync_fetch_and_add(&M->up_refresh_fail,1); }
    up_lock_release();
    return ok;
}

/* 返回上游 tools 数组的快照副本（调用方 free）；过期时尝试刷新，失败沿用旧快照 */
static char *up_tools_get(void){
    if(!UP_ENABLED || !M) return NULL;
    if(!(M->up_ok && now_ms() - M->up_ts < UP_TTL_MS)){
        up_tools_refresh_shared();
    }
    int repaired = 0;
    for(int tries=0; tries<400; tries++){
        long g1 = M->up_gen;
        if(g1 & 1){
            __sync_synchronize();
            if(!repaired && tries>=50){ repaired = 1; up_gen_repair(); }  /* v1.11.0: 死锁自愈 */
            if(tries<20) sched_yield(); else usleep(1000);   /* v1.12.0: 自旋上限约 350ms→60ms */
            continue;
        }
        if(!M->up_ok) return NULL;
        long len = M->up_len;
        if(len <= 0 || len >= UPT_CAP) return NULL;
        char *copy = (char*)malloc((size_t)len+1);
        if(!copy) return NULL;
        memcpy(copy, M->up_buf, (size_t)len);
        copy[len] = 0;
        __sync_synchronize();
        if(M->up_gen == g1) return copy;
        free(copy);
    }
    return NULL;
}/* ============================================================
 * MCP 方法层（响应格式与 Java 内核完全同构）
 * ============================================================ */
/* 把 "a:string:desc,b:string:desc" 里真正的参数分隔符统一成 '|'
 * 判据：分隔符后（跳过空格）必须形如 key: 才算分隔，
 * 否则是描述里的普通逗号（如 "path:string:相对路径,可空列根目录"）。*/
static void normalize_params(char *s){
    char *p=s;
    while(*p){
        if(*p==','||*p=='|'){
            char *q=p+1; while(*q==' ') q++;
            char *r=q;
            while((*r>='A'&&*r<='Z')||(*r>='a'&&*r<='z')||(*r>='0'&&*r<='9')||*r=='_'||*r=='-') r++;
            if(r>q && *r==':') *p='|';
        }
        p++;
    }
}

static void sb_params_schema(SB *s, const char *params, const char *required){
    sb_put(s,"{\"type\":\"object\",\"properties\":{");
    int first=1;
    if(params && *params){
        char *tmp = strdup(params);
        normalize_params(tmp);
        char *sp = NULL;
        char *seg = strtok_r(tmp,"|",&sp);
        int nseg = 0;                     /* v1.15.0 (M14): 防御性上限，防病态 params 串；正常远达不到 */
        while(seg){
            if(++nseg > 4096) break;
            char *c1 = strchr(seg,':');
            if(c1){
                *c1=0;
                char *k=seg, *rest=c1+1;
                char *c2 = strchr(rest,':');
                const char *ty="string", *ds="";
                if(c2){ *c2=0; ty=rest; ds=c2+1; }
                else { ty=rest; }
                if(!first) sb_putc(s,',');
                first=0;
                sb_json_str(s,k);
                sb_put(s,":{\"type\":"); sb_json_str(s,ty);
                sb_put(s,",\"description\":"); sb_json_str(s,ds);
                sb_put(s,"}");
            }
            seg = strtok_r(NULL,"|",&sp);
        }
        free(tmp);
    }
    sb_put(s,"}");
    if(required && *required){
        char *rt = strdup(required);
        char *rsp = NULL;
        int rf = 1;
        sb_put(s,",\"required\":[");
        for(char *rn = strtok_r(rt,", ",&rsp); rn; rn = strtok_r(NULL,", ",&rsp)){
            if(!rf) sb_putc(s,',');
            rf = 0;
            sb_json_str(s,rn);
        }
        free(rt);
        sb_put(s,"]");
    }
    sb_put(s,"}");
}

/* ---------- 精简模式（lean）：只暴露白名单工具，避免 980 工具灌爆客户端上下文 ---------- */
/* v1.10.0: 精确名 → 哈希集 O(1)；冒号结尾的前缀条目 → 线性小表 */
static int  LEAN_STATE = -1;
static char **LEAN_EX = NULL; static int LEAN_EX_N = 0, LEAN_EX_CAP = 0;
static int  *LEAN_HT = NULL; static int LEAN_HT_CAP = 0;
static char **LEAN_PFX = NULL; static int LEAN_PFX_N = 0;

static void lean_add_exact(const char *s, size_t len){
    if(!s || !len) return;
    if(LEAN_EX_N==LEAN_EX_CAP){
        LEAN_EX_CAP = LEAN_EX_CAP ? LEAN_EX_CAP*2 : 128;
        LEAN_EX = (char**)realloc(LEAN_EX, sizeof(char*)*(size_t)LEAN_EX_CAP);
        if(!LEAN_EX) return;
    }
    char *x = (char*)malloc(len+1);
    if(!x) return;
    memcpy(x,s,len); x[len]=0;
    LEAN_EX[LEAN_EX_N++] = x;
}
static void lean_build_index(void){
    int cap = 256; while(cap < LEAN_EX_N*3) cap *= 2;
    LEAN_HT = (int*)malloc(sizeof(int)*(size_t)cap);
    if(!LEAN_HT){ LEAN_HT_CAP = 0; return; }
    for(int i=0;i<cap;i++) LEAN_HT[i] = -1;
    unsigned mask = (unsigned)(cap-1);
    for(int i=0;i<LEAN_EX_N;i++){
        unsigned h = hash_str(LEAN_EX[i]) & mask;
        while(LEAN_HT[h]!=-1) h = (h+1) & mask;
        LEAN_HT[h] = i;
    }
    LEAN_HT_CAP = cap;
}
static void lean_load(void){
    if(LEAN_STATE>=0) return;
    LEAN_STATE = 0;
    const char *f = getenv("LEMON_LEAN_FILE");
    if(!f) f = "/data/adb/lemon_core/lean.txt";
    FILE *fp = fopen(f,"r");
    if(fp){
        fseek(fp,0,SEEK_END); long n=ftell(fp); fseek(fp,0,SEEK_SET);
        if(n>0 && n<65536){
            char *buf = (char*)malloc((size_t)n+1);
            if(buf){
                size_t r=fread(buf,1,(size_t)n,fp); buf[r]=0;
                char *p = buf;
                while(*p){
                    char *nl = strchr(p,'\n');
                    size_t len = nl ? (size_t)(nl-p) : strlen(p);
                    if(len && p[0]!='#'){
                        if(p[len-1]==':'){
                            LEAN_PFX = (char**)realloc(LEAN_PFX, sizeof(char*)*(size_t)(LEAN_PFX_N+1));
                            if(LEAN_PFX){
                                char *x = (char*)malloc(len);
                                if(x){ memcpy(x,p,len-1); x[len-1]=0; LEAN_PFX[LEAN_PFX_N++] = x; }
                            }
                        } else {
                            size_t l2 = len;
                            while(l2 && (p[l2-1]=='\r' || p[l2-1]==' ')) l2--;
                            if(l2) lean_add_exact(p,l2);
                        }
                    }
                    if(!nl) break;
                    p = nl+1;
                }
                free(buf);
            }
        }
        fclose(fp);
    }
    if(LEAN_EX_N) lean_build_index();
    const char *e = getenv("LEMON_LEAN");
    if(e) LEAN_STATE = atoi(e) ? 1 : 0;
    else  LEAN_STATE = (LEAN_EX_N>0 || LEAN_PFX_N>0) ? 1 : 0;
}

static int lean_on(void){ lean_load(); return LEAN_STATE; }

static int lean_match(const char *name){
    if(!name) return 0;
    for(int i=0;i<LEAN_PFX_N;i++){
        size_t l = strlen(LEAN_PFX[i]);
        if(l && strncmp(name, LEAN_PFX[i], l)==0) return 1;
    }
    if(!LEAN_HT || !LEAN_HT_CAP || LEAN_EX_N==0) return 0;
    unsigned mask = (unsigned)(LEAN_HT_CAP-1);
    unsigned h = hash_str(name) & mask;
    for(int probe=0; probe<LEAN_HT_CAP; probe++){
        int i = LEAN_HT[h];
        if(i<0) return 0;
        if(i<LEAN_EX_N && strcmp(LEAN_EX[i], name)==0) return 1;
        h = (h+1) & mask;
    }
    return 0;
}

static void tl_entry(SB *out, int i){
    sb_put(out,"{\"name\":"); sb_json_str(out,TL[i].name);
    /* v1.15.0 (M12, 真机对拍 v1.9.0 后并入): 线上线在每工具顶层加了 "required":"a,b" 字符串；
     * 纯增量并集 —— 本标准 inputSchema.required 数组保留（v1.9.0 线把它删了，属倒退，不跟随）。 */
    if(TL[i].required && TL[i].required[0]){ sb_put(out,",\"required\":"); sb_json_str(out,TL[i].required); }
    char dbuf[9216];
    if(TL[i].desc[0]=='[') snprintf(dbuf,sizeof dbuf,"%s",TL[i].desc);
    else snprintf(dbuf,sizeof dbuf,"[%s] %s",TL[i].cat,TL[i].desc);
    sb_put(out,",\"description\":"); sb_json_str(out,dbuf);
    sb_put(out,",\"inputSchema\":"); sb_params_schema(out,TL[i].params,TL[i].required);
    sb_put(out,"}");
}

/* v1.12.0: tools/list 本地段预构建（all / lean 两档）。
 * 1288 个工具每次现拼要 strdup/strtok 出 473KB；改成父进程构建一次，
 * fork 出来的连接子进程靠 COW 直接读，全程零拷贝零重建。注册表换代自动重建。 */
static char  *g_tl_cache[2] = {NULL,NULL};
static size_t g_tl_clen[2]  = {0,0};
static int    g_tl_cn[2]    = {0,0};
static long   g_tl_gen = -1;
static long   g_tl_built = 0;

static void tl_cache_build(void){
    for(int v=0; v<2; v++){
        if(g_tl_cache[v]){ free(g_tl_cache[v]); g_tl_cache[v]=NULL; }
        g_tl_clen[v]=0; g_tl_cn[v]=0;
        int lean = (v==0) && lean_on();
        SB s; sb_init(&s);
        sb_put(&s,"{\"tools\":[");
        int first=1, cnt=0;
        for(int i=0;i<TN;i++){
            if(lean && !lean_match(TL[i].name)) continue;
            if(!first) sb_putc(&s,',');
            first=0;
            tl_entry(&s,i);
            cnt++;
        }
        g_tl_cache[v] = s.p;        /* 直接接管 SB 缓冲，不做二次拷贝 */
        g_tl_clen[v]  = s.len;
        g_tl_cn[v]    = cnt;
    }
    g_tl_gen = g_reg_gen;
    g_tl_built = now_ms();
}

/* v1.15.0 (M4): 并入线上 v1.9.0 的 cursor/limit 分页。
 * off<=0 && lim<=0 走原零拷贝全量路径（输出与 v1.14.0 逐字节一致）；
 * 分页时对 tl_cache 已构建好的 JSON 数组做切片扫描（skip_value），不重建条目。
 * v1.15.0 (M12, 真机对拍 v1.9.0 后修正): 返回/输出 total = 本次视图「可见」条目数
 * （本地该档视图条目 + 本视图纳入的 remote），与线上 v1.9.0 的 total 语义一致，
 * 且分页 nextCursor 以可见数为边界（曾用 TN+remote 当边界，lean 视图 nextCursor 会越界空转）。 */
static int l1_ns_filter_on(void);
static int l1_ns_allow_tool(const char *tool);
static int conf_on(void);
static int sb_tools_list(SB *out, int all, int off, int lim){
    int v = all ? 1 : 0;
    if(!g_tl_cache[v] || g_tl_gen != g_reg_gen) tl_cache_build();
    int nsf = l1_ns_filter_on();
    int paged = (off > 0 || lim > 0);
    int iter = paged || nsf;
    if(off < 0) off = 0;
    if(lim < 0) lim = 0;
    int first = 1, emitted = 0, idx = 0;
    if(iter){
        sb_put(out,"{\"tools\":[");
        const char *cs = g_tl_cache[v], *p = NULL;
        if(cs){
            const char *ce = cs + g_tl_clen[v];
            p = (const char*)memchr(cs,'[',g_tl_clen[v]);
            if(p){
                p++;
                for(;;){
                    p = skip_ws(p,ce);
                    if(p>=ce || *p==']') break;
                    const char *ms = p;
                    p = skip_value(p,ce);
                    if(p <= ms) break;
                    if(nsf){
                        char nm[512];
                        if(!json_str(ms,ms+(p-ms),"name",nm,sizeof nm) || !l1_ns_allow_tool(nm)){
                            p = skip_ws(p,ce);
                            if(p<ce && *p==',') p++;
                            continue;
                        }
                    }
                    if(idx>=off && (lim<=0 || emitted<lim)){
                        if(!first) sb_putc(out,',');
                        first=0;
                        sb_putn(out,ms,(size_t)(p-ms));
                        emitted++;
                    }
                    idx++;
                    p = skip_ws(p,ce);
                    if(p<ce && *p==',') p++;
                }
            }
        }
        first = (emitted == 0);
    } else {
        sb_putn(out, g_tl_cache[v], g_tl_clen[v]);
        first = (g_tl_cn[v] == 0);
        idx = g_tl_cn[v];
    }
    int remote = 0;
    if(UP_ENABLED){
        char *arr = up_tools_get();
        if(arr){
            size_t al = strlen(arr);
            const char *p = skip_ws(arr,arr+al);
            if(p<arr+al && *p=='[') p++;
            for(;;){
                p = skip_ws(p,arr+al);
                if(p>=arr+al || *p==']') break;
                const char *ms = p;
                p = skip_value(p,arr+al);
                size_t ml = (size_t)(p-ms);
                char nm[512];
                if(json_str(ms,ms+ml,"name",nm,sizeof nm) && !reg_find(nm) && !(all==0 && lean_on() && !lean_match(nm))
                   && (!nsf || l1_ns_allow_tool(nm))){
                    if(!iter || (idx>=off && (lim<=0 || emitted<lim))){
                        if(!first) sb_putc(out,',');
                        first=0;
                        sb_putn(out,ms,ml);
                        if(iter) emitted++;
                    }
                    idx++;
                    remote++;
                }
                p = skip_ws(p,arr+al);
                if(p<arr+al && *p==',') p++;
            }
            free(arr);
        }
    }
    if(conf_on() && strstr(out->p,"\"test_missing_capability\"")==NULL){
        if(!first) sb_putc(out,',');
        first=0;
        sb_put(out,"{\"name\":\"test_missing_capability\",\"description\":\"fixture requiring sampling capability\",\"inputSchema\":{\"type\":\"object\",\"properties\":{}}}");
    }
    if(conf_on() && strstr(out->p,"\"json_schema_2020_12_tool\"")==NULL){
        if(!first) sb_putc(out,',');
        first=0;
        sb_put(out,"{\"name\":\"json_schema_2020_12_tool\",\"description\":\"fixture tool for JSON Schema 2020-12 dialect coverage\",\"inputSchema\":{\"$schema\":\"https://json-schema.org/draft/2020-12/schema\",\"type\":\"object\",\"$defs\":{\"address\":{\"$anchor\":\"address\",\"type\":\"object\",\"properties\":{\"street\":{\"type\":\"string\"}}}},\"properties\":{\"name\":{\"type\":\"string\",\"minLength\":1}},\"allOf\":[{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\"}},\"anyOf\":[{\"required\":[\"name\"]},{\"required\":[\"extra\"]}]}],\"if\":{\"properties\":{\"name\":{\"const\":\"__never__\"}}},\"then\":{\"properties\":{\"extra\":{\"type\":\"string\"}}},\"else\":{\"properties\":{\"name\":{\"type\":\"string\"}}},\"required\":[\"name\"],\"additionalProperties\":false}}");
    }
    sb_put(out,"],\"local\":"); sb_puti(out,TN);
    sb_put(out,",\"remote_added\":"); sb_puti(out,remote);
    sb_put(out,",\"total\":"); sb_puti(out,idx);
    sb_put(out,",\"upstream_enabled\":"); sb_put(out,UP_ENABLED?"true":"false");
    sb_put(out,"}");
    return idx;
}

/* ---------- #418 防上下文撑爆：统一分流（限长 + 落盘） ----------
 * 四条返回路径（本地成功/本地失败/上游成功/上游失败）全走 sb_result_text，
 * 在此一处收口：超限 → UTF-8 安全截断 + 全文落盘 toolout/ + 一行提示。
 * g_slim_max：-1=未指定(默认4096)  0=全量(内部检测器专用)  >0=覆盖上限
 * fork-per-connection 模型：全局变量每连接独立进程，天然隔离。 ---------- */
static const char *TOOLOUT_DIR = "/data/lemonbrain/logs/toolout";
#define SLIM_DEFAULT_LIMIT 4096
static char g_slim_tool[160] = "";
static long g_slim_max = -1;

static size_t utf8_clip(const char *s, size_t n){
    if(n==0 || !s) return 0;
    /* ① 截断点落在续字节上(10xxxxxx)：回退到字符首 */
    while(n>0 && (s[n-1]&0xC0)==0x80) n--;
    if(n==0) return 0;
    /* ② 截断点落在多字节字符首字节上(C2~F4)但该字符不完整：整字符丢弃 */
    unsigned char c = (unsigned char)s[n-1];
    if(c>=0xC2 && c<=0xF4) n--;
    return n;
}

static int g_dump_cnt = 0;
/* v1.7.0: toolout 保留策略 —— 目录名带 yyyymmdd-hhmmss 前缀，字典序即时间序 */
static void toolout_reap(int keep){
    DIR *d = opendir(TOOLOUT_DIR);
    if(!d) return;
    struct dirent *de;
    char **names = NULL; int nn = 0, cap = 0;
    while((de = readdir(d))){
        size_t l = strlen(de->d_name);
        if(l < 5 || strcmp(de->d_name + l - 4, ".txt") != 0) continue;
        if(nn == cap){ cap = cap ? cap*2 : 64; names = (char**)realloc(names,(size_t)cap*sizeof(char*)); if(!names){ closedir(d); return; } }
        names[nn++] = strdup(de->d_name);
    }
    closedir(d);
    if(nn <= keep){ for(int i=0;i<nn;i++) free(names[i]); free(names); return; }
    for(int i=1;i<nn;i++){
        char *k = names[i]; int j = i-1;
        while(j>=0 && strcmp(names[j],k)>0){ names[j+1]=names[j]; j--; }
        names[j+1]=k;
    }
    int del = nn - keep;
    char p[1024];
    for(int i=0;i<del;i++){
        snprintf(p,sizeof p,"%s/%s",TOOLOUT_DIR,names[i]);
        unlink(p);
    }
    for(int i=0;i<nn;i++) free(names[i]);
    free(names);
}

static int slim_toolout_dump(const char *text, size_t len, char *path_out, size_t psz){
    struct stat st;
    /* mkdir 竞态(EEXIST)：另一并发连接先建了 = 目录可用，不算失败 */
    if(stat("/data/lemonbrain/logs",&st)!=0 &&
       (mkdir("/data/lemonbrain/logs",0755)!=0 && errno!=EEXIST)) return 0;
    if(stat(TOOLOUT_DIR,&st)!=0 &&
       (mkdir(TOOLOUT_DIR,0755)!=0 && errno!=EEXIST)) return 0;
    char ts[32];
    time_t tsec = time(NULL);
    struct tm tmv; localtime_r(&tsec,&tmv);
    snprintf(ts,sizeof ts,"%04d%02d%02d-%02d%02d%02d",
        tmv.tm_year+1900,tmv.tm_mon+1,tmv.tm_mday,tmv.tm_hour,tmv.tm_min,tmv.tm_sec);
    char safe[128]; size_t si=0;
    for(size_t i=0; g_slim_tool[i] && si<sizeof safe-1; i++){
        char c=g_slim_tool[i];
        safe[si++]=(isalnum((unsigned char)c)||c=='_'||c=='-')?c:'_';
    }
    safe[si]=0;
    if(!safe[0]){ safe[0]='t'; safe[1]=0; }
    snprintf(path_out,psz,"%s/%s-p%d-%s.txt",TOOLOUT_DIR,ts,(int)getpid(),safe);
    int fd=open(path_out,O_WRONLY|O_CREAT|O_TRUNC,0644);
    if(fd<0) return 0;
    size_t off=0;
    while(off<len){
        ssize_t w=write(fd,text+off,len-off);
        if(w<=0){ close(fd); return 0; }
        off+=(size_t)w;
    }
    close(fd);
    g_dump_cnt++;
    if((g_dump_cnt % 64) == 0) toolout_reap(60);
    return 1;
}

/* 在原始 JSON 片段里找 "key":数字（仅用于 maxChars，宽松匹配可接受：
 * 误命中只影响限长数值，全文永远落盘兜底，不丢数据） */
static long json_find_num(const char *s, size_t n, const char *key){
    /* 状态机解析：in_str 内的一切内容都只是字符串值，不参与匹配。
     * 这是为了挡住「参数值里内嵌 "maxChars":5 字样被误当配置」的针孔。 */
    char pat[64]; snprintf(pat,sizeof pat,"\"%s\"",key);
    size_t pl=strlen(pat);
    int in_str = 0;
    for(size_t i=0;i+pl<=n;i++){
        char c = s[i];
        if(in_str){
            if(c=='\\'){ i++; if(i+pl>n) break; }
            else if(c=='\"') in_str = 0;
            continue;
        }
        if(c=='\"'){
            if(memcmp(s+i,pat,pl)==0 && i+pl<n){
                size_t j=i+pl;
                while(j<n && (s[j]==' '||s[j]==':'||s[j]=='\t')) j++;
                if(j<n && (isdigit((unsigned char)s[j])||s[j]=='-'))
                    return strtol(s+j,NULL,10);
            }
            in_str = 1;   /* 非目标 key：进入字符串，跳过后续字符直到下一个未转义引号 */
            continue;
        }
    }
    return -1;
}

/* v1.13.0: len 版本 —— 工具输出含内嵌 NUL 时按字节长度输出（\u0000），不再在首个 NUL 处截断 */
static void sb_result_textn(SB *out, const char *idraw, const char *text, size_t tlen, int is_error){
    long slim_lim = (g_slim_max >= 0) ? g_slim_max : SLIM_DEFAULT_LIMIT;
    size_t slim_len = text ? tlen : 0;
    if(slim_lim > 0 && (long)slim_len > slim_lim){
        char pbuf[512];
        int dumped = slim_toolout_dump(text, slim_len, pbuf, sizeof pbuf);
        size_t cut = utf8_clip(text, (size_t)slim_lim);
        /* 截断体+提示拼成完整文本后统一走 sb_json_str 转义（防换行/引号打坏JSON） */
        size_t need = cut + 700;
        char *buf = (char*)malloc(need);
        if(buf){
            size_t off = 0;
            if(cut){ memcpy(buf, text, cut); off = cut; }
            int w = snprintf(buf+off, need-off,
                "\n[slim] 输出 %dB 超 %dB 上限", (int)slim_len, (int)slim_lim);
            if(w>0 && (size_t)w < need-off) off += (size_t)w;
            if(dumped) w = snprintf(buf+off, need-off, "，全文：%s", pbuf);
            else       w = snprintf(buf+off, need-off, "（落盘失败，请查 toolout 目录权限）");
            if(w>0 && (size_t)w < need-off) off += (size_t)w;
            buf[off] = 0;
            sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":");
            sb_put(out, idraw && *idraw ? idraw : "null");
            sb_put(out,",\"result\":{\"content\":[{\"type\":\"text\",\"text\":");
            sb_json_strn(out, buf, off);
            sb_put(out,"}],\"isError\":");
            sb_put(out, is_error?"true":"false");
            sb_put(out,"}}");
            free(buf);
            return;
        }
        /* malloc 失败：不截断走原路径，宁可不省也不坏数据 */
    }
    sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":");
    sb_put(out, idraw && *idraw ? idraw : "null");
    sb_put(out,",\"result\":{\"content\":[{\"type\":\"text\",\"text\":");
    sb_json_strn(out, text?text:"", text?tlen:0);
    sb_put(out,"}],\"isError\":");
    sb_put(out, is_error?"true":"false");
    sb_put(out,"}}");
}

static void sb_result_text(SB *out, const char *idraw, const char *text, int is_error){
    sb_result_textn(out, idraw, text, text?strlen(text):0, is_error);
}

static void sb_error(SB *out, const char *idraw, int code, const char *msg){
    sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":");
    sb_put(out, idraw && *idraw ? idraw : "null");
    sb_put(out,",\"error\":{\"code\":"); sb_puti(out,code);
    sb_put(out,",\"message\":"); sb_json_str(out,msg);
    sb_put(out,"}}");
}

/* 统计上游工具里本地没有的数量
 * v1.11.0: 不再整包 malloc+memcpy 523KB。原先 /readyz 与 initialize 每次调用都会白拷一整包
 * 上游 tools 数组（只为读一个已经预存在共享内存里的计数）。现在只读 M->up_uniq：
 * 过期则刷新（刷新内部自带 uniq 统计），拿不到就返回 0。 */
static int up_unique_count(void){
    if(!UP_ENABLED || !M) return 0;
    if(!(M->up_ok && now_ms() - M->up_ts < UP_TTL_MS)) up_tools_refresh_shared();
    if(!M->up_ok) return 0;
    long gen = M->up_gen;
    if(gen & 1) return (int)M->up_uniq;     /* 正在刷新：先用上一代结果 */
    return (int)M->up_uniq;
}

/* v1.11.0: /stats?tool= 的 %XX 解码（中文/特殊字符工具名原来查不到） */
static void url_decode(char *s){
    if(!s) return;
    char *w = s;
    for(char *p = s; *p; p++){
        if(*p=='%' && isxdigit((unsigned char)p[1]) && isxdigit((unsigned char)p[2])){
            char h[3] = { p[1], p[2], 0 };
            *w++ = (char)strtol(h,NULL,16);
            p += 2;
        } else if(*p=='+') *w++ = ' ';
        else *w++ = *p;
    }
    *w = 0;
}

/* ---------- v1.9.0: 进程自检辅助（rss / fd） ----------
 * v1.11.0 修正：原来读 /proc/self，而请求都跑在 fork 出来的临时子进程里，
 * 所以 /metrics 报的是子进程的 1MB/4fd，不是真主进程。改为按主进程 pid 读。 */
static long proc_rss_kb(long pid){
    long rss = 0;
    char path[64];
    snprintf(path,sizeof path,"/proc/%ld/statm", pid>0 ? pid : (long)getpid());
    FILE *sf = fopen(path,"r");
    if(sf){ long sz=0, rs=0; if(fscanf(sf,"%ld %ld",&sz,&rs)==2) rss = rs*4; fclose(sf); }
    return rss;
}
static int proc_fd_count(long pid){
    char path[64];
    snprintf(path,sizeof path,"/proc/%ld/fd", pid>0 ? pid : (long)getpid());
    DIR *d = opendir(path);
    if(!d) return -1;
    int n = 0; struct dirent *de;
    while((de = readdir(d))){ if(de->d_name[0] != '.') n++; }
    closedir(d);
    /* 读 /proc/self/fd 时目录句柄自己也在列表里，要减 1；读别的 pid 则不用 */
    return (pid > 0) ? n : (n > 0 ? n - 1 : n);
}

/* ---------- v1.9.0: 未知工具名相似推荐（本地注册表 + 上游缓存，大小写不敏感子串匹配，最多 3 个） ---------- */
static int dym_ci_contains(const char *hay, const char *needle){
    if(!hay || !needle || !*needle) return 0;
    size_t nl = strlen(needle);
    for(const char *p = hay; *p; p++){
        size_t i = 0;
        while(i < nl && p[i] && tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) i++;
        if(i == nl) return 1;
    }
    return 0;
}
static void did_you_mean(const char *name, char *out, size_t osz){
    if(!out || osz < 2) return;
    out[0] = 0;
    if(!name || !*name) return;
    size_t nl = strlen(name);
    if(nl < 3) return;                       /* 过短（如 fuzz 的单字符名）不做推荐 */
    int got = 0;
    for(int i=0;i<TN && got<3;i++){
        if(!TL[i].name) continue;
        if(dym_ci_contains(TL[i].name, name)){
            if(got && osz - strlen(out) > 2) strcat(out, ",");
            strncat(out, TL[i].name, osz - strlen(out) - 1);
            got++;
        }
    }
    if(got < 3 && UP_ENABLED){
        char *arr = up_tools_get();
        if(arr){
            size_t al = strlen(arr);
            const char *p = skip_ws(arr, arr+al);
            if(p < arr+al && *p == '[') p++;
            for(;;){
                p = skip_ws(p, arr+al);
                if(p >= arr+al || *p == ']') break;
                const char *ms = p;
                p = skip_value(p, arr+al);
                char nm[128];
                if(json_str(ms, ms + (size_t)(p-ms), "name", nm, sizeof nm) && !reg_find(nm) && dym_ci_contains(nm, name)){
                    if(got && osz - strlen(out) > 2) strcat(out, ",");
                    strncat(out, nm, osz - strlen(out) - 1);
                    got++;
                    if(got >= 3) break;
                }
                p = skip_ws(p, arr+al);
                if(p < arr+al && *p == ',') p++;
            }
            free(arr);
        }
    }
}

/* ============================================================
 * LemonPilot · 内核级数据感知智能体 —— 内建原生工具 (v1.3.0)
 * 授权：小良 · 2026-11-16
 * 感知：控件树语义解析（数据优先，视觉兜底）
 * 执行：动作原语 + 三级降级基础（协议/语义/GUI）
 * 结晶：成功路径沉淀为技能脚本，回放零Token
 * 护栏：敏感动作强制 confirm=1 + JSONL 全程审计
 * ============================================================ */
#define PILOT_DIR    "/data/lemonbrain/pilot"
#define PILOT_SKILLS PILOT_DIR "/skills"
#define PILOT_AUDIT  PILOT_DIR "/audit"
#define PILOT_UI     PILOT_DIR "/ui.xml"

typedef struct { char text[256], id[192], cls[96], pkg[96]; int x1,y1,x2,y2,click; } PElem;

static const char *parg(const char *k){
    for(int i=0;i<g_nargs;i++) if(strcmp(g_args[i].k,k)==0) return g_args[i].v;
    return NULL;
}
static int parg_int(const char *k, int def){ const char *v=parg(k); return (v&&*v)?atoi(v):def; }

static void pilot_dirs(void){
    mkdir(PILOT_DIR,0755); mkdir(PILOT_SKILLS,0755); mkdir(PILOT_AUDIT,0755);
}

/* ---- v1.4.0 动态数据绑定：任务内变量表 + {{var}} 替换 + POSIX正则提取 ---- */
typedef struct { char name[32]; char val[512]; } PVar;
static PVar g_pvars[16]; static int g_npvars = 0;
static void pvars_reset(void){ g_npvars = 0; }
static void pvar_set(const char *name, const char *val){
    if(!name||!*name) return;
    for(int i=0;i<g_npvars;i++) if(strcmp(g_pvars[i].name,name)==0){
        snprintf(g_pvars[i].val,sizeof g_pvars[i].val,"%s",val?val:""); return;
    }
    if(g_npvars>=16) return;
    snprintf(g_pvars[g_npvars].name,sizeof g_pvars[0].name,"%s",name);
    snprintf(g_pvars[g_npvars].val,sizeof g_pvars[0].val,"%s",val?val:"");
    g_npvars++;
}
static const char *pvar_get(const char *name){
    for(int i=0;i<g_npvars;i++) if(strcmp(g_pvars[i].name,name)==0) return g_pvars[i].val;
    return NULL;
}
static void pvar_subst(const char *in, char *out, size_t n){
    size_t o=0; const char *p=in;
    while(*p && o+1<n){
        if(p[0]=='{'&&p[1]=='{'){
            const char *e=strstr(p+2,"}}");
            if(e && (size_t)(e-(p+2))<32){
                char nm[32]; size_t l=(size_t)(e-(p+2));
                memcpy(nm,p+2,l); nm[l]=0;
                const char *v=pvar_get(nm);
                if(v){
                    size_t vl=strlen(v);
                    if(o+vl>=n) vl=n-o-1;
                    memcpy(out+o,v,vl); o+=vl; p=e+2; continue;
                }
            }
        }
        out[o++]=*p++;
    }
    out[o]=0;
}
/* 带变量替换的步骤字段读取 */
static int pj_str(const char *o, const char *e, const char *key, char *out, size_t n){
    if(!json_str(o,e,key,out,n)) return 0;
    char tmp[8192];
    pvar_subst(out,tmp,sizeof tmp);
    snprintf(out,n,"%s",tmp);
    return 1;
}
/* POSIX正则提取：有第1捕获组取组1，否则取整体匹配；返回malloc串 */
static char *pregex_extract(const char *pattern, const char *text){
    regex_t re; regmatch_t m[2];
    if(!pattern||!*pattern||!text) return NULL;
    if(regcomp(&re,pattern,REG_EXTENDED)!=0) return NULL;
    char *res=NULL;
    if(regexec(&re,text,2,m,0)==0){
        int g=(m[1].rm_so>=0)?1:0;
        size_t l=(size_t)(m[g].rm_eo-m[g].rm_so);
        res=(char*)malloc(l+1);
        if(res){ memcpy(res,text+m[g].rm_so,l); res[l]=0; }
    }
    regfree(&re);
    return res;
}

/* XML 属性值提取 + 实体反转义（仅在属性起始位置匹配，避免误中值内容） */
static int xml_attr(const char *s, const char *e, const char *key, char *out, size_t n){
    size_t kl=strlen(key);
    out[0]=0;
    for(const char *p=s;p+kl+2<e;p++){
        if((p==s||isspace((unsigned char)p[-1])) && strncmp(p,key,kl)==0 && p[kl]=='=' && p[kl+1]=='"'){
            const char *v=p+kl+2; const char *q=v;
            while(q<e && *q!='"') q++;
            size_t o=0;
            for(const char *c=v;c<q && o+1<n;c++){
                if(*c=='&'){
                    if(!strncmp(c,"&amp;",5)){out[o++]='&';c+=4;}
                    else if(!strncmp(c,"&lt;",4)){out[o++]='<';c+=3;}
                    else if(!strncmp(c,"&gt;",4)){out[o++]='>';c+=3;}
                    else if(!strncmp(c,"&quot;",6)){out[o++]='"';c+=5;}
                    else if(!strncmp(c,"&apos;",6)){out[o++]='\'';c+=5;}
                    else out[o++]=*c;
                } else out[o++]=*c;
            }
            out[o]=0; return 1;
        }
    }
    return 0;
}

/* 控件树 dump（失败自动重试一次） */
static int pilot_dump(char *err, size_t errn){
    SB o; sb_init(&o); int code=0;
    run_sh("uiautomator dump " PILOT_UI " >/dev/null 2>&1", 15000, &o, &code);
    if(code!=0){
        sb_free(&o); sb_init(&o);
        usleep(800000);
        run_sh("uiautomator dump " PILOT_UI " >/dev/null 2>&1", 15000, &o, &code);
    }
    sb_free(&o);
    if(code!=0){ snprintf(err,errn,"uiautomator dump 失败(code=%d)：可能锁屏/动画中/无障碍冲突",code); return 0; }
    return 1;
}

/* 解析 node 节点 → 语义元素表（只保留有 text 或 id 的语义节点） */
static int pilot_parse(const char *xml, PElem *arr, int max){
    int n=0; const char *p=xml;
    while(n<max && (p=strstr(p,"<node"))!=NULL){
        const char *q=p; int inq=0;
        while(*q){ if(*q=='"') inq=!inq; else if(*q=='>'&&!inq) break; q++; }
        if(!*q) break;
        PElem *el=&arr[n];
        memset(el,0,sizeof *el);
        xml_attr(p,q,"text",el->text,sizeof el->text);
        xml_attr(p,q,"resource-id",el->id,sizeof el->id);
        xml_attr(p,q,"class",el->cls,sizeof el->cls);
        xml_attr(p,q,"package",el->pkg,sizeof el->pkg);
        char b[64]="";
        if(xml_attr(p,q,"bounds",b,sizeof b)) sscanf(b,"[%d,%d][%d,%d]",&el->x1,&el->y1,&el->x2,&el->y2);
        char c[8]="";
        xml_attr(p,q,"clickable",c,sizeof c);
        el->click = (strcmp(c,"true")==0);
        if(el->text[0]||el->id[0]) n++;
        p=q+1;
    }
    return n;
}

static int pilot_load_ui(PElem **arr, char *err, size_t errn){
    if(!pilot_dump(err,errn)) return -1;
    size_t l=0; char *xml=read_file(PILOT_UI,&l);
    if(!xml){ snprintf(err,errn,"读取控件树文件失败"); return -1; }
    PElem *a=(PElem*)malloc(sizeof(PElem)*768);
    if(!a){ free(xml); snprintf(err,errn,"OOM"); return -1; }
    int n=pilot_parse(xml,a,768);
    free(xml);
    *arr=a; return n;
}

static int pilot_match(PElem *el, const char *text, const char *id){
    if(text&&*text && !strstr(el->text,text)) return 0;
    if(id&&*id && !strstr(el->id,id)) return 0;
    return 1;
}

/* 审计：JSONL 追加（按日分文件） */
static void pilot_audit(const char *task, int step, const char *act, const char *detail, const char *result, long ms){
    char path[256]; time_t t=time(NULL); struct tm tm; localtime_r(&t,&tm);
    snprintf(path,sizeof path,PILOT_AUDIT "/pilot-%04d%02d%02d.jsonl",tm.tm_year+1900,tm.tm_mon+1,tm.tm_mday);
    FILE *f=fopen(path,"a"); if(!f) return;
    SB s; sb_init(&s);
    sb_put(&s,"{\"ts\":"); sb_puti(&s,(long)t);
    sb_put(&s,",\"task\":"); sb_json_str(&s,task?task:"");
    sb_put(&s,",\"step\":"); sb_puti(&s,step);
    sb_put(&s,",\"act\":"); sb_json_str(&s,act?act:"");
    sb_put(&s,",\"detail\":"); sb_json_str(&s,detail?detail:"");
    sb_put(&s,",\"result\":"); sb_json_str(&s,result?result:"");
    sb_put(&s,",\"ms\":"); sb_puti(&s,ms);
    sb_put(&s,"}\n");
    fwrite(s.p,1,s.len,f); fclose(f); sb_free(&s);
}

static int pilot_name_ok(const char *s){
    if(!s||!*s||s[0]=='.') return 0;
    for(const unsigned char *p=(const unsigned char*)s;*p;p++)
        if(*p=='/'||*p=='\\'||*p=='"'||*p=='\''||*p<0x20) return 0;
    return 1;
}

static int pilot_write_skill(const char *name, const char *steps_raw, int runs){
    char path[512]; snprintf(path,sizeof path,PILOT_SKILLS "/%s.json",name);
    FILE *f=fopen(path,"w"); if(!f) return 0;
    SB s; sb_init(&s);
    sb_put(&s,"{\"name\":"); sb_json_str(&s,name);
    sb_put(&s,",\"updated\":"); sb_puti(&s,(long)time(NULL));
    sb_put(&s,",\"runs\":"); sb_puti(&s,runs);
    sb_put(&s,",\"steps\":"); sb_put(&s,steps_raw);
    sb_put(&s,"}\n");
    fwrite(s.p,1,s.len,f); fclose(f); sb_free(&s);
    return 1;
}

/* input text 转义：空格→%s，单引号→shell安全拼接 */
static void pilot_input_text(const char *txt, SB *cmd){
    sb_put(cmd,"input text '");
    for(const char *p=txt;*p;p++){
        if(*p==' ') sb_put(cmd,"%s");
        else if(*p=='\'') sb_put(cmd,"'\\''");
        else sb_putc(cmd,*p);
    }
    sb_putc(cmd,'\'');
}

static int pilot_pkg_ok(const char *s){
    if(!s||!*s) return 0;
    for(const char *p=s;*p;p++)
        if(!(isalnum((unsigned char)*p)||*p=='.'||*p=='_')) return 0;
    return 1;
}

/* ---- 工具1：pilot_perceive 语义感知 ---- */
static void pilot_perceive(SB *text){
    char err[256]=""; PElem *arr=NULL;
    int n=pilot_load_ui(&arr,err,sizeof err);
    if(n<0){ sb_put(text,err); return; }
    const char *kw=parg("keyword"); int limit=parg_int("limit",40);
    if(limit<1) limit=1; if(limit>200) limit=200;
    int shown=0, matched=0;
    sb_put(text,"[pilot] 语义元素表");
    if(n>0) { sb_put(text," · 当前包: "); sb_put(text,arr[0].pkg); }
    sb_putc(text,'\n');
    for(int i=0;i<n;i++){
        if(kw&&*kw && !pilot_match(&arr[i],kw,kw)) continue;
        matched++;
        if(shown>=limit) continue;
        sb_putc(text,'['); sb_puti(text,i); sb_put(text,"] ");
        if(arr[i].text[0]){ sb_put(text,"text="); sb_json_str(text,arr[i].text); sb_putc(text,' '); }
        if(arr[i].id[0]){ sb_put(text,"id="); sb_put(text,arr[i].id); sb_putc(text,' '); }
        sb_put(text,arr[i].cls);
        char b[80]; snprintf(b,sizeof b," [%d,%d][%d,%d]",arr[i].x1,arr[i].y1,arr[i].x2,arr[i].y2);
        sb_put(text,b);
        if(arr[i].click) sb_put(text," click");
        sb_putc(text,'\n');
        shown++;
    }
    sb_put(text,"共 "); sb_puti(text,n); sb_put(text," 个语义节点");
    if(kw&&*kw){ sb_put(text,"，关键词命中 "); sb_puti(text,matched); }
    if(matched>shown){ sb_put(text,"，仅显示前 "); sb_puti(text,shown); sb_put(text," 条(limit可调)"); }
    free(arr);
}

/* ---- 工具2：pilot_tap 语义点击 ---- */
static void pilot_tap(SB *text){
    const char *t=parg("text"), *id=parg("id");
    if((!t||!*t)&&(!id||!*id)){ sb_put(text,"需要 text 或 id 定位参数"); return; }
    char err[256]=""; PElem *arr=NULL;
    int n=pilot_load_ui(&arr,err,sizeof err);
    if(n<0){ sb_put(text,err); return; }
    int want=parg_int("index",0), hit=-1, cnt=0;
    for(int i=0;i<n;i++){
        if(!pilot_match(&arr[i],t,id)) continue;
        if(cnt==want){ hit=i; break; }
        cnt++;
    }
    if(hit<0){
        sb_put(text,"未找到匹配控件。当前可见语义节点(前10):\n");
        for(int i=0;i<n&&i<10;i++){
            sb_put(text,"  "); sb_json_str(text,arr[i].text);
            if(arr[i].id[0]){ sb_put(text," / "); sb_put(text,arr[i].id); }
            sb_putc(text,'\n');
        }
        free(arr); return;
    }
    PElem *el=&arr[hit];
    int cx=(el->x1+el->x2)/2, cy=(el->y1+el->y2)/2;
    char cmd[128]; snprintf(cmd,sizeof cmd,"input tap %d %d",cx,cy);
    SB o; sb_init(&o); int code;
    run_sh(cmd,10000,&o,&code); sb_free(&o);
    pilot_audit("pilot_tap",0,"tap",el->text[0]?el->text:el->id,code==0?"ok":"fail",0);
    sb_put(text,code==0?"已点击: ":"点击失败: ");
    sb_json_str(text,el->text[0]?el->text:el->id);
    char b[96]; snprintf(b,sizeof b," @(%d,%d) bounds[%d,%d][%d,%d]",cx,cy,el->x1,el->y1,el->x2,el->y2);
    sb_put(text,b);
    free(arr);
}

/* ---- 工具3：pilot_run 任务执行（技能回放/步骤序列） ---- */
/* ================= LemonPilot v2.0 稳定性原语（261204） ================= */
/* 屏幕逻辑尺寸（wm size，失败回退 1080x2400） */
static void pilot_screen_wh(int *w, int *h){
    static int W=0, H=0;
    if(!W){
        SB o; sb_init(&o); int rc=0;
        run_sh("wm size",5000,&o,&rc);
        const char *x = o.p ? strstr(o.p,"x") : NULL;
        if(x){
            const char *s=x;
            while(s>o.p && isdigit((unsigned char)s[-1])) s--;
            int a=atoi(s), b=atoi(x+1);
            if(a>0 && b>0){ W=a; H=b; }
        }
        sb_free(&o);
        if(!W){ W=1080; H=2400; }
    }
    *w=W; *h=H;
}

/* 动态文本判定：纯数字/时间(12:34)视为滚动噪声，不计入稳定性 */
static int pilot_dyn_text(const char *t){
    if(!t || !*t) return 1;
    int digits=0;
    for(const char *p=t; *p; p++){
        if(isdigit((unsigned char)*p)) digits++;
        else if(*p==':' || *p==' ' || *p=='.' || *p=='-') continue;
        else return 0;
    }
    return digits>0;
}

/* 控件树里是否命中（by_id=1 比 id，否则比 text） */
static int pilot_has_text(PElem *ua, int n, const char *key, int by_id){
    for(int i=0;i<n;i++){
        const char *t = by_id ? ua[i].id : ua[i].text;
        if(t && strstr(t,key)) return 1;
    }
    return 0;
}

/* 轮询等待：want=1 等出现，want=0 等消失。1=达成 0=超时 */
static int pilot_wait_for(const char *key, int by_id, int want, int timeout_ms, int gap_ms){
    if(gap_ms<200) gap_ms=200;
    if(gap_ms>3000) gap_ms=3000;
    if(timeout_ms<0) timeout_ms=0;
    if(timeout_ms>120000) timeout_ms=120000;
    long t0=now_ms();
    for(;;){
        char err[256]=""; PElem *ua=NULL;
        int n=pilot_load_ui(&ua,err,sizeof err);
        int found = (n>=0) ? pilot_has_text(ua,n,key,by_id) : 0;
        if(ua) free(ua);
        if(found==want) return 1;
        if(now_ms()-t0 >= timeout_ms) return 0;
        usleep((useconds_t)gap_ms*1000);
    }
}

/* 滚动查找（列表/长页通用）：dir=down 内容下一屏；tap=1 找到即点 */
static int pilot_scroll_find(const char *key, int by_id, const char *dir,
                             int max, int tap, char *detail, size_t dn){
    int w=0,h=0; pilot_screen_wh(&w,&h);
    int x=w/2;
    int upward = (dir && !strcmp(dir,"up")) ? 1 : 0;
    if(max<0) max=0; if(max>20) max=20;
    for(int k=0;k<=max;k++){
        char err[256]=""; PElem *ua=NULL;
        int n=pilot_load_ui(&ua,err,sizeof err);
        if(n>=0){
            for(int i=0;i<n;i++){
                const char *t = by_id ? ua[i].id : ua[i].text;
                if(t && strstr(t,key)){
                    int cx=(ua[i].x1+ua[i].x2)/2, cy=(ua[i].y1+ua[i].y2)/2;
                    snprintf(detail,dn,"found round=%d @(%d,%d)",k,cx,cy);
                    if(tap){
                        char c[128]; snprintf(c,sizeof c,"input tap %d %d",cx,cy);
                        SB o; sb_init(&o); int rc=0; run_sh(c,10000,&o,&rc); sb_free(&o);
                        free(ua); return (rc==0)?1:0;
                    }
                    free(ua); return 1;
                }
            }
            free(ua);
        }
        if(k==max) break;
        int y1,y2;
        if(upward){ y1=(int)(h*0.32); y2=(int)(h*0.70); }
        else      { y1=(int)(h*0.72); y2=(int)(h*0.32); }
        char c[160]; snprintf(c,sizeof c,"input swipe %d %d %d %d 320",x,y1,x,y2);
        SB o; sb_init(&o); int rc=0; run_sh(c,15000,&o,&rc); sb_free(&o);
        usleep(450000);
    }
    snprintf(detail,dn,"not_found after %d scrolls",max);
    return 0;
}

static void pilot_run(SB *text, int *is_error){
    const char *skill=parg("skill"), *steps_arg=parg("steps");
    const char *save_as=parg("save_as"), *confirm=parg("confirm");
    const char *on_fail=parg("on_fail");
    int cont = (on_fail && (!strcmp(on_fail,"continue")||!strcmp(on_fail,"skip")));
    int allow_sensitive = (confirm && (!strcmp(confirm,"1")||!strcmp(confirm,"true")));
    char *steps_raw=NULL; char *skill_file=NULL; int runs=0;
    const char *task = (skill&&*skill)?skill:(save_as&&*save_as?save_as:"adhoc");

    if(skill&&*skill){
        if(!pilot_name_ok(skill)){ sb_put(text,"非法技能名"); *is_error=1; return; }
        char path[512]; snprintf(path,sizeof path,PILOT_SKILLS "/%s.json",skill);
        size_t fl=0; skill_file=read_file(path,&fl);
        if(!skill_file){ sb_put(text,"技能不存在: "); sb_put(text,skill); *is_error=1; return; }
        const char *vs=NULL; size_t vl=0;
        if(!json_find(skill_file,skill_file+fl,"steps",&vs,&vl)){ sb_put(text,"技能文件缺少 steps"); free(skill_file); *is_error=1; return; }
        steps_raw=(char*)malloc(vl+1); memcpy(steps_raw,vs,vl); steps_raw[vl]=0;
        runs=json_int(skill_file,skill_file+fl,"runs",0);
    } else if(steps_arg&&*steps_arg){
        steps_raw=strdup(steps_arg);
    } else {
        sb_put(text,"需要 skill(回放) 或 steps(JSON步骤数组) 参数"); *is_error=1; return;
    }

    pvars_reset();
    long t0=now_ms();
    const char *arr=steps_raw; size_t al=strlen(steps_raw);
    const char *p=skip_ws(arr,arr+al);
    if(p>=arr+al||*p!='['){ sb_put(text,"steps 必须是 JSON 数组"); free(steps_raw); free(skill_file); *is_error=1; return; }
    p++;
    int si=0, ok_all=1;
    sb_put(text,"[pilot] 任务: "); sb_put(text,task); sb_putc(text,'\n');
    for(;;){
        p=skip_ws(p,arr+al);
        if(p>=arr+al||*p==']') break;
        const char *os=p;
        p=skip_value(p,arr+al);
        size_t ol=(size_t)(p-os);
        char act[64]="";
        pj_str(os,os+ol,"act",act,sizeof act);
        long s0=now_ms();
        char detail[512]=""; char result[32]="ok";
        int sensitive=0, ok=1;

        /* 敏感标记 */
        char sens[16]="";
        pj_str(os,os+ol,"sensitive",sens,sizeof sens);
        if(!strcmp(sens,"1")||!strcmp(sens,"true")) sensitive=1;
        if(!strcmp(act,"shell")) sensitive=1;

        if(!strcmp(act,"open_app")){
            char pkg[256]=""; pj_str(os,os+ol,"package",pkg,sizeof pkg);
            snprintf(detail,sizeof detail,"package=%s",pkg);
            if(!pilot_pkg_ok(pkg)){ ok=0; snprintf(result,sizeof result,"bad_package"); }
            else {
                char cmd[768]; snprintf(cmd,sizeof cmd,"ACT=$(cmd package resolve-activity --brief %s 2>/dev/null | tail -1); case \"$ACT\" in */*) am start -n \"$ACT\" >/dev/null 2>&1;; *) monkey -p %s -c android.intent.category.LAUNCHER 1 >/dev/null 2>&1;; esac",pkg,pkg);
                SB o; sb_init(&o); int code; run_sh(cmd,15000,&o,&code); sb_free(&o);
                ok=(code==0); if(!ok) snprintf(result,sizeof result,"exit=%d",code);
                usleep(1200000);
            }
        } else if(!strcmp(act,"tap_text")||!strcmp(act,"tap_id")){
            char key[256]=""; pj_str(os,os+ol,!strcmp(act,"tap_text")?"text":"id",key,sizeof key);
            snprintf(detail,sizeof detail,"%s",key);
            char err[256]=""; PElem *ua=NULL;
            int n=pilot_load_ui(&ua,err,sizeof err);
            if(n<0){ ok=0; snprintf(result,sizeof result,"dump_fail"); }
            else {
                int hit=-1;
                for(int i=0;i<n;i++){
                    int m = !strcmp(act,"tap_text") ? (strstr(ua[i].text,key)!=NULL) : (strstr(ua[i].id,key)!=NULL);
                    if(m){ hit=i; break; }
                }
                if(hit<0){ ok=0; snprintf(result,sizeof result,"not_found"); }
                else {
                    int cx=(ua[hit].x1+ua[hit].x2)/2, cy=(ua[hit].y1+ua[hit].y2)/2;
                    char cmd[128]; snprintf(cmd,sizeof cmd,"input tap %d %d",cx,cy);
                    SB o; sb_init(&o); int code; run_sh(cmd,10000,&o,&code); sb_free(&o);
                    ok=(code==0);
                    snprintf(detail,sizeof detail,"%s @(%d,%d)",key,cx,cy);
                }
                free(ua);
            }
        } else if(!strcmp(act,"tap_xy")){
            int x=json_int(os,os+ol,"x",0), y=json_int(os,os+ol,"y",0);
            snprintf(detail,sizeof detail,"(%d,%d)",x,y);
            char cmd[128]; snprintf(cmd,sizeof cmd,"input tap %d %d",x,y);
            SB o; sb_init(&o); int code; run_sh(cmd,10000,&o,&code); sb_free(&o);
            ok=(code==0);
        } else if(!strcmp(act,"swipe")){
            int x1=json_int(os,os+ol,"x1",0),y1=json_int(os,os+ol,"y1",0),
                x2=json_int(os,os+ol,"x2",0),y2=json_int(os,os+ol,"y2",0),
                ms=json_int(os,os+ol,"ms",300);
            snprintf(detail,sizeof detail,"(%d,%d)->(%d,%d)",x1,y1,x2,y2);
            char cmd[192]; snprintf(cmd,sizeof cmd,"input swipe %d %d %d %d %d",x1,y1,x2,y2,ms);
            SB o; sb_init(&o); int code; run_sh(cmd,15000,&o,&code); sb_free(&o);
            ok=(code==0);
        } else if(!strcmp(act,"key")){
            int code=json_int(os,os+ol,"code",4);
            snprintf(detail,sizeof detail,"keycode=%d",code);
            char cmd[96]; snprintf(cmd,sizeof cmd,"input keyevent %d",code);
            SB o; sb_init(&o); int rc; run_sh(cmd,10000,&o,&rc); sb_free(&o);
            ok=(rc==0);
        } else if(!strcmp(act,"text")){
            char buf[2048]=""; pj_str(os,os+ol,"text",buf,sizeof buf);
            snprintf(detail,sizeof detail,"%.200s",buf);
            SB cmd; sb_init(&cmd); pilot_input_text(buf,&cmd);
            SB o; sb_init(&o); int rc; run_sh(cmd.p,10000,&o,&rc); sb_free(&o); sb_free(&cmd);
            ok=(rc==0);
        } else if(!strcmp(act,"wait")){
            int ms=json_int(os,os+ol,"ms",1000);
            if(ms<0) ms=0; if(ms>60000) ms=60000;
            snprintf(detail,sizeof detail,"%dms",ms);
            usleep((useconds_t)ms*1000);
        } else if(!strcmp(act,"assert_text")){
            char key[256]=""; pj_str(os,os+ol,"text",key,sizeof key);
            snprintf(detail,sizeof detail,"assert:%s",key);
            char err[256]=""; PElem *ua=NULL;
            int n=pilot_load_ui(&ua,err,sizeof err);
            if(n<0){ ok=0; snprintf(result,sizeof result,"dump_fail"); }
            else {
                int found=0;
                for(int i=0;i<n;i++) if(strstr(ua[i].text,key)){ found=1; break; }
                ok=found; if(!ok) snprintf(result,sizeof result,"assert_fail");
                free(ua);
            }
        } else if(!strcmp(act,"write_file")){
            char path[512]="", content[8192]="";
            pj_str(os,os+ol,"path",path,sizeof path);
            pj_str(os,os+ol,"content",content,sizeof content);
            snprintf(detail,sizeof detail,"path=%s bytes=%zu",path,strlen(content));
            if(strncmp(path,PILOT_DIR,strlen(PILOT_DIR))!=0 &&
               strncmp(path,"/sdcard/",8)!=0 &&
               strncmp(path,"/storage/emulated/0/",20)!=0) sensitive=1;
            if(!sensitive || allow_sensitive){
                FILE *f=fopen(path,"w");
                if(!f){ ok=0; snprintf(result,sizeof result,"open_fail"); }
                else { fwrite(content,1,strlen(content),f); fclose(f); }
            }
        } else if(!strcmp(act,"shell")){
            char cmd[4096]=""; pj_str(os,os+ol,"cmd",cmd,sizeof cmd);
            snprintf(detail,sizeof detail,"%.300s",cmd);
            if(allow_sensitive){
                SB o; sb_init(&o); int rc; run_sh(cmd,60000,&o,&rc);
                ok=(rc==0); if(!ok) snprintf(result,sizeof result,"exit=%d",rc);
                if(o.len){ size_t tl=o.len>200?200:o.len; strncat(detail," | ",sizeof detail-strlen(detail)-1); strncat(detail,o.p,tl); }
                sb_free(&o);
            }
        } else if(!strcmp(act,"stop_app")){
            char pkg[256]=""; pj_str(os,os+ol,"package",pkg,sizeof pkg);
            snprintf(detail,sizeof detail,"package=%s",pkg);
            if(!pilot_pkg_ok(pkg)){ ok=0; snprintf(result,sizeof result,"bad_package"); }
            else {
                char cmd[384]; snprintf(cmd,sizeof cmd,"am force-stop %s",pkg);
                SB o; sb_init(&o); int code; run_sh(cmd,15000,&o,&code); sb_free(&o);
                ok=(code==0); if(!ok) snprintf(result,sizeof result,"exit=%d",code);
                usleep(500000);
            }
        } else if(!strcmp(act,"capture")){
            char var[32]="", source[16]="ui", kw[256]="", rx[512]="", path[512]="", prop[128]="", cmd[2048]="";
            pj_str(os,os+ol,"var",var,sizeof var);
            pj_str(os,os+ol,"source",source,sizeof source);
            pj_str(os,os+ol,"keyword",kw,sizeof kw);
            pj_str(os,os+ol,"regex",rx,sizeof rx);
            char *val=NULL;
            if(!strcmp(source,"ui")){
                char pick[16]="first";
                pj_str(os,os+ol,"pick",pick,sizeof pick);
                char err[256]=""; PElem *ua=NULL;
                int n=pilot_load_ui(&ua,err,sizeof err);
                if(n<0){ ok=0; snprintf(result,sizeof result,"dump_fail"); }
                else {
                    double bestv=0;
                    for(int i=0;i<n;i++){
                        if(kw[0] && !strstr(ua[i].text,kw)) continue;
                        char *m=NULL;
                        if(rx[0]) m=pregex_extract(rx,ua[i].text);
                        else if(kw[0]) m=strdup(ua[i].text);
                        if(!m) continue;
                        if(!strcmp(pick,"max")){
                            double v=atof(m);
                            if(!val||v>bestv){ free(val); val=m; bestv=v; } else free(m);
                        } else if(!strcmp(pick,"min")){
                            double v=atof(m);
                            if(!val||v<bestv){ free(val); val=m; bestv=v; } else free(m);
                        } else if(!strcmp(pick,"last")){
                            free(val); val=m;
                        } else {
                            if(!val) val=m; else free(m);
                        }
                    }
                    free(ua);
                    if(!val && ok){ ok=0; snprintf(result,sizeof result,"no_match"); }
                }
            } else if(!strcmp(source,"file")){
                pj_str(os,os+ol,"path",path,sizeof path);
                snprintf(detail,sizeof detail,"file=%.200s",path);
                size_t fl=0; char *fc=read_file(path,&fl);
                if(!fc){ ok=0; snprintf(result,sizeof result,"read_fail"); }
                else {
                    if(rx[0]) val=pregex_extract(rx,fc);
                    else { size_t vl=fl>500?500:fl; val=(char*)malloc(vl+1); if(val){ memcpy(val,fc,vl); val[vl]=0; } }
                    free(fc);
                    if(!val && ok){ ok=0; snprintf(result,sizeof result,"no_match"); }
                }
            } else if(!strcmp(source,"prop")){
                pj_str(os,os+ol,"prop",prop,sizeof prop);
                int bad=0;
                for(const char *q=prop;*q;q++)
                    if(!(isalnum((unsigned char)*q)||*q=='.'||*q=='_'||*q=='-')) bad=1;
                if(!prop[0]||bad){ ok=0; snprintf(result,sizeof result,"bad_prop"); }
                else {
                    char c[256]; snprintf(c,sizeof c,"getprop %s",prop);
                    SB o; sb_init(&o); int rc; run_sh(c,10000,&o,&rc);
                    if(rc==0&&o.len){ char *nl=strchr(o.p,'\n'); if(nl)*nl=0; val=strdup(o.p); }
                    else { ok=0; snprintf(result,sizeof result,"prop_fail"); }
                    sb_free(&o);
                }
            } else if(!strcmp(source,"shell")){
                sensitive=1;
                pj_str(os,os+ol,"cmd",cmd,sizeof cmd);
                snprintf(detail,sizeof detail,"shell=%.200s",cmd);
                if(allow_sensitive){
                    SB o; sb_init(&o); int rc; run_sh(cmd,30000,&o,&rc);
                    if(rc==0&&o.len){
                        if(rx[0]) val=pregex_extract(rx,o.p);
                        else { char *nl=strchr(o.p,'\n'); if(nl)*nl=0; val=strdup(o.p); }
                    }
                    if(!val && ok){ ok=0; snprintf(result,sizeof result,"no_output"); }
                    sb_free(&o);
                }
            } else { ok=0; snprintf(result,sizeof result,"bad_source"); }
            if(!var[0]){ ok=0; snprintf(result,sizeof result,"need_var"); }
            if(val){
                pvar_set(var,val);
                snprintf(detail,sizeof detail,"%s=%.200s",var,val);
                free(val);
            }
        } else if(!strcmp(act,"assert_regex")){
            char rx[512]=""; pj_str(os,os+ol,"regex",rx,sizeof rx);
            snprintf(detail,sizeof detail,"assert_regex:%.200s",rx);
            char err[256]=""; PElem *ua=NULL;
            int n=pilot_load_ui(&ua,err,sizeof err);
            if(n<0){ ok=0; snprintf(result,sizeof result,"dump_fail"); }
            else {
                int found=0;
                for(int i=0;i<n && !found;i++){
                    char *m=pregex_extract(rx,ua[i].text);
                    if(m){ found=1; free(m); }
                }
                ok=found; if(!ok) snprintf(result,sizeof result,"assert_fail");
                free(ua);
            }
        } else if(!strcmp(act,"wait_text")){
            char key[256]=""; pj_str(os,os+ol,"text",key,sizeof key);
            int to=json_int(os,os+ol,"timeout",15000);
            int gap=json_int(os,os+ol,"gap",500);
            snprintf(detail,sizeof detail,"wait_text:%s to=%d",key,to);
            if(!key[0]){ ok=0; snprintf(result,sizeof result,"need_text"); }
            else { ok=pilot_wait_for(key,0,1,to,gap); if(!ok) snprintf(result,sizeof result,"timeout"); }
        } else if(!strcmp(act,"assert_gone")){
            char key[256]=""; pj_str(os,os+ol,"text",key,sizeof key);
            int to=json_int(os,os+ol,"timeout",10000);
            snprintf(detail,sizeof detail,"assert_gone:%s to=%d",key,to);
            if(!key[0]){ ok=0; snprintf(result,sizeof result,"need_text"); }
            else { ok=pilot_wait_for(key,0,0,to,500); if(!ok) snprintf(result,sizeof result,"still_present"); }
        } else if(!strcmp(act,"scroll_find")){
            char key[256]=""; pj_str(os,os+ol,"text",key,sizeof key);
            char idk[256]=""; pj_str(os,os+ol,"id",idk,sizeof idk);
            char dir[8]="down"; pj_str(os,os+ol,"dir",dir,sizeof dir);
            int mx=json_int(os,os+ol,"max",6), tp=json_int(os,os+ol,"tap",0);
            int by_id = idk[0]?1:0;
            const char *need = by_id?idk:key;
            if(!need[0]){ ok=0; snprintf(result,sizeof result,"need_text_or_id"); }
            else {
                char d2[256]="";
                ok=pilot_scroll_find(need,by_id,dir,mx,tp,d2,sizeof d2);
                snprintf(detail,sizeof detail,"%s => %s",need,d2);
                if(!ok) snprintf(result,sizeof result,"not_found");
            }
        } else if(!strcmp(act,"type_into")){
            char key[256]=""; pj_str(os,os+ol,"text",key,sizeof key);
            char idk[256]=""; pj_str(os,os+ol,"id",idk,sizeof idk);
            char inbuf[1024]=""; pj_str(os,os+ol,"input",inbuf,sizeof inbuf);
            int clr=json_int(os,os+ol,"clear",0);
            int by_id = idk[0]?1:0;
            const char *need = by_id?idk:key;
            snprintf(detail,sizeof detail,"type_into:%s",need);
            if(!need[0]){ ok=0; snprintf(result,sizeof result,"need_text_or_id"); }
            else {
                char err[256]=""; PElem *ua=NULL;
                int n=pilot_load_ui(&ua,err,sizeof err);
                int hit=-1;
                if(n<0){ ok=0; snprintf(result,sizeof result,"dump_fail"); }
                else {
                    for(int i=0;i<n;i++){
                        const char *t = by_id ? ua[i].id : ua[i].text;
                        if(t && strstr(t,need)){ hit=i; break; }
                    }
                    if(hit<0){ ok=0; snprintf(result,sizeof result,"not_found"); }
                    else {
                        int cx=(ua[hit].x1+ua[hit].x2)/2, cy=(ua[hit].y1+ua[hit].y2)/2;
                        char c[128]; snprintf(c,sizeof c,"input tap %d %d",cx,cy);
                        SB o1; sb_init(&o1); int rc1=0; run_sh(c,10000,&o1,&rc1); sb_free(&o1);
                        usleep(300000);
                        if(clr){
                            SB o2; sb_init(&o2); int rc2=0; run_sh("input keyevent 123",8000,&o2,&rc2); sb_free(&o2);
                            for(int k=0;k<24;k++){
                                SB o3; sb_init(&o3); int rc3=0; run_sh("input keyevent 67",8000,&o3,&rc3); sb_free(&o3);
                            }
                            usleep(150000);
                        }
                        SB cmd; sb_init(&cmd); pilot_input_text(inbuf,&cmd);
                        SB o4; sb_init(&o4); int rc4=0; run_sh(cmd.p,15000,&o4,&rc4); sb_free(&o4); sb_free(&cmd);
                        ok=(rc1==0 && rc4==0);
                        if(!ok) snprintf(result,sizeof result,"input_fail");
                        snprintf(detail,sizeof detail,"%s @(%d,%d) len=%zu clr=%d",need,cx,cy,strlen(inbuf),clr);
                    }
                    free(ua);
                }
            }
        } else if(!strcmp(act,"screen_stable")){
            int quiet=json_int(os,os+ol,"quiet",600);
            int to=json_int(os,os+ol,"timeout",8000);
            (void)quiet;
            snprintf(detail,sizeof detail,"stable to=%d",to);
            long t0b=now_ms(); int prev_n=-1; char prev_h[32]=""; int stable=0;
            while(now_ms()-t0b < to){
                char err[256]=""; PElem *ua=NULL;
                int n=pilot_load_ui(&ua,err,sizeof err);
                if(n>=0){
                    unsigned long hsh=1469598103934665603UL;
                    for(int i=0;i<n;i++){
                        const char *t=ua[i].text;
                        if(pilot_dyn_text(t)) continue;
                        for(const char *q=t; q&&*q; q++){ hsh^=(unsigned char)*q; hsh*=1099511628211UL; }
                        hsh^=0x1f; hsh*=1099511628211UL;
                    }
                    char hs[32]; snprintf(hs,sizeof hs,"%lu",hsh);
                    free(ua);
                    if(n==prev_n && !strcmp(hs,prev_h)){ stable=1; break; }
                    prev_n=n; snprintf(prev_h,sizeof prev_h,"%s",hs);
                }
                usleep(300000);
            }
            ok=stable;
            if(!ok) snprintf(result,sizeof result,"unstable");
        } else {
            ok=0; snprintf(result,sizeof result,"unknown_act");
            snprintf(detail,sizeof detail,"act=%s",act);
        }

        /* 敏感动作未确认 → 暂停（此前步骤已执行并审计） */
        if(sensitive && !allow_sensitive && ok){
            pilot_audit(task,si,act,detail,"NEED_CONFIRM",now_ms()-s0);
            sb_put(text,"⏸ 步骤"); sb_puti(text,si); sb_put(text," 为敏感动作("); sb_put(text,act);
            sb_put(text,")，需确认后继续：pilot_run 带 confirm=1 重新提交。详情: ");
            sb_put(text,detail); sb_putc(text,'\n');
            *is_error=1; ok_all=0;
            free(steps_raw); free(skill_file);
            return;
        }

        pilot_audit(task,si,act,detail,result,now_ms()-s0);
        sb_put(text,"  step"); sb_puti(text,si); sb_putc(text,' '); sb_put(text,act);
        sb_put(text," → "); sb_put(text,result); sb_putc(text,'\n');
        si++;
        if(!ok){
            ok_all=0;
            sb_put(text,"任务在步骤"); sb_puti(text,si-1);
            sb_put(text, cont ? "失败（继续执行）\n" : "失败中止\n");
            if(!cont) break;
        }
        p=skip_ws(p,arr+al);
        if(p<arr+al&&*p==',') p++;
    }
    long elapsed=now_ms()-t0;
    if(ok_all){
        if(save_as&&*save_as&&pilot_name_ok(save_as)){
            if(pilot_write_skill(save_as,steps_raw,1)){
                sb_put(text,"✔ 技能已结晶: "); sb_put(text,save_as); sb_putc(text,'\n');
            }
        } else if(skill&&*skill){
            pilot_write_skill(skill,steps_raw,runs+1);
            sb_put(text,"✔ 技能回放成功: "); sb_put(text,skill);
            sb_put(text," (累计 "); sb_puti(text,runs+1); sb_put(text," 次)\n");
        }
        for(int i=0;i<g_npvars;i++){
            sb_put(text,"  var "); sb_put(text,g_pvars[i].name);
            sb_putc(text,'='); sb_put(text,g_pvars[i].val); sb_putc(text,'\n');
        }
        sb_put(text,"总耗时 "); sb_puti(text,elapsed); sb_put(text," ms\n");
    } else {
        *is_error=1;
        sb_put(text,"总耗时 "); sb_puti(text,elapsed); sb_put(text," ms（审计已留痕）\n");
    }
    free(steps_raw); free(skill_file);
}

/* ---- 工具4：pilot_skills 技能库管理 ---- */
static void pilot_skills(SB *text){
    const char *action=parg("action"); const char *name=parg("name");
    if(!action) action="list";
    if(!strcmp(action,"list")){
        DIR *d=opendir(PILOT_SKILLS);
        if(!d){ sb_put(text,"技能库为空"); return; }
        struct dirent *de; int n=0;
        while((de=readdir(d))){
            size_t l=strlen(de->d_name);
            if(l<6||strcmp(de->d_name+l-5,".json")!=0) continue;
            char path[768]; snprintf(path,sizeof path,PILOT_SKILLS "/%s",de->d_name);
            size_t fl=0; char *j=read_file(path,&fl);
            int runs=j?json_int(j,j+fl,"runs",0):0;
            char nm[256]=""; if(j) json_str(j,j+fl,"name",nm,sizeof nm);
            sb_put(text,nm[0]?nm:de->d_name);
            sb_put(text,"  runs="); sb_puti(text,runs); sb_putc(text,'\n');
            free(j); n++;
        }
        closedir(d);
        if(!n) sb_put(text,"技能库为空");
        else { sb_put(text,"共 "); sb_puti(text,n); sb_put(text," 个技能"); }
    } else if(!strcmp(action,"show")){
        if(!pilot_name_ok(name)){ sb_put(text,"非法技能名"); return; }
        char path[512]; snprintf(path,sizeof path,PILOT_SKILLS "/%s.json",name);
        size_t fl=0; char *j=read_file(path,&fl);
        if(!j){ sb_put(text,"技能不存在"); return; }
        sb_putn(text,j,fl); free(j);
    } else if(!strcmp(action,"del")){
        if(!pilot_name_ok(name)){ sb_put(text,"非法技能名"); return; }
        char path[512]; snprintf(path,sizeof path,PILOT_SKILLS "/%s.json",name);
        if(unlink(path)==0){ sb_put(text,"已删除技能: "); sb_put(text,name); }
        else sb_put(text,"删除失败(不存在?)");
    } else sb_put(text,"action 须为 list/show/del");
}

/* ---- 工具5：pilot_audit 审计查询 ---- */
static void pilot_audit_view(SB *text){
    int lines=parg_int("lines",20);
    if(lines<1) lines=1; if(lines>200) lines=200;
    char path[256]; time_t t=time(NULL); struct tm tm; localtime_r(&t,&tm);
    snprintf(path,sizeof path,PILOT_AUDIT "/pilot-%04d%02d%02d.jsonl",tm.tm_year+1900,tm.tm_mon+1,tm.tm_mday);
    size_t fl=0; char *j=read_file(path,&fl);
    if(!j){ sb_put(text,"今日暂无审计记录"); return; }
    /* 定位最后 N 行 */
    int nl=0; char *start=j;
    for(char *p=j+fl;p>j;p--){
        if(*p=='\n'){ nl++; if(nl>lines){ start=p+1; break; } }
    }
    sb_put(text,start);
    free(j);
}

/* ---- 工具6：kernel_info 实时元信息（v1.15.0 (M9) 并入线上 v1.9.0 线；本地直出不回落上游） ---- */
static void pilot_kernel_info(SB *text){
    sb_put(text,"{\n  \"server\": "); sb_json_str(text,CORE_NAME);
    sb_put(text,",\n  \"version\": "); sb_json_str(text,CORE_VER);
    sb_put(text,",\n  \"protocol\": "); sb_json_str(text,PROTOCOL_VERSION_MODERN);
    sb_put(text,",\n  \"tools\": "); sb_puti(text,TN+up_unique_count());
    sb_put(text,",\n  \"local_tools\": "); sb_puti(text,TN);
    sb_put(text,",\n  \"uptime_ms\": "); sb_puti(text,now_ms()-M->start_ms);
    sb_put(text,",\n  \"tasks_extension\": true");
    sb_put(text,",\n  \"pagination\": true");
    sb_put(text,"\n}");
}

/* ---- 内建分发 ---- */
static void pilot_dispatch(const char *name, SB *out, const char *idraw){
    SB text; sb_init(&text);
    int is_error=0;
    pilot_dirs();
    if(!strcmp(name,"pilot_perceive")) pilot_perceive(&text);
    else if(!strcmp(name,"pilot_tap")) pilot_tap(&text);
    else if(!strcmp(name,"pilot_run")) pilot_run(&text,&is_error);
    else if(!strcmp(name,"pilot_skills")) pilot_skills(&text);
    else if(!strcmp(name,"pilot_audit")) pilot_audit_view(&text);
    else if(!strcmp(name,"kernel_info")) pilot_kernel_info(&text);   /* v1.15.0 (M9) */
    else { sb_put(&text,"未知内建工具"); is_error=1; }
    if(is_error) M->failures++;
    sb_result_text(out,idraw,text.p,is_error);
    sb_free(&text);
}

static void pilot_register(void){
    pilot_dirs();
    reg_add("pilot_perceive","LemonPilot",
        "[LemonPilot] 语义感知：dump控件树解析为语义元素表(text/id/bounds/clickable)，关键词过滤，数据优先视觉兜底",
        "keyword:string:过滤关键词(匹配text或id,空=全部)|limit:integer:最大条数默认40",
        "@builtin:pilot_perceive",30000);
    reg_add("pilot_tap","LemonPilot",
        "[LemonPilot] 语义点击：按text/id定位控件并点击中心(自动重新感知，免坐标硬编码)",
        "text:string:控件文本子串|id:string:resource-id子串|index:integer:第几个匹配默认0",
        "@builtin:pilot_tap",30000);
    reg_add("pilot_run","LemonPilot",
        "[LemonPilot] 任务执行：回放技能或执行JSON步骤序列(open_app/stop_app/tap_text/tap_id/tap_xy/swipe/key/text/wait/assert_text/assert_regex/capture/write_file/shell)，capture捕获UI/文件/属性/shell数据到变量(UI支持pick=first/last/max/min择值)，后续步骤{{var}}动态绑定，敏感动作需confirm=1，全程JSONL审计，成功自动结晶技能",
        "skill:string:技能名(回放)|steps:string:JSON步骤数组(新任务)|save_as:string:成功后结晶为技能名|confirm:string:1=允许敏感动作",
        "@builtin:pilot_run",180000);
    reg_add("pilot_skills","LemonPilot",
        "[LemonPilot] 技能库：list/show/del 已结晶技能(成功路径沉淀，回放零Token)",
        "action:string:list或show或del|name:string:技能名",
        "@builtin:pilot_skills",15000);
    reg_add("pilot_audit","LemonPilot",
        "[LemonPilot] 审计日志：查看最近动作审计记录(JSONL，含敏感动作暂停留痕)",
        "lines:integer:条数默认20",
        "@builtin:pilot_audit",15000);
    /* v1.15.0 (M9): 并入线上 v1.9.0 线的 kernel_info 内建（工具数 1311→1312 与线上持平） */
    reg_add("kernel_info","元信息",
        "[元信息] 内核实时元信息：版本/协议/工具总数/本地数/启动时长/扩展开关(本地直出，不再回落上游陈旧值)",
        "",
        "@builtin:kernel_info",15000);
}

/* v1.10.0: kernel/search —— 服务端工具检索（名字 > 分类 > 描述加权打分，最多 50 条） */
typedef struct { char name[128]; char cat[48]; char desc[200]; int local; int score; long calls; } SrHit;
#define SR_MAX 50
static SrHit g_sr[SR_MAX];
static int g_sr_n = 0;

/* v1.13.0: 先走 memmem（SIMD），只有"串里含 ASCII 字母且原文没命中"时才回退逐字节折叠比较。
 * 语义与 v1.12 的纯 tolower 循环逐字节一致：非 ASCII 字节 tolower 不改变，
 * 所以无 ASCII 字母的 needle 用 memmem 的结论就是最终结论。 */
static int ci_find_pos_slow(const char *hay, const char *nd){
    if(!hay || !nd || !*nd) return -1;
    size_t nl = strlen(nd);
    for(const char *p = hay; *p; p++){
        size_t i = 0;
        while(i < nl && p[i] && tolower((unsigned char)p[i]) == tolower((unsigned char)nd[i])) i++;
        if(i == nl) return (int)(p - hay);
    }
    return -1;
}
static inline int has_ascii_alpha(const char *nd, size_t nl){
    for(size_t i=0;i<nl;i++){
        unsigned char c=(unsigned char)nd[i];
        if((c>='a'&&c<='z')||(c>='A'&&c<='Z')) return 1;
    }
    return 0;
}
static int ci_find_pos(const char *hay, const char *nd){
    if(!hay || !nd || !*nd) return -1;
    size_t nl = strlen(nd), hl = strlen(hay);
    if(nl > hl) return -1;
    const char *f = (const char*)memmem(hay, hl, nd, nl);
    if(f) return (int)(f - hay);
    if(!has_ascii_alpha(nd, nl)) return -1;
    return ci_find_pos_slow(hay, nd);
}
static int sr_score(const char *name, const char *cat, const char *desc, const char *ql, char toks[][48], int nt){
    int sc = 0;
    int np = ci_find_pos(name, ql);
    if(np == 0 && (int)strlen(name) == (int)strlen(ql)) sc += 1000;
    else if(np == 0) sc += 180;
    else if(np > 0) sc += 120;
    int tok_hit = 0;
    for(int i=0;i<nt;i++){
        int pn = ci_find_pos(name, toks[i]);
        if(pn >= 0){ sc += (pn==0) ? 70 : 45; tok_hit++; }
        if(cat && *cat && ci_find_pos(cat, toks[i]) >= 0){ sc += 18; tok_hit++; }
        if(desc && *desc && ci_find_pos(desc, toks[i]) >= 0){ sc += 7; tok_hit++; }
    }
    if(desc && *desc && ci_find_pos(desc, ql) >= 0) sc += 30;
    if(tok_hit > 0 && sc == 0) sc = tok_hit;
    return sc;
}
static void sr_offer(const char *name, int local, const char *cat, const char *desc, int score, long calls){
    if(score<=0 || !name || !*name) return;
    int pos = g_sr_n;
    for(int i=0;i<g_sr_n;i++){
        if(score > g_sr[i].score || (score == g_sr[i].score && local > g_sr[i].local)){ pos = i; break; }
    }
    if(pos >= SR_MAX) return;
    if(g_sr_n < SR_MAX) g_sr_n++;
    for(int i=g_sr_n-1; i>pos; i--) g_sr[i] = g_sr[i-1];
    SrHit *h = &g_sr[pos];
    snprintf(h->name,sizeof h->name,"%s",name);
    snprintf(h->cat,sizeof h->cat,"%s",cat?cat:"");
    snprintf(h->desc,sizeof h->desc,"%s",desc?desc:"");
    h->local = local; h->score = score; h->calls = calls;
}
/* ============================================================
 * v1.19.0 (L1.0): 只读 eBPF 观测 + /proc 采样 + 完整 ATCB + 空转/异常检测
 * ------------------------------------------------------------
 * 红线：默认 observe-only；本模块不发送任何 SIGKILL/SIGTERM/SIGSTOP，
 *       W->kills 永远保持 0；不修改现有 lemonbpf loader / pinned map / 内核模块。
 * v1.19 增补：ATCB 生命周期状态机、POSIX session/source/env 归属、
 *       祖先链、资源记账（threads/vsize/rss_peak/syscalls/CPU），
 *       /atcb + kernel/atcb 观测面（既有 /watch 字段语义不变）。
 * ============================================================ */
#define LK_WATCH_EV_CAP    256
#define LK_WATCH_PROC_MAX  2048
#define LK_WATCH_BPF_N     7
#define LK_ATCB_TRANS_CAP  256
#define LK_WATCH_RETAIN_MAX 256   /* v1.27: 保留 exited 槽上限，避免 2048 槽被 300s 保留填满引发容量驱逐抖动 */

#define LK_ATCB_DISCOVERED 1
#define LK_ATCB_RUNNING    2
#define LK_ATCB_ORPHAN     3
#define LK_ATCB_EXITED     4
#define LK_ATCB_REAPED     5
#define LK_MODE_OBSERVE    0
#define LK_MODE_ENFORCE    1

#define LK_FLAG_HIGH_CPU   1
#define LK_FLAG_LONG_RUN   2
#define LK_FLAG_ORPHAN_SH  4
#define LK_FLAG_GROUP_CPU  8

#define LK_BPF_MAP_LOOKUP_ELEM 1
#define LK_BPF_OBJ_GET         7

typedef struct {
    int used, pid, ppid, pgid;
    char comm[32];
    char cmd[256];
    unsigned long long start_ticks;
    long long start_epoch;
    long long etime_s;
    int cpu_x10, cpu_ema_x10, peak_x10, cpu_streak;
    unsigned long long cpu_ticks, prev_ticks;
    long long last_scan_ms, last_sys_ms;
    unsigned long long syscalls, last_syscalls;
    long sys_delta;
    int sys_per_s;
    int child_count, orphan;
    int group_members, group_cpu_x10, group_alert;
    int flags, alerted_flags;
    int last_dt_ms;
    unsigned long long first_gen, sampled_gen;
    int ebpf_exec, ebpf_open, ebpf_conn, ebpf_kill, ebpf_unlink;
    unsigned long long rss_kb;
    unsigned long long seen_gen;
    char state[8];
    char verdict[64];
    char evidence[512];
    /* --- v1.19.0 ATCB 扩展（append-only，不改既有字段含义） --- */
    int sid;
    int threads;
    unsigned long long vsize_kb;
    unsigned long long rss_peak_kb;
    int atcb_state;
    char lifecycle[16];
    char origin[24];
    char source_tag[48];
    char ns_tag[48];
    char client_tag[48];
    char session_tag[48];
    char token_fp[24];
    char task_id[48];
    unsigned short recon_miss;
    int ancestry[8];
    int ancestry_n;
    int ancestry_ppid;
    unsigned long long ancestry_gen;
    long long discovered_ms;
    long long state_ms;
    long long exited_ms;
    int term_audited;            /* v1.21: terminal snapshot appended once */
    long long first_flagged_ms;
    int flagged_stale;
} WProc;

typedef struct {
    unsigned long long seq;
    long long ts_ms, mono_ms;
    int kind_id;
    char kind[32];
    int severity;
    int pid, ppid, pgid;
    int cpu_x10, peak_x10;
    long long etime_s;
    unsigned long long start_ticks;
    unsigned long long syscalls;
    int child_count;
    char comm[32];
    char cmd[256];
    char verdict[64];
    char evidence[512];
    char action[24];
    int mode;
    int sid;
    char lifecycle[16];
    char source_tag[48];
    char ns_tag[48];
} WEvent;

typedef struct {
    unsigned long long seq;
    long long ts_ms;
    int pid, ppid, pgid, sid;
    unsigned long long start_ticks;
    char comm[32];
    char from[16];
    char to[16];
    char reason[32];
} WAtcbTrans;

typedef struct {
    char name[20];
    int available;
    int initialized;
    unsigned long long events;
    unsigned long long overwrite_gaps;
    unsigned long long last_ktime;
    unsigned int last_pid;
    unsigned long errors;
    char sample[96];
} WBpfMap;

#define LK_L2_EV_CAP 128
typedef struct {
    unsigned long long seq;
    long long ts_ms;
    char kind[16];
    unsigned int pid;
    unsigned long long start_ticks;
    int reconciled;
    char source[48];
    char client[48];
    char session[48];
    char ns[48];
    char cap[24];
    char rule[32];
    char action[16];
    char detail[96];
} WL2Ev;

#define LK_L1_MAX_L2RULES 32
#define LK_L1_MAX_L2SESS 32
typedef struct {
    int used;
    char id[48];
    char tool[128];          /* comma-separated patterns; supports * */
    char action[24];         /* deny / throttle / revoke / quarantine_session */
    long hits;
    long actions_taken;
} L1L2Rule;
typedef struct { int used; char id[48]; char tool[128]; char action[24]; long hits; long actions_taken; } L1L2RuleConf;
typedef struct {
    volatile long magic;
    volatile long seq;
    volatile long enabled;
    volatile long mode;
    volatile long daemon_pid;
    volatile long interval_ms;
    volatile long samples;
    volatile long last_scan_ms;
    volatile long scan_ms_last;
    volatile long scan_ms_total;
    volatile long t_proc_ms;
    volatile long t_bpf_ms;
    volatile long t_group_ms;
    volatile long t_eval_ms;
    volatile long proc_count;
    volatile long flagged_count;
    volatile long events_total;
    volatile long kills;
    volatile long would_actions;
    volatile long audit_records;
    volatile long audit_errors;
    volatile long bpf_present;
    volatile long bpf_missing;
    volatile long bpf_events;
    volatile long bpf_overwrite_gaps;
    volatile long config_high_x10;
    volatile long config_long_sec;
    volatile long config_long_cpu_x10;
    volatile long config_group_x10;
    unsigned long long syscount_total;
    unsigned long long syscount_delta;
    char audit_path[256];
    volatile long atcb_tracked;
    volatile long atcb_orphan;
    volatile long atcb_zombie;
    volatile long atcb_discovered_total;
    volatile long atcb_exited_total;
    volatile long atcb_reaped_total;
    volatile long atcb_transitions_total;
    volatile long atcb_rss_total_kb;
    volatile long atcb_threads_total;
    volatile long atcb_evictions_total;
    volatile long bpf_stale_events;
    /* v1.21.0 audit closure counters */
    volatile long bpf_reconciled_events;
    volatile long bpf_pid_mismatch;
    volatile long bpf_untracked_events;
    volatile long bpf_ktime_stale_events;
    volatile long atcb_retained;
    volatile long pids_dropped_total;
    volatile long audit_rotations;
    /* v1.22.0: ATCB 长稳收敛 + L2 事件驱动策略（observe-only; enforce 仅 would_freeze） */
    volatile long atcb_flagged_stale;
    volatile long atcb_zombie_reaped;
    volatile long atcb_orphan_cleaned;
    volatile long atcb_recon_checks;
    volatile long atcb_recon_mismatch;
    volatile long atcb_pid_reuse;
    volatile long policy_enabled;
    volatile long policy_mask;
    volatile long l2_total;
    volatile long l2_matched;
    volatile long l2_would;
    volatile long l2_unowned;
    volatile long l2_cap_deny;
    volatile long l2_ring_total;
    volatile long l2_policy_changes;
    WL2Ev l2ev[LK_L2_EV_CAP];
    WAtcbTrans atcb_trans[LK_ATCB_TRANS_CAP];
    WBpfMap bpf[LK_WATCH_BPF_N];
    WEvent ev[LK_WATCH_EV_CAP];
    WProc procs[LK_WATCH_PROC_MAX];
} WatchState;

static WatchState *W = NULL;
static long long g_atcb_retain_ms = 300000;
static long long g_atcb_flagged_ms = 600000;
static int  g_watch_wanted = 0;
static pid_t g_watch_pid = -1;
static long g_watch_last_spawn_ms = 0;

static const char *const g_w_bpf_names[LK_WATCH_BPF_N] = {
    "syscount", "opencap", "pidcount", "execmon", "killmon", "connectmon", "unlinkmon"
};
enum { WB_SYSCOUNT=0, WB_OPENCAP=1, WB_PIDCOUNT=2, WB_EXECMON=3,
       WB_KILLMON=4, WB_CONNECTMON=5, WB_UNLINKMON=6 };

/* --- 只读 bpf(2) 最小属性布局（不依赖 libbpf / linux/bpf.h） --- */
#ifndef SYS_bpf
#if defined(__aarch64__)
#define SYS_bpf 280
#elif defined(__x86_64__)
#define SYS_bpf 321
#else
#define SYS_bpf 280
#endif
#endif

typedef struct {
    uint32_t map_fd;
    uint32_t pad0;
    uint64_t key;
    uint64_t value;
    uint64_t flags;
    uint64_t tail[5];
} LkAttrElem;

typedef struct {
    uint64_t pathname;
    uint32_t bpf_fd;
    uint32_t file_flags;
    uint64_t tail[7];
} LkAttrObj;

typedef struct {
    uint64_t ktime;
    uint32_t pid;
    uint32_t aux;
    char name[128];
} RawNameEvt;           /* 144 B: opencap / execmon / unlinkmon */

typedef struct {
    uint64_t ktime;
    uint32_t pid;
    uint32_t tpid;
    uint32_t sig;
} RawKillEvt;           /* sizeof=24 (含 4B 尾对齐) */

typedef struct {
    uint64_t ktime;
    uint32_t pid;
    uint32_t fd;
    unsigned char sa[32];
} RawConnEvt;           /* 48 B */

static long long w_mono_ms(void){
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC,&ts);
    return (long long)ts.tv_sec*1000LL + ts.tv_nsec/1000000LL;
}
static long long w_wall_ms(void){
    struct timespec ts; clock_gettime(CLOCK_REALTIME,&ts);
    return (long long)ts.tv_sec*1000LL + ts.tv_nsec/1000000LL;
}
static void w_copy_clean(char *dst, size_t dn, const char *src, size_t sn){
    size_t o=0;
    if(!dn) return;
    if(src) for(size_t i=0; i<sn && o+1<dn; i++){
        unsigned char c=(unsigned char)src[i];
        if(c==0) break;
        if(c=='\n'||c=='\r'||c=='\t') c=' ';
        if(c<0x20 || c==0x7f) c='?';
        dst[o++]=(char)c;
    }
    while(o>0 && dst[o-1]==' ') o--;
    dst[o]=0;
}
static int g_procfd = -1;
static int w_read_small(const char *path, char *buf, size_t bn, int *outn){
    int fd=open(path,O_RDONLY|O_CLOEXEC);
    if(fd<0) return -1;
    ssize_t n=read(fd,buf,bn-1);
    close(fd);
    if(n<0) n=0;
    buf[n]=0;
    if(outn) *outn=(int)n;
    return 0;
}
static int w_read_small_at(int dfd, const char *rel, char *buf, size_t bn, int *outn){
    int fd=openat(dfd,rel,O_RDONLY|O_CLOEXEC);
    if(fd<0) return -1;
    ssize_t n=read(fd,buf,bn-1);
    close(fd);
    if(n<0) n=0;
    buf[n]=0;
    if(outn) *outn=(int)n;
    return 0;
}
static int w_read_stat(int pid, int *ppid, int *pgid, int *sid, char *comm, size_t cn,
                       unsigned long long *cpu_ticks, unsigned long long *start_ticks,
                       long long *rss_kb, char *state, size_t sn,
                       int *threads, unsigned long long *vsize_kb){
    char rel[32], buf[2048];
    snprintf(rel,sizeof rel,"%d/stat",pid);
    int n=0;
    int rr = (g_procfd>=0) ? w_read_small_at(g_procfd,rel,buf,sizeof buf,&n)
                           : ({ char pth[64]; snprintf(pth,sizeof pth,"/proc/%s",rel); w_read_small(pth,buf,sizeof buf,&n); });
    if(rr<0 || n<=0) return -1;
    char *lp=strchr(buf,'('), *rp=strrchr(buf,')');
    if(!lp || !rp || rp<lp) return -1;
    size_t cl=(size_t)(rp-lp-1);
    w_copy_clean(comm,cn,lp+1,cl);
    char *tail=rp+2;
    char *sv=NULL, *tok=strtok_r(tail," ",&sv);
    int idx=0;
    long long p_ut=0,p_st=0,p_start=0,p_rss=0,p_threads=0,p_vsize=0;
    int p_pid=0,p_sid=0,p_pgid=0;
    char st='?';
    while(tok){
        if(idx==0) st=tok[0];
        else if(idx==1) p_pid=atoi(tok);
        else if(idx==2) p_pgid=atoi(tok);
        else if(idx==3) p_sid=atoi(tok);
        else if(idx==11) p_ut=strtoll(tok,NULL,10);
        else if(idx==12) p_st=strtoll(tok,NULL,10);
        else if(idx==17) p_threads=strtoll(tok,NULL,10);
        else if(idx==19) p_start=strtoll(tok,NULL,10);
        else if(idx==20) p_vsize=strtoll(tok,NULL,10);
        else if(idx==21) p_rss=strtoll(tok,NULL,10);
        idx++; tok=strtok_r(NULL," ",&sv);
    }
    if(idx<22) return -1;
    if(ppid) *ppid=p_pid;
    if(pgid) *pgid=p_pgid;
    if(sid) *sid=p_sid;
    if(cpu_ticks) *cpu_ticks=(unsigned long long)(p_ut+p_st);
    if(start_ticks) *start_ticks=(unsigned long long)p_start;
    if(rss_kb) *rss_kb=(unsigned long long)(p_rss>0?p_rss:0);
    if(threads) *threads=(int)(p_threads>0?p_threads:0);
    if(vsize_kb) *vsize_kb=(unsigned long long)(p_vsize>0?p_vsize/1024:0);
    if(state&&sn){ state[0]=st; state[1]=0; }
    return 0;
}
static void w_read_environ_tags(int pid, WProc *p){
    if(!p) return;
    p->source_tag[0]=0; p->ns_tag[0]=0; p->client_tag[0]=0; p->session_tag[0]=0; p->token_fp[0]=0; p->task_id[0]=0;
    static char envbuf[65536];
    char rel[32]; snprintf(rel,sizeof rel,"%d/environ",pid);
    int fd;
    if(g_procfd>=0) fd=openat(g_procfd,rel,O_RDONLY|O_CLOEXEC);
    else { char pth[64]; snprintf(pth,sizeof pth,"/proc/%s",rel); fd=open(pth,O_RDONLY|O_CLOEXEC); }
    if(fd<0) return;
    size_t n=0;
    while(n<sizeof(envbuf)-1){ ssize_t r=read(fd,envbuf+n,sizeof(envbuf)-1-n); if(r<=0) break; n+=(size_t)r; }
    close(fd);
    if(n==0) return;
    envbuf[n]=0;
    size_t i=0;
    while(i<n){
        char *kv=envbuf+i; size_t l=0; while(i+l<n && kv[l]) l++;
        if(l>0){
            if(!strncmp(kv,"LEMON_SOURCE=",13) && !p->source_tag[0]) w_copy_clean(p->source_tag,sizeof p->source_tag,kv+13,l-13);
            else if(!strncmp(kv,"LEMON_CLIENT=",13)){ if(!p->client_tag[0]) w_copy_clean(p->client_tag,sizeof p->client_tag,kv+13,l-13); if(!p->source_tag[0]) w_copy_clean(p->source_tag,sizeof p->source_tag,kv+13,l-13); }
            else if(!strncmp(kv,"LEMON_SESSION_ID=",17)){ if(!p->session_tag[0]) w_copy_clean(p->session_tag,sizeof p->session_tag,kv+17,l-17); if(!p->source_tag[0]) w_copy_clean(p->source_tag,sizeof p->source_tag,kv+17,l-17); }
            else if(!strncmp(kv,"LEMON_TOKEN_FP=",15)){ if(!p->token_fp[0]) w_copy_clean(p->token_fp,sizeof p->token_fp,kv+15,l-15); }
            else if(!strncmp(kv,"LEMON_TASK_ID=",14)){ if(!p->task_id[0]) w_copy_clean(p->task_id,sizeof p->task_id,kv+14,l-14); }
            else if(!strncmp(kv,"LEMON_L1_NS=",12) && !p->ns_tag[0]) w_copy_clean(p->ns_tag,sizeof p->ns_tag,kv+12,l-12);
            else if(!strncmp(kv,"LEMON_NAMESPACE=",16) && !p->ns_tag[0]) w_copy_clean(p->ns_tag,sizeof p->ns_tag,kv+16,l-16);
        }
        i += l + 1;
    }
}
static void w_read_cmdline(int pid, const char *comm, char *out, size_t on){
    char rel[32], buf[512];
    snprintf(rel,sizeof rel,"%d/cmdline",pid);
    int n=0;
    if(!out || on<2) return;
    out[0]=0;
    int rc = (g_procfd>=0) ? w_read_small_at(g_procfd,rel,buf,sizeof buf,&n)
                           : ({ char pth[64]; snprintf(pth,sizeof pth,"/proc/%s",rel); w_read_small(pth,buf,sizeof buf,&n); });
    if(rc==0 && n>0){
        for(int i=0;i<n;i++) if(buf[i]==0) buf[i]=' ';
        w_copy_clean(out,on,buf,(size_t)n);
        while(*out==' ') memmove(out,out+1,strlen(out));
    }
    if(!out[0] && comm && *comm) snprintf(out,on,"[%s]",comm);
}

/* --- BPF 只读访问（守护进程内打开 fd 后长期持有） --- */
static int g_bpf_fd[LK_WATCH_BPF_N];
static int g_bpf_inited = 0;
static long long g_bpf_retry_ms = 0;

static int w_bpf_lookup(int fd, uint32_t key, void *val){
    if(fd<0 || !val) return -1;
    LkAttrElem a; memset(&a,0,sizeof a);
    a.map_fd=(uint32_t)fd; a.key=(uint64_t)(uintptr_t)&key; a.value=(uint64_t)(uintptr_t)val;
    return (int)syscall(SYS_bpf, LK_BPF_MAP_LOOKUP_ELEM, &a, sizeof a);
}
static void w_bpf_try_open(void){
    long long now=w_mono_ms();
    if(g_bpf_inited && now-g_bpf_retry_ms < 5000) return;
    g_bpf_retry_ms=now;
    const char *dir=getenv("LEMON_WATCH_BPF_DIR");
    if(!dir || !*dir) dir="/sys/fs/bpf";
    const char *off=getenv("LEMON_WATCH_BPF");
    int disable=(off && !strcmp(off,"0"));
    int present=0, missing=0;
    for(int i=0;i<LK_WATCH_BPF_N;i++){
        if(g_bpf_fd[i] >= 0){ present++; W->bpf[i].available=1; continue; }
        if(disable){ missing++; W->bpf[i].available=0; continue; }
        char path[256]; LkAttrObj a;
        snprintf(path,sizeof path,"%s/lemon_%s_map",dir,g_w_bpf_names[i]);
        memset(&a,0,sizeof a); a.pathname=(uint64_t)(uintptr_t)path;
        long fd=syscall(SYS_bpf, LK_BPF_OBJ_GET, &a, sizeof a);
        if(fd>=0){
            g_bpf_fd[i]=(int)fd; present++; W->bpf[i].available=1;
        } else {
            missing++; W->bpf[i].available=0; W->bpf[i].errors++;
        }
    }
    g_bpf_inited=1;
    W->bpf_present=present; W->bpf_missing=missing;
}
#define LK_WATCH_HASH 4096
static int g_hash[LK_WATCH_HASH];
static int g_hash_ready = 0;
static void w_hash_rebuild(void){
    memset(g_hash,0,sizeof g_hash);
    if(!W) return;
    for(int i=0;i<LK_WATCH_PROC_MAX;i++){
        if(!W->procs[i].used) continue;
        int k=W->procs[i].pid & (LK_WATCH_HASH-1), n=0;
        while(g_hash[k] && n<LK_WATCH_HASH){ k=(k+1)&(LK_WATCH_HASH-1); n++; }
        if(!g_hash[k]) g_hash[k]=i+1;
    }
    g_hash_ready=1;
}
static int w_hash_lookup(int pid, unsigned long long st, int check_st){
    if(!g_hash_ready || pid<=0) return -1;
    int k=pid & (LK_WATCH_HASH-1);
    for(int n=0;n<LK_WATCH_HASH;n++){
        int v=g_hash[k]; if(!v) return -1;
        int slot=v-1;
        if(slot>=0 && slot<LK_WATCH_PROC_MAX && W->procs[slot].pid==pid){
            if(check_st && W->procs[slot].start_ticks!=st) return -1;
            return slot;
        }
        k=(k+1)&(LK_WATCH_HASH-1);
    }
    return -1;
}
static void w_hash_insert(int pid, int slot){
    if(!g_hash_ready || pid<=0 || slot<0 || slot>=LK_WATCH_PROC_MAX) return;
    int k=pid & (LK_WATCH_HASH-1), n=0;
    while(g_hash[k] && n<LK_WATCH_HASH){
        int s=g_hash[k]-1;
        if(s==slot || (s>=0 && s<LK_WATCH_PROC_MAX && W->procs[s].pid==pid)){ g_hash[k]=slot+1; return; }
        k=(k+1)&(LK_WATCH_HASH-1); n++;
    }
    if(!g_hash[k]) g_hash[k]=slot+1;
}
static WProc *w_find_proc_pid(int pid){
    if(!W || pid<=0) return NULL;
    if(g_hash_ready){
        int slot=w_hash_lookup(pid,0,0);
        if(slot>=0 && W->procs[slot].used) return &W->procs[slot];
        return NULL;
    }
    for(int i=0;i<LK_WATCH_PROC_MAX;i++) if(W->procs[i].used && W->procs[i].pid==pid) return &W->procs[i];
    return NULL;
}
static void w_bpf_read_syscount(void){
    if(g_bpf_fd[WB_SYSCOUNT] < 0) return;
    uint64_t total=0;
    for(uint32_t k=0;k<1024;k++){
        uint64_t v=0;
        if(w_bpf_lookup(g_bpf_fd[WB_SYSCOUNT],k,&v)==0) total += v;
    }
    unsigned long long prev=W->syscount_total;
    W->syscount_delta = total>=prev ? (unsigned long long)(total-prev) : 0ULL;
    W->syscount_total = (unsigned long long)total;
}
static void w_bpf_read_pidcount_for(WProc *p, int is_new, long long now){
    if(g_bpf_fd[WB_PIDCOUNT] < 0) return;
    uint64_t v=0;
    if(w_bpf_lookup(g_bpf_fd[WB_PIDCOUNT],(uint32_t)p->pid,&v)!=0) return;
    unsigned long long uv=(unsigned long long)v;
    if(is_new){
        p->last_syscalls=uv; p->syscalls=uv; p->sys_delta=0; p->last_sys_ms=now; p->sys_per_s=0;
    } else {
        p->sys_delta = (long)(uv>=p->last_syscalls ? uv-p->last_syscalls : 0ULL);
        p->last_syscalls=uv; p->syscalls=uv;
        long long dt=now - p->last_sys_ms;
        p->sys_per_s = (dt>0) ? (int)((long long)p->sys_delta*1000LL/dt) : (int)p->sys_delta;
        p->last_sys_ms=now;
    }
}
static unsigned long long w_ktime_to_ticks(unsigned long long kt){
    long hz=sysconf(_SC_CLK_TCK); if(hz<=0) hz=100;
    unsigned long long den=1000000000ULL/(unsigned long long)hz;
    return den?kt/den:0;
}
/* v1.21 P2-1: eBPF 事件归属强制 (pid, start_ticks) 强对账：
 * 1) 事件 PID 必须命中已跟踪槽位；2) 现场重读 /proc/<pid>/stat 核验 start_ticks 与槽位一致；
 * 3) 事件 ktime 换算后的 tick 必须 >= 进程 start_ticks（早于进程启动的事件判 stale）。
 * 任一不符即不挂载计数，分别累计 mismatch/untracked/ktime_stale，并保留 stale_events 总计数。 */
static WProc *w_recon_event_proc(uint32_t pid, unsigned long long ktime){
    /* P2-1 强对账（低开销版）：事件 pid 必须命中已跟踪槽位；槽位 start_ticks 必须有效且
     * 事件 ktime 换算 tick >= 槽位 start_ticks（PID 复用后新进程 start_ticks 必晚于旧事件，直接拒绝）。
     * 槽位自身每轮 w_scan_once 都会现场重读 /proc/<pid>/stat 校验 start_ticks，不一致立即 pid_reuse 换槽；
     * 因此无需对每个事件重复 open /proc，避免 watchd CPU 回退。 */
    int slot = w_hash_lookup((int)pid, 0, 0);
    if(slot < 0 || !W->procs[slot].used){ __sync_fetch_and_add(&W->bpf_untracked_events, 1); return NULL; }
    WProc *p = &W->procs[slot];
    if(p->start_ticks == 0){ __sync_fetch_and_add(&W->bpf_pid_mismatch, 1); __sync_fetch_and_add(&W->bpf_stale_events, 1); return NULL; }
    if(w_ktime_to_ticks(ktime) < p->start_ticks){ __sync_fetch_and_add(&W->bpf_ktime_stale_events, 1); __sync_fetch_and_add(&W->bpf_stale_events, 1); return NULL; }
    __sync_fetch_and_add(&W->bpf_reconciled_events, 1);
    return p;
}
static void w_l2_on_event(const char *kind, unsigned int pid, WProc *p, unsigned long long ktime, const char *detail);
static void w_l2_cap_eval_hook(const WProc *p, const char *kind, char *out, size_t on);

static void w_bpf_scan_name_map(int midx, int counter_off, const char *label, int *ok_any){
    if(g_bpf_fd[midx] < 0) return;
    WBpfMap *bm=&W->bpf[midx];
    uint64_t maxkt=bm->last_ktime;
    int newcnt=0, parsed=0;
    for(uint32_t k=0;k<64;k++){
        RawNameEvt e; memset(&e,0,sizeof e);
        if(w_bpf_lookup(g_bpf_fd[midx],k,&e)!=0) continue;
        parsed++;
        if(!e.ktime) continue;
        if(!bm->initialized){ if(e.ktime>maxkt) maxkt=e.ktime; continue; }
        if(e.ktime <= bm->last_ktime) continue;
        newcnt++; if(e.ktime>maxkt) maxkt=e.ktime;
        char nm[129]; w_copy_clean(nm,sizeof nm,e.name,sizeof e.name);
        WProc *p=w_recon_event_proc(e.pid,e.ktime);
        w_l2_on_event(counter_off==1?"opencap":label,e.pid,p,e.ktime,nm);
        if(p && counter_off>=0){
            if(counter_off==0) p->ebpf_exec++;
            else if(counter_off==1) p->ebpf_open++;
            else if(counter_off==2) p->ebpf_unlink++;
        }
        char samp[96];
        snprintf(samp,sizeof samp,"pid=%u %s=%s",e.pid,label,nm[0]?nm:"(empty)");
        w_copy_clean(bm->sample,sizeof bm->sample,samp,strlen(samp));
        bm->last_pid=e.pid;
    }
    if(!bm->initialized && parsed>0){ bm->initialized=1; bm->last_ktime=maxkt; }
    else if(newcnt>0){ bm->last_ktime=maxkt; bm->events += (unsigned long long)newcnt; W->bpf_events += newcnt; }
    if(newcnt>=64) bm->overwrite_gaps++;
    if(ok_any && newcnt>0) *ok_any += newcnt;
}
static void w_bpf_read_events(void){
    int ok=0;
    w_bpf_scan_name_map(WB_OPENCAP,1,"open",&ok);
    w_bpf_scan_name_map(WB_EXECMON,0,"exec",&ok);
    w_bpf_scan_name_map(WB_UNLINKMON,2,"unlink",&ok);
    if(g_bpf_fd[WB_KILLMON] >= 0){
        WBpfMap *bm=&W->bpf[WB_KILLMON];
        uint64_t maxkt=bm->last_ktime; int newcnt=0, initialized=bm->initialized;
        for(uint32_t k=0;k<64;k++){
            RawKillEvt e; memset(&e,0,sizeof e);
            if(w_bpf_lookup(g_bpf_fd[WB_KILLMON],k,&e)!=0) continue;
            if(!e.ktime) continue;
            if(!bm->initialized){ if(e.ktime>maxkt) maxkt=e.ktime; continue; }
            if(e.ktime <= bm->last_ktime) continue;
            newcnt++; if(e.ktime>maxkt) maxkt=e.ktime;
            WProc *p=w_recon_event_proc(e.pid,e.ktime);
            w_l2_on_event("kill",e.pid,p,e.ktime,"");
            if(p) p->ebpf_kill++;
            char samp[96]; snprintf(samp,sizeof samp,"pid=%u kill(tpid=%u,sig=%u)",e.pid,e.tpid,e.sig);
            w_copy_clean(bm->sample,sizeof bm->sample,samp,strlen(samp)); bm->last_pid=e.pid;
        }
        if(!initialized){ bm->initialized=1; bm->last_ktime=maxkt; }
        else if(newcnt>0){ bm->last_ktime=maxkt; bm->events+=(unsigned long long)newcnt; W->bpf_events+=newcnt; }
        if(newcnt>=64) bm->overwrite_gaps++;
    }
    if(g_bpf_fd[WB_CONNECTMON] >= 0){
        WBpfMap *bm=&W->bpf[WB_CONNECTMON];
        uint64_t maxkt=bm->last_ktime; int newcnt=0, initialized=bm->initialized;
        for(uint32_t k=0;k<64;k++){
            RawConnEvt e; memset(&e,0,sizeof e);
            if(w_bpf_lookup(g_bpf_fd[WB_CONNECTMON],k,&e)!=0) continue;
            if(!e.ktime) continue;
            if(!bm->initialized){ if(e.ktime>maxkt) maxkt=e.ktime; continue; }
            if(e.ktime <= bm->last_ktime) continue;
            newcnt++; if(e.ktime>maxkt) maxkt=e.ktime;
            WProc *p=w_recon_event_proc(e.pid,e.ktime);
            char cd[32]; snprintf(cd,sizeof cd,"fd=%u sa0=%u",e.fd,e.sa[0]);
            w_l2_on_event("connect",e.pid,p,e.ktime,cd);
            if(p) p->ebpf_conn++;
            char samp[96]; snprintf(samp,sizeof samp,"pid=%u connect(fd=%u,sa0=%u)",e.pid,e.fd,e.sa[0]);
            w_copy_clean(bm->sample,sizeof bm->sample,samp,strlen(samp)); bm->last_pid=e.pid;
        }
        if(!initialized){ bm->initialized=1; bm->last_ktime=maxkt; }
        else if(newcnt>0){ bm->last_ktime=maxkt; bm->events+=(unsigned long long)newcnt; W->bpf_events+=newcnt; }
        if(newcnt>=64) bm->overwrite_gaps++;
    }
    long gaps=0;
    for(int i=0;i<LK_WATCH_BPF_N;i++) gaps += (long)W->bpf[i].overwrite_gaps;
    W->bpf_overwrite_gaps=gaps;
}

/* --- 审计 JSONL 追加（单条 write；root-only 路径；失败只计数不影响观测） --- */
static size_t w_json_esc(char *dst, size_t dn, const char *s){
    size_t o=0;
    if(!dn) return 0;
    if(!s) s="";
    for(; *s && o+7<dn; s++){
        unsigned char c=(unsigned char)*s;
        if(c=='"'||c=='\\'){ dst[o++]='\\'; dst[o++]=(char)c; }
        else if(c=='\n'){ dst[o++]='\\'; dst[o++]='n'; }
        else if(c=='\r'){ dst[o++]='\\'; dst[o++]='r'; }
        else if(c=='\t'){ dst[o++]='\\'; dst[o++]='t'; }
        else if(c<0x20){ o += (size_t)snprintf(dst+o,dn-o,"\\u%04x",c); }
        else dst[o++]=(char)c;
    }
    dst[o]=0; return o;
}
static int w_audit_fd = -1;
static void w_audit_write_line(const char *line){
    if(!W || !line) return;
    if(w_audit_fd >= 0){   /* v1.21 P3-7: 外部轮转后按 inode 变化重开，避免继续写旧 inode */
        struct stat fst, pst;
        if(W->audit_path[0] && fstat(w_audit_fd,&fst)==0 && stat(W->audit_path,&pst)==0 &&
           (fst.st_ino!=pst.st_ino || fst.st_dev!=pst.st_dev)){
            close(w_audit_fd); w_audit_fd=-1; __sync_fetch_and_add(&W->audit_rotations,1);
        }
    }
    if(w_audit_fd < 0){
        if(!W->audit_path[0]) { __sync_fetch_and_add(&W->audit_errors,1); return; }
        w_audit_fd=open(W->audit_path,O_WRONLY|O_CREAT|O_APPEND|O_CLOEXEC,0600);
        if(w_audit_fd < 0){ __sync_fetch_and_add(&W->audit_errors,1); return; }
        fchmod(w_audit_fd,0600);
    }
    size_t l=strlen(line);
    ssize_t n=write(w_audit_fd,line,l);
    if(n==(ssize_t)l) __sync_fetch_and_add(&W->audit_records,1);
    else __sync_fetch_and_add(&W->audit_errors,1);
}
static void w_audit_event(const WEvent *e){
    char ec[600],em[700],ev[1100];
    w_json_esc(ec,sizeof ec,e->cmd); w_json_esc(em,sizeof em,e->evidence); w_json_esc(ev,sizeof ev,e->verdict);
    char line[3072];
    int n=snprintf(line,sizeof line,
        "{\"ts_ms\":%lld,\"kind\":\"%s\",\"severity\":%d,\"mode\":\"%s\",\"action\":\"%s\",\"kill\":false,"
        "\"seq\":%llu,\"pid\":%d,\"ppid\":%d,\"pgid\":%d,\"comm\":\"%s\",\"cmd\":\"%s\",\"cpu_pct_x10\":%d,"
        "\"peak_x10\":%d,\"etime_s\":%lld,\"syscalls\":%llu,\"children\":%d,\"verdict\":\"%s\",\"evidence\":\"%s\"}\n",
        e->ts_ms,e->kind,e->severity,e->mode==LK_MODE_ENFORCE?"enforce":"observe",e->action,
        e->seq,e->pid,e->ppid,e->pgid,e->comm,ec,e->cpu_x10,e->peak_x10,e->etime_s,e->syscalls,
        e->child_count,ev,em);
    if(n>0) w_audit_write_line(line);
}
static void w_audit_mode_change(int oldm, int newm){
    char line[256];
    snprintf(line,sizeof line,"{\"ts_ms\":%lld,\"kind\":\"mode_change\",\"from\":\"%s\",\"to\":\"%s\",\"kill\":false}\n",
             w_wall_ms(), oldm==LK_MODE_ENFORCE?"enforce":"observe", newm==LK_MODE_ENFORCE?"enforce":"observe");
    w_audit_write_line(line);
}
static void w_audit_atcb_terminal(const WProc *p, const char *reason){
    if(!W || !p) return;
    char c[120],cmd[520]; w_json_esc(c,sizeof c,p->comm); w_json_esc(cmd,sizeof cmd,p->cmd);
    char line[1400];
    snprintf(line,sizeof line,
      "{\"ts_ms\":%lld,\"kind\":\"atcb_exit\",\"reason\":\"%s\",\"pid\":%d,\"ppid\":%d,\"pgid\":%d,\"sid\":%d,"
      "\"start_ticks\":%llu,\"comm\":\"%s\",\"cmd\":\"%s\",\"lifecycle\":\"exited\",\"rss_peak_kb\":%llu,"
      "\"threads\":%d,\"vsize_kb\":%llu,\"client\":\"%s\",\"session\":\"%s\",\"namespace\":\"%s\",\"kill\":false}\n",
      w_wall_ms(),reason?reason:"vanished",p->pid,p->ppid,p->pgid,p->sid,p->start_ticks,c,cmd,p->rss_peak_kb,p->threads,p->vsize_kb,
      p->client_tag,p->session_tag,p->ns_tag);
    w_audit_write_line(line);
}

static void w_audit_atcb_terminal_once(WProc *p, const char *reason){
    if(!p || p->term_audited) return;
    p->term_audited = 1;
    w_audit_atcb_terminal(p, reason);
}

/* --- v1.22.0 L2 事件驱动策略引擎（observe-only；enforce 仅输出 would_freeze，绝不杀进程） --- */
static int w_l2_sensitive_path(const char *s){
    if(!s || !*s) return 0;
    return strstr(s,"/data/adb")||strstr(s,"/data/system")||strstr(s,"/data/小柠檬")||
           strstr(s,"/dev/block")||strstr(s,"/system/")||strstr(s,"magisk")||(strstr(s,"/proc/")&&strstr(s,"mem"));
}
static int w_l2_policy_parse(const char *s, long *mask, int *enabled){
    if(!s || !*s) return 0;
    while(*s==' '||*s=='\t') s++;
    if(!strcmp(s,"off")||!strcmp(s,"0")||!strcmp(s,"disabled")){ *enabled=0; *mask=0; return 1; }
    if(!strcmp(s,"all")){ *enabled=1; *mask=0x1FF; return 1; }
    long m=0; int any=0;
    if(!strncmp(s,"0x",2)||!strncmp(s,"0X",2)){ m=strtol(s,NULL,16); *mask=m&0x1FF; *enabled=1; return 1; }
    if(isdigit((unsigned char)*s)){ long v=strtol(s,NULL,10); if(v>=0){ *mask=v&0x1FF; *enabled=1; return 1; } }
    static const char *names[9]={"exec_unowned","connect_unowned","kill_unowned","unlink_unowned","opencap_unowned","exec_orphan","opencap_sensitive","exec_cap_deny","unlink_cap_deny"};
    char tmp[256]; snprintf(tmp,sizeof tmp,"%s",s);
    char *save=NULL; for(char *tok=strtok_r(tmp,",;|+ ",&save); tok; tok=strtok_r(NULL,",;|+ ",&save)){
        for(int i=0;i<9;i++) if(!strcmp(tok,names[i])){ m|=1L<<i; any=1; break; }
    }
    if(!any) return 0;
    *mask=m; *enabled=1; return 1;
}
static void w_l2_on_event(const char *kind, unsigned int pid, WProc *p, unsigned long long ktime, const char *detail){
    (void)ktime;
    if(!W || !W->policy_enabled) return;
    char cap[24]="cap_unavailable";
    if(p) w_l2_cap_eval_hook(p,kind,cap,sizeof cap); else snprintf(cap,sizeof cap,"unowned");
    if(!p) __sync_fetch_and_add(&W->l2_unowned,1);
    if(!strncmp(cap,"cap_deny",8)) __sync_fetch_and_add(&W->l2_cap_deny,1);
    int bit=-1; const char *rule="none";
    if(!p){
        if(!strcmp(kind,"exec")){bit=0;rule="exec_unowned";}
        else if(!strcmp(kind,"connect")){bit=1;rule="connect_unowned";}
        else if(!strcmp(kind,"kill")){bit=2;rule="kill_unowned";}
        else if(!strcmp(kind,"unlink")){bit=3;rule="unlink_unowned";}
        else if(!strcmp(kind,"opencap")){bit=4;rule="opencap_unowned";}
    } else if(!strcmp(kind,"exec") && p->orphan){ bit=5; rule="exec_orphan"; }
    else if(!strcmp(kind,"opencap") && w_l2_sensitive_path(detail)){ bit=6; rule="opencap_sensitive"; }
    else if(!strcmp(kind,"exec") && !strncmp(cap,"cap_deny",8)){ bit=7; rule="exec_cap_deny"; }
    else if(!strcmp(kind,"unlink") && !strncmp(cap,"cap_deny",8)){ bit=8; rule="unlink_cap_deny"; }
    int matched=(bit>=0 && (W->policy_mask & (1L<<bit)));
    if(matched) __sync_fetch_and_add(&W->l2_matched,1);
    int would=(matched && W->mode==LK_MODE_ENFORCE);
    if(would) __sync_fetch_and_add(&W->l2_would,1);
    unsigned long long seq=(unsigned long long)W->l2_ring_total+1ULL;
    WL2Ev *e=&W->l2ev[(seq-1ULL)%LK_L2_EV_CAP];
    memset(e,0,sizeof *e);
    e->seq=seq; e->ts_ms=w_wall_ms(); snprintf(e->kind,sizeof e->kind,"%s",kind);
    e->pid=pid; e->start_ticks=p?p->start_ticks:0ULL; e->reconciled=p?1:0;
    if(p){ snprintf(e->source,sizeof e->source,"%s",p->source_tag); snprintf(e->client,sizeof e->client,"%s",p->client_tag);
           snprintf(e->session,sizeof e->session,"%s",p->session_tag); snprintf(e->ns,sizeof e->ns,"%s",p->ns_tag); }
    snprintf(e->cap,sizeof e->cap,"%s",cap); snprintf(e->rule,sizeof e->rule,"%s",rule);
    snprintf(e->action,sizeof e->action,"%s",matched?(would?"would_freeze":"observe"):"none");
    snprintf(e->detail,sizeof e->detail,"%s",detail?detail:"");
    __sync_synchronize(); W->l2_ring_total=(long)seq; __sync_fetch_and_add(&W->l2_total,1);
    if(matched){
        char d[180],line[768]; w_json_esc(d,sizeof d,e->detail);
        snprintf(line,sizeof line,
          "{\"ts_ms\":%lld,\"kind\":\"l2_policy\",\"rule\":\"%s\",\"event\":\"%s\",\"pid\":%u,"
          "\"reconciled\":%s,\"cap\":\"%s\",\"action\":\"%s\",\"kill\":false,\"client\":\"%s\",\"namespace\":\"%s\",\"detail\":\"%s\"}\n",
          w_wall_ms(),rule,kind,pid,p?"true":"false",cap,e->action,e->client,e->ns,d);
        w_audit_write_line(line);
    }
}

/* --- flags/verdict/evidence --- */
static void w_flags_text(int flags, char *out, size_t on){
    size_t o=0; out[0]=0;
    const char *names[4]={"high_cpu","long_run","orphan_redirect_sh","group_cpu"};
    int bits[4]={LK_FLAG_HIGH_CPU,LK_FLAG_LONG_RUN,LK_FLAG_ORPHAN_SH,LK_FLAG_GROUP_CPU};
    for(int i=0;i<4;i++){
        if(!(flags & bits[i])) continue;
        if(o) o += (size_t)snprintf(out+o,on-o,"+");
        o += (size_t)snprintf(out+o,on-o,"%s",names[i]);
    }
    if(!o) snprintf(out,on,"none");
}
static void w_build_verdict(WProc *p){
    int f=p->flags;
    if(f==0) snprintf(p->verdict,sizeof p->verdict,"normal");
    else if(f & (LK_FLAG_HIGH_CPU|LK_FLAG_GROUP_CPU)) snprintf(p->verdict,sizeof p->verdict,"idle_suspect");
    else if(f & LK_FLAG_ORPHAN_SH) snprintf(p->verdict,sizeof p->verdict,"orphan_redirect_sh");
    else snprintf(p->verdict,sizeof p->verdict,"long_runner");
    char ft[64]; w_flags_text(f,ft,sizeof ft);
    int cpu_int=p->cpu_x10/10, cpu_dec=p->cpu_x10%10;
    int ema_int=p->cpu_ema_x10/10, ema_dec=p->cpu_ema_x10%10;
    snprintf(p->evidence,sizeof p->evidence,
        "flags=%s;cpu=%d.%d%%;ema=%d.%d%%;streak=%d;age=%llds;ppid=%d;pgid=%d;orphan=%d;children=%d;"
        "syscalls=%llu;sys_delta=%ld;sys_per_s=%d;group_cpu=%d.%d%%;group_members=%d;"
        "bpf_exec=%d;bpf_open=%d;bpf_conn=%d;bpf_kill=%d;bpf_unlink=%d;rss_kb=%llu;"
        "lifecycle=%s;sid=%d;origin=%s;source=%s;ns=%s;threads=%d;vsize_kb=%llu;rss_peak_kb=%llu;ancestors=%d",
        ft,cpu_int,cpu_dec,ema_int,ema_dec,p->cpu_streak,p->etime_s,p->ppid,p->pgid,p->orphan,
        p->child_count,p->syscalls,p->sys_delta,p->sys_per_s,p->group_cpu_x10/10,p->group_cpu_x10%10,
        p->group_members,p->ebpf_exec,p->ebpf_open,p->ebpf_conn,p->ebpf_kill,p->ebpf_unlink,p->rss_kb,
        p->lifecycle[0]?p->lifecycle:"unknown",p->sid,p->origin[0]?p->origin:"process",
        p->source_tag[0]?p->source_tag:"-",p->ns_tag[0]?p->ns_tag:"-",
        p->threads,p->vsize_kb,p->rss_peak_kb,p->ancestry_n);
}
static void w_emit_event(WProc *p, int kind_id, const char *kind, int severity, long long mono_now){
    unsigned long long seq=(unsigned long long)W->events_total + 1ULL;
    WEvent *e=&W->ev[(seq-1ULL)%LK_WATCH_EV_CAP];
    memset(e,0,sizeof *e);
    e->seq=seq; e->ts_ms=w_wall_ms(); e->mono_ms=mono_now;
    e->kind_id=kind_id; snprintf(e->kind,sizeof e->kind,"%s",kind); e->severity=severity;
    e->pid=p->pid; e->ppid=p->ppid; e->pgid=p->pgid;
    e->cpu_x10=p->cpu_x10; e->peak_x10=p->peak_x10; e->etime_s=p->etime_s;
    e->start_ticks=p->start_ticks; e->syscalls=p->syscalls; e->child_count=p->child_count;
    snprintf(e->comm,sizeof e->comm,"%s",p->comm);
    snprintf(e->cmd,sizeof e->cmd,"%s",p->cmd);
    snprintf(e->verdict,sizeof e->verdict,"%s",p->verdict);
    snprintf(e->evidence,sizeof e->evidence,"%s",p->evidence);
    e->sid=p->sid;
    snprintf(e->lifecycle,sizeof e->lifecycle,"%s",p->lifecycle[0]?p->lifecycle:"unknown");
    snprintf(e->source_tag,sizeof e->source_tag,"%s",p->source_tag);
    snprintf(e->ns_tag,sizeof e->ns_tag,"%s",p->ns_tag);
    e->mode=(int)W->mode;
    snprintf(e->action,sizeof e->action,"%s",(e->mode==LK_MODE_ENFORCE)?"would_freeze":"none");
    __sync_synchronize();
    W->events_total=(long)seq;
    if(e->mode==LK_MODE_ENFORCE) __sync_fetch_and_add(&W->would_actions,1);
    w_audit_event(e);
}

/* --- v1.19.0 ATCB 生命周期/归属/祖先链 --- */
static const char *w_atcb_state_name(int st){
    switch(st){
        case LK_ATCB_DISCOVERED: return "discovered";
        case LK_ATCB_RUNNING:    return "running";
        case LK_ATCB_ORPHAN:     return "orphan";
        case LK_ATCB_EXITED:     return "exited";
        case LK_ATCB_REAPED:     return "reaped";
        default:                 return "unknown";
    }
}
static void w_atcb_push(const WProc *p, int from, int to, const char *reason){
    if(!W || !p) return;
    if(W->samples <= 0 && from != LK_ATCB_EXITED) return;   /* 首轮不灌满 256 环 */
    unsigned long long seq=(unsigned long long)W->atcb_transitions_total + 1ULL;
    WAtcbTrans *t=&W->atcb_trans[(seq-1ULL)%LK_ATCB_TRANS_CAP];
    memset(t,0,sizeof *t);
    t->seq=seq; t->ts_ms=w_wall_ms();
    t->pid=p->pid; t->ppid=p->ppid; t->pgid=p->pgid; t->sid=p->sid;
    t->start_ticks=p->start_ticks;
    snprintf(t->comm,sizeof t->comm,"%s",p->comm);
    snprintf(t->from,sizeof t->from,"%s",w_atcb_state_name(from));
    snprintf(t->to,sizeof t->to,"%s",w_atcb_state_name(to));
    snprintf(t->reason,sizeof t->reason,"%s",reason?reason:"");
    __sync_synchronize();
    W->atcb_transitions_total=(long)seq;
}
static void w_atcb_set_state(WProc *p, int newst, const char *reason){
    if(!p) return;
    int old=p->atcb_state;
    if(old==newst) return;
    snprintf(p->lifecycle,sizeof p->lifecycle,"%s",w_atcb_state_name(newst));
    p->state_ms=w_wall_ms();
    w_atcb_push(p,old,newst,reason);
    p->atcb_state=newst;
    if(newst==LK_ATCB_DISCOVERED) __sync_fetch_and_add(&W->atcb_discovered_total,1);
    else if(newst==LK_ATCB_EXITED){ __sync_fetch_and_add(&W->atcb_exited_total,1); p->exited_ms=p->state_ms; }
    else if(newst==LK_ATCB_REAPED) __sync_fetch_and_add(&W->atcb_reaped_total,1);
}
static const char *w_guess_origin(const WProc *p){
    if(!p) return "unknown";
    if(p->pid==2 || p->ppid==2) return "kernel";
    if(strstr(p->cmd,"lemoncore")||!strcmp(p->comm,"lemoncore")||strstr(p->comm,"watchd")) return "core";
    if(p->source_tag[0] || p->ns_tag[0]) return "agent";
    if(p->ppid==1) return "service";
    return "process";
}
static void w_atcb_fill_ancestry(WProc *p){
    p->ancestry_n=0;
    int cur=p->ppid, guard=0;
    while(cur>1 && guard++<8 && p->ancestry_n<8){
        p->ancestry[p->ancestry_n++]=(int)cur;
        int slot=w_hash_lookup(cur,0,0);
        if(slot<0 || !W->procs[slot].used) break;
        cur=W->procs[slot].ppid;
        if(cur==W->procs[slot].pid) break;
    }
}

/* --- /proc 扫描 + 进程组聚合 + 检测 --- */
typedef struct { int pgid, members, sum_x10, max_x10, max_slot; } TmpGrp;
static int g_gpgid[LK_WATCH_PROC_MAX], g_gstreak[LK_WATCH_PROC_MAX], g_gn=0;

static int w_is_shell_comm(const char *c){
    return c && (!strcmp(c,"sh")||!strcmp(c,"bash")||!strcmp(c,"mksh")||!strcmp(c,"ash")||!strcmp(c,"dash")||!strcmp(c,"ksh"));
}
static void w_atcb_trim_retained(void){
    if(!W) return;
    int retained=0;
    for(int i=0;i<LK_WATCH_PROC_MAX;i++) if(W->procs[i].used && W->procs[i].atcb_state==LK_ATCB_EXITED) retained++;
    while(retained > LK_WATCH_RETAIN_MAX){
        int oldest=-1; long long om=0;
        for(int i=0;i<LK_WATCH_PROC_MAX;i++){
            WProc *p=&W->procs[i];
            if(p->used && p->atcb_state==LK_ATCB_EXITED && (oldest<0 || p->exited_ms<om)){ oldest=i; om=p->exited_ms; }
        }
        if(oldest<0) break;
        WProc *p=&W->procs[oldest];
        w_atcb_push(p,LK_ATCB_EXITED,LK_ATCB_REAPED,"retained_cap");
        __sync_fetch_and_add(&W->atcb_reaped_total,1);
        p->used=0; retained--;
    }
}
static void w_scan_once(void){
    long long mono0=w_mono_ms();
    long long seg_t0=mono0;
    W->seq = W->seq + 1;               /* odd: writer active */
    __sync_synchronize();
    if(W->audit_path[0] && w_audit_fd<0){
        w_audit_fd=open(W->audit_path,O_WRONLY|O_CREAT|O_APPEND|O_CLOEXEC,0600);
        if(w_audit_fd>=0) fchmod(w_audit_fd,0600);
    }

    static unsigned long long s_gen=0;
    static unsigned long long s_tick=0;
    static int s_alloc_cursor=0;
    s_gen++; s_tick++;
    w_atcb_trim_retained();
    w_hash_rebuild();
    long hz=sysconf(_SC_CLK_TCK); if(hz<=0) hz=100;
    if(g_procfd<0) g_procfd=open("/proc",O_RDONLY|O_DIRECTORY|O_CLOEXEC);
    /* boot epoch 由 /proc/uptime 反推；每轮都读一下 uptime 用于 etime */
    double uptime=0.0; { char b[64]; int n=0;
        int rr=(g_procfd>=0)?w_read_small_at(g_procfd,"uptime",b,sizeof b,&n):w_read_small("/proc/uptime",b,sizeof b,&n);
        if(rr==0) uptime=strtod(b,NULL); }
    long long now_epoch=w_wall_ms()/1000LL;
    long long boot_epoch=now_epoch - (long long)uptime;
    int active=0;

    /* 阶段 1：仅 readdir 获取 PID 集合（便宜），enumerate 后按轮转采样：
     *   - 新建进程前 5 tick 每 tick 采样，保证 m1121 同型 2 个连续窗口内检出
     *   - 常驻进程 5 槽轮转（每 tick 约 1/5 做 open+read stat），单次长窗口高 CPU 直接判定
     *   - flagged 进程每 tick 采样；避免 1200×open/read/close 每秒数次造成 >1% CPU */
    static int g_pids[8192];
    int npids=0;
    DIR *d=NULL;
    int dfd=(g_procfd>=0)?openat(g_procfd,".",O_RDONLY|O_DIRECTORY|O_CLOEXEC):open("/proc",O_RDONLY|O_DIRECTORY|O_CLOEXEC);
    if(dfd>=0) d=fdopendir(dfd);
    if(d){
        struct dirent *de;
        while((de=readdir(d))!=NULL){
            if(!isdigit((unsigned char)de->d_name[0])) continue;
            int pid=atoi(de->d_name); if(pid<=0) continue;
            if(npids<8192) g_pids[npids++]=pid; else __sync_fetch_and_add(&W->pids_dropped_total,1);
        }
        closedir(d);
    }
    for(int pi=0; pi<npids; pi++){
        int pid=g_pids[pi];
        int slot=w_hash_lookup(pid,0,0);
        int need_stat=1, is_new=0;
        if(slot>=0 && W->procs[slot].used){
            WProc *op=&W->procs[slot];
            int stride = 128;   /* v1.26 CPU收敛: 稳态进程1/128，新进程young与已flagged仍每tick采样(保 m1121 召回/时延) */
            int phase = ((slot % stride) == (int)(s_gen % (unsigned long long)stride));
            int young = (op->first_gen > 1ULL) && ((s_gen - op->first_gen) < 5ULL);  /* 启动首批进程不进入 young 连采 */
            if(!(phase || young || op->flags)){
                op->seen_gen=s_gen;
                need_stat=0;
            }
        }
        if(!need_stat) continue;
        int ppid=0,pgid=0,sid=0,threads=0; char comm[32]=""; unsigned long long cpu_ticks=0,start_ticks=0,vsize_kb=0;
        long long rss_kb=0; char st[8]="?";
        if(w_read_stat(pid,&ppid,&pgid,&sid,comm,sizeof comm,&cpu_ticks,&start_ticks,&rss_kb,st,sizeof st,&threads,&vsize_kb)<0){
            if(slot>=0 && W->procs[slot].used){
                WProc *op=&W->procs[slot];
                op->seen_gen=s_gen; op->recon_miss++;
                if(op->recon_miss>=3){
                    int ost=op->atcb_state?op->atcb_state:LK_ATCB_RUNNING;
                    if(ost!=LK_ATCB_EXITED){ w_atcb_push(op,ost,LK_ATCB_EXITED,"stat_unreadable_timeout"); __sync_fetch_and_add(&W->atcb_exited_total,1); op->atcb_state=LK_ATCB_EXITED; }
                    w_atcb_push(op,LK_ATCB_EXITED,LK_ATCB_REAPED,"stat_unreadable_timeout");
                    __sync_fetch_and_add(&W->atcb_reaped_total,1);
                    w_audit_atcb_terminal_once(op,"stat_unreadable_timeout");
                    op->used=0;
                }
            }
            continue;
        }
        if(slot>=0 && W->procs[slot].used) W->procs[slot].recon_miss=0;
        if(slot>=0 && W->procs[slot].used && W->procs[slot].start_ticks==start_ticks){
            /* 同一进程：继续（v1.22: 持续 start_ticks 强对账计数） */
            __sync_fetch_and_add(&W->atcb_recon_checks,1);
        } else {
            if(slot>=0 && W->procs[slot].used && W->procs[slot].start_ticks!=start_ticks) __sync_fetch_and_add(&W->atcb_pid_reuse,1);
            else if(slot>=0 && W->procs[slot].used) __sync_fetch_and_add(&W->atcb_recon_mismatch,1);
            if(slot>=0 && W->procs[slot].used && W->procs[slot].start_ticks!=start_ticks){
                WProc *oldp=&W->procs[slot];
                int ost=oldp->atcb_state?oldp->atcb_state:LK_ATCB_RUNNING;
                if(ost!=LK_ATCB_EXITED){ w_atcb_push(oldp,ost,LK_ATCB_EXITED,"pid_reuse"); __sync_fetch_and_add(&W->atcb_exited_total,1); oldp->atcb_state=LK_ATCB_EXITED; }
                w_atcb_push(oldp,LK_ATCB_EXITED,LK_ATCB_REAPED,"pid_reuse");
                __sync_fetch_and_add(&W->atcb_reaped_total,1);
                w_audit_atcb_terminal_once(oldp,"pid_reuse");
            }
            if(slot<0){
                int freeidx=-1;
                for(int n=0;n<LK_WATCH_PROC_MAX;n++){
                    int i=s_alloc_cursor; s_alloc_cursor=(s_alloc_cursor+1)%LK_WATCH_PROC_MAX;
                    if(!W->procs[i].used){ freeidx=i; break; }
                }
                if(freeidx>=0) slot=freeidx;
                else {
                    long long oldest=0x7fffffffffffffffLL; slot=0;
                    for(int i=0;i<LK_WATCH_PROC_MAX;i++) if(W->procs[i].last_scan_ms<oldest){ oldest=W->procs[i].last_scan_ms; slot=i; }
                    WProc *evp=&W->procs[slot];
                    if(evp->used){
                        int ost=evp->atcb_state?evp->atcb_state:LK_ATCB_RUNNING;
                        if(ost!=LK_ATCB_EXITED){ w_atcb_push(evp,ost,LK_ATCB_EXITED,"evicted_capacity"); __sync_fetch_and_add(&W->atcb_exited_total,1); evp->atcb_state=LK_ATCB_EXITED; }
                        w_atcb_push(evp,LK_ATCB_EXITED,LK_ATCB_REAPED,"evicted_capacity");
                        __sync_fetch_and_add(&W->atcb_reaped_total,1);
                        __sync_fetch_and_add(&W->atcb_evictions_total,1);
                        w_audit_atcb_terminal_once(evp,"evicted_capacity");
                    }
                }
                w_hash_insert(pid,slot);
            } else {
                w_hash_insert(pid,slot);   /* 同 PID 复用旧槽 */
            }
            is_new=1; memset(&W->procs[slot],0,sizeof(WProc));
        }
        WProc *p=&W->procs[slot];
        long long nowm=w_mono_ms();
        if(is_new){
            p->used=1; p->pid=pid; p->ppid=ppid; p->pgid=pgid; p->sid=sid;
            p->start_ticks=start_ticks; p->cpu_ticks=cpu_ticks; p->prev_ticks=cpu_ticks;
            p->last_scan_ms=nowm; p->last_sys_ms=nowm;
            p->rss_kb=(unsigned long long)rss_kb; p->rss_peak_kb=p->rss_kb;
            p->threads=threads; p->vsize_kb=vsize_kb;
            p->first_gen=s_gen; p->sampled_gen=s_gen;
            p->discovered_ms=w_wall_ms(); p->state_ms=p->discovered_ms;
            snprintf(p->comm,sizeof p->comm,"%s",comm); snprintf(p->state,sizeof p->state,"%s",st);
            w_read_cmdline(pid,comm,p->cmd,sizeof p->cmd);
            if(W->samples>0){
                int pslot=(ppid>1)?w_hash_lookup(ppid,0,0):-1;
                WProc *par=(pslot>=0 && W->procs[pslot].used && W->procs[pslot].pid==ppid)?&W->procs[pslot]:NULL;
                int got=0;
                if(par && (par->source_tag[0] || par->ns_tag[0] || par->client_tag[0] || par->session_tag[0] || par->token_fp[0] || par->task_id[0])){
                    snprintf(p->source_tag,sizeof p->source_tag,"%s",par->source_tag);
                    snprintf(p->ns_tag,sizeof p->ns_tag,"%s",par->ns_tag);
                    snprintf(p->client_tag,sizeof p->client_tag,"%s",par->client_tag);
                    snprintf(p->session_tag,sizeof p->session_tag,"%s",par->session_tag);
                    snprintf(p->token_fp,sizeof p->token_fp,"%s",par->token_fp);
                    snprintf(p->task_id,sizeof p->task_id,"%s",par->task_id);
                    got=1;
                }
                if(!got){
                    int is_launcher=(!par) || ppid==1 || w_is_shell_comm(comm);
                    if(!is_launcher && par && par->comm[0]){
                        /* 系统守护/zygote 子进程不读 environ，避免每轮内核拷贝开销 */
                        is_launcher = (!strcmp(par->comm,"python3")||!strcmp(par->comm,"python")||
                                       !strcmp(par->comm,"sleep")||!strcmp(par->comm,"curl")||
                                       !strcmp(par->comm,"wget")||!strcmp(par->comm,"start-stop-daemon"));
                    }
                    if(is_launcher) w_read_environ_tags(pid,p);
                }
            }
            snprintf(p->origin,sizeof p->origin,"%s",w_guess_origin(p));
            __sync_fetch_and_add(&W->atcb_discovered_total,1);
            if(W->samples<=0){ p->atcb_state=LK_ATCB_RUNNING; snprintf(p->lifecycle,sizeof p->lifecycle,"running"); }
            else {
                p->atcb_state=LK_ATCB_DISCOVERED; snprintf(p->lifecycle,sizeof p->lifecycle,"discovered");
                w_atcb_push(p,0,LK_ATCB_DISCOVERED,"new");
                w_atcb_set_state(p,LK_ATCB_RUNNING,"scanned");
            }
        } else {
            long long dt=nowm - p->last_scan_ms;
            int lastdt=0;
            if(dt>0 && p->last_scan_ms>0 && cpu_ticks>=p->prev_ticks){
                unsigned long long dticks=cpu_ticks-p->prev_ticks;
                long long x10=(long long)(dticks*1000000ULL/(unsigned long long)hz/(unsigned long long)dt);
                if(x10<0) x10=0; if(x10>32000) x10=32000;
                p->cpu_x10=(int)x10;
                if(p->sampled_gen>0) p->cpu_ema_x10=(p->cpu_ema_x10*3 + p->cpu_x10)/4;
                else p->cpu_ema_x10=p->cpu_x10;
                if(p->cpu_x10>p->peak_x10) p->peak_x10=p->cpu_x10;
                lastdt=(dt>1000000LL)?1000000:(int)dt;
            } else { p->cpu_x10=0; }
            p->last_dt_ms=lastdt;
            p->prev_ticks=cpu_ticks; p->last_scan_ms=nowm; p->cpu_ticks=cpu_ticks;
            p->ppid=ppid; p->pgid=pgid; p->sid=sid; p->rss_kb=(unsigned long long)rss_kb;
            if(p->rss_kb>p->rss_peak_kb) p->rss_peak_kb=p->rss_kb;
            p->threads=threads; p->vsize_kb=vsize_kb;
            p->sampled_gen=s_gen;
            int comm_changed = (strcmp(p->comm,comm)!=0);
            snprintf(p->comm,sizeof p->comm,"%s",comm); snprintf(p->state,sizeof p->state,"%s",st);
            if(comm_changed || ((slot % 20) == (int)(s_gen % 20ULL))){   /* 每轮只刷新 1/20 的 cmdline，消除第20轮全表尖峰 */
                w_read_cmdline(pid,comm,p->cmd,sizeof p->cmd);
                snprintf(p->origin,sizeof p->origin,"%s",w_guess_origin(p));
            }
        }
        p->used=1; p->seen_gen=s_gen;
        p->start_epoch=boot_epoch + (long long)(p->start_ticks/(unsigned long long)hz);
        if(is_new || (s_tick%3ULL)==0ULL) w_bpf_read_pidcount_for(p,is_new,nowm);
        else p->sys_delta=0;
    }
    /* 清理已退出；对未在本 tick 采样到的活跃进程只刷新 etime（廉价值） */
    static int g_active[LK_WATCH_PROC_MAX];
    int nactive=0;
    long atcb_rss_total=0, atcb_threads_total=0, atcb_retained=0;
    for(int i=0;i<LK_WATCH_PROC_MAX;i++){
        WProc *p=&W->procs[i];
        if(p->used && p->seen_gen!=s_gen){
            int ost=p->atcb_state?p->atcb_state:LK_ATCB_RUNNING;
            if(ost!=LK_ATCB_EXITED){
                w_atcb_push(p,ost,LK_ATCB_EXITED,"vanished");
                __sync_fetch_and_add(&W->atcb_exited_total,1);
                p->atcb_state=LK_ATCB_EXITED;
                snprintf(p->lifecycle,sizeof p->lifecycle,"exited");
                p->state_ms=w_wall_ms(); p->exited_ms=p->state_ms;
                w_audit_atcb_terminal_once(p,"vanished");     /* v1.21 P2-6: 终态快照固化进 watch_audit.jsonl */
            }
            long long exit_age = w_wall_ms() - p->exited_ms;
            if(g_atcb_retain_ms<=0 || exit_age >= g_atcb_retain_ms){
                w_atcb_push(p,LK_ATCB_EXITED,LK_ATCB_REAPED,"retention_expired");
                snprintf(p->lifecycle,sizeof p->lifecycle,"reaped");
                __sync_fetch_and_add(&W->atcb_reaped_total,1);
                p->used=0;
            }
        }
        if(p->used && p->atcb_state==LK_ATCB_EXITED && p->seen_gen==s_gen){
            long long age=w_wall_ms()-p->exited_ms;
            if(p->exited_ms>0 && (g_atcb_retain_ms<=0 || age>=g_atcb_retain_ms)){
                int wasz=(p->state[0]=='Z');
                w_atcb_push(p,LK_ATCB_EXITED,LK_ATCB_REAPED,"retention_expired");
                snprintf(p->lifecycle,sizeof p->lifecycle,"reaped");
                __sync_fetch_and_add(&W->atcb_reaped_total,1);
                if(wasz) __sync_fetch_and_add(&W->atcb_zombie_reaped,1);
                p->used=0;
            }
        }
        if(p->used){
            if(p->atcb_state==LK_ATCB_EXITED){ atcb_retained++; continue; }   /* 保留窗口内不计入活跃/父子关系 */
            active++; g_active[nactive++]=i;
            p->etime_s=(long long)uptime - (long long)(p->start_ticks/(unsigned long long)hz);
            if(p->etime_s<0) p->etime_s=0;
            if(p->sampled_gen!=s_gen) p->sys_delta=0;
            if(p->rss_kb>p->rss_peak_kb) p->rss_peak_kb=p->rss_kb;
            atcb_rss_total += (long)(p->rss_kb>0x7fffffffULL?0x7fffffffULL:p->rss_kb);
            atcb_threads_total += p->threads;
        }
    }
    W->proc_count=active;
    W->atcb_tracked=active;
    W->atcb_retained=atcb_retained;
    W->atcb_rss_total_kb=atcb_rss_total;
    W->atcb_threads_total=atcb_threads_total;
    { long long _n=w_mono_ms(); W->t_proc_ms=(long)(_n-seg_t0); seg_t0=_n; }
    /* 父子关系 / children / orphan（hash 查父，避免 O(n^2)） */
    for(int ai=0;ai<nactive;ai++) W->procs[g_active[ai]].child_count=0;
    for(int ai=0;ai<nactive;ai++){
        int i=g_active[ai]; WProc *p=&W->procs[i];
        int found=0;
        if(p->ppid>1){
            int j=w_hash_lookup(p->ppid,0,0);
            if(j>=0 && j!=i && W->procs[j].used && W->procs[j].seen_gen==s_gen){
                W->procs[j].child_count++; found=1;
            }
        }
        p->orphan = (p->ppid==1 || !found) ? 1 : 0;
    }
    /* v1.19.0: ATCB 生命周期状态 + 祖先链（父先，最多 8 层） */
    long atcb_orph=0, atcb_zmb=0;
    for(int ai=0;ai<nactive;ai++){
        int i=g_active[ai]; WProc *p=&W->procs[i];
        int oldst=p->atcb_state;
        if(p->state[0]=='Z'){ w_atcb_set_state(p,LK_ATCB_EXITED,"zombie"); w_audit_atcb_terminal_once(p,"zombie"); atcb_zmb++; }
        else if(p->orphan){ w_atcb_set_state(p,LK_ATCB_ORPHAN,"ppid_gone"); atcb_orph++; }
        else { w_atcb_set_state(p,LK_ATCB_RUNNING,"observed"); if(oldst==LK_ATCB_ORPHAN) __sync_fetch_and_add(&W->atcb_orphan_cleaned,1); }
        if(p->ancestry_gen==0ULL || p->ancestry_ppid!=p->ppid || ((s_gen + (unsigned long long)i) % 60ULL)==0ULL){
            w_atcb_fill_ancestry(p);
            p->ancestry_ppid=p->ppid; p->ancestry_gen=s_gen;
        }
    }
    W->atcb_orphan=atcb_orph;
    W->atcb_zombie=atcb_zmb;
    /* eBPF 全局 syscount(每5tick) + 事件流(每tick) */
    w_bpf_try_open();
    if((s_tick%30ULL)==0ULL || s_tick==1ULL) w_bpf_read_syscount();
    w_bpf_read_events();
    { long long _n=w_mono_ms(); W->t_bpf_ms=(long)(_n-seg_t0); seg_t0=_n; }
    /* 进程组 CPU 聚合 + 连续窗口 */
    TmpGrp tg[LK_WATCH_PROC_MAX]; int ntg=0;
    for(int ai=0;ai<nactive;ai++){
        int i=g_active[ai]; WProc *p=&W->procs[i];
        p->group_alert=0; p->group_cpu_x10=0; p->group_members=0;
        int g=-1;
        for(int k=0;k<ntg;k++) if(tg[k].pgid==p->pgid){ g=k; break; }
        if(g<0 && ntg<LK_WATCH_PROC_MAX){ g=ntg++; memset(&tg[g],0,sizeof(TmpGrp)); tg[g].pgid=p->pgid; tg[g].max_slot=i; }
        if(g>=0){
            tg[g].members++; tg[g].sum_x10 += p->cpu_x10;
            if(p->cpu_x10 > tg[g].max_x10){ tg[g].max_x10=p->cpu_x10; tg[g].max_slot=i; }
        }
    }
    {   /* 持久 streak 仅保留本窗口仍存在的 pgid，避免长期运行后 128 槽被历史组占满 */
        int new_pgid[LK_WATCH_PROC_MAX], new_streak[LK_WATCH_PROC_MAX], new_n=0;
        for(int k=0;k<ntg;k++){
            int old_streak=0;
            for(int g=0;g<g_gn;g++) if(g_gpgid[g]==tg[k].pgid){ old_streak=g_gstreak[g]; break; }
            int highgrp = (tg[k].members>=2 && tg[k].sum_x10 >= (int)W->config_group_x10 &&
                           tg[k].max_x10 < (int)W->config_high_x10);
            int ns = highgrp ? old_streak+1 : 0;
            if(new_n<LK_WATCH_PROC_MAX){ new_pgid[new_n]=tg[k].pgid; new_streak[new_n]=ns; new_n++; }
            int flagged=(ns>=2)?1:0;
            for(int ai=0;ai<nactive;ai++){
                int i=g_active[ai]; WProc *p=&W->procs[i];
                if(p->pgid!=tg[k].pgid) continue;
                p->group_members=tg[k].members; p->group_cpu_x10=tg[k].sum_x10;
                if(flagged && i==tg[k].max_slot) p->group_alert=1;
            }
        }
        g_gn=new_n;
        for(int g=0;g<new_n;g++){ g_gpgid[g]=new_pgid[g]; g_gstreak[g]=new_streak[g]; }
    }
    { long long _n=w_mono_ms(); W->t_group_ms=(long)(_n-seg_t0); seg_t0=_n; }
    /* 单进程 / 长时间 / 孤儿形态判定 */
    int flagged=0;
    long long mono_now=w_mono_ms();
    int high_thr=(int)W->config_high_x10, long_thr=(int)W->config_long_cpu_x10;
    long long long_sec=(long long)W->config_long_sec;
    for(int ai=0;ai<nactive;ai++){
        int i=g_active[ai]; WProc *p=&W->procs[i];
        int fl=0;
        if(p->sampled_gen == s_gen){
            if(p->cpu_x10 >= high_thr){
                int youngp=(p->first_gen > 1ULL) && ((s_gen - p->first_gen) < 8ULL);
                if(p->last_dt_ms >= 2500 || (youngp && p->last_dt_ms >= 1200)) p->cpu_streak += 2;   /* v1.27: 长窗口或新进程满一档高CPU即判持续，降 m1121 延迟 */
                else p->cpu_streak++;
            } else p->cpu_streak=0;
        }
        if(p->cpu_streak >= 2) fl |= LK_FLAG_HIGH_CPU;
        if(p->etime_s >= long_sec && p->cpu_ema_x10 >= long_thr) fl |= LK_FLAG_LONG_RUN;
        if(p->orphan && w_is_shell_comm(p->comm) && strstr(p->cmd,"-c") && strchr(p->cmd,'>')) fl |= LK_FLAG_ORPHAN_SH;
        if(p->group_alert) fl |= LK_FLAG_GROUP_CPU;
        p->flags=fl;
        w_build_verdict(p);
        if(fl){ flagged++;
            long long fnow=w_wall_ms();
            if(!p->first_flagged_ms) p->first_flagged_ms=fnow;
            if(!p->flagged_stale && fnow-p->first_flagged_ms>=g_atcb_flagged_ms){ p->flagged_stale=1; __sync_fetch_and_add(&W->atcb_flagged_stale,1); }
        } else { p->first_flagged_ms=0; p->flagged_stale=0; }
        int newfl = fl & ~p->alerted_flags;
        if(newfl){
            int kid=1, sev=2; const char *kind="idle_cpu_process";
            if(newfl & LK_FLAG_HIGH_CPU){ kid=1; sev=2; kind="idle_cpu_process"; }
            else if(newfl & LK_FLAG_GROUP_CPU){ kid=2; sev=2; kind="idle_cpu_group"; }
            else if(newfl & LK_FLAG_ORPHAN_SH){ kid=3; sev=1; kind="orphan_redirect_sh"; }
            else { kid=4; sev=1; kind="long_runner"; }
            w_emit_event(p,kid,kind,sev,mono_now);
        }
        p->alerted_flags=fl;
    }
    W->flagged_count=flagged;
    W->t_eval_ms=(long)(w_mono_ms()-seg_t0);
    W->samples = W->samples + 1;
    W->last_scan_ms=(long)w_wall_ms();
    long long dur=w_mono_ms()-mono0; if(dur<0) dur=0;
    W->scan_ms_last=(long)dur; W->scan_ms_total += (long)dur;
    W->enabled=1; W->daemon_pid=(long)getpid();
    __sync_synchronize();
    W->seq = W->seq + 1;               /* even: snapshot stable */
}

static void w_watchd_main(void){
    prctl(PR_SET_PDEATHSIG,SIGTERM);
    if(getppid()==1) _exit(0);
    for(int fd=3; fd<256; fd++) close(fd);   /* 不持有监听 socket，避免 main 退出后端口残留 */
    W->daemon_pid=(long)getpid(); W->enabled=1;
    int iv=(int)W->interval_ms; if(iv<100) iv=100; if(iv>10000) iv=10000;
    for(;;){
        w_scan_once();
        struct timespec ts; ts.tv_sec=iv/1000; ts.tv_nsec=(long)(iv%1000)*1000000L;
        nanosleep(&ts,NULL);
        if(getppid()==1) _exit(0);
    }
}

static const char *lc_state_dir(void){
    const char *d=getenv("LEMON_STATE_DIR"); if(d && *d) return d;
    return "/data/adb/lemon_core";
}
static void lc_state_path(char *buf, size_t n, const char *name){
    snprintf(buf,n,"%s/%s",lc_state_dir(),name);
}
/* v1.23: L2 policy persistence 0600 (atomic tmp+rename) */
static void lc_l2_save(void){
    char p[320],t[360]; lc_state_path(p,sizeof p,"l2_policy.conf"); snprintf(t,sizeof t,"%s.tmp",p);
    if(!W) return;
    int fd=open(t,O_WRONLY|O_CREAT|O_TRUNC,0600); if(fd<0) return;
    char b[128]; int n=snprintf(b,sizeof b,"enabled=%d\nmask=0x%lx\n",W->policy_enabled?1:0,(unsigned long)W->policy_mask);
    if(n>0) { ssize_t wr=write(fd,b,(size_t)n); (void)wr; }
    fchmod(fd,0600); close(fd); rename(t,p); chmod(p,0600);
}
static void lc_l2_load(long *pm, int *pe){
    char p[320]; lc_state_path(p,sizeof p,"l2_policy.conf");
    FILE *f=fopen(p,"r"); if(!f) return; char line[128]; long m=*pm; int e=*pe; int have=0;
    while(fgets(line,sizeof line,f)){
        if(!strncmp(line,"enabled=",8)){ e=atoi(line+8); have=1; }
        else if(!strncmp(line,"mask=",5)){ m=strtol(line+5,NULL,0)&0x1FF; have=1; }
    }
    fclose(f); if(have){ *pm=m; *pe=e?1:0; }
}
static void watch_init_state(void){
    W=(WatchState*)mmap(NULL,sizeof(WatchState),PROT_READ|PROT_WRITE,MAP_SHARED|MAP_ANONYMOUS,-1,0);
    if(W==MAP_FAILED){ W=NULL; return; }
    memset((void*)W,0,sizeof(WatchState));
    W->magic=0x4c57543138303031L;
    W->enabled=0; W->mode=LK_MODE_OBSERVE;
    const char *ev=getenv("LEMON_WATCH");
    g_watch_wanted = !(ev && !strcmp(ev,"0"));
    int iv=1600; { const char *e2=getenv("LEMON_WATCH_INTERVAL_MS"); if(e2&&*e2) iv=atoi(e2); }   /* v1.24 CPU留余量: 默认1600ms (仍≤4.5s m1121延迟) */
    if(iv<100) iv=100; if(iv>10000) iv=10000;
    int hx=800; { const char *e2=getenv("LEMON_WATCH_HIGH_X10"); if(e2&&*e2) hx=atoi(e2); }
    if(hx<100) hx=100; if(hx>32000) hx=32000;
    int ls=300; { const char *e2=getenv("LEMON_WATCH_LONG_SEC"); if(e2&&*e2) ls=atoi(e2); }
    if(ls<5) ls=5; if(ls>86400) ls=86400;
    int lx=300; { const char *e2=getenv("LEMON_WATCH_LONG_X10"); if(e2&&*e2) lx=atoi(e2); }
    if(lx<1) lx=1; if(lx>32000) lx=32000;
    int gx=800; { const char *e2=getenv("LEMON_WATCH_GROUP_X10"); if(e2&&*e2) gx=atoi(e2); }
    if(gx<100) gx=100; if(gx>32000) gx=32000;
    { const char *er=getenv("LEMON_ATCB_EXIT_RETAIN_MS");
      if(er && *er){ long long v=atoll(er); if(v<0) v=0; if(v>3600000LL) v=3600000LL; g_atcb_retain_ms=v; }
      else g_atcb_retain_ms=300000; }
    { const char *ef=getenv("LEMON_ATCB_FLAGGED_MS");
      if(ef && *ef){ long long v=atoll(ef); if(v<0) v=0; if(v>86400000LL) v=86400000LL; g_atcb_flagged_ms=v; }
      else g_atcb_flagged_ms=600000LL; }
    W->policy_enabled=1; W->policy_mask=0x1E0L;   /* v1.22: 默认 observe-only 策略开关（exec_orphan/opencap_sensitive/cap_deny） */
    { const char *lp=getenv("LEMON_L2_POLICY");
      if(lp && *lp){ long pm=W->policy_mask; int pe=(int)W->policy_enabled; if(w_l2_policy_parse(lp,&pm,&pe)){ W->policy_mask=pm; W->policy_enabled=pe; } }
      else { long pm=W->policy_mask; int pe=(int)W->policy_enabled; lc_l2_load(&pm,&pe); W->policy_mask=pm; W->policy_enabled=pe; } }
    W->interval_ms=iv; W->config_high_x10=hx; W->config_long_sec=ls;
    W->config_long_cpu_x10=lx; W->config_group_x10=gx;
    for(int i=0;i<LK_WATCH_BPF_N;i++) snprintf(W->bpf[i].name,sizeof W->bpf[i].name,"%s",g_w_bpf_names[i]);
    const char *ap=getenv("LEMON_WATCH_AUDIT");
    if(!ap || !*ap) ap="/data/lemonbrain/logs/watch_audit.jsonl";
    snprintf(W->audit_path,sizeof W->audit_path,"%s",ap);
    for(int i=0;i<LK_WATCH_BPF_N;i++) g_bpf_fd[i]=-1;
}
static pid_t watch_spawn_daemon(void){
    if(!W || !g_watch_wanted) return -1;
    pid_t p=fork();
    if(p==0){ w_watchd_main(); _exit(0); }
    if(p>0){ g_watch_pid=p; g_watch_last_spawn_ms=now_ms(); W->daemon_pid=(long)p; }
    return p;
}

/* --- HTTP / MCP 只读查询序列化 --- */
static void sb_put_x10(SB *o, int x10){
    if(x10<0) x10=0;
    char b[32]; snprintf(b,sizeof b,"%d.%d",x10/10,x10%10); sb_put(o,b);
}
static void w_put_event_json(SB *o, const WEvent *e){
    sb_put(o,"{\"seq\":"); sb_puti(o,(long)e->seq);
    sb_put(o,",\"ts_ms\":"); sb_puti(o,(long)e->ts_ms);
    sb_put(o,",\"kind\":"); sb_json_str(o,e->kind);
    sb_put(o,",\"severity\":"); sb_puti(o,e->severity);
    sb_put(o,",\"mode\":"); sb_json_str(o,e->mode==LK_MODE_ENFORCE?"enforce":"observe");
    sb_put(o,",\"action\":"); sb_json_str(o,e->action);
    sb_put(o,",\"kill\":false");
    sb_put(o,",\"pid\":"); sb_puti(o,e->pid);
    sb_put(o,",\"ppid\":"); sb_puti(o,e->ppid);
    sb_put(o,",\"pgid\":"); sb_puti(o,e->pgid);
    sb_put(o,",\"comm\":"); sb_json_str(o,e->comm);
    sb_put(o,",\"cmd\":"); sb_json_str(o,e->cmd);
    sb_put(o,",\"cpu_pct\":");
    { char b[32]; snprintf(b,sizeof b,"%d.%d",e->cpu_x10/10,e->cpu_x10%10); sb_put(o,b); }
    sb_put(o,",\"cpu_pct_x10\":"); sb_puti(o,e->cpu_x10);
    sb_put(o,",\"peak_cpu_pct\":"); sb_put_x10(o,e->peak_x10);
    sb_put(o,",\"etime_s\":"); sb_puti(o,(long)e->etime_s);
    sb_put(o,",\"syscalls\":"); sb_puti(o,(long)e->syscalls);
    sb_put(o,",\"children\":"); sb_puti(o,e->child_count);
    sb_put(o,",\"verdict\":"); sb_json_str(o,e->verdict);
    sb_put(o,",\"evidence\":"); sb_json_str(o,e->evidence);
    sb_put(o,",\"sid\":"); sb_puti(o,e->sid);
    sb_put(o,",\"lifecycle\":"); sb_json_str(o,e->lifecycle[0]?e->lifecycle:"unknown");
    sb_put(o,",\"source\":"); sb_json_str(o,e->source_tag);
    sb_put(o,",\"namespace\":"); sb_json_str(o,e->ns_tag);
    sb_put(o,"}");
}
static int w_active_count(void){ long c=0; for(int i=0;i<LK_WATCH_PROC_MAX;i++) if(W->procs[i].used) c++; return (int)c; }
static int w_flagged_count(void){ long c=0; for(int i=0;i<LK_WATCH_PROC_MAX;i++) if(W->procs[i].used && W->procs[i].flags) c++; return (int)c; }

static void w_build_status_fields(SB *o){
    sb_put(o,"\"ok\":true,\"version\":"); sb_json_str(o,CORE_VER);
    int mode=(int)W->mode;
    sb_put(o,",\"mode\":"); sb_json_str(o,mode==LK_MODE_ENFORCE?"enforce":"observe");
    sb_put(o,",\"enforce\":"); sb_put(o,mode==LK_MODE_ENFORCE?"true":"false");
    sb_put(o,",\"kill_enabled\":false,\"auto_kill\":0,\"enforcement\":\"observe-only\"");
    sb_put(o,",\"enabled\":"); sb_put(o,W->enabled?"true":"false");
    sb_put(o,",\"observer\":{\"pid\":"); sb_puti(o,W->daemon_pid);
    sb_put(o,",\"interval_ms\":"); sb_puti(o,W->interval_ms);
    sb_put(o,",\"samples\":"); sb_puti(o,W->samples);
    sb_put(o,",\"last_scan_ms\":"); sb_puti(o,W->last_scan_ms);
    sb_put(o,",\"scan_ms_last\":"); sb_puti(o,W->scan_ms_last);
    sb_put(o,",\"scan_ms_avg_x100\":");
    sb_puti(o, W->samples>0 ? (W->scan_ms_total*100)/W->samples : 0);
    sb_put(o,",\"timing_ms\":{\"proc\":"); sb_puti(o,W->t_proc_ms);
    sb_put(o,",\"bpf\":"); sb_puti(o,W->t_bpf_ms);
    sb_put(o,",\"group\":"); sb_puti(o,W->t_group_ms);
    sb_put(o,",\"eval\":"); sb_puti(o,W->t_eval_ms);
    sb_put(o,"},\"kills\":"); sb_puti(o,W->kills);
    sb_put(o,",\"would_actions\":"); sb_puti(o,W->would_actions);
    sb_put(o,"}");
    sb_put(o,",\"thresholds\":{\"high_cpu_x10\":"); sb_puti(o,W->config_high_x10);
    sb_put(o,",\"long_sec\":"); sb_puti(o,W->config_long_sec);
    sb_put(o,",\"long_cpu_x10\":"); sb_puti(o,W->config_long_cpu_x10);
    sb_put(o,",\"group_cpu_x10\":"); sb_puti(o,W->config_group_x10); sb_put(o,"}");
    sb_put(o,",\"audit\":{\"path\":"); if(g_l1_role==2) sb_json_str(o,W->audit_path); else sb_json_str(o,"[redacted]");
    sb_put(o,",\"records\":"); sb_puti(o,W->audit_records);
    sb_put(o,",\"errors\":"); sb_puti(o,W->audit_errors);
    sb_put(o,",\"rotations\":"); sb_puti(o,W->audit_rotations); sb_put(o,"}");
    sb_put(o,",\"processes\":{\"total\":"); sb_puti(o,W->proc_count);
    sb_put(o,",\"flagged\":"); sb_puti(o,W->flagged_count); sb_put(o,"}");
    sb_put(o,",\"events\":{\"total\":"); sb_puti(o,(long)W->events_total);
    sb_put(o,",\"ring_capacity\":"); sb_puti(o,LK_WATCH_EV_CAP); sb_put(o,"}");
    sb_put(o,",\"l2\":{\"enabled\":"); sb_put(o,W->policy_enabled?"true":"false");
    sb_put(o,",\"mask\":"); sb_puti(o,W->policy_mask);
    sb_put(o,",\"total\":"); sb_puti(o,W->l2_total);
    sb_put(o,",\"matched\":"); sb_puti(o,W->l2_matched);
    sb_put(o,",\"would_freeze\":"); sb_puti(o,W->l2_would);
    sb_put(o,",\"unowned\":"); sb_puti(o,W->l2_unowned);
    sb_put(o,",\"cap_deny\":"); sb_puti(o,W->l2_cap_deny);
    sb_put(o,",\"policy_changes\":"); sb_puti(o,W->l2_policy_changes); sb_put(o,"}");
    sb_put(o,",\"bpf\":{\"present\":"); sb_puti(o,W->bpf_present);
    sb_put(o,",\"missing\":"); sb_puti(o,W->bpf_missing);
    sb_put(o,",\"events\":"); sb_puti(o,(long)W->bpf_events);
    sb_put(o,",\"overwrite_gaps\":"); sb_puti(o,(long)W->bpf_overwrite_gaps);
    sb_put(o,",\"stale_events\":"); sb_puti(o,(long)W->bpf_stale_events);
    sb_put(o,",\"reconciled_events\":"); sb_puti(o,(long)W->bpf_reconciled_events);
    sb_put(o,",\"pid_mismatch\":"); sb_puti(o,(long)W->bpf_pid_mismatch);
    sb_put(o,",\"untracked_events\":"); sb_puti(o,(long)W->bpf_untracked_events);
    sb_put(o,",\"ktime_stale_events\":"); sb_puti(o,(long)W->bpf_ktime_stale_events);
    sb_put(o,",\"syscount_total\":"); sb_puti(o,(long)W->syscount_total);
    sb_put(o,",\"syscount_delta\":"); sb_puti(o,(long)W->syscount_delta);
    sb_put(o,",\"atcb\":{\"tracked\":"); sb_puti(o,W->atcb_tracked);
    sb_put(o,",\"orphan\":"); sb_puti(o,W->atcb_orphan);
    sb_put(o,",\"zombie\":"); sb_puti(o,W->atcb_zombie);
    sb_put(o,",\"discovered_total\":"); sb_puti(o,W->atcb_discovered_total);
    sb_put(o,",\"exited_total\":"); sb_puti(o,W->atcb_exited_total);
    sb_put(o,",\"reaped_total\":"); sb_puti(o,W->atcb_reaped_total);
    sb_put(o,",\"transitions_total\":"); sb_puti(o,W->atcb_transitions_total);
    sb_put(o,",\"rss_total_kb\":"); sb_puti(o,W->atcb_rss_total_kb);
    sb_put(o,",\"threads_total\":"); sb_puti(o,W->atcb_threads_total);
    sb_put(o,",\"retained\":"); sb_puti(o,W->atcb_retained);
    sb_put(o,",\"exit_retain_ms\":"); sb_puti(o,(long)g_atcb_retain_ms);
    sb_put(o,",\"flagged_stale\":"); sb_puti(o,W->atcb_flagged_stale);
    sb_put(o,",\"zombie_reaped\":"); sb_puti(o,W->atcb_zombie_reaped);
    sb_put(o,",\"orphan_cleaned\":"); sb_puti(o,W->atcb_orphan_cleaned);
    sb_put(o,",\"recon_checks\":"); sb_puti(o,W->atcb_recon_checks);
    sb_put(o,",\"recon_mismatch\":"); sb_puti(o,W->atcb_recon_mismatch); sb_put(o,",\"pid_reuse\":"); sb_puti(o,W->atcb_pid_reuse);
    sb_put(o,",\"flagged_threshold_ms\":"); sb_puti(o,(long)g_atcb_flagged_ms);
    sb_put(o,"}");
    sb_put(o,",\"maps\":[");
    for(int i=0;i<LK_WATCH_BPF_N;i++){
        WBpfMap *m=&W->bpf[i]; if(i) sb_putc(o,',');
        sb_put(o,"{\"name\":"); sb_json_str(o,m->name);
        sb_put(o,",\"available\":"); sb_put(o,m->available?"true":"false");
        sb_put(o,",\"events\":"); sb_puti(o,(long)m->events);
        sb_put(o,",\"overwrite_gaps\":"); sb_puti(o,(long)m->overwrite_gaps);
        sb_put(o,",\"last_ktime\":"); sb_puti(o,(long)m->last_ktime);
        sb_put(o,",\"last_pid\":"); sb_puti(o,(long)m->last_pid);
        sb_put(o,",\"sample\":"); if(g_l1_role==2) sb_json_str(o,m->sample); else sb_json_str(o,"[redacted]");
        sb_put(o,",\"errors\":"); sb_puti(o,(long)m->errors); sb_put(o,"}");
    }
    sb_put(o,"]}");
}
static int w_cmp_proc(const void *a, const void *b){
    int ia=*(const int*)a, ib=*(const int*)b;
    WProc *pa=&W->procs[ia], *pb=&W->procs[ib];
    int fa=pa->flags?1:0, fb=pb->flags?1:0;
    if(fa!=fb) return fb-fa;
    if(pa->cpu_x10!=pb->cpu_x10) return pb->cpu_x10-pa->cpu_x10;
    return pa->pid-pb->pid;
}
static void w_put_proc_json(SB *o, const WProc *p){
    sb_put(o,"{\"pid\":"); sb_puti(o,p->pid);
    sb_put(o,",\"ppid\":"); sb_puti(o,p->ppid);
    sb_put(o,",\"pgid\":"); sb_puti(o,p->pgid);
    sb_put(o,",\"comm\":"); sb_json_str(o,p->comm);
    sb_put(o,",\"cmd\":"); sb_json_str(o,p->cmd);
    sb_put(o,",\"start\":"); sb_puti(o,(long)p->start_epoch);
    sb_put(o,",\"start_ticks\":"); sb_puti(o,(long)p->start_ticks);
    sb_put(o,",\"etime_s\":"); sb_puti(o,(long)p->etime_s);
    sb_put(o,",\"cpu_pct\":");
    { char b[32]; snprintf(b,sizeof b,"%d.%d",p->cpu_x10/10,p->cpu_x10%10); sb_put(o,b); }
    sb_put(o,",\"cpu_pct_x10\":"); sb_puti(o,p->cpu_x10);
    sb_put(o,",\"peak_cpu_pct\":"); sb_put_x10(o,p->peak_x10);
    sb_put(o,",\"cpu_ema_pct\":"); sb_put_x10(o,p->cpu_ema_x10);
    sb_put(o,",\"syscalls\":"); sb_puti(o,(long)p->syscalls);
    sb_put(o,",\"sys_per_s\":"); sb_puti(o,p->sys_per_s);
    sb_put(o,",\"children\":"); sb_puti(o,p->child_count);
    sb_put(o,",\"orphan\":"); sb_put(o,p->orphan?"true":"false");
    sb_put(o,",\"flags\":"); sb_puti(o,p->flags);
    sb_put(o,",\"verdict\":"); sb_json_str(o,p->verdict);
    sb_put(o,",\"evidence\":"); sb_json_str(o,p->evidence);
    sb_put(o,",\"sid\":"); sb_puti(o,p->sid);
    sb_put(o,",\"threads\":"); sb_puti(o,p->threads);
    sb_put(o,",\"vsize_kb\":"); sb_puti(o,(long)p->vsize_kb);
    sb_put(o,",\"rss_peak_kb\":"); sb_puti(o,(long)p->rss_peak_kb);
    sb_put(o,",\"rss_kb\":"); sb_puti(o,(long)p->rss_kb);
    sb_put(o,",\"lifecycle\":"); sb_json_str(o,p->lifecycle[0]?p->lifecycle:"unknown");
    sb_put(o,",\"origin\":"); sb_json_str(o,p->origin[0]?p->origin:"process");
    sb_put(o,",\"source\":"); sb_json_str(o,p->source_tag);
    sb_put(o,",\"client\":"); sb_json_str(o,p->client_tag);
    sb_put(o,",\"session\":"); sb_json_str(o,p->session_tag);
    sb_put(o,",\"token_fp\":"); sb_json_str(o,p->token_fp);
    sb_put(o,",\"task_id\":"); sb_json_str(o,p->task_id);
    sb_put(o,",\"namespace\":"); sb_json_str(o,p->ns_tag);
    sb_put(o,",\"ancestors\":[");
    for(int k=0;k<p->ancestry_n;k++){ if(k) sb_putc(o,','); sb_puti(o,p->ancestry[k]); }
    sb_put(o,"]");
    sb_put(o,"}");
}
static int w_is_action(const char *a){
    return !strcmp(a,"status")||!strcmp(a,"events")||!strcmp(a,"processes")||!strcmp(a,"snapshot")||!strcmp(a,"l2");
}
static void w_build_view(const char *action, int limit, const char *mode_note, SB *o){
    sb_put(o,"{");
    if(!W){
        sb_put(o,"\"ok\":false,\"enabled\":false,\"version\":"); sb_json_str(o,CORE_VER);
        sb_put(o,",\"kill_enabled\":false,\"error\":\"watch state unavailable\"}");
        return;
    }
    if(!action || !*action || !strcmp(action,"status")) action="status";
    if(limit<1) limit=20; if(limit>500) limit=500;
    w_build_status_fields(o);
    if(mode_note && *mode_note){ sb_put(o,",\"mode_changed\":"); sb_json_str(o,mode_note); }
    if(!strcmp(action,"processes") || !strcmp(action,"snapshot")){
        int idx[LK_WATCH_PROC_MAX]; int n=0;
        for(int i=0;i<LK_WATCH_PROC_MAX;i++) if(W->procs[i].used) idx[n++]=i;
        if(n>0) qsort(idx,(size_t)n,sizeof(int),w_cmp_proc);
        int m=n<limit?n:limit;
        sb_put(o,",\"snapshot\":{\"total\":"); sb_puti(o,n);
        sb_put(o,",\"returned\":"); sb_puti(o,m);
        sb_put(o,",\"items\":[");
        for(int k=0;k<m;k++){ if(k) sb_putc(o,','); w_put_proc_json(o,&W->procs[idx[k]]); }
        sb_put(o,"]}");
    }
    if(!strcmp(action,"events")){
        unsigned long long total=(unsigned long long)W->events_total;
        int m=(int)(total<(unsigned long long)limit?total:(unsigned long long)limit);
        sb_put(o,",\"recent_events\":{\"total\":"); sb_puti(o,(long)total);
        sb_put(o,",\"returned\":"); sb_puti(o,m);
        sb_put(o,",\"items\":[");
        for(int k=0;k<m;k++){
            unsigned long long seq=total-(unsigned long long)k;
            WEvent *e=&W->ev[(seq-1ULL)%LK_WATCH_EV_CAP];
            if(e->seq!=seq) continue;
            if(k) sb_putc(o,',');
            w_put_event_json(o,e);
        }
        sb_put(o,"]}");
    }
    if(!strcmp(action,"l2")){
        unsigned long long total=(unsigned long long)W->l2_ring_total;
        int m=(int)(total<(unsigned long long)limit?total:(unsigned long long)limit);
        sb_put(o,",\"l2_policy\":{\"enabled\":"); sb_put(o,W->policy_enabled?"true":"false");
        sb_put(o,",\"mask\":"); sb_puti(o,W->policy_mask);
        sb_put(o,",\"total\":"); sb_puti(o,W->l2_total);
        sb_put(o,",\"matched\":"); sb_puti(o,W->l2_matched);
        sb_put(o,",\"would_freeze\":"); sb_puti(o,W->l2_would);
        sb_put(o,",\"unowned\":"); sb_puti(o,W->l2_unowned);
        sb_put(o,",\"cap_deny\":"); sb_puti(o,W->l2_cap_deny);
        sb_put(o,",\"ring_capacity\":"); sb_puti(o,LK_L2_EV_CAP);
        sb_put(o,",\"recent\":[");
        int first=1;
        for(int k=0;k<m;k++){
            unsigned long long seq=total-(unsigned long long)k;
            WL2Ev *e=&W->l2ev[(seq-1ULL)%LK_L2_EV_CAP];
            if(e->seq!=seq) continue;
            if(!first) sb_putc(o,','); first=0;
            sb_put(o,"{\"seq\":"); sb_puti(o,(long)e->seq);
            sb_put(o,",\"ts_ms\":"); sb_puti(o,(long)e->ts_ms);
            sb_put(o,",\"event\":"); sb_json_str(o,e->kind);
            sb_put(o,",\"pid\":"); sb_puti(o,(long)e->pid);
            sb_put(o,",\"reconciled\":"); sb_put(o,e->reconciled?"true":"false");
            sb_put(o,",\"cap\":"); sb_json_str(o,e->cap);
            sb_put(o,",\"rule\":"); sb_json_str(o,e->rule);
            sb_put(o,",\"action\":"); sb_json_str(o,e->action);
            sb_put(o,",\"client\":"); sb_json_str(o,e->client);
            sb_put(o,",\"namespace\":"); sb_json_str(o,e->ns);
            sb_put(o,",\"detail\":"); sb_json_str(o,e->detail);
            sb_put(o,"}");
        }
        sb_put(o,"]}}");
        return;
    }
    sb_put(o,"}");
}
static void w_put_atcb_summary(SB *o){
    sb_put(o,"\"atcb\":{\"tracked\":"); sb_puti(o,W->atcb_tracked);
    sb_put(o,",\"orphan\":"); sb_puti(o,W->atcb_orphan);
    sb_put(o,",\"zombie\":"); sb_puti(o,W->atcb_zombie);
    sb_put(o,",\"capacity\":"); sb_puti(o,LK_WATCH_PROC_MAX);
    sb_put(o,",\"discovered_total\":"); sb_puti(o,W->atcb_discovered_total);
    sb_put(o,",\"exited_total\":"); sb_puti(o,W->atcb_exited_total);
    sb_put(o,",\"reaped_total\":"); sb_puti(o,W->atcb_reaped_total);
    sb_put(o,",\"transitions_total\":"); sb_puti(o,W->atcb_transitions_total);
    sb_put(o,",\"evictions_total\":"); sb_puti(o,W->atcb_evictions_total);
    sb_put(o,",\"retained\":"); sb_puti(o,W->atcb_retained);
    sb_put(o,",\"pids_dropped_total\":"); sb_puti(o,W->pids_dropped_total);
    sb_put(o,",\"exit_retain_ms\":"); sb_puti(o,(long)g_atcb_retain_ms);
    sb_put(o,",\"flagged_stale\":"); sb_puti(o,W->atcb_flagged_stale);
    sb_put(o,",\"zombie_reaped\":"); sb_puti(o,W->atcb_zombie_reaped);
    sb_put(o,",\"orphan_cleaned\":"); sb_puti(o,W->atcb_orphan_cleaned);
    sb_put(o,",\"recon_checks\":"); sb_puti(o,W->atcb_recon_checks);
    sb_put(o,",\"recon_mismatch\":"); sb_puti(o,W->atcb_recon_mismatch); sb_put(o,",\"pid_reuse\":"); sb_puti(o,W->atcb_pid_reuse);
    sb_put(o,",\"flagged_threshold_ms\":"); sb_puti(o,(long)g_atcb_flagged_ms);
    sb_put(o,",\"transitions_capacity\":"); sb_puti(o,LK_ATCB_TRANS_CAP);
    sb_put(o,",\"rss_total_kb\":"); sb_puti(o,W->atcb_rss_total_kb);
    sb_put(o,",\"threads_total\":"); sb_puti(o,W->atcb_threads_total);
    sb_put(o,",\"lifecycle_states\":[\"discovered\",\"running\",\"orphan\",\"exited\",\"reaped\"]}");
}
static void w_put_atcb_trans_json(SB *o, const WAtcbTrans *t){
    sb_put(o,"{\"seq\":"); sb_puti(o,(long)t->seq);
    sb_put(o,",\"ts_ms\":"); sb_puti(o,(long)t->ts_ms);
    sb_put(o,",\"pid\":"); sb_puti(o,t->pid);
    sb_put(o,",\"ppid\":"); sb_puti(o,t->ppid);
    sb_put(o,",\"pgid\":"); sb_puti(o,t->pgid);
    sb_put(o,",\"sid\":"); sb_puti(o,t->sid);
    sb_put(o,",\"comm\":"); sb_json_str(o,t->comm);
    sb_put(o,",\"from\":"); sb_json_str(o,t->from);
    sb_put(o,",\"to\":"); sb_json_str(o,t->to);
    sb_put(o,",\"reason\":"); sb_json_str(o,t->reason);
    sb_put(o,"}");
}
static void w_build_atcb_view(const char *action, int limit, SB *o){
    sb_put(o,"{");
    if(!W){ sb_put(o,"\"ok\":false,\"version\":"); sb_json_str(o,CORE_VER); sb_put(o,",\"error\":\"watch state unavailable\"}"); return; }
    if(!action || !*action) action="status";
    if(limit<1) limit=20; if(limit>LK_WATCH_PROC_MAX) limit=LK_WATCH_PROC_MAX;
    sb_put(o,"\"ok\":true,\"version\":"); sb_json_str(o,CORE_VER);
    sb_put(o,",\"table\":\"ATCB\",\"process_total\":"); sb_puti(o,W->proc_count);
    sb_put(o,","); w_put_atcb_summary(o);
    if(!strcmp(action,"processes") || !strcmp(action,"snapshot")){
        int idx[LK_WATCH_PROC_MAX]; int n=0;
        for(int i=0;i<LK_WATCH_PROC_MAX;i++) if(W->procs[i].used) idx[n++]=i;
        if(n>0) qsort(idx,(size_t)n,sizeof(int),w_cmp_proc);
        int m=n<limit?n:limit;
        sb_put(o,",\"snapshot\":{\"total\":"); sb_puti(o,n);
        sb_put(o,",\"returned\":"); sb_puti(o,m);
        sb_put(o,",\"items\":[");
        for(int k=0;k<m;k++){ if(k) sb_putc(o,','); w_put_proc_json(o,&W->procs[idx[k]]); }
        sb_put(o,"]}");
    }
    if(!strcmp(action,"transitions")){
        unsigned long long total=(unsigned long long)W->atcb_transitions_total;
        int m=(int)(total<(unsigned long long)limit?total:(unsigned long long)limit);
        sb_put(o,",\"recent_transitions\":{\"total\":"); sb_puti(o,(long)total);
        sb_put(o,",\"returned\":"); sb_puti(o,m);
        sb_put(o,",\"items\":[");
        int first=1;
        for(int k=0;k<m;k++){
            unsigned long long seq=total-(unsigned long long)k;
            WAtcbTrans *t=&W->atcb_trans[(seq-1ULL)%LK_ATCB_TRANS_CAP];
            if(t->seq!=seq) continue;
            if(!first) sb_putc(o,','); first=0;
            w_put_atcb_trans_json(o,t);
        }
        sb_put(o,"]}");
    }
    sb_put(o,"}");
}
static void do_http_atcb(const char *path, SB *out){
    char action[32]="status", lim[32]="20";
    const char *q=strchr(path,'?');
    if(q){ q++;
        while(*q){
            const char *amp=strchr(q,'&'); size_t seg=amp?(size_t)(amp-q):strlen(q);
            if(seg>8 && !strncmp(q,"action=",7)){
                size_t n=seg-7; if(n>=sizeof action) n=sizeof action-1;
                memcpy(action,q+7,n); action[n]=0; url_decode(action);
            } else if(seg>6 && !strncmp(q,"limit=",6)){
                size_t n=seg-6; if(n>=sizeof lim) n=sizeof lim-1;
                memcpy(lim,q+6,n); lim[n]=0;
            }
            if(!amp) break; q=amp+1;
        }
    }
    if(strcmp(action,"status")&&strcmp(action,"processes")&&strcmp(action,"snapshot")&&strcmp(action,"transitions")) snprintf(action,sizeof action,"status");
    int l=atoi(lim); if(l<1) l=20; if(l>LK_WATCH_PROC_MAX) l=LK_WATCH_PROC_MAX;
    w_build_atcb_view(action,l,out);
}
static void do_kernel_atcb(const char *body, size_t blen, SB *out, const char *idraw){
    const char *e=body+blen, *sc=body, *pv=NULL, *av=NULL; size_t sn=blen, pl=0, al=0;
    if(json_find(body,e,"params",&pv,&pl)){
        sc=pv; sn=pl;
        if(json_find(pv,pv+pl,"arguments",&av,&al)){ sc=av; sn=al; }
    }
    char action[32]="status";
    json_str(sc,sc+sn,"action",action,sizeof action);
    if(!action[0]) json_str(body,e,"action",action,sizeof action);
    if(!action[0]) snprintf(action,sizeof action,"status");
    int limit=json_int(sc,sc+sn,"limit",20);
    if(limit<1) limit=20; if(limit>LK_WATCH_PROC_MAX) limit=LK_WATCH_PROC_MAX;
    sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,(idraw&&*idraw)?idraw:"null");
    if(!W){ sb_put(out,",\"error\":{\"code\":-32000,\"message\":\"kernel/atcb: state unavailable\"}}"); return; }
    if(strcmp(action,"status")&&strcmp(action,"processes")&&strcmp(action,"snapshot")&&strcmp(action,"transitions")){
        sb_put(out,",\"error\":{\"code\":-32602,\"message\":\"kernel/atcb: unknown action (status|processes|snapshot|transitions)\"}}");
        return;
    }
    SB r; sb_init(&r); w_build_atcb_view(action,limit,&r);
    sb_put(out,",\"result\":"); sb_putn(out,r.p,r.len); sb_put(out,"}");
    sb_free(&r);
}
static void do_http_watch(const char *path, SB *out){
    char action[32]="status", lim[32]="20";
    const char *q=strchr(path,'?');
    if(q){
        q++;
        while(*q){
            const char *amp=strchr(q,'&'); size_t seg=amp?(size_t)(amp-q):strlen(q);
            if(seg>8 && !strncmp(q,"action=",7)){
                size_t n=seg-7; if(n>=sizeof action) n=sizeof action-1;
                memcpy(action,q+7,n); action[n]=0; url_decode(action);
            } else if(seg>6 && !strncmp(q,"limit=",6)){
                size_t n=seg-6; if(n>=sizeof lim) n=sizeof lim-1;
                memcpy(lim,q+6,n); lim[n]=0;
            }
            if(!amp) break;
            q=amp+1;
        }
    }
    if(!w_is_action(action)) snprintf(action,sizeof action,"status");
    int l=atoi(lim); if(l<1) l=20; if(l>500) l=500;
    w_build_view(action,l,NULL,out);
}
static void do_kernel_watch(const char *body, size_t blen, SB *out, const char *idraw){
    const char *e=body+blen;
    const char *sc=body; size_t sn=blen;
    const char *pv=NULL, *av=NULL; size_t pl=0, al=0;
    if(json_find(body,e,"params",&pv,&pl)){
        sc=pv; sn=pl;
        if(json_find(pv,pv+pl,"arguments",&av,&al)){ sc=av; sn=al; }
    }
    char action[32]="status", mode[32]="";
    json_str(sc,sc+sn,"action",action,sizeof action);
    if(!action[0]) json_str(body,e,"action",action,sizeof action);
    if(!action[0]) snprintf(action,sizeof action,"status");
    int limit=json_int(sc,sc+sn,"limit",20);
    if(limit<1) limit=20; if(limit>500) limit=500;
    sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,(idraw&&*idraw)?idraw:"null");
    if(!W){
        sb_put(out,",\"error\":{\"code\":-32000,\"message\":\"kernel/watch: state unavailable\"}}");
        return;
    }
    if(!strcmp(action,"set_policy")){
        char pol[256]=""; int haspol=json_str(sc,sc+sn,"policy",pol,sizeof pol);
        if(!haspol) haspol=json_str(body,e,"policy",pol,sizeof pol);
        int hasen=0, en=(int)W->policy_enabled;
        { const char *ep=strstr(body,"\"enabled\""); if(ep){ ep=strchr(ep,':'); if(ep){ ep++; while(*ep==' '||*ep=='\t') ep++; if(!strncmp(ep,"true",4)){ hasen=1; en=1; } else if(!strncmp(ep,"false",5)){ hasen=1; en=0; } else if(*ep=='0'||*ep=='1'){ hasen=1; en=atoi(ep); } } } }
        long nm=W->policy_mask; int ne=(int)W->policy_enabled;
        if(haspol && pol[0]){ if(!w_l2_policy_parse(pol,&nm,&ne)){ sb_put(out,",\"error\":{\"code\":-32602,\"message\":\"kernel/watch: invalid policy (comma list exec_unowned,connect_unowned,kill_unowned,unlink_unowned,opencap_unowned,exec_orphan,opencap_sensitive,exec_cap_deny,unlink_cap_deny | all | off | 0xHEX)\"}}"); return; } }
        else if(hasen){ ne=en?1:0; }
        else { sb_put(out,",\"error\":{\"code\":-32602,\"message\":\"kernel/watch: set_policy requires policy or enabled\"}}"); return; }
        if(hasen && haspol) ne=en?1:0;
        long oldm=W->policy_mask; int olde=(int)W->policy_enabled;
        __sync_lock_test_and_set(&W->policy_mask,nm&0x1FF);
        __sync_lock_test_and_set(&W->policy_enabled,ne?1:0);
        __sync_fetch_and_add(&W->l2_policy_changes,1);
        lc_l2_save();
        char aline[256]; snprintf(aline,sizeof aline,"{\"ts_ms\":%lld,\"kind\":\"l2_policy_change\",\"from_mask\":%ld,\"to_mask\":%ld,\"from_enabled\":%s,\"to_enabled\":%s,\"kill\":false}\n",w_wall_ms(),oldm,W->policy_mask,olde?"true":"false",W->policy_enabled?"true":"false");
        w_audit_write_line(aline);
        SB r; sb_init(&r); w_build_view("status",limit,NULL,&r);
        sb_put(out,",\"result\":"); sb_putn(out,r.p,r.len); sb_put(out,"}"); sb_free(&r); return;
    }
    if(!strcmp(action,"set_mode")){
        if(!json_str(sc,sc+sn,"mode",mode,sizeof mode) || !mode[0]) json_str(body,e,"mode",mode,sizeof mode);
        int nm=-1;
        if(!strcmp(mode,"observe")) nm=LK_MODE_OBSERVE;
        else if(!strcmp(mode,"enforce")) nm=LK_MODE_ENFORCE;
        if(nm<0){
            sb_put(out,",\"error\":{\"code\":-32602,\"message\":\"kernel/watch: mode must be observe or enforce\"}}");
            return;
        }
        int old=(int)W->mode;
        __sync_lock_test_and_set(&W->mode,(long)nm);
        if(old!=nm) w_audit_mode_change(old,nm);
        char note[64]; snprintf(note,sizeof note,"%s->%s",old==LK_MODE_ENFORCE?"enforce":"observe",nm==LK_MODE_ENFORCE?"enforce":"observe");
        SB r; sb_init(&r); w_build_view("status",limit,note,&r);
        sb_put(out,",\"result\":"); sb_putn(out,r.p,r.len); sb_put(out,"}");
        sb_free(&r); return;
    }
    if(!w_is_action(action)){
        sb_put(out,",\"error\":{\"code\":-32602,\"message\":\"kernel/watch: unknown action (status|events|processes|snapshot|l2|set_mode|set_policy)\"}}");
        return;
    }
    SB r; sb_init(&r); w_build_view(action,limit,NULL,&r);
    sb_put(out,",\"result\":"); sb_putn(out,r.p,r.len); sb_put(out,"}");
    sb_free(&r);
}

/* ============================================================
 * v1.19.0 (L1.0): Agent OS 用户态最小内核原语
 * ------------------------------------------------------------
 * 范围（additive only，不改既有方法/字段语义）：
 *   - Capability 策略：按来源（client/token 指纹/session）与工具分级
 *     readonly(0) / readwrite(1) / dangerous(2)，显式 deny_all / deny_tool；
 *     默认 cap_enabled=0（兼容现状，只审计 would_deny），可运行时开关。
 *   - 审计哈希链：/data/lemonbrain/logs/l1_audit.jsonl（LEMON_L1_AUDIT 覆盖），
 *     每条含 seq / prev_hash / entry_hash（SHA-256(prev_hash + "\n" + body)）。
 *   - 逻辑 namespace：软件层工具视图过滤 + 分级上限 + 调用/分钟配额
 *     （不依赖 Linux user/pid namespace；由请求头 X-Lemon-Namespace 选择）。
 *   - 观测面：GET /capabilities /namespaces /audit/verify /l1，
 *     MCP kernel/capability / kernel/namespace / kernel/audit / kernel/l1。
 *   - 红线：不改 lemonbpf loader/map，不杀进程，不依赖外部库。
 * ============================================================ */
#include <stdint.h>
#include <sys/file.h>

#define LK_L1_MAGIC          0x4c4b4c3131393031L
#define LK_L1_MAX_RULES      128
#define LK_L1_MAX_TOOLOV     128
#define LK_L1_MAX_NS         32
#define LK_CAP_RO            0
#define LK_CAP_RW            1
#define LK_CAP_DANGER        2

/* ---------- 自包含 SHA-256 ---------- */
typedef struct { uint32_t h[8]; uint64_t len; unsigned char buf[64]; size_t n; } L1Sha;
static uint32_t l1_ror(uint32_t x, int n){ return (x>>n)|(x<<(32-n)); }
static void l1_sha_init(L1Sha *c){
    c->h[0]=0x6a09e667U; c->h[1]=0xbb67ae85U; c->h[2]=0x3c6ef372U; c->h[3]=0xa54ff53aU;
    c->h[4]=0x510e527fU; c->h[5]=0x9b05688cU; c->h[6]=0x1f83d9abU; c->h[7]=0x5be0cd19U;
    c->len=0; c->n=0;
}
static void l1_sha_block(L1Sha *c, const unsigned char *p){
    static const uint32_t K[64]={
        0x428a2f98U,0x71374491U,0xb5c0fbcfU,0xe9b5dba5U,0x3956c25bU,0x59f111f1U,0x923f82a4U,0xab1c5ed5U,
        0xd807aa98U,0x12835b01U,0x243185beU,0x550c7dc3U,0x72be5d74U,0x80deb1feU,0x9bdc06a7U,0xc19bf174U,
        0xe49b69c1U,0xefbe4786U,0x0fc19dc6U,0x240ca1ccU,0x2de92c6fU,0x4a7484aaU,0x5cb0a9dcU,0x76f988daU,
        0x983e5152U,0xa831c66dU,0xb00327c8U,0xbf597fc7U,0xc6e00bf3U,0xd5a79147U,0x06ca6351U,0x14292967U,
        0x27b70a85U,0x2e1b2138U,0x4d2c6dfcU,0x53380d13U,0x650a7354U,0x766a0abbU,0x81c2c92eU,0x92722c85U,
        0xa2bfe8a1U,0xa81a664bU,0xc24b8b70U,0xc76c51a3U,0xd192e819U,0xd6990624U,0xf40e3585U,0x106aa070U,
        0x19a4c116U,0x1e376c08U,0x2748774cU,0x34b0bcb5U,0x391c0cb3U,0x4ed8aa4aU,0x5b9cca4fU,0x682e6ff3U,
        0x748f82eeU,0x78a5636fU,0x84c87814U,0x8cc70208U,0x90befffaU,0xa4506cebU,0xbef9a3f7U,0xc67178f2U};
    uint32_t w[64], a,b,cc,d,e,f,g,h,t1,t2;
    for(int i=0;i<16;i++) w[i]=((uint32_t)p[i*4]<<24)|((uint32_t)p[i*4+1]<<16)|((uint32_t)p[i*4+2]<<8)|(uint32_t)p[i*4+3];
    for(int i=16;i<64;i++){
        uint32_t s0=l1_ror(w[i-15],7)^l1_ror(w[i-15],18)^(w[i-15]>>3);
        uint32_t s1=l1_ror(w[i-2],17)^l1_ror(w[i-2],19)^(w[i-2]>>10);
        w[i]=w[i-16]+s0+w[i-7]+s1;
    }
    a=c->h[0]; b=c->h[1]; cc=c->h[2]; d=c->h[3]; e=c->h[4]; f=c->h[5]; g=c->h[6]; h=c->h[7];
    for(int i=0;i<64;i++){
        uint32_t S1=l1_ror(e,6)^l1_ror(e,11)^l1_ror(e,25);
        uint32_t ch=(e&f)^((~e)&g);
        t1=h+S1+ch+K[i]+w[i];
        uint32_t S0=l1_ror(a,2)^l1_ror(a,13)^l1_ror(a,22);
        uint32_t maj=(a&b)^(a&cc)^(b&cc);
        t2=S0+maj;
        h=g; g=f; f=e; e=d+t1; d=cc; cc=b; b=a; a=t1+t2;
    }
    c->h[0]+=a; c->h[1]+=b; c->h[2]+=cc; c->h[3]+=d; c->h[4]+=e; c->h[5]+=f; c->h[6]+=g; c->h[7]+=h;
}
static void l1_sha_update(L1Sha *c, const void *data, size_t n){
    const unsigned char *p=(const unsigned char*)data;
    c->len += n;
    while(n){
        size_t take=64-c->n; if(take>n) take=n;
        memcpy(c->buf+c->n,p,take); c->n+=take; p+=take; n-=take;
        if(c->n==64){ l1_sha_block(c,c->buf); c->n=0; }
    }
}
static void l1_sha_final(L1Sha *c, unsigned char out[32]){
    uint64_t bits=c->len*8;
    unsigned char pad[72]; memset(pad,0,sizeof pad); pad[0]=0x80;
    size_t padlen = (c->n < 56) ? (56 - c->n) : (120 - c->n);
    l1_sha_update(c,pad,padlen);
    unsigned char lb[8];
    for(int i=0;i<8;i++) lb[i]=(unsigned char)(bits>>(56-8*i));
    l1_sha_update(c,lb,8);
    for(int i=0;i<8;i++){ out[i*4]=(unsigned char)(c->h[i]>>24); out[i*4+1]=(unsigned char)(c->h[i]>>16); out[i*4+2]=(unsigned char)(c->h[i]>>8); out[i*4+3]=(unsigned char)c->h[i]; }
}
static void l1_hex(const unsigned char *b, size_t n, char *out){
    static const char hx[]="0123456789abcdef";
    for(size_t i=0;i<n;i++){ out[i*2]=hx[b[i]>>4]; out[i*2+1]=hx[b[i]&15]; }
    out[n*2]=0;
}
static void l1_sha256_hex(const void *data, size_t len, char out[65]){
    L1Sha c; unsigned char d[32]; l1_sha_init(&c); l1_sha_update(&c,data,len); l1_sha_final(&c,d); l1_hex(d,32,out);
}
static void l1_sha256_parts(const char *a, const char *b, char out[65]){
    L1Sha c; unsigned char d[32]; l1_sha_init(&c); l1_sha_update(&c,a,strlen(a)); l1_sha_update(&c,"\n",1); l1_sha_update(&c,b,strlen(b)); l1_sha_final(&c,d); l1_hex(d,32,out);
}

/* ---------- 策略/命名空间共享状态 ---------- */
typedef struct {
    int used;
    int effect;              /* 0=allow(max_class), 1=deny_tool, 2=deny_all */
    char src_kind[16];       /* any / client / token / session */
    char src_val[64];
    char tool[128];          /* 空或 "*" = 所有；支持尾部 * 前缀匹配 */
    int max_class;
    char tool_group[16];     /* v1.20: 空=不限；readonly/readwrite/dangerous=按工具分级过滤 */
    int tool_group_class;    /* -2 不限，0/1/2 对应 RO/RW/DANGER */
    long created_ms;
    char note[64];
} L1CapRule;
typedef struct { int used; char tool[128]; int class_id; } L1ToolOverride;
typedef struct {
    int used;
    char name[48];
    int max_class;
    char allow[512];         /* 逗号分隔模式；空=不限制；支持 * 通配 */
    char deny[512];
    long quota_calls;        /* 生命周期总调用上限，0=不限 */
    long quota_per_min;      /* 每分钟上限，0=不限 */
    long created_ms;
    volatile long window_start_ms;
    volatile long window_calls;
    volatile long total_calls;
    volatile long denied_calls;
    long quota_concurrency;  /* v1.21: 生命周期并发上限，0=不限 */
} L1Namespace;
#define LK_L1_MAX_QUOTA 64
#define LK_L1_MAX_ACTIVE 128
typedef struct {
    int used;
    char kind[16];           /* client / session / namespace */
    char subject[64];        /* 精确值或含 * 通配 */
    long per_min;            /* 每分钟速率上限，0=不限 */
    long budget_calls;       /* 生命周期调用预算，0=不限 */
    long max_concurrency;    /* 并发上限，0=不限 */
    long created_ms;
    volatile long window_start_ms;
    volatile long window_calls;
    volatile long total_calls;
    volatile long denied_calls;
} L1QuotaRule;
typedef struct {
    int used;
    int pid;
    unsigned long long start_ticks;
    int owner_kind;          /* 1=quota rule, 2=namespace */
    int owner_idx;
    long acquire_ms;
} L1ActiveSlot;
typedef struct {
    volatile long magic;
    volatile long cap_enabled;
    volatile long cap_default_class;
    volatile long cap_rules_n;
    volatile long cap_toolov_n;
    volatile long cap_checks, cap_allowed, cap_denied, cap_would_deny;
    volatile long audit_ok, audit_errors, audit_records;
    volatile long ns_count, ns_created, ns_deleted, ns_quota_denied, ns_tool_denied;
    volatile long audit_degraded, audit_file_records, audit_verifies, audit_verify_fail;
    volatile long auth_denied;
    volatile long auth_role_denied;
    volatile long auth_revoked_denied;
    volatile long auth_expired_denied;
    volatile long auth_client_tool_denied;
    volatile long anon_calls, anon_denied;
    volatile long sensitive_path_denied;
    volatile long quota_rules_n;
    volatile long quota_checks, quota_allowed, quota_denied;
    volatile long quota_rate_denied, quota_budget_denied, quota_concurrency_denied;
    volatile long l2exec_enabled, l2exec_rules_n, l2exec_observe, l2exec_applied;
    volatile long l2exec_denied, l2exec_throttled, l2exec_revoked, l2exec_quarantined, l2exec_unquarantined, l2exec_throttle_denied;
    volatile long l2exec_hits;
    volatile long l2exec_whitelist_denied;
    L1L2RuleConf l2rule[LK_L1_MAX_L2RULES];
    char l2quar[LK_L1_MAX_L2SESS][96];
    int l2quar_n;
    char l2thr_sess[LK_L1_MAX_L2SESS][96];
    long long l2thr_until[LK_L1_MAX_L2SESS];
    int l2thr_n;
    volatile int ns_lock;
    char audit_path[256];
    L1CapRule rules[LK_L1_MAX_RULES];
    L1ToolOverride toolov[LK_L1_MAX_TOOLOV];
    L1Namespace ns[LK_L1_MAX_NS];
    L1QuotaRule quota[LK_L1_MAX_QUOTA];
    L1ActiveSlot active[LK_L1_MAX_ACTIVE];
} L1State;
static L1State *L1S = NULL;

/* 请求级来源（fork-per-connection 天然隔离；handle_conn 解析头后设置） */
static char g_l1_client[96] = "local";
static char g_l1_token_fp[32] = "";
static char g_l1_session[96] = "";
static char g_l1_ns_req[64] = "";
/* v1.20.0: 管理面 Bearer 鉴权 / 已认证来源映射 / namespace 主体绑定 */
static char g_l1_auth_raw[256] = "";
static char g_l1_admin_token[160] = "";
static int  g_l1_admin_auth = 0;
static char g_l1_token_names[8][64];
static char g_l1_token_vals[8][96];
static int  g_l1_token_n = 0;
/* v1.33.0: env client token lifecycle metadata (revoke/TTL apply uniformly) */
static long long g_l1_tok_created_ms[8];
static long long g_l1_tok_expires_ms[8];
static long long g_l1_tok_ttl_ms[8];
static int  g_l1_source_auth = 0;
static char g_l1_ns_bind_names[8][64];
static char g_l1_ns_bind_vals[8][96];
static int  g_l1_ns_bind_n = 0;
static char g_l1_default_ns[64] = "";
static char g_l1_verified_client[96] = "";
static int  g_l1_verified = 0;
/* v1.21.0 服务化：角色令牌（admin=2/readonly=1/client=0）、文件化凭据、每次请求重读实现轮换 */
typedef struct { char name[64]; char val[160]; int role; long long created_ms; long long expires_ms; long long ttl_ms; } L1Cred;
static L1Cred g_l1_creds[32];
static int  g_l1_cred_n = 0;
static int  g_l1_role = -1;   /* v1.32: fail-closed default (anonymous) */
static int  g_l1_auth_required = 0;
static int  g_l1_allow_anon_ro = 0;   /* v1.32: explicit admin opt-in for harmless anonymous discovery only */
static char g_l1_admin_file_state[16] = "missing";
static int  g_l1_admin_from_env = 0;
static int  g_l1_admin_override_active = 0;
static char g_l1_client_file_state[16] = "missing";
static int  g_l1_token_file_reloads = 0;
static long long g_l1_admin_created_ms = 0, g_l1_admin_expires_ms = 0, g_l1_admin_ttl_ms = 0;
static void l1_audit_append(const char *kind, const char *tool, const char *class_s, const char *decision, const char *reason, const char *detail);
static void l1_load_cred_meta(void);
static int l1_cred_meta_set(const char *name, long long created_ms, long long expires_ms, long long ttl_ms);
static int l1_client_tool_allowed(const char *name);
static int l1_client_ro_count(void);

static int l1_token_eq(const char *a, const char *b){
    if(!a || !b) return 0;
    size_t la=strlen(a), lb=strlen(b), n=la>lb?la:lb;
    unsigned char d=(unsigned char)(la^lb);
    for(size_t i=0;i<n;i++){ unsigned char ca=i<la?(unsigned char)a[i]:0, cb=i<lb?(unsigned char)b[i]:0; d=(unsigned char)(d|(ca^cb)); }
    return d==0;
}
static const char *l1_bearer_value(const char *auth){
    if(!auth) return "";
    const char *p=auth;
    if(!strncasecmp(p,"Bearer ",7)) p+=7;
    while(*p==' '||*p=='\t') p++;
    return p;
}
static int l1_admin_auth_enabled(void){ return g_l1_admin_auth; }
/* 返回认证角色：2=admin, 1=readonly, 0=client token, -1=无效/匿名 */
static int l1_token_revoked(const char *val){
    if(!val || !*val) return 0;
    char p[320]; lc_state_path(p,sizeof p,"token_revoked.txt");
    FILE *f=fopen(p,"r"); if(!f) return 0;
    char h[65]; l1_sha256_hex(val,strlen(val),h); char line[160]; int rev=0;
    while(fgets(line,sizeof line,f)){
        if(!strncmp(line,h,64) && (line[64]=='\n'||line[64]=='\r'||line[64]==0)){ rev=1; break; }
    }
    fclose(f); return rev;
}
static int l1_token_revoke_append(const char *val){
    if(!val || !*val) return -1;
    char h[65]; l1_sha256_hex(val,strlen(val),h);
    char p[320]; lc_state_path(p,sizeof p,"token_revoked.txt");
    int fd=open(p,O_WRONLY|O_CREAT|O_APPEND,0600);
    if(fd<0) return -1;
    flock(fd,LOCK_EX);
    int rc=0;
    if(l1_token_revoked(val)) rc=0;
    else { char line[96]; int n=snprintf(line,sizeof line,"%s\n",h); if(n<=0 || write(fd,line,(size_t)n)!=n) rc=-1; else if(fsync(fd)<0) rc=-1; }
    fchmod(fd,0600); flock(fd,LOCK_UN); close(fd); chmod(p,0600);
    return rc;
}
/* 返回认证角色：2=admin, 1=readonly, 0=client token, -1=无效/匿名 */
static int l1_auth_role_of(const char *auth){
    const char *p=l1_bearer_value(auth);
    if(!p || !*p) return -1;
    if(g_l1_admin_auth && g_l1_admin_token[0] && l1_token_eq(p,g_l1_admin_token)){
        if(l1_token_revoked(p)){ if(L1S) __sync_fetch_and_add(&L1S->auth_revoked_denied,1); l1_audit_append("auth","bearer","","denied","token_revoked","admin credential revoked"); return -1; }
        if(g_l1_admin_expires_ms>0 && (long long)now_ms()>g_l1_admin_expires_ms){
            if(L1S) __sync_fetch_and_add(&L1S->auth_expired_denied,1);
            l1_audit_append("auth","bearer","","denied","token_expired","admin credential expired (ttl)");
            return -1;
        }
        return 2;
    }
    for(int i=0;i<g_l1_token_n;i++) if(l1_token_eq(p,g_l1_token_vals[i])){
        if(l1_token_revoked(p)){ if(L1S) __sync_fetch_and_add(&L1S->auth_revoked_denied,1); l1_audit_append("auth","bearer","","denied","token_revoked","client env credential revoked"); return -1; }
        if(g_l1_tok_expires_ms[i]>0 && (long long)now_ms()>g_l1_tok_expires_ms[i]){
            if(L1S) __sync_fetch_and_add(&L1S->auth_expired_denied,1);
            char det[128]; snprintf(det,sizeof det,"name=%s expires_ms=%lld",g_l1_token_names[i],g_l1_tok_expires_ms[i]);
            l1_audit_append("auth","bearer","","denied","token_expired",det);
            return -1;
        }
        return 0;
    }
    for(int i=0;i<g_l1_cred_n;i++) if(l1_token_eq(p,g_l1_creds[i].val)){
        if(l1_token_revoked(g_l1_creds[i].val)){ if(L1S) __sync_fetch_and_add(&L1S->auth_revoked_denied,1); l1_audit_append("auth","bearer","","denied","token_revoked","credential revoked"); return -1; }
        if(g_l1_creds[i].expires_ms>0 && (long long)now_ms()>g_l1_creds[i].expires_ms){
            if(L1S) __sync_fetch_and_add(&L1S->auth_expired_denied,1);
            char det[128]; snprintf(det,sizeof det,"name=%s expires_ms=%lld",g_l1_creds[i].name,g_l1_creds[i].expires_ms);
            l1_audit_append("auth","bearer","","denied","token_expired",det);
            return -1;
        }
        return g_l1_creds[i].role;
    }
    if(L1S) __sync_fetch_and_add(&L1S->auth_revoked_denied,1);
    return -1;
}
static int l1_bearer_ok(const char *auth){
    if(!g_l1_admin_auth) return 1;
    return l1_auth_role_of(auth) >= 1;   /* 管理只读角色可访问 GET 观测面 */
}
static int l1_auth_any_ok(const char *auth){
    if(!g_l1_auth_required) return 1;
    return l1_auth_role_of(auth) >= 0;
}
static int l1_role_valid_admin(const char *auth){ return l1_auth_role_of(auth) == 2; }
static void l1_split_assign(const char *envname, char names[8][64], char vals[8][96], int *np, int is_binding){
    if(!envname || !*envname) return;
    char *tmp=strdup(envname); if(!tmp) return;
    char *save=NULL;
    for(char *e=strtok_r(tmp,",;&",&save); e && *np<8; e=strtok_r(NULL,",;&",&save)){
        while(*e==' '||*e=='\t') e++;
        char *eq=strchr(e,'='); if(!eq) continue;
        *eq=0; char *nm=e, *vl=eq+1;
        while(*nm==' '||*nm=='\t') nm++;
        char *ne=nm+strlen(nm); while(ne>nm && (ne[-1]==' '||ne[-1]=='\t')) *--ne=0;
        while(*vl==' '||*vl=='\t') vl++;
        char *ve=vl+strlen(vl); while(ve>vl && (ve[-1]==' '||ve[-1]=='\t'||ve[-1]=='\r'||ve[-1]=='\n')) *--ve=0;
        if(!nm[0] || !vl[0]) continue;
        if(is_binding){ /* 支持 name=ns 或 name:ns（name 先按 = 已切分） */
            char *colon=strchr(vl,':');
            if(colon){ /* 若写成 name=ns:extra 只取前段 */
                *colon=0;
            }
        }
        snprintf(names[*np],64,"%s",nm);
        snprintf(vals[*np],96,"%s",vl);
        (*np)++;
    }
    free(tmp);
}
static void l1_cred_add(const char *name, const char *val, int role){
    if(!name || !*name || !val || !*val || g_l1_cred_n >= 32) return;
    for(int i=0;i<g_l1_cred_n;i++) if(!strcmp(g_l1_creds[i].name,name)) return;
    snprintf(g_l1_creds[g_l1_cred_n].name,64,"%s",name);
    snprintf(g_l1_creds[g_l1_cred_n].val,160,"%s",val);
    g_l1_creds[g_l1_cred_n].role=role;
    g_l1_creds[g_l1_cred_n].created_ms=0; g_l1_creds[g_l1_cred_n].expires_ms=0; g_l1_creds[g_l1_cred_n].ttl_ms=0;
    g_l1_cred_n++;
}
static void l1_trim_line(char *b){
    size_t n=strlen(b);
    while(n>0 && (b[n-1]=='\n'||b[n-1]=='\r'||b[n-1]==' '||b[n-1]=='\t')) b[--n]=0;
    size_t i=0; while(b[i]==' '||b[i]=='\t') i++;
    if(i) memmove(b,b+i,n-i+1);
}
/* 读取 0600 token 文件；不合格（非普通文件/权限非 0600）整文件不加载，状态记入 state。
 * 行格式: name=value   或  role:name=value（role=admin|readonly|ro|client） */
static int l1_read_cred_file(const char *path, int default_role, char *state, size_t sn, int admin_raw){
    snprintf(state,sn,"missing");
    if(!path || !*path) return 0;
    struct stat st;
    if(lstat(path,&st)<0) return 0;
    if(!S_ISREG(st.st_mode) || (st.st_mode & 0777)!=0600){ snprintf(state,sn,"insecure_mode"); __sync_fetch_and_add(&L1S->auth_denied,1); return 0; }
    int fd=open(path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);
    if(fd<0){ snprintf(state,sn,"unreadable"); return 0; }
    if(fstat(fd,&st)<0 || !S_ISREG(st.st_mode) || (st.st_mode & 0777)!=0600){ close(fd); snprintf(state,sn,"insecure_mode"); return 0; }
    char buf[8192]; ssize_t n=read(fd,buf,sizeof buf-1); close(fd);
    if(n<0) n=0; buf[n]=0; snprintf(state,sn,"0600");
    int added=0, line_no=0;
    char *save=NULL;
    for(char *ln=strtok_r(buf,"\n",&save); ln; ln=strtok_r(NULL,"\n",&save)){
        line_no++;
        l1_trim_line(ln);
        if(!ln[0] || ln[0]=='#') continue;
        char *eq=strchr(ln,'=');
        if(!eq){
            /* 裸 token：仅 admin 文件首行兼容旧格式 */
            if(admin_raw && line_no==1 && !strchr(ln,':') && !g_l1_admin_token[0]){ snprintf(g_l1_admin_token,sizeof g_l1_admin_token,"%s",ln); g_l1_admin_auth=1; added++; }
            continue;
        }
        *eq=0;
        int role=default_role; char *name=ln;
        char *colon=strchr(ln,':');
        if(colon){
            *colon=0;
            if(!strcmp(ln,"admin")) role=2;
            else if(!strcmp(ln,"readonly")||!strcmp(ln,"ro")) role=1;
            else if(!strcmp(ln,"client")) role=0;
            else { *colon=':'; continue; }
            name=colon+1;
        }
        l1_trim_line(name);
        char *val=eq+1; while(*val==' '||*val=='\t') val++;
        long long inl_c=0, inl_e=0, inl_t=0;
        char *suf=strchr(val,'|');
        if(suf){ *suf=0; char *m=suf+1;
            while(*m){ char *nx=strchr(m,'|'); if(nx) *nx=0;
                if(!strncmp(m,"c=",2)) inl_c=atoll(m+2);
                else if(!strncmp(m,"e=",2)) inl_e=atoll(m+2);
                else if(!strncmp(m,"ttl=",4)) inl_t=atoll(m+4);
                if(!nx) break; m=nx+1; }
        }
        if(*name && *val){
            if(role==2 && !g_l1_admin_token[0]){ snprintf(g_l1_admin_token,sizeof g_l1_admin_token,"%s",val); g_l1_admin_auth=1; g_l1_admin_created_ms=inl_c; g_l1_admin_expires_ms=inl_e; g_l1_admin_ttl_ms=inl_t; added++; }
            else { int oldn=g_l1_cred_n; l1_cred_add(name,val,role); if(g_l1_cred_n>oldn){ g_l1_creds[oldn].created_ms=inl_c; g_l1_creds[oldn].expires_ms=inl_e; g_l1_creds[oldn].ttl_ms=inl_t; } added++; if(role>=1) g_l1_auth_required=1; }
        }
    }
    return added;
}
static void l1_auth_policy_env(void){
    g_l1_ns_bind_n=0;
    const char *nb=getenv("LEMON_L1_NS_BINDINGS");
    if(nb && *nb) l1_split_assign(nb,g_l1_ns_bind_names,g_l1_ns_bind_vals,&g_l1_ns_bind_n,1);
    const char *dn=getenv("LEMON_L1_DEFAULT_NS"); if(dn && *dn) snprintf(g_l1_default_ns,sizeof g_l1_default_ns,"%s",dn);
}
/* v1.24: token 生命周期元数据（0600 文件 token_ttl.conf: name<TAB>created_ms<TAB>expires_ms<TAB>ttl_ms） */
static void l1_load_cred_meta(void){
    char p[320]; lc_state_path(p,sizeof p,"token_ttl.conf");
    FILE *f=fopen(p,"r"); if(!f) return;
    char line[256];
    while(fgets(line,sizeof line,f)){
        char *t1=strchr(line,'\t'); if(!t1) continue; *t1=0;
        long long c=0,e=0,t=0; sscanf(t1+1,"%lld\t%lld\t%lld",&c,&e,&t);
        if(!strcmp(line,"admin")){ g_l1_admin_created_ms=c; g_l1_admin_expires_ms=e; g_l1_admin_ttl_ms=t; continue; }
        for(int i=0;i<g_l1_cred_n;i++) if(!strcmp(g_l1_creds[i].name,line)){ g_l1_creds[i].created_ms=c; g_l1_creds[i].expires_ms=e; g_l1_creds[i].ttl_ms=t; }
        for(int i=0;i<g_l1_token_n;i++) if(!strcmp(g_l1_token_names[i],line)){ g_l1_tok_created_ms[i]=c; g_l1_tok_expires_ms[i]=e; g_l1_tok_ttl_ms[i]=t; }
    }
    fclose(f);
}
static int l1_cred_meta_set(const char *name, long long created_ms, long long expires_ms, long long ttl_ms){
    if(!name || !*name) return -1;
    char p[320], buf[8192]; size_t bo=0; lc_state_path(p,sizeof p,"token_ttl.conf");
    FILE *fi=fopen(p,"r");
    if(fi){ char line[256]; while(fgets(line,sizeof line,fi)){
        char cp[256]; snprintf(cp,sizeof cp,"%s",line); char *t1=strchr(cp,'\t'); if(t1) *t1=0;
        if(!strcmp(cp,name)) continue;
        size_t ll=strlen(line); if(bo+ll>=sizeof buf-1){ fclose(fi); return -1; }
        memcpy(buf+bo,line,ll); bo+=ll;
    } fclose(fi); }
    char nl[220]; int n=snprintf(nl,sizeof nl,"%s\t%lld\t%lld\t%lld\n",name,created_ms,expires_ms,ttl_ms);
    if(n<=0 || bo+(size_t)n>=sizeof buf) return -1;
    memcpy(buf+bo,nl,(size_t)n); bo+=(size_t)n;
    if(lc_safe_save(p,buf,bo)!=0) return -1;
    if(!strcmp(name,"admin")){ g_l1_admin_created_ms=created_ms; g_l1_admin_expires_ms=expires_ms; g_l1_admin_ttl_ms=ttl_ms; }
    for(int i=0;i<g_l1_cred_n;i++) if(!strcmp(g_l1_creds[i].name,name)){ g_l1_creds[i].created_ms=created_ms; g_l1_creds[i].expires_ms=expires_ms; g_l1_creds[i].ttl_ms=ttl_ms; }
    for(int i=0;i<g_l1_token_n;i++) if(!strcmp(g_l1_token_names[i],name)){ g_l1_tok_created_ms[i]=created_ms; g_l1_tok_expires_ms[i]=expires_ms; g_l1_tok_ttl_ms[i]=ttl_ms; }
    return 0;
}
/* v1.34.0: env admin/client hot-rotation override (0600 token_override.conf).
 * Precedence: override > env (same name/key), so rotated value immediately replaces the old env token
 * without process restart; override persists across restart while env var still exists. */
static void l1_rotate_override_load(void){
    char p[320]; lc_state_path(p,sizeof p,"token_override.conf");
    struct stat st;
    if(lstat(p,&st)<0) return;
    if(!S_ISREG(st.st_mode) || (st.st_mode & 0777)!=0600) return;
    int fd=open(p,O_RDONLY|O_CLOEXEC|O_NOFOLLOW); if(fd<0) return;
    char buf[8192]; ssize_t n=read(fd,buf,sizeof buf-1); close(fd);
    if(n<=0) return; buf[n]=0;
    char *save=NULL;
    for(char *ln=strtok_r(buf,"\n",&save); ln; ln=strtok_r(NULL,"\n",&save)){
        l1_trim_line(ln); if(!*ln || *ln=='#') continue;
        char *eq=strchr(ln,'='); if(!eq) continue; *eq=0;
        char *k=ln, *v=eq+1; l1_trim_line(k); while(*v==' '||*v=='\t') v++;
        char *ve=v+strlen(v); while(ve>v && (ve[-1]=='\r'||ve[-1]==' '||ve[-1]=='\t')) *--ve=0;
        if(!*k || !*v) continue;
        if(!strcmp(k,"admin")){
            if(g_l1_admin_from_env){
                snprintf(g_l1_admin_token,sizeof g_l1_admin_token,"%s",v);
                g_l1_admin_auth=1; g_l1_admin_override_active=1;
            }
        } else {
            for(int i=0;i<g_l1_token_n;i++) if(!strcmp(g_l1_token_names[i],k)){ snprintf(g_l1_token_vals[i],96,"%s",v); break; }
        }
    }
}
static int l1_rotate_override_set(const char *key, const char *val){
    if(!key || !*key || !val || !*val) return -1;
    for(const char *q=key; *q; q++){
        char c=*q;
        if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='-'||c=='.')) return -1;
    }
    for(const char *q=val; *q; q++) if(*q=='\n'||*q=='\r') return -1;
    char p[320], buf[8192]; size_t bo=0; lc_state_path(p,sizeof p,"token_override.conf");
    FILE *fi=fopen(p,"r");
    if(fi){
        char line[512];
        while(fgets(line,sizeof line,fi)){
            char cp[512]; snprintf(cp,sizeof cp,"%s",line); char *eq=strchr(cp,'='); if(eq) *eq=0; l1_trim_line(cp);
            if(!strcmp(cp,key)) continue;
            size_t ll=strlen(line); if(bo+ll>=sizeof buf-1){ fclose(fi); return -1; }
            memcpy(buf+bo,line,ll); bo+=ll;
        }
        fclose(fi);
    }
    char nl[256]; int n=snprintf(nl,sizeof nl,"%s=%s\n",key,val);
    if(n<=0 || bo+(size_t)n>=sizeof buf) return -1;
    memcpy(buf+bo,nl,(size_t)n); bo+=(size_t)n;
    return lc_safe_save(p,buf,bo);
}
static int l1_gen_token(char *out, size_t on){
    if(!out || on<65) return -1;
    unsigned char rnd[32]; int uf=open("/dev/urandom",O_RDONLY);
    if(uf<0) return -1;
    ssize_t got=read(uf,rnd,32); close(uf);
    if(got!=32) return -1;
    l1_hex(rnd,32,out); out[64]=0;
    return 0;
}
/* 全量装载凭据：admin env/file + client env/file + 角色令牌；file 每次请求都重读，实现 token 轮换 */
static void l1_load_credentials(void){
    g_l1_admin_auth=0; g_l1_admin_token[0]=0; g_l1_token_n=0; g_l1_cred_n=0;
    g_l1_admin_from_env=0; g_l1_admin_override_active=0;
    for(int i=0;i<8;i++){ g_l1_tok_created_ms[i]=0; g_l1_tok_expires_ms[i]=0; g_l1_tok_ttl_ms[i]=0; }
    g_l1_default_ns[0]=0; g_l1_verified=0; g_l1_verified_client[0]=0; g_l1_role=-1;
    { const char *aa=getenv("LEMON_ALLOW_ANON_RO"); g_l1_allow_anon_ro=(aa && (!strcmp(aa,"1")||!strcasecmp(aa,"true")||!strcasecmp(aa,"on")))?1:0; }
    snprintf(g_l1_admin_file_state,sizeof g_l1_admin_file_state,"missing");
    snprintf(g_l1_client_file_state,sizeof g_l1_client_file_state,"missing");
    const char *at=getenv("LEMON_L1_ADMIN_TOKEN");
    if(at && *at){ snprintf(g_l1_admin_token,sizeof g_l1_admin_token,"%s",at); g_l1_admin_auth=1; snprintf(g_l1_admin_file_state,sizeof g_l1_admin_file_state,"env"); g_l1_admin_from_env=1; }
    else {
        const char *af=getenv("LEMON_L1_ADMIN_FILE");
        if(!af || !*af) af="/data/adb/lemon_core/.l1_admin_token";
        l1_read_cred_file(af,2,g_l1_admin_file_state,sizeof g_l1_admin_file_state,1);
    }
    const char *ct=getenv("LEMON_L1_CLIENT_TOKENS");
    if(ct && *ct) l1_split_assign(ct,g_l1_token_names,g_l1_token_vals,&g_l1_token_n,0);
    l1_rotate_override_load();   /* v1.34: hot-rotated env override replaces old env values */
    const char *cf=getenv("LEMON_L1_CLIENT_TOKENS_FILE");
    if(!cf || !*cf) cf="/data/adb/lemon_core/.l1_client_tokens";
    l1_read_cred_file(cf,0,g_l1_client_file_state,sizeof g_l1_client_file_state,0);
    /* creds 中 role>=1 即管理角色令牌：存在则启用管理面鉴权 */
    for(int i=0;i<g_l1_cred_n;i++) if(g_l1_creds[i].role>=1){ g_l1_admin_auth=1; break; }
    l1_auth_policy_env();
    const char *sa=getenv("LEMON_L1_SOURCE_AUTH");
    g_l1_auth_required = (g_l1_admin_auth || g_l1_token_n>0 || g_l1_cred_n>0 || (sa && (!strcmp(sa,"1")||!strcasecmp(sa,"true")))) ? 1 : 0;
    g_l1_source_auth = g_l1_auth_required;
    l1_load_cred_meta();
    __sync_fetch_and_add(&g_l1_token_file_reloads,1);
}
static void l1_init_auth_config(void){
    g_l1_auth_raw[0]=0; l1_load_credentials();
}
static int l1_pattern_match(const char *pat, const char *s);
static int l1_src_val_match(const char *pat, const char *val);
/* v1.22 L2: 用 ATCB 归属标签匹配 L1 capability 规则，输出只读 cap 决策标签 */
static int w_l2_tag_match(const L1CapRule *r, const WProc *p){
    if(!r || !p) return 0;
    if(!r->src_kind[0] || !strcasecmp(r->src_kind,"any") || !strcasecmp(r->src_kind,"default")) return 1;
    if(!strcasecmp(r->src_kind,"client")) return p->client_tag[0] && l1_src_val_match(r->src_val,p->client_tag);
    if(!strcasecmp(r->src_kind,"token")) return p->token_fp[0] && l1_src_val_match(r->src_val,p->token_fp);
    if(!strcasecmp(r->src_kind,"session")) return p->session_tag[0] && l1_src_val_match(r->src_val,p->session_tag);
    return 0;
}
static void w_l2_cap_eval_hook(const WProc *p, const char *kind, char *out, size_t on){
    if(!out || !on) return;
    snprintf(out,on,"cap_unavailable");
    if(!L1S || !p) return;
    const char *tool=kind?kind:"event";
    int deny=0; snprintf(out,on,"cap_default");
    for(int i=0;i<L1S->cap_rules_n && i<LK_L1_MAX_RULES;i++){
        L1CapRule *r=&L1S->rules[i];
        if(!r->used || !w_l2_tag_match(r,p)) continue;
        if(r->tool[0] && strcmp(r->tool,"*") && !l1_pattern_match(r->tool,tool)) continue;
        if(r->effect==1) { snprintf(out,on,"cap_deny_tool"); deny=1; break; }
        if(r->effect==2) { snprintf(out,on,"cap_deny_all"); deny=1; break; }
        if(r->effect==0) { if(r->max_class>=LK_CAP_DANGER) snprintf(out,on,"cap_allow_danger"); else if(r->max_class>=LK_CAP_RW) snprintf(out,on,"cap_allow_rw"); else snprintf(out,on,"cap_allow_ro"); }
    }
    if(!deny && !strncmp(out,"cap_default",11)) snprintf(out,on,"cap_default_%s", L1S->cap_default_class>=2?"danger":(L1S->cap_default_class>=1?"rw":"ro"));
}

static void l1_mkdir_parents(const char *path){
    if(!path || !*path) return;
    char tmp[256]; snprintf(tmp,sizeof tmp,"%s",path);
    char *sl=strrchr(tmp,'/'); if(!sl || sl==tmp) return;
    *sl=0;
    for(char *p=tmp+1; *p; p++){ if(*p=='/'){ *p=0; mkdir(tmp,0700); *p='/'; } }
    mkdir(tmp,0700);
}

static void l1_clean_ident(char *dst, size_t dn, const char *src){
    size_t o=0;
    if(!dn) return;
    if(!src) src="";
    for(; *src && o+1<dn; src++){
        unsigned char c=(unsigned char)*src;
        if(c=='\r'||c=='\n'||c=='\t') continue;
        if(c<0x20||c==0x7f) continue;
        dst[o++]=(char)c;
    }
    while(o>0 && dst[o-1]==' ') o--;
    dst[o]=0;
}
static void l1_set_request_sources(const char *client, const char *session, const char *ns, const char *auth){
    l1_load_credentials();   /* v1.21: 令牌文件轮换即时生效（每连接重读） */
    snprintf(g_l1_client,sizeof g_l1_client,"%s","local");
    g_l1_token_fp[0]=0; g_l1_session[0]=0; g_l1_ns_req[0]=0;
    g_l1_auth_raw[0]=0; g_l1_verified=0; g_l1_verified_client[0]=0; g_l1_role=-1;
    if(auth && *auth){ snprintf(g_l1_auth_raw,sizeof g_l1_auth_raw,"%s",auth); }
    if(client && *client) l1_clean_ident(g_l1_client,sizeof g_l1_client,client);
    if(session && *session) l1_clean_ident(g_l1_session,sizeof g_l1_session,session);
    if(ns && *ns) l1_clean_ident(g_l1_ns_req,sizeof g_l1_ns_req,ns);
    const char *tp=l1_bearer_value(g_l1_auth_raw);
    if(*tp){
        g_l1_role=l1_auth_role_of(g_l1_auth_raw);
        if(g_l1_role==2){ g_l1_verified=1; snprintf(g_l1_verified_client,sizeof g_l1_verified_client,"%s","admin"); }
        else if(g_l1_role==1){
            g_l1_verified=1; snprintf(g_l1_verified_client,sizeof g_l1_verified_client,"%s","readonly");
            for(int i=0;i<g_l1_cred_n;i++) if(g_l1_creds[i].role==1 && l1_token_eq(tp,g_l1_creds[i].val)){ snprintf(g_l1_verified_client,sizeof g_l1_verified_client,"%s",g_l1_creds[i].name); break; }
        } else if(g_l1_role==0){
            g_l1_verified=1;
            int got=0;
            for(int i=0;i<g_l1_token_n;i++) if(l1_token_eq(tp,g_l1_token_vals[i])){ snprintf(g_l1_verified_client,sizeof g_l1_verified_client,"%s",g_l1_token_names[i]); got=1; break; }
            if(!got) for(int i=0;i<g_l1_cred_n;i++) if(g_l1_creds[i].role==0 && l1_token_eq(tp,g_l1_creds[i].val)){ snprintf(g_l1_verified_client,sizeof g_l1_verified_client,"%s",g_l1_creds[i].name); break; }
        }
        /* 严格来源模式：只接受已校验令牌，未校验的 Authorization 不产生可匹配身份 */
        if(g_l1_verified || !g_l1_source_auth){
            char h[65]; l1_sha256_hex(tp,strlen(tp),h);
            snprintf(g_l1_token_fp,sizeof g_l1_token_fp,"%.16s",h);
        }
    }
    if(g_l1_source_auth){
        /* 自声明头仅作标签：client/session 只取已认证主体，未认证请求无来源身份 */
        if(g_l1_verified){
            snprintf(g_l1_client,sizeof g_l1_client,"%s",g_l1_verified_client[0]?g_l1_verified_client:"local");
        } else {
            g_l1_client[0]=0; g_l1_session[0]=0; g_l1_token_fp[0]=0;
        }
        /* namespace 绑定：已认证主体命中绑定则服务端强制；否则用 default_ns；忽略伪造/缺失头 */
        if(g_l1_ns_bind_n>0 || g_l1_default_ns[0]){
            g_l1_ns_req[0]=0;
            if(g_l1_verified){
                for(int i=0;i<g_l1_ns_bind_n;i++){
                    if(!strcmp(g_l1_ns_bind_names[i],g_l1_client)){ snprintf(g_l1_ns_req,sizeof g_l1_ns_req,"%s",g_l1_ns_bind_vals[i]); break; }
                }
            }
            if(!g_l1_ns_req[0] && g_l1_default_ns[0]) snprintf(g_l1_ns_req,sizeof g_l1_ns_req,"%s",g_l1_default_ns);
        }
    }
}
static const char *l1_class_name(int c){ return c<=LK_CAP_RO?"readonly":(c==LK_CAP_RW?"readwrite":"dangerous"); }
static int l1_parse_class(const char *s, int def){
    if(!s || !*s) return def;
    if(!strcasecmp(s,"readonly")||!strcmp(s,"0")||!strcasecmp(s,"ro")) return LK_CAP_RO;
    if(!strcasecmp(s,"readwrite")||!strcmp(s,"1")||!strcasecmp(s,"rw")) return LK_CAP_RW;
    if(!strcasecmp(s,"dangerous")||!strcmp(s,"2")||!strcasecmp(s,"danger")) return LK_CAP_DANGER;
    return def;
}
static int l1_json_present(const char *obj, const char *e, const char *key){
    const char *v=NULL; size_t vl=0; return json_find(obj,e,key,&v,&vl);
}
static int l1_json_bool(const char *obj, const char *e, const char *key, int *out){
    const char *v=NULL; size_t vl=0;
    if(!json_find(obj,e,key,&v,&vl)) return 0;
    if(vl==4 && !strncmp(v,"true",4)){ *out=1; return 1; }
    if(vl==5 && !strncmp(v,"false",5)){ *out=0; return 1; }
    char b[32]; size_t n=vl<31?vl:31; memcpy(b,v,n); b[n]=0;
    if(!strcasecmp(b,"1")||!strcasecmp(b,"yes")||!strcasecmp(b,"enforce")){ *out=1; return 1; }
    if(!strcasecmp(b,"0")||!strcasecmp(b,"no")||!strcasecmp(b,"observe")){ *out=0; return 1; }
    return 0;
}
static int l1_lower_contains(const char *hay, const char *needle){
    if(!hay || !needle || !*needle) return 0;
    char *h=strdup(hay); if(!h) return 0;
    for(char *p=h; *p; p++) *p=(char)tolower((unsigned char)*p);
    int r = strstr(h,needle)!=NULL;
    free(h); return r;
}
static int l1_pattern_match(const char *pat, const char *s){
    if(!pat || !*pat) return 1;
    if(!s) s="";
    const char *p=pat, *q=s;
    const char *star=NULL, *ss=NULL;
    while(*q){
        if(*p=='*'){ star=p++; ss=q; }
        else if(*p && *p==*q){ p++; q++; }
        else if(star){ p=star+1; q=++ss; }
        else return 0;
    }
    while(*p=='*') p++;
    return *p==0;
}
static int l1_pattern_list_match(const char *list, const char *s){
    if(!list || !*list) return 0;
    char *tmp=strdup(list); if(!tmp) return 0;
    int hit=0; char *sv=NULL;
    for(char *tok=strtok_r(tmp,",",&sv); tok; tok=strtok_r(NULL,",",&sv)){
        while(*tok==' '||*tok=='\t') tok++;
        char *e=tok+strlen(tok); while(e>tok && (e[-1]==' '||e[-1]=='\t')) *--e=0;
        if(*tok && l1_pattern_match(tok,s)){ hit=1; break; }
    }
    free(tmp); return hit;
}
static int l1_tool_class_by_name(const char *name, const char *cat, const char *desc){
    static const char *danger[] = {
        "kill","exec","shell","command","run_","runshell","termux","bash","reboot","shutdown","poweroff","flash",
        "fastboot","recovery","format","mkfs","mount","umount","chmod","chown","delete","remove","uninstall",
        "install","write","patch","edit","save","create","move","copy","rename","upload","download","wget",
        "curl","http","socket","proxy","vpn","firewall","iptables","input","tap","click","swipe","keyevent",
        "send","sms","dial","record","camera","root","magisk","lsposed","sql","database","inject","hook",
        "debug","dump","extract","compress","encrypt","decrypt","settings","clipboard","screenshot",NULL};
    static const char *ro[] = {
        "get_","list_","read_","stat_","show_","query_","search_","find_","cat_","ls_","info","status",
        "health","version","metrics","read","list","search","query","find","stat","cat","ps",
        "读取","查询","元信息","查看",NULL};
    if(!name) name="";
    if(L1S) for(int i=0;i<L1S->cap_toolov_n && i<LK_L1_MAX_TOOLOV;i++){
        if(L1S->toolov[i].used && !strcmp(L1S->toolov[i].tool,name)) return L1S->toolov[i].class_id;
    }
    for(int i=0; danger[i]; i++){
        if(l1_lower_contains(name,danger[i])) return LK_CAP_DANGER;
    }
    if(cat){
        for(int i=0; danger[i]; i++) if(l1_lower_contains(cat,danger[i])) return LK_CAP_DANGER;
    }
    if(desc) for(int i=0; danger[i] && i<20; i++) if(l1_lower_contains(desc,danger[i])) return LK_CAP_DANGER;
    for(int i=0; ro[i]; i++){
        if(l1_lower_contains(name,ro[i])) return LK_CAP_RO;
    }
    if(cat) for(int i=0; ro[i]; i++) if(l1_lower_contains(cat,ro[i])) return LK_CAP_RO;
    return LK_CAP_RW;
}
static int l1_tool_ro_hint_safe(const Tool *t){
    if(!t || !t->ro_hint) return 0;
    static const char *hard[] = {"exec","shell","kill","delete","remove","install","uninstall","write","patch","edit","save","create","move","copy","rename","upload","download","tap","click","swipe","send","sms","dial","record","root","magisk","inject","hook","sql","reboot","shutdown","flash","format","mkfs","mount","chmod","chown","setprop","wipe","fastboot",NULL};
    for(int i=0;hard[i];i++) if(l1_lower_contains(t->name,hard[i])) return 0;
    static const char *danger_cmd[] = {"rm -rf","rm -f","rm -r","mkfs","dd if=","wipe","format","flash ","uninstall","reboot","shutdown","setprop","chmod","chown",NULL};
    for(int i=0;danger_cmd[i];i++) if(l1_lower_contains(t->cmd,danger_cmd[i])) return 0;
    return 1;
}
static int l1_tool_class_tool(const Tool *t){
    if(!t) return LK_CAP_RW;
    if(l1_tool_ro_hint_safe(t)) return LK_CAP_RO;
    return l1_tool_class_by_name(t->name,t->cat,t->desc);
}
static int l1_tool_class_name(const char *name){
    Tool *t = reg_find(name);
    if(t) return l1_tool_class_tool(t);
    return l1_tool_class_by_name(name,"","");
}
static L1Namespace *l1_ns_find(const char *name){
    if(!L1S || !name || !*name) return NULL;
    for(int i=0;i<LK_L1_MAX_NS;i++) if(L1S->ns[i].used && !strcmp(L1S->ns[i].name,name)) return &L1S->ns[i];
    return NULL;
}
static int l1_ns_name_ok(const char *n){
    if(!n || !*n || strlen(n)>47) return 0;
    for(const char *p=n; *p; p++){ unsigned char c=(unsigned char)*p; if(!(isalnum(c)||c=='_'||c=='-'||c=='.'||c==':')) return 0; }
    return 1;
}
static int l1_ns_filter_on(void){ return g_l1_ns_req[0] ? 1 : 0; }
static int l1_ns_allow_tool(const char *tool){
    if(!g_l1_ns_req[0]) return 1;
    L1Namespace *ns=l1_ns_find(g_l1_ns_req);
    if(!ns) return 0;
    int cls=l1_tool_class_name(tool);
    if(cls>ns->max_class) return 0;
    if(ns->allow[0] && !l1_pattern_list_match(ns->allow,tool)) return 0;
    if(ns->deny[0] && l1_pattern_list_match(ns->deny,tool)) return 0;
    return 1;
}
static int l1_src_val_match(const char *pat, const char *val){
    if(!pat || !*pat || !val || !*val) return 0;
    if(strchr(pat,'*')) return l1_pattern_match(pat,val);
    return !strcmp(pat,val);
}
static int l1_rule_src_match(const L1CapRule *r){
    if(!strcasecmp(r->src_kind,"any")||!strcasecmp(r->src_kind,"default")||!r->src_kind[0]) return 1;
    if(!strcasecmp(r->src_kind,"client")) return g_l1_client[0] && l1_src_val_match(r->src_val,g_l1_client);
    if(!strcasecmp(r->src_kind,"token")) return g_l1_token_fp[0] && l1_src_val_match(r->src_val,g_l1_token_fp);
    if(!strcasecmp(r->src_kind,"session")) return g_l1_session[0] && l1_src_val_match(r->src_val,g_l1_session);
    return 0;
}
static int l1_parse_group(const char *s){ /* -2 不限，0/1/2 分级，-1 非法 */
    if(!s || !*s) return -2;
    if(!strcasecmp(s,"any")||!strcmp(s,"*")) return -2;
    if(!strcasecmp(s,"readonly")||!strcasecmp(s,"ro")||!strcmp(s,"0")) return LK_CAP_RO;
    if(!strcasecmp(s,"readwrite")||!strcasecmp(s,"rw")||!strcmp(s,"1")) return LK_CAP_RW;
    if(!strcasecmp(s,"dangerous")||!strcasecmp(s,"danger")||!strcmp(s,"2")) return LK_CAP_DANGER;
    return -1;
}
static int l1_src_kind_ok(const char *k){
    return !k || !*k || !strcasecmp(k,"any")||!strcasecmp(k,"default")||!strcasecmp(k,"client")||
           !strcasecmp(k,"token")||!strcasecmp(k,"session");
}
static int l1_cap_eval(const char *tool, int *cls_out, int *grant_out, char *reason, size_t rn){
    int cls=l1_tool_class_name(tool);
    int grant=(int)(L1S?L1S->cap_default_class:LK_CAP_RO);
    int deny=0; const char *dreason="default";
    char why[160]; why[0]=0;
    if(cls_out) *cls_out=cls;
    if(L1S){
        while(__sync_lock_test_and_set(&L1S->ns_lock,1)) sched_yield();
        for(int i=0;i<L1S->cap_rules_n && i<LK_L1_MAX_RULES;i++){
            L1CapRule *r=&L1S->rules[i];
            if(!r->used || !l1_rule_src_match(r)) continue;
            if(r->effect==2){ deny=1; dreason="explicit_deny_all"; break; }
            int tmatch = (!r->tool[0] || !strcmp(r->tool,"*") || l1_pattern_match(r->tool,tool));
            if(!tmatch) continue;
            if(r->tool_group_class>=0 && r->tool_group_class<=2 && cls!=r->tool_group_class) continue;
            if(r->effect==1){ deny=1; dreason="explicit_deny_tool"; break; }
            if(r->effect==0 && r->max_class>grant) grant=r->max_class;
        }
        __sync_lock_release(&L1S->ns_lock);
    }
    if(grant_out) *grant_out=grant;
    if(deny){ snprintf(reason,rn,"%s",dreason); return 0; }
    if(cls>grant){ snprintf(reason,rn,"class_%s_exceeds_grant_%s",l1_class_name(cls),l1_class_name(grant)); return 0; }
    snprintf(why,sizeof why,"%s<=%s",l1_class_name(cls),l1_class_name(grant));
    snprintf(reason,rn,"%s",why);
    return 1;
}

/* ---------- 审计哈希链 ---------- */
static int l1_tail_state(int fd, unsigned long long *seq, char hash[65]){
    struct stat st;
    if(fstat(fd,&st)<0) return -1;
    seq[0]=0; memset(hash,'0',64); hash[64]=0;
    if(st.st_size<=0) return 0;
    size_t want=st.st_size>8192?8192:(size_t)st.st_size;
    char *b=(char*)malloc(want+1); if(!b) return -1;
    ssize_t n=pread(fd,b,want,st.st_size-(off_t)want);
    if(n<=0){ free(b); return -1; }
    b[n]=0;
    char *end=b+n;
    while(end>b && (end[-1]=='\n'||end[-1]=='\r')) end--;
    if(end<=b){ free(b); return -1; }
    char *nl=end-1; while(nl>=b && *nl!='\n') nl--;
    char *line=nl>=b?nl+1:b;
    char *sp=strstr(line,"\"seq\":");
    char *ep=strstr(line,",\"entry_hash\":\"");
    if(!sp || !ep || ep+15+64>(b+n)){ free(b); return -1; }
    unsigned long long sv=strtoull(sp+6,NULL,10);
    char hh[65]; if(ep+15+64>end){ free(b); return -1; } memcpy(hh,ep+15,64); hh[64]=0;
    for(int i=0;i<64;i++){ char c=hh[i]; if(!((c>='0'&&c<='9')||(c>='a'&&c<='f'))){ free(b); return -1; } }
    *seq=sv; memcpy(hash,hh,65);
    free(b); return 0;
}
static void l1_audit_append(const char *kind, const char *tool, const char *class_s, const char *decision, const char *reason, const char *detail){
    if(!L1S) return;
    const char *path=L1S->audit_path;
    if(!path[0]){ __sync_fetch_and_add(&L1S->audit_errors,1); return; }
    int fd=open(path,O_RDWR|O_CREAT|O_APPEND|O_CLOEXEC,0600);
    if(fd<0){ __sync_fetch_and_add(&L1S->audit_errors,1); L1S->audit_degraded=1; return; }
    fchmod(fd,0600);
    flock(fd,LOCK_EX);
    struct stat fst; memset(&fst,0,sizeof fst); fstat(fd,&fst);
    unsigned long long seq=0; char prev[65]; memset(prev,'0',64); prev[64]=0;
    int tr=l1_tail_state(fd,&seq,prev);
    if(tr<0){
        __sync_fetch_and_add(&L1S->audit_errors,1); L1S->audit_degraded=1;
        flock(fd,LOCK_UN); close(fd); return;   /* v1.20 F-11: 尾解析失败拒绝续写，不静默回到创世值 */
    }
    unsigned long long nseq=seq+1ULL;
    SB b; sb_init(&b);
    sb_put(&b,"{\"seq\":"); sb_puti(&b,(long)nseq);
    sb_put(&b,",\"ts_ms\":"); sb_puti(&b,wall_ms());
    sb_put(&b,",\"mono_ms\":"); sb_puti(&b,now_ms());
    sb_put(&b,",\"kind\":"); sb_json_str(&b,kind?kind:"event");
    sb_put(&b,",\"source\":{\"client\":"); sb_json_str(&b,g_l1_client[0]?g_l1_client:(g_l1_source_auth?"anonymous":"local"));
    sb_put(&b,",\"token_fp\":"); sb_json_str(&b,g_l1_token_fp);
    sb_put(&b,",\"session\":"); sb_json_str(&b,g_l1_session);
    sb_put(&b,",\"namespace\":"); sb_json_str(&b,g_l1_ns_req);
    sb_put(&b,"}");
    sb_put(&b,",\"tool\":"); sb_json_str(&b,tool?tool:"");
    sb_put(&b,",\"class\":"); sb_json_str(&b,class_s?class_s:"");
    sb_put(&b,",\"decision\":"); sb_json_str(&b,decision?decision:"");
    sb_put(&b,",\"reason\":"); sb_json_str(&b,reason?reason:"");
    sb_put(&b,",\"detail\":"); sb_json_str(&b,detail?detail:"");
    char body[4096]; size_t bl=b.len<sizeof(body)-1?b.len:sizeof(body)-1;
    memcpy(body,b.p,bl); body[bl]=0; sb_free(&b);
    if(b.len>sizeof(body)-1){ __sync_fetch_and_add(&L1S->audit_errors,1); L1S->audit_degraded=1; }
    char eh[65]; l1_sha256_parts(prev,body,eh);
    SB line; sb_init(&line);
    sb_putn(&line,body,bl);
    sb_put(&line,",\"prev_hash\":\""); sb_put(&line,prev);
    sb_put(&line,"\",\"entry_hash\":\""); sb_put(&line,eh);
    sb_put(&line,"\"}\n");
    ssize_t wn=write(fd,line.p,line.len);
    if(wn==(ssize_t)line.len){
        __sync_fetch_and_add(&L1S->audit_ok,1);
        __sync_fetch_and_add(&L1S->audit_records,1);
    } else { __sync_fetch_and_add(&L1S->audit_errors,1); L1S->audit_degraded=1; }
    sb_free(&line);
    flock(fd,LOCK_UN);
    close(fd);
}
static void l1_query_param(const char *path, const char *key, char *out, size_t on){
    if(out && on) out[0]=0;
    if(!path || !key || !out || !on) return;
    const char *q=strchr(path,'?'); if(!q) return;
    size_t kl=strlen(key); q++;
    while(*q){
        if(!strncmp(q,key,kl) && q[kl]=='='){
            const char *v=q+kl+1; size_t n=strcspn(v,"&"); if(n>=on)n=on-1; memcpy(out,v,n); out[n]=0; return;
        }
        const char *np=strchr(q,'&'); if(!np) break; q=np+1;
    }
}
static int l1_hex64_ok(const char *h){
    if(!h) return 0;
    for(int i=0;i<64;i++){ char c=h[i]; if(!((c>='0'&&c<='9')||(c>='a'&&c<='f'))) return 0; }
    return 1;
}
static void l1_audit_verify_json(SB *o, const char *expect_hash, long expect_seq){
    const char *path=L1S?L1S->audit_path:"";
    if(!expect_hash) expect_hash="";
    sb_put(o,"{\"ok\":true,\"scheme\":\"sha256-chain-v1\",\"algorithm\":\"SHA-256\",\"domain\":\"prev_hash\\n+body\",\"path\":"); sb_json_str(o,path);
    int fd=open(path,O_RDONLY|O_CLOEXEC);
    if(fd<0){
        sb_put(o,",\"exists\":false,\"valid\":true,\"records\":0,\"verified\":0,\"broken_at\":0,\"last_seq\":0,\"reason\":\"no_audit_file\",\"last_hash\":\"");
        for(int i=0;i<64;i++) sb_putc(o,'0');
        sb_put(o,"\",\"head_hash\":\""); for(int i=0;i<64;i++) sb_putc(o,'0');
        sb_put(o,"\",\"tail_complete\":true,\"anchored\":");
        sb_put(o,((expect_hash && *expect_hash)||expect_seq>=0)?"true":"false");
        sb_put(o,",\"expect_hash\":"); sb_json_str(o,expect_hash);
        sb_put(o,",\"expect_seq\":"); sb_puti(o,expect_seq);
        sb_put(o,",\"expect_ok\":true}");
        return;
    }
    flock(fd,LOCK_SH);
    struct stat st;
    if(fstat(fd,&st)<0 || st.st_size<0 || st.st_size>64*1024*1024){
        flock(fd,LOCK_UN); close(fd);
        sb_put(o,",\"exists\":true,\"valid\":false,\"records\":0,\"verified\":0,\"broken_at\":0,\"reason\":\"size_or_stat_error\"}");
        return;
    }
    size_t sz=(size_t)st.st_size;
    char *buf=(char*)malloc(sz+1);
    if(!buf){ flock(fd,LOCK_UN); close(fd); sb_put(o,",\"exists\":true,\"valid\":false,\"reason\":\"oom\"}"); return; }
    size_t rd=0; ssize_t n;
    while(rd<sz && (n=read(fd,buf+rd,sz-rd))>0) rd+=(size_t)n;
    flock(fd,LOCK_UN); close(fd); buf[rd]=0;
    char expected[65]; memset(expected,'0',64); expected[64]=0;
    unsigned long long exp_seq=1, last_seq=0;
    size_t pos=0, records=0, verified=0, broken_at=0;
    char reason[96]=""; char last[65]; memset(last,'0',64); last[64]=0; char head[65]; head[0]=0;
    while(pos<rd){
        char *ls=buf+pos;
        char *nl=strchr(ls,'\n');
        size_t ll=nl?(size_t)(nl-ls):rd-pos;
        pos += ll + (nl?1:0);
        while(ll>0 && (ls[ll-1]=='\r'||ls[ll-1]==' ')) ll--;
        if(ll==0) continue;
        records++;
        if(ll>=sizeof(reason)+1024 || ll>16384){ broken_at=records; snprintf(reason,sizeof reason,"line_too_long"); break; }
        char line[17000]; memcpy(line,ls,ll); line[ll]=0;
        char *pp=strstr(line,",\"prev_hash\":\"");
        char *ep=strstr(line,",\"entry_hash\":\"");
        if(!pp || !ep || ep<pp || pp+14+64>line+ll || ep+15+64>line+ll){
            broken_at=records; snprintf(reason,sizeof reason,"missing_hash_fields"); break;
        }
        if(pp+14+64>line+ll || ep+15+64>=line+ll || *(ep+15+64)!='"' || *(ep+15+65)!='}' || (size_t)(ep+15+66-line)!=ll){
            broken_at=records; snprintf(reason,sizeof reason,"invalid_hash_suffix"); break;
        }
        char prev[65], eh[65];
        memcpy(prev,pp+14,64); prev[64]=0;
        memcpy(eh,ep+15,64); eh[64]=0;
        if(!l1_hex64_ok(prev) || !l1_hex64_ok(eh)){ broken_at=records; snprintf(reason,sizeof reason,"bad_hash_hex"); break; }
        char sp[32]=""; char *sq=strstr(line,"\"seq\":");
        if(sq){ int k=0; sq+=6; while(k<30 && sq[k]>='0'&&sq[k]<='9'){ sp[k]=sq[k]; k++; } sp[k]=0; }
        unsigned long long got_seq=strtoull(sp,NULL,10);
        if(got_seq!=exp_seq){ broken_at=records; snprintf(reason,sizeof reason,"seq_mismatch"); break; }
        if(strcmp(prev,expected)!=0){ broken_at=records; snprintf(reason,sizeof reason,"prev_hash_mismatch"); break; }
        *pp=0;
        char calc[65]; l1_sha256_parts(prev,line,calc);
        if(strcmp(calc,eh)!=0){ broken_at=records; snprintf(reason,sizeof reason,"entry_hash_mismatch"); break; }
        verified++; last_seq=got_seq;
        memcpy(expected,eh,65); memcpy(last,eh,65);
        if(records==1) memcpy(head,eh,65);
        exp_seq++;
    }
    int tail_complete=1;
    if(broken_at==0 && rd>0 && buf[rd-1]!='\n'){ broken_at=records; snprintf(reason,sizeof reason,"missing_trailing_newline"); tail_complete=0; }
    int valid=(broken_at==0);
    int anchored=((expect_hash && *expect_hash) || expect_seq>=0);
    int expect_ok=1;
    if(expect_hash && *expect_hash && strcmp(last,expect_hash)!=0) expect_ok=0;
    if(expect_seq>=0 && (long)last_seq!=expect_seq) expect_ok=0;
    if(valid && anchored && !expect_ok){ valid=0; snprintf(reason,sizeof reason,"anchor_mismatch"); }
    sb_put(o,",\"exists\":true,\"valid\":"); sb_put(o,valid?"true":"false");
    sb_put(o,",\"records\":"); sb_puti(o,(long)records);
    sb_put(o,",\"verified\":"); sb_puti(o,(long)verified);
    sb_put(o,",\"broken_at\":"); sb_puti(o,(long)broken_at);
    sb_put(o,",\"last_seq\":"); sb_puti(o,(long)last_seq);
    sb_put(o,",\"reason\":"); sb_json_str(o,valid?"ok":reason);
    sb_put(o,",\"reason_code\":"); sb_json_str(o,valid?"ok":reason);
    sb_put(o,",\"last_hash\":"); sb_json_str(o,last);
    sb_put(o,",\"head_hash\":"); sb_json_str(o,head);
    sb_put(o,",\"tail_complete\":"); sb_put(o,tail_complete?"true":"false");
    sb_put(o,",\"anchored\":"); sb_put(o,anchored?"true":"false");
    sb_put(o,",\"expect_hash\":"); sb_json_str(o,expect_hash);
    sb_put(o,",\"expect_seq\":"); sb_puti(o,expect_seq);
    sb_put(o,",\"expect_ok\":"); sb_put(o,expect_ok?"true":"false");
    sb_put(o,"}");
    free(buf);
    if(L1S){ __sync_fetch_and_add(&L1S->audit_verifies,1); if(!valid) __sync_fetch_and_add(&L1S->audit_verify_fail,1); L1S->audit_file_records=(long)records; }
}
static void l1_audit_head_json(SB *o){
    const char *path=L1S?L1S->audit_path:"";
    sb_put(o,"{\"ok\":true,\"path\":"); sb_json_str(o,path);
    int fd=open(path,O_RDONLY|O_CLOEXEC);
    if(fd<0){ sb_put(o,",\"exists\":false,\"last_seq\":0,\"head_hash\":\""); for(int i=0;i<64;i++) sb_putc(o,'0'); sb_put(o,"\",\"last_hash\":\""); for(int i=0;i<64;i++) sb_putc(o,'0'); sb_put(o,"\"}"); return; }
    flock(fd,LOCK_SH);
    unsigned long long seq=0; char hh[65]; memset(hh,'0',64); hh[64]=0;
    int tr=l1_tail_state(fd,&seq,hh); struct stat st; fstat(fd,&st);
    flock(fd,LOCK_UN); close(fd);
    sb_put(o,",\"exists\":true,\"size\":"); sb_puti(o,(long)st.st_size);
    sb_put(o,",\"tail_parse_ok\":"); sb_put(o,tr==0?"true":"false");
    sb_put(o,",\"last_seq\":"); sb_puti(o,(long)seq);
    sb_put(o,",\"head_hash\":"); sb_json_str(o,hh);
    sb_put(o,",\"last_hash\":"); sb_json_str(o,hh);
    sb_put(o,",\"algorithm\":\"SHA-256\"}");
}
/* ---------- v1.21 软件配额/调度辅助 ---------- */
static unsigned long long l1_proc_start_ticks(int pid){
    char path[64], buf[1024];
    snprintf(path,sizeof path,"/proc/%d/stat",pid);
    int fd=open(path,O_RDONLY|O_CLOEXEC);
    if(fd<0) return 0;
    ssize_t n=read(fd,buf,sizeof buf-1); close(fd);
    if(n<=0) return 0; buf[n]=0;
    char *rp=strrchr(buf,')'); if(!rp) return 0;
    char *p=rp+1; if(*p==' ') p++;
    for(int i=0;i<19 && *p;i++){
        while(*p && *p!=' ') p++;
        while(*p==' ') p++;
    }
    if(!*p) return 0;
    return strtoull(p,NULL,10);
}
static int l1_owner_alive(int pid, unsigned long long st){
    if(pid<=0) return 0;
    if(kill(pid,0)!=0) return 0;
    if(st==0) return 1;
    unsigned long long cur=l1_proc_start_ticks(pid);
    return cur==0 || cur==st;
}
static void l1_active_cleanup_locked(long nowm){
    for(int i=0;i<LK_L1_MAX_ACTIVE;i++){
        L1ActiveSlot *a=&L1S->active[i];
        if(!a->used) continue;
        if(nowm - a->acquire_ms > 3600000LL || !l1_owner_alive(a->pid,a->start_ticks)) a->used=0;
    }
}
static int l1_active_count_locked(int kind, int idx){
    int n=0; for(int i=0;i<LK_L1_MAX_ACTIVE;i++) if(L1S->active[i].used && L1S->active[i].owner_kind==kind && L1S->active[i].owner_idx==idx) n++;
    return n;
}
static int l1_active_count_raw(int kind, int idx){
    int n=0; if(!L1S) return 0; for(int i=0;i<LK_L1_MAX_ACTIVE;i++) if(L1S->active[i].used && L1S->active[i].owner_kind==kind && L1S->active[i].owner_idx==idx) n++;
    return n;
}
static int l1_active_free_locked(void){
    int n=0; for(int i=0;i<LK_L1_MAX_ACTIVE;i++) if(!L1S->active[i].used) n++;
    return n;
}
static int l1_active_slots_used(void){
    int n=0; if(!L1S) return 0; for(int i=0;i<LK_L1_MAX_ACTIVE;i++) if(L1S->active[i].used) n++;
    return n;
}
static int l1_active_slot_set_locked(int kind, int idx, int pid, unsigned long long st, long nowm){
    for(int i=0;i<LK_L1_MAX_ACTIVE;i++) if(!L1S->active[i].used){
        L1S->active[i].used=1; L1S->active[i].pid=pid; L1S->active[i].start_ticks=st;
        L1S->active[i].owner_kind=kind; L1S->active[i].owner_idx=idx; L1S->active[i].acquire_ms=nowm;
        return 1;
    }
    return 0;
}
static void l1_quota_release(void){
    if(!L1S) return;
    int pid=(int)getpid();
    while(__sync_lock_test_and_set(&L1S->ns_lock,1)) sched_yield();
    for(int i=0;i<LK_L1_MAX_ACTIVE;i++) if(L1S->active[i].used && L1S->active[i].pid==pid) L1S->active[i].used=0;
    __sync_lock_release(&L1S->ns_lock);
}
static const char *l1_quota_subject_value(const char *kind){
    if(!kind) return "";
    if(!strcmp(kind,"client")) return g_l1_client;
    if(!strcmp(kind,"session")) return g_l1_session;
    if(!strcmp(kind,"namespace")) return g_l1_ns_req;
    return "";
}
static int l1_quota_rule_matches(const L1QuotaRule *r){
    const char *val=l1_quota_subject_value(r->kind);
    if(!val || !*val) return 0;
    if(strchr(r->subject,'*')) return l1_pattern_match(r->subject,val);
    return !strcmp(r->subject,val);
}

/* ---------- v1.25.0 L2 策略执行（仅在 agent/工具调用层强制；不操作进程） ---------- */
static int l2exec_action_ok(const char *a){
    return a && (!strcmp(a,"deny")||!strcmp(a,"throttle")||!strcmp(a,"revoke")||!strcmp(a,"quarantine_session"));
}
static int l2exec_pat_match(const char *pats, const char *tool){
    if(!pats || !*pats || !strcmp(pats,"*") || !strcmp(pats,"all")) return 1;
    char *tmp=strdup(pats); if(!tmp) return 0;
    int hit=0; char *save=NULL;
    for(char *e=strtok_r(tmp,",;",&save); e && !hit; e=strtok_r(NULL,",;",&save)){
        while(*e==' '||*e=='\t') e++;
        char *ee=e+strlen(e); while(ee>e && (ee[-1]==' '||ee[-1]=='\t')) *--ee=0;
        if(*e && l1_pattern_match(e,tool)) hit=1;
    }
    free(tmp); return hit;
}
/* v1.30: L2 会话表(quar/thr)是 fork 后共享 mmap 状态，读写必须串行化（复用 ns_lock 自旋锁） */
static void l2sess_lock(void){ if(L1S) while(__sync_lock_test_and_set(&L1S->ns_lock,1)) sched_yield(); }
static void l2sess_unlock(void){ if(L1S) __sync_lock_release(&L1S->ns_lock); }
static int l2exec_quar_find_locked(const char *sess){
    if(!L1S || !sess || !*sess) return -1;
    for(int i=0;i<L1S->l2quar_n && i<LK_L1_MAX_L2SESS;i++) if(!strcmp(L1S->l2quar[i],sess)) return i;
    return -1;
}
static int l2exec_quar_find(const char *sess){
    l2sess_lock(); int i=l2exec_quar_find_locked(sess); l2sess_unlock(); return i;
}
static int l2exec_quar_add(const char *sess, int *evicted){
    if(evicted) *evicted=0;
    if(!L1S || !sess || !*sess) return -1;
    l2sess_lock();
    int i=l2exec_quar_find_locked(sess);
    if(i<0){
        if(L1S->l2quar_n>=LK_L1_MAX_L2SESS){
            /* v1.30: 表满不再静默 fail-open —— 淘汰最旧会话(下标 0)并追加新会话 */
            memmove(L1S->l2quar[0],L1S->l2quar[1],(size_t)(LK_L1_MAX_L2SESS-1)*96);
            L1S->l2quar_n=LK_L1_MAX_L2SESS-1;
            if(evicted) *evicted=1;
        }
        i=L1S->l2quar_n++;
        snprintf(L1S->l2quar[i],96,"%s",sess);
    }
    l2sess_unlock();
    return i;
}
static int l2exec_quar_del(const char *sess){
    l2sess_lock();
    int i=l2exec_quar_find_locked(sess);
    if(i<0){ l2sess_unlock(); return 0; }
    for(int j=i;j+1<L1S->l2quar_n;j++) memcpy(L1S->l2quar[j],L1S->l2quar[j+1],96);
    L1S->l2quar_n--; L1S->l2quar[L1S->l2quar_n][0]=0;
    l2sess_unlock();
    return 1;
}
static int l2exec_thr_find_locked(const char *sess){
    if(!L1S || !sess || !*sess) return -1;
    for(int i=0;i<L1S->l2thr_n && i<LK_L1_MAX_L2SESS;i++) if(!strcmp(L1S->l2thr_sess[i],sess)) return i;
    return -1;
}
static int l2exec_thr_find(const char *sess){
    l2sess_lock(); int i=l2exec_thr_find_locked(sess); l2sess_unlock(); return i;
}
static void l2exec_thr_set(const char *sess, long long until){
    if(!L1S || !sess || !*sess) return;
    l2sess_lock();
    int i=l2exec_thr_find_locked(sess);
    if(i<0){ if(L1S->l2thr_n>=LK_L1_MAX_L2SESS) i=0; else i=L1S->l2thr_n++; snprintf(L1S->l2thr_sess[i],96,"%s",sess); }
    L1S->l2thr_until[i]=until;
    l2sess_unlock();
}
static int l2exec_cred_idx_for_raw(const char *auth){
    const char *p=l1_bearer_value(auth);
    if(!p || !*p) return -1;
    for(int i=0;i<g_l1_cred_n;i++) if(l1_token_eq(p,g_l1_creds[i].val)) return i;
    return -1;
}
/* v1.33.0: env token revoke support (L2 action=revoke covers env/file uniformly) */
static const char *l2exec_env_token_for_raw(const char *auth, char *name, size_t nn){
    const char *p=l1_bearer_value(auth);
    if(!p || !*p) return NULL;
    for(int i=0;i<g_l1_token_n;i++) if(l1_token_eq(p,g_l1_token_vals[i])){
        if(name && nn) snprintf(name,nn,"%s",g_l1_token_names[i]);
        return g_l1_token_vals[i];
    }
    if(g_l1_admin_auth && g_l1_admin_token[0] && l1_token_eq(p,g_l1_admin_token)){
        if(name && nn) snprintf(name,nn,"admin");
        return g_l1_admin_token;
    }
    return NULL;
}
static int g_l2_prechecked = 0;
static char g_l2_prechecked_tool[160] = "";
static int l2exec_save(void);
static int l2exec_tool_gate(const char *tool, char *msg, size_t mn){
    if(msg && mn) msg[0]=0;
    if(!L1S){ if(msg && mn) snprintf(msg,mn,"[denied] l2 state unavailable (fail-closed)"); return 0; }
    if(!tool || !*tool) return 1;
    if(g_l1_role==2) return 1;   /* v1.26: 生产保守 enforce 仅作用域 client/session，admin 不受影响 */
    const char *sess = g_l1_session[0] ? g_l1_session : (g_l1_client[0] ? g_l1_client : "unknown");
    int cls=l1_tool_class_name(tool); const char *cname=l1_class_name(cls);
    long long nowm=(long long)now_ms();
    int qi=l2exec_quar_find(sess);
    if(qi>=0){
        __sync_fetch_and_add(&L1S->l2exec_hits,1);
        __sync_fetch_and_add(&L1S->l2exec_applied,1);
        __sync_fetch_and_add(&L1S->l2exec_denied,1);
        char det[224]; snprintf(det,sizeof det,"policy=session_quarantine action=quarantine_session object=%s session=%s tool=%s",sess,sess,tool);
        l1_audit_append("l2_enforce",tool,cname,"denied","quarantine_session",det);
        snprintf(msg,mn,"[denied] l2 quarantine_session active for session %s (tool %s)",sess,tool);
        return 0;
    }
    int ti=l2exec_thr_find(sess);
    if(ti>=0 && L1S->l2thr_until[ti]>nowm){
        __sync_fetch_and_add(&L1S->l2exec_applied,1);
        __sync_fetch_and_add(&L1S->l2exec_throttle_denied,1);
        __sync_fetch_and_add(&L1S->l2exec_denied,1);
        char det[224]; snprintf(det,sizeof det,"policy=throttle_window action=throttle object=%s session=%s tool=%s retry_after_ms=%lld",sess,sess,tool,(long long)(L1S->l2thr_until[ti]-nowm));
        l1_audit_append("l2_enforce",tool,cname,"denied","throttle_window",det);
        snprintf(msg,mn,"[throttled] l2 policy session %s retry_after_ms=%lld",sess,(long long)(L1S->l2thr_until[ti]-nowm));
        return 0;
    }
    for(int i=0;i<LK_L1_MAX_L2RULES;i++){
        L1L2RuleConf *r=&L1S->l2rule[i];
        if(!r->used || !l2exec_pat_match(r->tool,tool)) continue;
        __sync_fetch_and_add(&r->hits,1); __sync_fetch_and_add(&L1S->l2exec_hits,1);
        char det[256];
        if(!L1S->l2exec_enabled){
            __sync_fetch_and_add(&L1S->l2exec_observe,1);
            snprintf(det,sizeof det,"policy=%s action=%s mode=observe object=%s session=%s tool=%s",r->id,r->action,tool,sess,tool);
            l1_audit_append("l2_policy","tool_call",cname,"observe","l2_policy_observe",det);
            continue;
        }
        if(!strcmp(r->action,"deny")){
            __sync_fetch_and_add(&r->actions_taken,1); __sync_fetch_and_add(&L1S->l2exec_applied,1); __sync_fetch_and_add(&L1S->l2exec_denied,1);
            snprintf(det,sizeof det,"policy=%s action=deny object=%s session=%s tool=%s",r->id,tool,sess,tool);
            l1_audit_append("l2_enforce",tool,cname,"denied","policy_deny",det);
            snprintf(msg,mn,"[denied] l2 policy %s action=deny (tool %s)",r->id,tool);
            return 0;
        } else if(!strcmp(r->action,"throttle")){
            __sync_fetch_and_add(&r->actions_taken,1); __sync_fetch_and_add(&L1S->l2exec_applied,1); __sync_fetch_and_add(&L1S->l2exec_throttled,1); __sync_fetch_and_add(&L1S->l2exec_denied,1);
            l2exec_thr_set(sess, nowm+2000);
            snprintf(det,sizeof det,"policy=%s action=throttle object=%s session=%s tool=%s window_ms=2000",r->id,sess,sess,tool);
            l1_audit_append("l2_enforce",tool,cname,"denied","policy_throttle",det);
            snprintf(msg,mn,"[throttled] l2 policy %s action=throttle session=%s retry_after_ms=2000",r->id,sess);
            return 0;
        } else if(!strcmp(r->action,"quarantine_session")){
            __sync_fetch_and_add(&r->actions_taken,1); __sync_fetch_and_add(&L1S->l2exec_applied,1); __sync_fetch_and_add(&L1S->l2exec_quarantined,1); __sync_fetch_and_add(&L1S->l2exec_denied,1);
            int qev=0; int qrc=l2exec_quar_add(sess,&qev);
            if(qrc<0) l1_audit_append("l2_enforce",tool,cname,"error","quarantine_table_error","failed to add session to quarantine table");
            else if(qev) l1_audit_append("l2_enforce",tool,cname,"changed","quarantine_evicted_oldest","quarantine table full; oldest session evicted");
            if(l2exec_save()!=0) l1_audit_append("l2_enforce",tool,cname,"error","quarantine_save_failed","quarantine active in memory but persist failed");
            snprintf(det,sizeof det,"policy=%s action=quarantine_session object=%s session=%s tool=%s",r->id,sess,sess,tool);
            l1_audit_append("l2_enforce",tool,cname,"denied","policy_quarantine_session",det);
            snprintf(msg,mn,"[denied] l2 policy %s action=quarantine_session session=%s",r->id,sess);
            return 0;
        } else if(!strcmp(r->action,"revoke")){
            int ci=l2exec_cred_idx_for_raw(g_l1_auth_raw);
            char rname[64]=""; const char *rawv=NULL;
            if(ci>=0){ rawv=g_l1_creds[ci].val; snprintf(rname,sizeof rname,"%s",g_l1_creds[ci].name); }
            else rawv=l2exec_env_token_for_raw(g_l1_auth_raw,rname,sizeof rname);
            __sync_fetch_and_add(&r->actions_taken,1); __sync_fetch_and_add(&L1S->l2exec_applied,1);
            if(!rawv){
                __sync_fetch_and_add(&L1S->l2exec_observe,1);
                snprintf(det,sizeof det,"policy=%s action=revoke object=unknown session=%s result=no_credential",r->id,sess);
                l1_audit_append("l2_enforce",tool,cname,"denied","policy_revoke_no_credential",det);
                snprintf(msg,mn,"[denied] l2 policy %s action=revoke failed: no credential bound",r->id);
                return 0;
            }
            char h[65]; l1_sha256_hex(rawv,strlen(rawv),h);
            if(l1_token_revoke_append(rawv)!=0){
                l1_audit_append("l2_enforce",tool,cname,"error","policy_revoke_save_failed","revoke persist failed");
                snprintf(msg,mn,"[denied] l2 policy %s action=revoke failed to persist revocation",r->id);
                return 0;
            }
            __sync_fetch_and_add(&L1S->l2exec_revoked,1); __sync_fetch_and_add(&L1S->l2exec_denied,1);
            snprintf(det,sizeof det,"policy=%s action=revoke object=%s session=%s fp=%.16s tool=%s",r->id,rname,sess,h,tool);
            l1_audit_append("l2_enforce",tool,cname,"denied","policy_revoke",det);
            snprintf(msg,mn,"[denied] l2 policy %s action=revoke credential %s revoked",r->id,rname);
            return 0;
        }
    }
    return 1;
}

/* ---------- 工具调用统一闸门（namespace + capability + 审计） ---------- */
static int l1_pre_tool_gate(const char *tool, char *msg, size_t mn){
    if(!tool || !*tool) return 1;
    if(!L1S){ if(msg&&mn) snprintf(msg,mn,"[denied] l1 state unavailable (fail-closed)"); return 0; }
    int cls=l1_tool_class_name(tool);
    const char *cname=l1_class_name(cls);
    if(msg && mn) msg[0]=0;
    /* v1.25.0: L2 策略执行闭环（agent/工具调用层；observe-only 默认，显式 enforce 才动作；不操作进程）
     * v1.28: tools/call path already evaluated L2 before the whitelist; avoid double counting. */
    if(!(g_l2_prechecked && !strcmp(g_l2_prechecked_tool,tool))){
        if(!l2exec_tool_gate(tool,msg,mn)) return 0;
    }
    /* 1) namespace 隔离（仅当请求明确带 X-Lemon-Namespace） */
    L1Namespace *qns=NULL;
    if(g_l1_ns_req[0]){
        L1Namespace *ns=l1_ns_find(g_l1_ns_req);
        qns=ns;
        if(!ns){
            __sync_fetch_and_add(&L1S->ns_tool_denied,1);
            l1_audit_append("tool_call",tool,cname,"denied","namespace_unknown","request namespace not found");
            snprintf(msg,mn,"[denied] namespace not found: %s",g_l1_ns_req);
            return 0;
        }
        if(!l1_ns_allow_tool(tool)){
            __sync_fetch_and_add(&ns->denied_calls,1);
            __sync_fetch_and_add(&L1S->ns_tool_denied,1);
            l1_audit_append("tool_call",tool,cname,"denied","namespace_tool_denied","tool not visible/allowed in namespace");
            snprintf(msg,mn,"[denied] namespace %s does not allow tool %s (class %s)",ns->name,tool,cname);
            return 0;
        }
    }
    /* v1.21: 统一软件配额/限流/并发闸门（namespace + client/session/namespace 规则）
     * 判定与记账同一 ns_lock 临界区；拒绝不消耗预算；并发租约以 (pid,start_ticks) 对账回收，不杀任何进程 */
    long my_st_ticks=(long)l1_proc_start_ticks(getpid());
    (void)my_st_ticks;
    while(__sync_lock_test_and_set(&L1S->ns_lock,1)) sched_yield();
    int qdeny=0; const char *qreason=""; char qdetail[192]="";
    long nowm=now_ms(); int mypid=(int)getpid(); unsigned long long myst=l1_proc_start_ticks(mypid);
    __sync_fetch_and_add(&L1S->quota_checks,1);
    l1_active_cleanup_locked(nowm);
    int qmatched[LK_L1_MAX_QUOTA]; int qn=0;
    int ns_need=0, rule_need[LK_L1_MAX_QUOTA]; memset(rule_need,0,sizeof rule_need); int need_slots=0;
    int rule_deny_idx=-1;
    if(qns){
        if(qns->quota_calls>0 && qns->total_calls>=qns->quota_calls){
            qdeny=1; qreason="namespace_quota_calls";
            snprintf(qdetail,sizeof qdetail,"dim=namespace subject=%s budget_calls=%ld total=%ld",qns->name,qns->quota_calls,qns->total_calls);
        } else if(qns->quota_per_min>0){
            if(qns->window_start_ms==0 || nowm-qns->window_start_ms>=60000){ qns->window_start_ms=nowm; qns->window_calls=0; }
            if(qns->window_calls>=qns->quota_per_min){
                qdeny=1; qreason="namespace_quota_per_min";
                snprintf(qdetail,sizeof qdetail,"dim=namespace subject=%s per_min=%ld window=%ld",qns->name,qns->quota_per_min,qns->window_calls);
            }
        }
        if(!qdeny && qns->quota_concurrency>0){
            long ac=l1_active_count_locked(2,(int)(qns-L1S->ns));
            ns_need=1; need_slots++;
            if(ac>=qns->quota_concurrency){
                qdeny=1; qreason="namespace_quota_concurrency";
                snprintf(qdetail,sizeof qdetail,"dim=namespace subject=%s max_concurrency=%ld active=%ld",qns->name,qns->quota_concurrency,ac);
            }
        }
    }
    for(int i=0; !qdeny && i<LK_L1_MAX_QUOTA && i<L1S->quota_rules_n; i++){
        L1QuotaRule *r=&L1S->quota[i];
        if(!r->used || !l1_quota_rule_matches(r)) continue;
        const char *val=l1_quota_subject_value(r->kind);
        if(r->per_min>0){
            if(r->window_start_ms==0 || nowm-r->window_start_ms>=60000){ r->window_start_ms=nowm; r->window_calls=0; }
            if(r->window_calls>=r->per_min){
                qdeny=1; qreason="quota_per_min"; rule_deny_idx=i;
                snprintf(qdetail,sizeof qdetail,"dim=%s subject=%s per_min=%ld window=%ld",r->kind,val,r->per_min,r->window_calls); break;
            }
        }
        if(r->budget_calls>0 && r->total_calls>=r->budget_calls){
            qdeny=1; qreason="quota_budget"; rule_deny_idx=i;
            snprintf(qdetail,sizeof qdetail,"dim=%s subject=%s budget_calls=%ld total=%ld",r->kind,val,r->budget_calls,r->total_calls); break;
        }
        if(r->max_concurrency>0){
            long ac=l1_active_count_locked(1,i);
            if(ac>=r->max_concurrency){
                qdeny=1; qreason="quota_concurrency"; rule_deny_idx=i;
                snprintf(qdetail,sizeof qdetail,"dim=%s subject=%s max_concurrency=%ld active=%ld",r->kind,val,r->max_concurrency,ac); break;
            }
            rule_need[i]=1; need_slots++;
        }
        qmatched[qn++]=i;
    }
    if(!qdeny && need_slots>l1_active_free_locked()){
        qdeny=1; qreason="quota_concurrency";
        snprintf(qdetail,sizeof qdetail,"active_slot_table_full need=%d capacity=%d",need_slots,LK_L1_MAX_ACTIVE);
    }
    if(qdeny){
        if(qns) __sync_fetch_and_add(&qns->denied_calls,1);
        if(rule_deny_idx>=0) __sync_fetch_and_add(&L1S->quota[rule_deny_idx].denied_calls,1);
        __sync_fetch_and_add(&L1S->quota_denied,1);
        if(!strcmp(qreason,"quota_per_min")) __sync_fetch_and_add(&L1S->quota_rate_denied,1);
        else if(!strcmp(qreason,"quota_budget")) __sync_fetch_and_add(&L1S->quota_budget_denied,1);
        else if(!strcmp(qreason,"quota_concurrency")) __sync_fetch_and_add(&L1S->quota_concurrency_denied,1);
        if(!strncmp(qreason,"namespace_",10)) __sync_fetch_and_add(&L1S->ns_quota_denied,1);
    } else {
        __sync_fetch_and_add(&L1S->quota_allowed,1);
        if(qns){
            qns->total_calls++; if(qns->quota_per_min>0) qns->window_calls++;
            if(ns_need) l1_active_slot_set_locked(2,(int)(qns-L1S->ns),mypid,myst,nowm);
        }
        for(int k=0;k<qn;k++){
            int i=qmatched[k]; L1QuotaRule *r=&L1S->quota[i];
            r->total_calls++; if(r->per_min>0) r->window_calls++;
            if(rule_need[i]) l1_active_slot_set_locked(1,i,mypid,myst,nowm);
        }
    }
    __sync_lock_release(&L1S->ns_lock);
    if(qdeny){
        l1_audit_append("tool_call",tool,cname,"denied",qreason,qdetail);
        if(!strncmp(qreason,"namespace_quota_",16)){
            if(!strcmp(qreason,"namespace_quota_per_min")) snprintf(msg,mn,"[denied] namespace %s quota_per_min exceeded",qns->name);
            else if(!strcmp(qreason,"namespace_quota_concurrency")) snprintf(msg,mn,"[denied] namespace %s quota_concurrency exceeded",qns->name);
            else snprintf(msg,mn,"[denied] namespace %s quota_calls exceeded",qns->name);
        } else snprintf(msg,mn,"[denied] %s (%s)",qreason,qdetail);
        return 0;
    }
    /* 2) capability 评估 */
    int grant=0; char reason[160]="";
    int allow=l1_cap_eval(tool,&cls,&grant,reason,sizeof reason);
    __sync_fetch_and_add(&L1S->cap_checks,1);
    if(allow){
        __sync_fetch_and_add(&L1S->cap_allowed,1);
        l1_audit_append("tool_call",tool,l1_class_name(cls),"allowed",reason,"executed under capability policy");
        return 1;
    }
    if(!L1S->cap_enabled){
        __sync_fetch_and_add(&L1S->cap_would_deny,1);
        __sync_fetch_and_add(&L1S->cap_allowed,1);
        l1_audit_append("tool_call",tool,l1_class_name(cls),"allowed_would_deny",reason,"capability enforce disabled (observe-only compat)");
        return 1;
    }
    __sync_fetch_and_add(&L1S->cap_denied,1);
    l1_audit_append("tool_call",tool,l1_class_name(cls),"denied",reason,"capability policy denied");
    snprintf(msg,mn,"[capability denied] tool=%s class=%s grant=%s reason=%s source=%s",
             tool,l1_class_name(cls),l1_class_name(grant),reason,g_l1_client[0]?g_l1_client:(g_l1_source_auth?"anonymous":"local"));
    return 0;
}

/* ---------- 策略校验（v1.20：可机读 errors/warnings） ---------- */
static int l1_policy_validate_json(SB *o, int *warns_out){
    int errs=0, warns=0;
    sb_put(o,"{");
    SB E; sb_init(&E); SB Wj; sb_init(&Wj);
    if(!L1S){ sb_put(o,"\"errors\":[\"l1_state_unavailable\"],\"warnings\":[]}"); sb_free(&E); sb_free(&Wj); return 1; }
    #define L1V_ERR(x) do{ if(errs) sb_putc(&E,','); sb_json_str(&E,(x)); errs++; }while(0)
    #define L1V_WARN(x) do{ if(warns) sb_putc(&Wj,','); sb_json_str(&Wj,(x)); warns++; }while(0)
    if(L1S->cap_default_class<0 || L1S->cap_default_class>2) L1V_ERR("invalid_default_class");
    if(L1S->cap_enabled && L1S->cap_default_class>=LK_CAP_DANGER) L1V_WARN("dangerous_default_with_enforce");
    if(!g_l1_admin_auth) L1V_WARN("admin_auth_disabled_compat_mode");
    if(g_l1_source_auth) { if(g_l1_token_n==0 && !g_l1_admin_auth) L1V_WARN("source_auth_without_tokens"); }
    for(int i=0;i<L1S->cap_rules_n && i<LK_L1_MAX_RULES;i++){
        L1CapRule *r=&L1S->rules[i]; if(!r->used) continue;
        char tag[64]; snprintf(tag,sizeof tag,"rule_%d",i);
        if(r->effect<0||r->effect>2){ char b[96]; snprintf(b,sizeof b,"%s_invalid_effect",tag); L1V_ERR(b); }
        if(!l1_src_kind_ok(r->src_kind)){ char b[96]; snprintf(b,sizeof b,"%s_invalid_source_kind",tag); L1V_ERR(b); }
        if(strcasecmp(r->src_kind,"any")&&strcasecmp(r->src_kind,"default")&&r->src_kind[0]&&!r->src_val[0]){ char b[96]; snprintf(b,sizeof b,"%s_empty_source",tag); L1V_ERR(b); }
        if(r->tool_group_class < -2 || r->tool_group_class > 2){ char b[96]; snprintf(b,sizeof b,"%s_invalid_tool_group",tag); L1V_ERR(b); }
        if(strcasecmp(r->src_kind,"any")&&strcasecmp(r->src_kind,"default")&&r->src_kind[0] && !g_l1_source_auth){
            char b[96]; snprintf(b,sizeof b,"%s_source_auth_legacy_headers",tag); L1V_WARN(b);
        }
        for(int j=0;j<i;j++){
            L1CapRule *q=&L1S->rules[j]; if(!q->used) continue;
            if(q->effect==r->effect && q->max_class==r->max_class && !strcmp(q->src_kind,r->src_kind) && !strcmp(q->src_val,r->src_val) && !strcmp(q->tool,r->tool) && q->tool_group_class==r->tool_group_class){
                char b[96]; snprintf(b,sizeof b,"%s_duplicate_of_%d",tag,j); L1V_WARN(b); break;
            }
        }
    }
    if(L1S->ns_count>0 && !g_l1_source_auth) L1V_WARN("namespace_not_subject_bound");
    sb_put(o,"\"ok\":"); sb_put(o,errs==0?"true":"false");
    sb_put(o,",\"errors\":["); sb_putn(o,E.p,E.len); sb_put(o,"],\"warnings\":["); sb_putn(o,Wj.p,Wj.len); sb_put(o,"]");
    sb_put(o,",\"admin_auth\":"); sb_json_str(o,g_l1_admin_auth?"bearer":"disabled");
    sb_put(o,",\"source_auth\":"); sb_json_str(o,g_l1_source_auth?"strict":"legacy");
    sb_put(o,"}");
    sb_free(&E); sb_free(&Wj);
    #undef L1V_ERR
    #undef L1V_WARN
    if(warns_out) *warns_out=warns;
    return errs;
}
static void l1_cap_status_json(SB *o){
    if(!L1S){ sb_put(o,"{\"ok\":false,\"error\":\"l1 state unavailable\"}"); return; }
    sb_put(o,"{\"ok\":true,\"version\":"); sb_json_str(o,CORE_VER);
    sb_put(o,",\"enabled\":"); sb_put(o,L1S->cap_enabled?"true":"false");
    sb_put(o,",\"enforce\":"); sb_put(o,L1S->cap_enabled?"true":"false");
    sb_put(o,",\"mode\":"); sb_json_str(o,L1S->cap_enabled?"enforce":"observe");
    sb_put(o,",\"default_class\":"); sb_json_str(o,l1_class_name((int)L1S->cap_default_class));
    sb_put(o,",\"default_class_id\":"); sb_puti(o,L1S->cap_default_class);
    sb_put(o,",\"rule_count\":"); sb_puti(o,L1S->cap_rules_n);
    sb_put(o,",\"tool_override_count\":"); sb_puti(o,L1S->cap_toolov_n);
    sb_put(o,",\"request_source\":{\"client\":"); sb_json_str(o,g_l1_client);
    sb_put(o,",\"token_fp\":"); sb_json_str(o,g_l1_token_fp);
    sb_put(o,",\"session\":"); sb_json_str(o,g_l1_session);
    sb_put(o,",\"namespace\":"); sb_json_str(o,g_l1_ns_req);
    sb_put(o,"},\"counters\":{\"checks\":"); sb_puti(o,L1S->cap_checks);
    sb_put(o,",\"allowed\":"); sb_puti(o,L1S->cap_allowed);
    sb_put(o,",\"denied\":"); sb_puti(o,L1S->cap_denied);
    sb_put(o,",\"would_deny\":"); sb_puti(o,L1S->cap_would_deny);
    sb_put(o,",\"audit_ok\":"); sb_puti(o,L1S->audit_ok);
    sb_put(o,",\"audit_errors\":"); sb_puti(o,L1S->audit_errors);
    sb_put(o,",\"namespaces\":"); sb_puti(o,L1S->ns_count);
    sb_put(o,",\"ns_quota_denied\":"); sb_puti(o,L1S->ns_quota_denied);
    sb_put(o,",\"ns_tool_denied\":"); sb_puti(o,L1S->ns_tool_denied);
    sb_put(o,",\"auth_denied\":"); sb_puti(o,L1S->auth_denied);
    sb_put(o,"},\"policy_check\":"); { SB v; sb_init(&v); l1_policy_validate_json(&v,NULL); sb_putn(o,v.p,v.len); sb_free(&v); }
    sb_put(o,",\"auth\":{\"admin\":"); sb_json_str(o,g_l1_admin_auth?"bearer":"disabled");
    sb_put(o,",\"source\":"); sb_json_str(o,g_l1_source_auth?"strict":"legacy");
    sb_put(o,",\"verified\":"); sb_put(o,g_l1_verified?"true":"false");
    sb_put(o,",\"verified_client\":"); sb_json_str(o,g_l1_verified_client);
    sb_put(o,"}");
    sb_put(o,",\"rules\":[");
    int first=1;
    for(int i=0;i<L1S->cap_rules_n && i<LK_L1_MAX_RULES;i++){
        L1CapRule *r=&L1S->rules[i]; if(!r->used) continue;
        if(!first) sb_putc(o,','); first=0;
        sb_put(o,"{\"effect\":"); sb_json_str(o,r->effect==2?"deny_all":(r->effect==1?"deny_tool":"allow"));
        sb_put(o,",\"source_kind\":"); sb_json_str(o,r->src_kind);
        sb_put(o,",\"source\":"); sb_json_str(o,r->src_val);
        sb_put(o,",\"tool\":"); sb_json_str(o,r->tool);
        sb_put(o,",\"tool_group\":"); sb_json_str(o,r->tool_group_class<0?"any":l1_class_name(r->tool_group_class));
        sb_put(o,",\"max_class\":"); sb_json_str(o,l1_class_name(r->max_class));
        sb_put(o,",\"note\":"); sb_json_str(o,r->note);
        sb_put(o,"}");
    }
    sb_put(o,"],\"tool_overrides\":[");
    first=1;
    for(int i=0;i<L1S->cap_toolov_n && i<LK_L1_MAX_TOOLOV;i++){
        L1ToolOverride *v=&L1S->toolov[i]; if(!v->used) continue;
        if(!first) sb_putc(o,','); first=0;
        sb_put(o,"{\"tool\":"); sb_json_str(o,v->tool);
        sb_put(o,",\"class\":"); sb_json_str(o,l1_class_name(v->class_id));
        sb_put(o,"}");
    }
    sb_put(o,"]}");
}
static void l1_ns_item_json(SB *o, const L1Namespace *ns){
    sb_put(o,"{\"name\":"); sb_json_str(o,ns->name);
    sb_put(o,",\"max_class\":"); sb_json_str(o,l1_class_name(ns->max_class));
    sb_put(o,",\"max_class_id\":"); sb_puti(o,ns->max_class);
    sb_put(o,",\"allow\":"); sb_json_str(o,ns->allow);
    sb_put(o,",\"deny\":"); sb_json_str(o,ns->deny);
    sb_put(o,",\"quota_calls\":"); sb_puti(o,ns->quota_calls);
    sb_put(o,",\"quota_per_min\":"); sb_puti(o,ns->quota_per_min);
    sb_put(o,",\"quota_concurrency\":"); sb_puti(o,ns->quota_concurrency);
    sb_put(o,",\"total_calls\":"); sb_puti(o,ns->total_calls);
    sb_put(o,",\"denied_calls\":"); sb_puti(o,ns->denied_calls);
    sb_put(o,",\"window_calls\":"); sb_puti(o,ns->window_calls);
    sb_put(o,",\"created_ms\":"); sb_puti(o,ns->created_ms);
    sb_put(o,"}");
}
static void l1_ns_status_json(SB *o){
    if(!L1S){ sb_put(o,"{\"ok\":false,\"error\":\"l1 state unavailable\"}"); return; }
    sb_put(o,"{\"ok\":true,\"version\":"); sb_json_str(o,CORE_VER);
    sb_put(o,",\"count\":"); sb_puti(o,L1S->ns_count);
    sb_put(o,",\"capacity\":"); sb_puti(o,LK_L1_MAX_NS);
    sb_put(o,",\"counters\":{\"created\":"); sb_puti(o,L1S->ns_created);
    sb_put(o,",\"deleted\":"); sb_puti(o,L1S->ns_deleted);
    sb_put(o,",\"quota_denied\":"); sb_puti(o,L1S->ns_quota_denied);
    sb_put(o,",\"tool_denied\":"); sb_puti(o,L1S->ns_tool_denied);
    sb_put(o,"},\"items\":[");
    int first=1;
    for(int i=0;i<LK_L1_MAX_NS;i++) if(L1S->ns[i].used){
        if(!first) sb_putc(o,','); first=0; l1_ns_item_json(o,&L1S->ns[i]);
    }
    sb_put(o,"]}");
}
static void l1_status_json(SB *o){
    sb_put(o,"{\"ok\":true,\"version\":"); sb_json_str(o,CORE_VER);
    sb_put(o,",\"capability\":");
    SB cs; sb_init(&cs); l1_cap_status_json(&cs); sb_putn(o,cs.p,cs.len); sb_free(&cs);
    sb_put(o,",\"namespaces\":"); sb_puti(o,L1S?L1S->ns_count:0);
    sb_put(o,",\"audit\":{\"path\":"); sb_json_str(o,L1S?L1S->audit_path:"");
    sb_put(o,",\"records\":"); sb_puti(o,L1S?L1S->audit_records:0);
    sb_put(o,",\"file_records\":"); sb_puti(o,L1S?L1S->audit_file_records:0);
    sb_put(o,",\"errors\":"); sb_puti(o,L1S?L1S->audit_errors:0);
    sb_put(o,",\"ok_count\":"); sb_puti(o,L1S?L1S->audit_ok:0);
    sb_put(o,",\"degraded\":"); sb_put(o,(L1S&&L1S->audit_degraded)?"true":"false");
    sb_put(o,",\"verifies\":"); sb_puti(o,L1S?L1S->audit_verifies:0);
    sb_put(o,",\"verify_fail\":"); sb_puti(o,L1S?L1S->audit_verify_fail:0);
    sb_put(o,"}");
    sb_put(o,",\"auth\":{\"admin\":"); sb_json_str(o,g_l1_admin_auth?"bearer":"disabled");
    sb_put(o,",\"source\":"); sb_json_str(o,g_l1_source_auth?"strict":"legacy");
    sb_put(o,",\"denied\":"); sb_puti(o,L1S?L1S->auth_denied:0);
    sb_put(o,"}");
    if(W){
        sb_put(o,",\"atcb\":{\"tracked\":"); sb_puti(o,W->atcb_tracked);
        sb_put(o,",\"orphan\":"); sb_puti(o,W->atcb_orphan);
        sb_put(o,",\"zombie\":"); sb_puti(o,W->atcb_zombie);
        sb_put(o,",\"transitions_total\":"); sb_puti(o,W->atcb_transitions_total);
        sb_put(o,",\"discovered_total\":"); sb_puti(o,W->atcb_discovered_total);
        sb_put(o,",\"exited_total\":"); sb_puti(o,W->atcb_exited_total);
        sb_put(o,",\"reaped_total\":"); sb_puti(o,W->atcb_reaped_total);
        sb_put(o,"}");
    }
    sb_put(o,"}");
}

/* ---------- HTTP GET 观测面 ---------- */
static void do_http_capabilities(const char *path, SB *out){ (void)path; if(!L1S){ sb_put(out,"{\"ok\":false,\"error\":\"l1 state unavailable\"}"); return; } l1_cap_status_json(out); }
/* /metrics 增量字段（始终追加在既有字段之后；不改变既有键语义） */
static void l1_put_metrics(SB *o){
    sb_put(o,",\"l1\":{\"cap_enforce\":"); sb_put(o,(L1S && L1S->cap_enabled)?"true":"false");
    sb_put(o,",\"cap_default_class\":"); sb_json_str(o,L1S?l1_class_name((int)L1S->cap_default_class):"readonly");
    sb_put(o,",\"cap_rules\":"); sb_puti(o,L1S?L1S->cap_rules_n:0);
    sb_put(o,",\"tool_overrides\":"); sb_puti(o,L1S?L1S->cap_toolov_n:0);
    sb_put(o,",\"cap_checks\":"); sb_puti(o,L1S?L1S->cap_checks:0);
    sb_put(o,",\"cap_allowed\":"); sb_puti(o,L1S?L1S->cap_allowed:0);
    sb_put(o,",\"cap_denied\":"); sb_puti(o,L1S?L1S->cap_denied:0);
    sb_put(o,",\"cap_would_deny\":"); sb_puti(o,L1S?L1S->cap_would_deny:0);
    sb_put(o,",\"audit_records\":"); sb_puti(o,L1S?L1S->audit_records:0);
    sb_put(o,",\"audit_errors\":"); sb_puti(o,L1S?L1S->audit_errors:0);
    sb_put(o,",\"audit_ok\":"); sb_puti(o,L1S?L1S->audit_ok:0);
    sb_put(o,",\"audit_degraded\":"); sb_put(o,(L1S&&L1S->audit_degraded)?"true":"false");
    sb_put(o,",\"audit_file_records\":"); sb_puti(o,L1S?L1S->audit_file_records:0);
    sb_put(o,",\"audit_verifies\":"); sb_puti(o,L1S?L1S->audit_verifies:0);
    sb_put(o,",\"audit_verify_fail\":"); sb_puti(o,L1S?L1S->audit_verify_fail:0);
    sb_put(o,",\"auth_denied\":"); sb_puti(o,L1S?L1S->auth_denied:0);
    sb_put(o,",\"auth_admin\":"); sb_json_str(o,g_l1_admin_auth?"bearer":"disabled");
    sb_put(o,",\"auth_source\":"); sb_json_str(o,g_l1_source_auth?"strict":"legacy");
    sb_put(o,",\"namespaces\":"); sb_puti(o,L1S?L1S->ns_count:0);
    sb_put(o,",\"ns_quota_denied\":"); sb_puti(o,L1S?L1S->ns_quota_denied:0);
    sb_put(o,",\"ns_tool_denied\":"); sb_puti(o,L1S?L1S->ns_tool_denied:0);
    sb_put(o,",\"quota_checks\":"); sb_puti(o,L1S?L1S->quota_checks:0);
    sb_put(o,",\"quota_allowed\":"); sb_puti(o,L1S?L1S->quota_allowed:0);
    sb_put(o,",\"quota_denied\":"); sb_puti(o,L1S?L1S->quota_denied:0);
    sb_put(o,",\"quota_rate_denied\":"); sb_puti(o,L1S?L1S->quota_rate_denied:0);
    sb_put(o,",\"quota_budget_denied\":"); sb_puti(o,L1S?L1S->quota_budget_denied:0);
    sb_put(o,",\"quota_concurrency_denied\":"); sb_puti(o,L1S?L1S->quota_concurrency_denied:0);
    sb_put(o,",\"quota_rules\":"); sb_puti(o,L1S?L1S->quota_rules_n:0);
    sb_put(o,",\"quota_active\":"); sb_puti(o,l1_active_slots_used());
    sb_put(o,",\"auth_role_denied\":"); sb_puti(o,L1S?L1S->auth_role_denied:0);
    sb_put(o,",\"auth_revoked_denied\":"); sb_puti(o,L1S?L1S->auth_revoked_denied:0);
    sb_put(o,",\"auth_expired_denied\":"); sb_puti(o,L1S?L1S->auth_expired_denied:0);
    sb_put(o,",\"auth_client_tool_denied\":"); sb_puti(o,L1S?L1S->auth_client_tool_denied:0);
    sb_put(o,",\"anon_calls\":"); sb_puti(o,L1S?L1S->anon_calls:0);
    sb_put(o,",\"anon_denied\":"); sb_puti(o,L1S?L1S->anon_denied:0);
    sb_put(o,",\"sensitive_path_denied\":"); sb_puti(o,L1S?L1S->sensitive_path_denied:0);
    sb_put(o,",\"anon_ro_allowed\":"); sb_put(o,g_l1_allow_anon_ro?"true":"false");
    sb_put(o,",\"client_ro_whitelist\":"); sb_puti(o,(long)l1_client_ro_count());
    sb_put(o,",\"token_lifecycle\":{\"file_ttl\":true,\"admin_rotate\":true,\"file_rotate\":\"hot\",\"file_rotate_scope\":\"all_credentials\",\"revoke_scope\":\"all_credentials\",\"ttl_scope\":\"all_credentials\",\"env_revoke\":true,\"env_ttl\":true,\"env_rotate\":\"hot\",\"env_rotate_scope\":\"all_credentials\",\"override_file\":\"token_override.conf\"}");
    sb_put(o,",\"auth_role\":"); sb_puti(o,g_l1_role);
    sb_put(o,",\"auth_required\":"); sb_put(o,g_l1_auth_required?"true":"false");
    sb_put(o,",\"auth_admin_file\":"); sb_json_str(o,g_l1_admin_file_state);
    sb_put(o,",\"auth_client_file\":"); sb_json_str(o,g_l1_client_file_state);
    sb_put(o,",\"auth_cred_tokens\":"); sb_puti(o,g_l1_cred_n);
    sb_put(o,",\"auth_token_file_reloads\":"); sb_puti(o,g_l1_token_file_reloads);
    sb_put(o,",\"atcb_tracked\":"); sb_puti(o,W?W->atcb_tracked:0);
    sb_put(o,",\"atcb_retained\":"); sb_puti(o,W?W->atcb_retained:0);
    sb_put(o,",\"atcb_orphan\":"); sb_puti(o,W?W->atcb_orphan:0);
    sb_put(o,",\"atcb_transitions_total\":"); sb_puti(o,W?W->atcb_transitions_total:0);
    sb_put(o,",\"atcb_evictions_total\":"); sb_puti(o,W?W->atcb_evictions_total:0);
    sb_put(o,",\"bpf_stale_events\":"); sb_puti(o,W?W->bpf_stale_events:0);
    sb_put(o,",\"bpf_reconciled_events\":"); sb_puti(o,W?W->bpf_reconciled_events:0);
    sb_put(o,",\"bpf_pid_mismatch\":"); sb_puti(o,W?W->bpf_pid_mismatch:0);
    sb_put(o,",\"l2_policy_enabled\":"); sb_put(o,(W&&W->policy_enabled)?"true":"false");
    sb_put(o,",\"l2_policy_mask\":"); sb_puti(o,W?W->policy_mask:0);
    sb_put(o,",\"l2_events_total\":"); sb_puti(o,W?W->l2_total:0);
    sb_put(o,",\"l2_matched\":"); sb_puti(o,W?W->l2_matched:0);
    sb_put(o,",\"l2_would_freeze\":"); sb_puti(o,W?W->l2_would:0);
    sb_put(o,",\"l2_unowned\":"); sb_puti(o,W?W->l2_unowned:0);
    sb_put(o,",\"l2_cap_deny\":"); sb_puti(o,W?W->l2_cap_deny:0);
    sb_put(o,",\"atcb_flagged_stale\":"); sb_puti(o,W?W->atcb_flagged_stale:0);
    sb_put(o,",\"atcb_zombie_reaped\":"); sb_puti(o,W?W->atcb_zombie_reaped:0);
    sb_put(o,",\"atcb_orphan_cleaned\":"); sb_puti(o,W?W->atcb_orphan_cleaned:0);
    sb_put(o,",\"atcb_recon_checks\":"); sb_puti(o,W?W->atcb_recon_checks:0);
    sb_put(o,",\"atcb_recon_mismatch\":"); sb_puti(o,W?W->atcb_recon_mismatch:0);
    sb_put(o,",\"atcb_pid_reuse\":"); sb_puti(o,W?W->atcb_pid_reuse:0);
    sb_put(o,",\"bpf_untracked_events\":"); sb_puti(o,W?W->bpf_untracked_events:0);
    sb_put(o,",\"bpf_ktime_stale_events\":"); sb_puti(o,W?W->bpf_ktime_stale_events:0);
    sb_put(o,",\"atcb_pids_dropped_total\":"); sb_puti(o,W?W->pids_dropped_total:0);
    sb_put(o,",\"watch_audit_rotations\":"); sb_puti(o,W?W->audit_rotations:0);
    sb_put(o,",\"kills\":"); sb_puti(o,W?W->kills:0);
    sb_put(o,",\"l2exec\":{\"enabled\":"); sb_put(o,(L1S&&L1S->l2exec_enabled)?"true":"false");
    sb_put(o,",\"hits\":"); sb_puti(o,L1S?L1S->l2exec_hits:0);
    sb_put(o,",\"observe\":"); sb_puti(o,L1S?L1S->l2exec_observe:0);
    sb_put(o,",\"applied\":"); sb_puti(o,L1S?L1S->l2exec_applied:0);
    sb_put(o,",\"denied\":"); sb_puti(o,L1S?L1S->l2exec_denied:0);
    sb_put(o,",\"throttled\":"); sb_puti(o,L1S?L1S->l2exec_throttled:0);
    sb_put(o,",\"throttle_denied\":"); sb_puti(o,L1S?L1S->l2exec_throttle_denied:0);
    sb_put(o,",\"revoked\":"); sb_puti(o,L1S?L1S->l2exec_revoked:0);
    sb_put(o,",\"quarantined\":"); sb_puti(o,L1S?L1S->l2exec_quarantined:0);
    sb_put(o,",\"whitelist_denied\":"); sb_puti(o,L1S?L1S->l2exec_whitelist_denied:0);
    sb_put(o,",\"kills\":0}}");
}
static void do_http_namespaces(const char *path, SB *out){ (void)path; if(!L1S){ sb_put(out,"{\"ok\":false,\"error\":\"l1 state unavailable\"}"); return; } l1_ns_status_json(out); }
static void do_http_l1(const char *path, SB *out){ (void)path; l1_status_json(out); }
static void do_http_audit_verify(const char *path, SB *out){
    char eh[80]="", sq[32]="";
    l1_query_param(path,"expect_hash",eh,sizeof eh);
    l1_query_param(path,"expect_seq",sq,sizeof sq);
    long es=-1;
    if(sq[0]){ char *ep=NULL; long v=strtol(sq,&ep,10); if(!ep || *ep || v<0){ sb_put(out,"{\"ok\":false,\"error\":\"bad_expect_seq\"}"); return; } es=v; }
    l1_audit_verify_json(out,eh,es);
}
static void do_http_audit_head(const char *path, SB *out){ (void)path; l1_audit_head_json(out); }
static void do_http_audit(const char *path, SB *out){
    (void)path;
    if(!L1S){ sb_put(out,"{\"ok\":false,\"error\":\"l1 state unavailable\"}"); return; }
    sb_put(out,"{\"ok\":true,\"version\":"); sb_json_str(out,CORE_VER);
    sb_put(out,",\"path\":"); sb_json_str(out,L1S->audit_path);
    sb_put(out,",\"records\":"); sb_puti(out,L1S->audit_records);
    sb_put(out,",\"file_records\":"); sb_puti(out,L1S->audit_file_records);
    sb_put(out,",\"errors\":"); sb_puti(out,L1S->audit_errors);
    sb_put(out,",\"ok_count\":"); sb_puti(out,L1S->audit_ok);
    sb_put(out,",\"degraded\":"); sb_put(out,L1S->audit_degraded?"true":"false");
    sb_put(out,",\"verifies\":"); sb_puti(out,L1S->audit_verifies);
    sb_put(out,",\"verify_fail\":"); sb_puti(out,L1S->audit_verify_fail);
    sb_put(out,",\"verify_hint\":\"GET /audit/verify?expect_seq=N&expect_hash=<hex>\"}");
}
static int l1_http_path_protected(const char *p){
    if(!p) return 0;
    static const char *pre[]={"/capabilities","/namespaces","/audit","/atcb","/l1","/quota","/tokens","/l2","/sandbox",NULL};
    for(int i=0;pre[i];i++){
        size_t n=strlen(pre[i]);
        if(!strncmp(p,pre[i],n) && (p[n]==0 || p[n]=='?' || p[n]=='/')) return 1;
    }
    return 0;
}
static int l1_method_needs_admin(const char *m){
    if(!m) return 0;
    /* v1.32: every kernel/* management method is explicitly role-gated (no implicit client/anonymous access). */
    if(!strncmp(m,"kernel/",7)) return 1;
    return 0;
}

/* ---------- MCP 管理方法 ---------- */
static void l1_res_obj(const char *body, size_t blen, const char **sc, size_t *sn){
    const char *e=body+blen, *pv=NULL, *av=NULL; size_t pl=0, al=0;
    *sc=body; *sn=blen;
    if(json_find(body,e,"params",&pv,&pl)){
        *sc=pv; *sn=pl;
        if(json_find(pv,pv+pl,"arguments",&av,&al)){ *sc=av; *sn=al; }
    }
}
static void l1_err(SB *out, const char *idraw, int code, const char *msg){
    sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,(idraw&&*idraw)?idraw:"null");
    sb_put(out,",\"error\":{\"code\":"); sb_puti(out,code); sb_put(out,",\"message\":"); sb_json_str(out,msg); sb_put(out,"}}");
}
static void l1_reply_obj(SB *out, const char *idraw, const char *json){
    sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,(idraw&&*idraw)?idraw:"null");
    sb_put(out,",\"result\":"); sb_put(out,json); sb_put(out,"}");
}
static void do_kernel_capability(const char *body, size_t blen, SB *out, const char *idraw){
    if(!L1S){ l1_err(out,idraw,-32000,"kernel/capability: state unavailable"); return; }
    const char *sc=body; size_t sn=blen; l1_res_obj(body,blen,&sc,&sn);
    const char *e=sc+sn;
    char action[32]="status"; json_str(sc,e,"action",action,sizeof action);
    if(!action[0]) json_str(body,body+blen,"action",action,sizeof action);
    if(!action[0]) snprintf(action,sizeof action,"status");
    if(!strcmp(action,"status")||!strcmp(action,"list")){
        SB r; sb_init(&r); l1_cap_status_json(&r); l1_reply_obj(out,idraw,r.p); sb_free(&r); return;
    }
    if(!strcmp(action,"validate")){
        SB r; sb_init(&r); sb_put(&r,"{\"policy_check\":"); l1_policy_validate_json(&r,NULL); sb_put(&r,"}");
        l1_reply_obj(out,idraw,r.p); sb_free(&r); return;
    }
    if(!strcmp(action,"check")){
        char tool[160]=""; json_str(sc,e,"tool",tool,sizeof tool);
        if(!tool[0]) json_str(sc,e,"name",tool,sizeof tool);
        if(!tool[0]){ l1_err(out,idraw,-32602,"kernel/capability check: missing tool"); return; }
        int cls=0, grant=0; char reason[160]=""; int allow=l1_cap_eval(tool,&cls,&grant,reason,sizeof reason);
        SB r; sb_init(&r);
        sb_put(&r,"{\"ok\":true,\"tool\":"); sb_json_str(&r,tool);
        sb_put(&r,",\"class\":"); sb_json_str(&r,l1_class_name(cls));
        sb_put(&r,",\"grant\":"); sb_json_str(&r,l1_class_name(grant));
        sb_put(&r,",\"would_allow\":"); sb_put(&r,allow?"true":"false");
        sb_put(&r,",\"enforce\":"); sb_put(&r,L1S->cap_enabled?"true":"false");
        sb_put(&r,",\"reason\":"); sb_json_str(&r,reason);
        sb_put(&r,",\"source\":{\"client\":"); sb_json_str(&r,g_l1_client);
        sb_put(&r,",\"token_fp\":"); sb_json_str(&r,g_l1_token_fp);
        sb_put(&r,",\"session\":"); sb_json_str(&r,g_l1_session);
        sb_put(&r,",\"namespace\":"); sb_json_str(&r,g_l1_ns_req); sb_put(&r,"}}");
        l1_reply_obj(out,idraw,r.p); sb_free(&r); return;
    }
    if(!strcmp(action,"set_enforce")||!strcmp(action,"set_mode")){
        int en=-1; char md[32]=""; char ev[32]="";
        if(json_str(sc,e,"mode",md,sizeof md) && md[0]){
            if(!strcasecmp(md,"enforce")||!strcmp(md,"1")) en=1;
            else if(!strcasecmp(md,"observe")||!strcmp(md,"0")) en=0;
        }
        int bv=-1;
        if(en<0 && l1_json_bool(sc,e,"enabled",&bv)) en=bv;
        if(en<0 && json_str(sc,e,"enabled",ev,sizeof ev) && ev[0]){
            if(!strcasecmp(ev,"true")||!strcmp(ev,"1")||!strcasecmp(ev,"yes")) en=1;
            else if(!strcasecmp(ev,"false")||!strcmp(ev,"0")||!strcasecmp(ev,"no")) en=0;
        }
        if(en<0) en=json_int(sc,e,"enabled",-1);
        if(en<0){ l1_err(out,idraw,-32602,"kernel/capability: mode/enabled required (observe|enforce)"); return; }
        int force=0; l1_json_bool(sc,e,"force",&force);
        if(en==1 && !force){
            SB vchk; sb_init(&vchk); int verr=l1_policy_validate_json(&vchk,NULL); sb_free(&vchk);
            if(verr>0){ l1_err(out,idraw,-32003,"kernel/capability: policy validation failed; pass force=true to override"); return; }
        }
        int old=(int)L1S->cap_enabled; __sync_lock_test_and_set(&L1S->cap_enabled,(long)en);
        char det[96]; snprintf(det,sizeof det,"%s->%s",old?"enforce":"observe",en?"enforce":"observe");
        l1_audit_append("policy","","", "changed","set_enforce",det);
        SB r; sb_init(&r); l1_cap_status_json(&r); l1_reply_obj(out,idraw,r.p); sb_free(&r); return;
    }
    if(!strcmp(action,"set_default")){
        char cl[32]=""; if(!json_str(sc,e,"class",cl,sizeof cl) || !cl[0]) json_str(sc,e,"max_class",cl,sizeof cl);
        if(!cl[0]){ l1_err(out,idraw,-32602,"kernel/capability: class required"); return; }
        int nc=l1_parse_class(cl,-1); if(nc<0){ l1_err(out,idraw,-32602,"kernel/capability: bad class"); return; }
        int old=(int)L1S->cap_default_class; __sync_lock_test_and_set(&L1S->cap_default_class,(long)nc);
        char det[96]; snprintf(det,sizeof det,"%s->%s",l1_class_name(old),l1_class_name(nc));
        l1_audit_append("policy","","","changed","set_default",det);
        SB r; sb_init(&r); l1_cap_status_json(&r); l1_reply_obj(out,idraw,r.p); sb_free(&r); return;
    }
    if(!strcmp(action,"add_rule")){
        char eff[32]="allow", sk[24]="any", sv[64]="", tool[128]="", cls[32]="readonly", note[64]="", grp[16]="";
        json_str(sc,e,"effect",eff,sizeof eff);
        json_str(sc,e,"source_kind",sk,sizeof sk); json_str(sc,e,"source",sv,sizeof sv);
        json_str(sc,e,"tool",tool,sizeof tool); json_str(sc,e,"class",cls,sizeof cls); json_str(sc,e,"max_class",cls,sizeof cls);
        json_str(sc,e,"tool_group",grp,sizeof grp); json_str(sc,e,"note",note,sizeof note);
        int effect=-1;
        if(!strcasecmp(eff,"deny")||!strcasecmp(eff,"deny_tool")) effect=1;
        else if(!strcasecmp(eff,"deny_all")) effect=2;
        else if(!strcasecmp(eff,"allow")) effect=0;
        else { l1_err(out,idraw,-32602,"kernel/capability: effect must be allow|deny|deny_all"); return; }
        if(!l1_src_kind_ok(sk[0]?sk:"any")){ l1_err(out,idraw,-32602,"kernel/capability: source_kind must be any|client|token|session"); return; }
        if(sk[0] && strcasecmp(sk,"any") && strcasecmp(sk,"default") && !sv[0]){ l1_err(out,idraw,-32602,"kernel/capability: source required for client|token|session rule"); return; }
        int mc=l1_parse_class(cls,-1); if(mc<0){ l1_err(out,idraw,-32602,"kernel/capability: bad class"); return; }
        int gc=l1_parse_group(grp[0]?grp:"");
        if(gc==-1){ l1_err(out,idraw,-32602,"kernel/capability: bad tool_group"); return; }
        int slot=-1;
        for(int i=0;i<LK_L1_MAX_RULES;i++) if(!L1S->rules[i].used){ slot=i; break; }
        if(slot<0){ l1_err(out,idraw,-32001,"kernel/capability: rule table full"); return; }
        while(__sync_lock_test_and_set(&L1S->ns_lock,1)) sched_yield();
        L1CapRule *r=&L1S->rules[slot]; memset(r,0,sizeof *r);
        r->effect=effect; r->max_class=mc; r->tool_group_class=gc;
        snprintf(r->src_kind,sizeof r->src_kind,"%s",sk[0]?sk:"any");
        snprintf(r->src_val,sizeof r->src_val,"%s",sv);
        snprintf(r->tool,sizeof r->tool,"%s",tool);
        snprintf(r->tool_group,sizeof r->tool_group,"%s",gc>=0?l1_class_name(gc):"any");
        r->created_ms=wall_ms(); snprintf(r->note,sizeof r->note,"%s",note);
        r->used=1;
        if(slot+1>(int)L1S->cap_rules_n) L1S->cap_rules_n=slot+1;
        __sync_lock_release(&L1S->ns_lock);
        char det[200]; snprintf(det,sizeof det,"slot=%d effect=%s src=%s:%s tool=%s group=%s class=%s note=%s",slot,eff,r->src_kind,r->src_val,r->tool,r->tool_group,l1_class_name(r->max_class),r->note);
        l1_audit_append("policy",r->tool,l1_class_name(r->max_class),"changed","add_rule",det);
        SB rj; sb_init(&rj); l1_cap_status_json(&rj); l1_reply_obj(out,idraw,rj.p); sb_free(&rj); return;
    }
    if(!strcmp(action,"clear_rules")){
        while(__sync_lock_test_and_set(&L1S->ns_lock,1)) sched_yield();
        memset(L1S->rules,0,sizeof L1S->rules); L1S->cap_rules_n=0;
        __sync_lock_release(&L1S->ns_lock);
        l1_audit_append("policy","","","changed","clear_rules","all source/tool rules cleared");
        SB r; sb_init(&r); l1_cap_status_json(&r); l1_reply_obj(out,idraw,r.p); sb_free(&r); return;
    }
    if(!strcmp(action,"set_tool_class")){
        char tool[160]="", cls[32]=""; json_str(sc,e,"tool",tool,sizeof tool); if(!tool[0]) json_str(sc,e,"name",tool,sizeof tool);
        json_str(sc,e,"class",cls,sizeof cls);
        if(!tool[0]||!cls[0]){ l1_err(out,idraw,-32602,"kernel/capability: tool and class required"); return; }
        int nc=l1_parse_class(cls,-1); if(nc<0){ l1_err(out,idraw,-32602,"kernel/capability: bad class"); return; }
        int found=-1;
        for(int i=0;i<LK_L1_MAX_TOOLOV;i++) if(L1S->toolov[i].used && !strcmp(L1S->toolov[i].tool,tool)){ found=i; break; }
        if(found<0){ for(int i=0;i<LK_L1_MAX_TOOLOV;i++) if(!L1S->toolov[i].used){ found=i; break; } }
        if(found<0){ l1_err(out,idraw,-32001,"kernel/capability: tool override table full"); return; }
        L1S->toolov[found].used=1; snprintf(L1S->toolov[found].tool,sizeof L1S->toolov[found].tool,"%s",tool);
        L1S->toolov[found].class_id=nc;
        int maxn=found+1; if(maxn>(int)L1S->cap_toolov_n) L1S->cap_toolov_n=maxn;
        char det[128]; snprintf(det,sizeof det,"tool=%s class=%s",tool,l1_class_name(nc));
        l1_audit_append("policy",tool,l1_class_name(nc),"changed","set_tool_class",det);
        SB r; sb_init(&r); l1_cap_status_json(&r); l1_reply_obj(out,idraw,r.p); sb_free(&r); return;
    }
    if(!strcmp(action,"clear_tool_classes")){
        while(__sync_lock_test_and_set(&L1S->ns_lock,1)) sched_yield();
        memset(L1S->toolov,0,sizeof L1S->toolov); L1S->cap_toolov_n=0;
        __sync_lock_release(&L1S->ns_lock);
        l1_audit_append("policy","","","changed","clear_tool_classes","all tool overrides cleared");
        SB r; sb_init(&r); l1_cap_status_json(&r); l1_reply_obj(out,idraw,r.p); sb_free(&r); return;
    }
    l1_err(out,idraw,-32602,"kernel/capability: unknown action (status|check|validate|set_enforce|set_mode|set_default|add_rule|clear_rules|set_tool_class|clear_tool_classes)");
}
static void do_kernel_namespace(const char *body, size_t blen, SB *out, const char *idraw){
    if(!L1S){ l1_err(out,idraw,-32000,"kernel/namespace: state unavailable"); return; }
    const char *sc=body; size_t sn=blen; l1_res_obj(body,blen,&sc,&sn);
    const char *e=sc+sn;
    char action[32]="list"; json_str(sc,e,"action",action,sizeof action);
    if(!action[0]) json_str(body,body+blen,"action",action,sizeof action);
    if(!action[0]) snprintf(action,sizeof action,"list");
    if(!strcmp(action,"list")||!strcmp(action,"status")){
        SB r; sb_init(&r); l1_ns_status_json(&r); l1_reply_obj(out,idraw,r.p); sb_free(&r); return;
    }
    char name[48]=""; json_str(sc,e,"name",name,sizeof name); json_str(sc,e,"namespace",name,sizeof name);
    if(!strcmp(action,"get")){
        if(!name[0]){ l1_err(out,idraw,-32602,"kernel/namespace get: name required"); return; }
        L1Namespace *ns=l1_ns_find(name);
        if(!ns){ l1_err(out,idraw,-32004,"kernel/namespace: not found"); return; }
        SB r; sb_init(&r); sb_put(&r,"{\"ok\":true,\"item\":"); l1_ns_item_json(&r,ns); sb_put(&r,"}");
        l1_reply_obj(out,idraw,r.p); sb_free(&r); return;
    }
    if(!strcmp(action,"create")){
        if(!name[0]){ l1_err(out,idraw,-32602,"kernel/namespace create: name required"); return; }
        if(!l1_ns_name_ok(name)){ l1_err(out,idraw,-32602,"kernel/namespace create: invalid name (allowed [A-Za-z0-9_.:-], <=47)"); return; }
        if(l1_ns_find(name)){ l1_err(out,idraw,-32000,"kernel/namespace: already exists"); return; }
        int slot=-1; for(int i=0;i<LK_L1_MAX_NS;i++) if(!L1S->ns[i].used){ slot=i; break; }
        if(slot<0){ l1_err(out,idraw,-32001,"kernel/namespace: table full"); return; }
        char cls[32]=""; int has_cls=json_str(sc,e,"max_class",cls,sizeof cls);
        int nc=LK_CAP_RO; /* v1.20 F-10: 新建缺省最小权限 readonly */
        if(has_cls && cls[0]){ nc=l1_parse_class(cls,-1); if(nc<0){ l1_err(out,idraw,-32602,"kernel/namespace create: bad max_class"); return; } }
        L1Namespace *ns=&L1S->ns[slot]; memset(ns,0,sizeof *ns); ns->used=1;
        snprintf(ns->name,sizeof ns->name,"%s",name); ns->created_ms=wall_ms();
        ns->max_class=nc;
        char tmp[512]=""; if(json_str(sc,e,"allow",tmp,sizeof tmp)||json_str(sc,e,"tools_allow",tmp,sizeof tmp)) snprintf(ns->allow,sizeof ns->allow,"%s",tmp);
        tmp[0]=0; if(json_str(sc,e,"deny",tmp,sizeof tmp)||json_str(sc,e,"tools_deny",tmp,sizeof tmp)) snprintf(ns->deny,sizeof ns->deny,"%s",tmp);
        ns->quota_calls=json_int(sc,e,"quota_calls",0); if(ns->quota_calls<0) ns->quota_calls=0;
        ns->quota_per_min=json_int(sc,e,"quota_per_min",0); if(ns->quota_per_min<0) ns->quota_per_min=0;
        ns->quota_concurrency=json_int(sc,e,"quota_concurrency",0); if(ns->quota_concurrency<0) ns->quota_concurrency=0;
        L1S->ns_count++;
        __sync_fetch_and_add(&L1S->ns_created,1);
        char det[288]; snprintf(det,sizeof det,"create name=%s max_class=%s quota_calls=%ld quota_per_min=%ld quota_concurrency=%ld",ns->name,l1_class_name(ns->max_class),ns->quota_calls,ns->quota_per_min,ns->quota_concurrency);
        l1_audit_append("namespace",ns->name,l1_class_name(ns->max_class),"changed","create",det);
        SB r; sb_init(&r); sb_put(&r,"{\"ok\":true,\"item\":"); l1_ns_item_json(&r,ns); sb_put(&r,"}");
        l1_reply_obj(out,idraw,r.p); sb_free(&r); return;
    }
    if(!strcmp(action,"update")){
        if(!name[0]){ l1_err(out,idraw,-32602,"kernel/namespace update: name required"); return; }
        L1Namespace *ns=l1_ns_find(name);
        if(!ns){ l1_err(out,idraw,-32004,"kernel/namespace: not found"); return; }
        char old_cls[24], old_allow[64], old_deny[64]; long old_qc=ns->quota_calls, old_qpm=ns->quota_per_min, old_qcc=ns->quota_concurrency;
        snprintf(old_cls,sizeof old_cls,"%s",l1_class_name(ns->max_class));
        snprintf(old_allow,sizeof old_allow,"%.48s",ns->allow); snprintf(old_deny,sizeof old_deny,"%.32s",ns->deny);
        char tmp[512]=""; char cls[32]="";
        if(json_str(sc,e,"max_class",cls,sizeof cls) && cls[0]){
            int nc=l1_parse_class(cls,-1); if(nc<0){ l1_err(out,idraw,-32602,"kernel/namespace update: bad max_class"); return; }
            ns->max_class=nc;
        }
        if(json_str(sc,e,"allow",tmp,sizeof tmp)||json_str(sc,e,"tools_allow",tmp,sizeof tmp)) snprintf(ns->allow,sizeof ns->allow,"%s",tmp);
        tmp[0]=0; if(json_str(sc,e,"deny",tmp,sizeof tmp)||json_str(sc,e,"tools_deny",tmp,sizeof tmp)) snprintf(ns->deny,sizeof ns->deny,"%s",tmp);
        if(l1_json_present(sc,e,"quota_calls")) ns->quota_calls=(long)json_int(sc,e,"quota_calls",(int)ns->quota_calls);
        if(l1_json_present(sc,e,"quota_per_min")) ns->quota_per_min=(long)json_int(sc,e,"quota_per_min",(int)ns->quota_per_min);
        if(l1_json_present(sc,e,"quota_concurrency")) ns->quota_concurrency=(long)json_int(sc,e,"quota_concurrency",(int)ns->quota_concurrency);
        if(ns->quota_calls<0) ns->quota_calls=0; if(ns->quota_per_min<0) ns->quota_per_min=0; if(ns->quota_concurrency<0) ns->quota_concurrency=0;
        char det[320]; snprintf(det,sizeof det,"old[max=%s,allow=%.48s,deny=%.32s,qc=%ld,qpm=%ld,qcc=%ld] new[max=%s,allow=%.48s,deny=%.32s,qc=%ld,qpm=%ld,qcc=%ld]",
            old_cls,old_allow,old_deny,old_qc,old_qpm,old_qcc,l1_class_name(ns->max_class),ns->allow,ns->deny,ns->quota_calls,ns->quota_per_min,ns->quota_concurrency);
        l1_audit_append("namespace",ns->name,l1_class_name(ns->max_class),"changed","update",det);
        SB r; sb_init(&r); sb_put(&r,"{\"ok\":true,\"item\":"); l1_ns_item_json(&r,ns); sb_put(&r,"}");
        l1_reply_obj(out,idraw,r.p); sb_free(&r); return;
    }
    if(!strcmp(action,"delete")){
        if(!name[0]){ l1_err(out,idraw,-32602,"kernel/namespace delete: name required"); return; }
        L1Namespace *ns=l1_ns_find(name);
        if(!ns){ l1_err(out,idraw,-32004,"kernel/namespace: not found"); return; }
        char nm[48]; snprintf(nm,sizeof nm,"%s",ns->name);
        memset(ns,0,sizeof *ns); if(L1S->ns_count>0) L1S->ns_count--;
        __sync_fetch_and_add(&L1S->ns_deleted,1);
        l1_audit_append("namespace",nm,"","changed","delete","namespace deleted");
        SB r; sb_init(&r); sb_put(&r,"{\"ok\":true,\"deleted\":"); sb_json_str(&r,nm); sb_put(&r,"}");
        l1_reply_obj(out,idraw,r.p); sb_free(&r); return;
    }
    l1_err(out,idraw,-32602,"kernel/namespace: unknown action (list|get|create|update|delete)");
}
/* v1.24: client/readonly 工具只读白名单（默认拒绝；仅分级判定为 readonly 的工具放行，漏判即拒绝） */
static int l1_client_tool_allowed(const char *name){
    if(!name || !*name) return 0;
    if(!L1S) return 0;
    int cls=l1_tool_class_name(name);
    return cls==LK_CAP_RO;
}
static int l1_client_ro_count(void){
    int n=0;
    for(int i=0;i<TN;i++) if(l1_tool_class_tool(&TL[i])==LK_CAP_RO) n++;
    return n;
}
static void l1_tokens_json(SB *o){
    if(!L1S){ sb_put(o,"{\"ok\":false,\"error\":\"l1 state unavailable\"}"); return; }
    sb_put(o,"{\"ok\":true,\"version\":"); sb_json_str(o,CORE_VER);
    sb_put(o,",\"auth_admin\":"); sb_json_str(o,g_l1_admin_auth?"bearer":"disabled");
    sb_put(o,",\"auth_required\":"); sb_put(o,g_l1_auth_required?"true":"false");
    sb_put(o,",\"admin_file\":"); sb_json_str(o,g_l1_admin_file_state);
    sb_put(o,",\"client_file\":"); sb_json_str(o,g_l1_client_file_state);
    sb_put(o,",\"token_file_reloads\":"); sb_puti(o,g_l1_token_file_reloads);
    sb_put(o,",\"counters\":{\"auth_denied\":"); sb_puti(o,L1S->auth_denied);
    sb_put(o,",\"auth_role_denied\":"); sb_puti(o,L1S->auth_role_denied);
    sb_put(o,",\"auth_revoked_denied\":"); sb_puti(o,L1S->auth_revoked_denied);
    sb_put(o,",\"auth_expired_denied\":"); sb_puti(o,L1S->auth_expired_denied);
    sb_put(o,",\"auth_client_tool_denied\":"); sb_puti(o,L1S->auth_client_tool_denied);
    sb_put(o,",\"anon_calls\":"); sb_puti(o,L1S->anon_calls);
    sb_put(o,",\"anon_denied\":"); sb_puti(o,L1S->anon_denied);
    sb_put(o,",\"sensitive_path_denied\":"); sb_puti(o,L1S->sensitive_path_denied);
    sb_put(o,"},\"lifecycle\":{\"file_ttl\":true,\"file_created_expires\":true,\"admin_rotate\":true,\"file_rotate\":\"hot\",\"file_rotate_scope\":\"all_credentials\",\"revoke_scope\":\"all_credentials\",\"ttl_scope\":\"all_credentials\",\"env_revoke\":true,\"env_ttl\":true,\"env_rotate\":\"hot\",\"env_rotate_scope\":\"all_credentials\",\"override_file\":\"token_override.conf\"},\"client_ro_whitelist\":"); sb_puti(o,(long)l1_client_ro_count());
    sb_put(o,",\"tokens\":[");
    int first=1;
    if(g_l1_admin_token[0]){
        char h[65]; l1_sha256_hex(g_l1_admin_token,strlen(g_l1_admin_token),h);
        sb_put(o,"{\"name\":\"admin\",\"role\":\"admin\",\"role_id\":2,\"source\":"); sb_json_str(o,g_l1_admin_file_state); sb_put(o,",\"fp\":"); sb_json_str(o,h);
        sb_put(o,",\"created_ms\":"); sb_puti(o,(long)g_l1_admin_created_ms); sb_put(o,",\"expires_ms\":"); sb_puti(o,(long)g_l1_admin_expires_ms); sb_put(o,",\"ttl_ms\":"); sb_puti(o,(long)g_l1_admin_ttl_ms);
        sb_put(o,",\"expired\":"); sb_put(o,(g_l1_admin_expires_ms>0 && (long long)now_ms()>g_l1_admin_expires_ms)?"true":"false");
        sb_put(o,",\"revoked\":"); sb_put(o,l1_token_revoked(g_l1_admin_token)?"true":"false"); sb_put(o,"}"); first=0;
    }
    for(int i=0;i<g_l1_token_n;i++){
        if(!first) sb_putc(o,','); first=0;
        char h[65]; l1_sha256_hex(g_l1_token_vals[i],strlen(g_l1_token_vals[i]),h);
        sb_put(o,"{\"name\":"); sb_json_str(o,g_l1_token_names[i]);
        sb_put(o,",\"role\":\"client\",\"role_id\":0,\"source\":\"env\",\"fp\":"); sb_json_str(o,h);
        sb_put(o,",\"created_ms\":"); sb_puti(o,(long)g_l1_tok_created_ms[i]); sb_put(o,",\"expires_ms\":"); sb_puti(o,(long)g_l1_tok_expires_ms[i]); sb_put(o,",\"ttl_ms\":"); sb_puti(o,(long)g_l1_tok_ttl_ms[i]);
        sb_put(o,",\"expired\":"); sb_put(o,(g_l1_tok_expires_ms[i]>0 && (long long)now_ms()>g_l1_tok_expires_ms[i])?"true":"false");
        sb_put(o,",\"revoked\":"); sb_put(o,l1_token_revoked(g_l1_token_vals[i])?"true":"false"); sb_put(o,"}");
    }
    for(int i=0;i<g_l1_cred_n;i++){
        if(!first) sb_putc(o,','); first=0;
        char h[65]; l1_sha256_hex(g_l1_creds[i].val,strlen(g_l1_creds[i].val),h);
        sb_put(o,"{\"name\":"); sb_json_str(o,g_l1_creds[i].name);
        sb_put(o,",\"role\":"); sb_json_str(o,g_l1_creds[i].role==2?"admin":(g_l1_creds[i].role==1?"readonly":"client"));
        sb_put(o,",\"role_id\":"); sb_puti(o,g_l1_creds[i].role);
        sb_put(o,",\"source\":\"file/env\",\"fp\":"); sb_json_str(o,h);
        sb_put(o,",\"created_ms\":"); sb_puti(o,(long)g_l1_creds[i].created_ms); sb_put(o,",\"expires_ms\":"); sb_puti(o,(long)g_l1_creds[i].expires_ms); sb_put(o,",\"ttl_ms\":"); sb_puti(o,(long)g_l1_creds[i].ttl_ms);
        sb_put(o,",\"expired\":"); sb_put(o,(g_l1_creds[i].expires_ms>0 && (long long)now_ms()>g_l1_creds[i].expires_ms)?"true":"false");
        sb_put(o,",\"revoked\":"); sb_put(o,l1_token_revoked(g_l1_creds[i].val)?"true":"false"); sb_put(o,"}");
    }
    sb_put(o,"]}");
}

/* v1.35.0: atomic rewrite of file client token (.l1_client_tokens, mode 0600) and
 * optional sync of slimproxy .tokens.json "write" slot so the rotated client works on
 * 8791/8792/8798 without restart (mtime hot reload). Never writes plaintext to audit. */
static int l1_write_tmp_rename(const char *path, const char *data, size_t len){
    char tmp[420]; snprintf(tmp,sizeof tmp,"%s.tmp.%d.%ld",path,(int)getpid(),(long)now_ms());
    int fd=open(tmp,O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC|O_NOFOLLOW,0600);
    if(fd<0) return -1;
    int err=0;
    size_t off=0;
    while(off<len){ ssize_t w=write(fd,data+off,len-off); if(w<0){ if(errno==EINTR) continue; err=1; break; } if(w==0){ err=1; break; } off+=(size_t)w; }
    if(!err && fsync(fd)<0) err=1;
    fchmod(fd,0600);
    if(close(fd)<0) err=1;
    if(err || rename(tmp,path)<0 || chmod(path,0600)<0){ unlink(tmp); return -1; }
    char dir[352]; snprintf(dir,sizeof dir,"%s",path); char *sl=strrchr(dir,'/');
    if(sl){ *sl=0; int df=open(dir,O_RDONLY); if(df>=0){ fsync(df); close(df); } }
    return 0;
}
static int l1_slim_tokens_sync(const char *newtok){
    const char *tj=getenv("LEMON_SLIM_TOKENS_JSON");
    if(!tj || !*tj) tj="/data/lemonbrain/slimproxy/.tokens.json";
    struct stat st;
    if(stat(tj,&st)<0) return 1; /* skipped: file absent */
    if(!S_ISREG(st.st_mode) || (st.st_mode & 0777)!=0600) return -1;
    int fd=open(tj,O_RDONLY|O_CLOEXEC|O_NOFOLLOW); if(fd<0) return -1;
    char buf[65536]; ssize_t n=read(fd,buf,sizeof buf-1); close(fd);
    if(n<=0) return -1; buf[n]=0;
    char *key=strstr(buf,"\"write\"");
    if(!key) return 1; /* skipped: no write slot */
    char *q=key+7; while(*q==' '||*q=='\t'||*q=='\r'||*q=='\n') q++;
    if(*q!=':') return -1; q++;
    while(*q==' '||*q=='\t'||*q=='\r'||*q=='\n') q++;
    if(*q!='\"') return -1; q++;
    char *ve=q; while(*ve && *ve!='\"'){ if(*ve=='\\') return -1; if(*ve=='\n'||*ve=='\r') return -1; ve++; }
    if(*ve!='\"') return -1;
    size_t pre=(size_t)(q-buf), post=(size_t)(ve-buf);
    char out[65600]; size_t on=(size_t)n, toklen=strlen(newtok);
    if(pre+toklen+(on-post)+2>=sizeof out) return -1;
    memcpy(out,buf,pre); memcpy(out+pre,newtok,toklen);
    memcpy(out+pre+toklen,buf+post,on-post); on=pre+toklen+(on-post); out[on]=0;
    if(l1_write_tmp_rename(tj,out,on)!=0) return -1;
    return 0;
}
static int l1_client_file_rotate(const char *name, const char *newtok, char *oldfp, size_t oldfp_n){
    const char *cf=getenv("LEMON_L1_CLIENT_TOKENS_FILE");
    if(!cf || !*cf) cf="/data/adb/lemon_core/.l1_client_tokens";
    char lockp[420]; snprintf(lockp,sizeof lockp,"%s.lock",cf);
    int lfd=open(lockp,O_RDWR|O_CREAT|O_CLOEXEC|O_NOFOLLOW,0600); if(lfd<0) return -1;
    if(flock(lfd,LOCK_EX)<0){ close(lfd); return -1; }
    struct stat st;
    if(stat(cf,&st)<0 || !S_ISREG(st.st_mode) || (st.st_mode & 0777)!=0600){ flock(lfd,LOCK_UN); close(lfd); return -1; }
    int fd=open(cf,O_RDONLY|O_CLOEXEC|O_NOFOLLOW); if(fd<0){ flock(lfd,LOCK_UN); close(lfd); return -1; }
    char buf[32768]; ssize_t n=read(fd,buf,sizeof buf-1); close(fd);
    if(n<=0 || n>=(ssize_t)sizeof buf-1){ flock(lfd,LOCK_UN); close(lfd); return -1; }
    buf[n]=0;
    char out[65536]; size_t bo=0, name_len=strlen(name); int matched=0;
    char *p=buf;
    while(*p){
        char *nl=strchr(p,'\n'); size_t ll=nl?(size_t)(nl-p+1):strlen(p);
        char line[1024]; if(ll>=sizeof line-1){ flock(lfd,LOCK_UN); close(lfd); return -1; }
        memcpy(line,p,ll); line[ll]=0;
        char *nl2=strchr(line,'\n'); if(nl2) *nl2=0; char *cr=strchr(line,'\r'); if(cr) *cr=0;
        char prefix[1024]; prefix[0]=0;
        char *eq=strchr(line,'=');
        int emit_orig=1, is_target=0;
        if(eq){
            size_t plen=(size_t)(eq-line); if(plen>=sizeof prefix) plen=sizeof prefix-1;
            memcpy(prefix,line,plen); prefix[plen]=0;
            *eq=0; char *nm=line; int role=0; char *colon=strchr(line,':');
            if(colon){ *colon=0; if(!strcmp(line,"client")) role=0; else if(!strcmp(line,"readonly")||!strcmp(line,"ro")) role=1; else if(!strcmp(line,"admin")) role=2; else role=-1; nm=colon+1; }
            char *ns=nm; while(*ns==' '||*ns=='\t') ns++; char *ne=ns+strlen(ns); while(ne>ns && (ne[-1]==' '||ne[-1]=='\t')) *--ne=0;
            if(role==0 && strlen(ns)==name_len && !strcmp(ns,name)){
                char *val=eq+1; while(*val==' '||*val=='\t') val++;
                char *pipe=strchr(val,'|'); if(pipe) *pipe=0;
                if(oldfp && oldfp_n){ char h[65]; l1_sha256_hex(val,strlen(val),h); snprintf(oldfp,oldfp_n,"%.16s",h); }
                emit_orig=0; is_target=1;
            }
        }
        if(is_target){
            char rbuf[1200]; int rn=snprintf(rbuf,sizeof rbuf,"%s=%s\n",prefix,newtok);
            if(rn<=0 || bo+(size_t)rn>=sizeof out){ flock(lfd,LOCK_UN); close(lfd); return -1; }
            memcpy(out+bo,rbuf,(size_t)rn); bo+=(size_t)rn; matched++;
            int multi=0; (void)multi;
        } else if(emit_orig){
            if(bo+ll+1>=sizeof out){ flock(lfd,LOCK_UN); close(lfd); return -1; }
            memcpy(out+bo,p,ll); bo+=ll;
            if(!nl){ out[bo++]='\n'; }
        }
        p+=ll;
    }
    int rc=-1;
    if(matched>0 && bo<sizeof out){
        char tmp[420]; snprintf(tmp,sizeof tmp,"%s.tmp.%d.%ld",cf,(int)getpid(),(long)now_ms());
        int tfd=open(tmp,O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC|O_NOFOLLOW,0600);
        if(tfd>=0){
            int err=0; size_t off=0;
            while(off<bo){ ssize_t w=write(tfd,out+off,bo-off); if(w<0){ if(errno==EINTR) continue; err=1; break; } if(w==0){ err=1; break; } off+=(size_t)w; }
            if(!err && fsync(tfd)<0) err=1; fchmod(tfd,0600);
            if(close(tfd)<0) err=1;
            if(!err && rename(tmp,cf)==0 && chmod(cf,0600)==0){
                char dir[352]; snprintf(dir,sizeof dir,"%s",cf); char *sl=strrchr(dir,'/'); if(sl){ *sl=0; int dfd=open(dir,O_RDONLY); if(dfd>=0){ fsync(dfd); close(dfd); } }
                rc=0;
            } else unlink(tmp);
        }
    }
    flock(lfd,LOCK_UN); close(lfd);
    return rc;
}
static void do_kernel_token(const char *body, size_t blen, SB *out, const char *idraw){
    const char *sc=body; size_t sn=blen; l1_res_obj(body,blen,&sc,&sn); const char *e=sc+sn;
    char action[32]="status"; json_str(sc,e,"action",action,sizeof action);
    if(!action[0]) json_str(body,body+blen,"action",action,sizeof action);
    if(!strcmp(action,"set_ttl")){
        char name[64]=""; json_str(sc,e,"name",name,sizeof name);
        if(!name[0]){ l1_err(out,idraw,-32602,"kernel/token: name required"); return; }
        long long ttl=(long long)json_int(sc,e,"ttl_ms",0);
        long long exp_abs=(long long)json_int(sc,e,"expires_ms",0);
        int found=0; long long oc=0,ot=0;
        if(!strcmp(name,"admin") && g_l1_admin_token[0]){ found=1; oc=g_l1_admin_created_ms; ot=g_l1_admin_ttl_ms; }
        for(int i=0;i<g_l1_token_n;i++) if(!strcmp(g_l1_token_names[i],name)){ found=1; oc=g_l1_tok_created_ms[i]; ot=g_l1_tok_ttl_ms[i]; }
        for(int i=0;i<g_l1_cred_n;i++) if(!strcmp(g_l1_creds[i].name,name)){ found=1; oc=g_l1_creds[i].created_ms; ot=g_l1_creds[i].ttl_ms; }
        if(!found){ l1_err(out,idraw,-32004,"kernel/token: token name not found"); return; }
        long long nowm=(long long)now_ms();
        if(oc<=0) oc=nowm;
        long long ex=exp_abs>0?exp_abs:(ttl>0?nowm+ttl:0);
        if(ttl<=0 && exp_abs<=0) ex=0;
        if(l1_cred_meta_set(name,oc,ex,(exp_abs>0?exp_abs-oc:ttl))<0){ l1_err(out,idraw,-32000,"kernel/token: cannot write ttl meta"); return; }
        char det[160]; snprintf(det,sizeof det,"name=%s created_ms=%lld expires_ms=%lld ttl_ms=%lld",name,oc,ex,(long long)(ttl>0?ttl:(ex>0?ex-oc:0)));
        l1_audit_append("auth","kernel/token","","changed","token_ttl_set",det);
        SB r; sb_init(&r); sb_put(&r,"{\"ok\":true,\"action\":\"set_ttl\",\"name\":"); sb_json_str(&r,name); sb_put(&r,",\"created_ms\":"); sb_puti(&r,(long)oc); sb_put(&r,",\"expires_ms\":"); sb_puti(&r,(long)ex); sb_put(&r,",\"ttl_ms\":"); sb_puti(&r,(long)(ttl>0?ttl:(ex>0?ex-oc:0))); sb_put(&r,"}"); l1_reply_obj(out,idraw,r.p); sb_free(&r); return;
    }
    if(!strcmp(action,"rotate_admin")){
        char ntok[80];
        if(l1_gen_token(ntok,sizeof ntok)!=0){ l1_err(out,idraw,-32000,"kernel/token: urandom unavailable or short read"); return; }
        int envsrc=(g_l1_admin_from_env || !strcmp(g_l1_admin_file_state,"env"));
        if(envsrc){
            if(l1_rotate_override_set("admin",ntok)!=0){ l1_err(out,idraw,-32000,"kernel/token: cannot persist env admin override"); return; }
        } else {
            const char *af=getenv("LEMON_L1_ADMIN_FILE"); if(!af || !*af) af="/data/adb/lemon_core/.l1_admin_token";
            char tmp[360]; snprintf(tmp,sizeof tmp,"%s.tmp",af); int fd=open(tmp,O_WRONLY|O_CREAT|O_TRUNC,0600);
            if(fd<0){ l1_err(out,idraw,-32000,"kernel/token: cannot write admin token file"); return; }
            char line[100]; int ln=snprintf(line,sizeof line,"%s\n",ntok); ssize_t wr=write(fd,line,(size_t)ln); (void)wr; fchmod(fd,0600); close(fd);
            if(rename(tmp,af)<0){ unlink(tmp); l1_err(out,idraw,-32000,"kernel/token: rotate rename failed"); return; }
            chmod(af,0600);
        }
        long long nowm=(long long)now_ms(); char oldh[65]; l1_sha256_hex(g_l1_admin_token,strlen(g_l1_admin_token),oldh);
        snprintf(g_l1_admin_token,sizeof g_l1_admin_token,"%s",ntok); g_l1_admin_auth=1; g_l1_admin_created_ms=nowm; g_l1_admin_expires_ms=0; g_l1_admin_ttl_ms=0;
        if(envsrc){ g_l1_admin_from_env=1; g_l1_admin_override_active=1; snprintf(g_l1_admin_file_state,sizeof g_l1_admin_file_state,"env"); }
        l1_cred_meta_set("admin",nowm,0,0);
        char nh[65]; l1_sha256_hex(ntok,strlen(ntok),nh);
        char det[192]; snprintf(det,sizeof det,"old_fp=%.16s new_fp=%.16s source=%s",oldh,nh,envsrc?"env_override":"file");
        l1_audit_append("auth","kernel/token","","changed","admin_token_rotated",det);
        SB r; sb_init(&r); sb_put(&r,"{\"ok\":true,\"action\":\"rotate_admin\",\"new_token\":"); sb_json_str(&r,ntok); sb_put(&r,",\"created_ms\":"); sb_puti(&r,(long)nowm); sb_put(&r,",\"source\":"); sb_json_str(&r,envsrc?"env_override":"file"); sb_put(&r,"}"); l1_reply_obj(out,idraw,r.p); sb_free(&r); return;
    }
    if(!strcmp(action,"rotate_client")){
        char name[64]=""; json_str(sc,e,"name",name,sizeof name);
        if(!name[0]){ l1_err(out,idraw,-32602,"kernel/token: name required"); return; }
        if(!strcmp(name,"admin")){ l1_err(out,idraw,-32602,"kernel/token: use action=rotate_admin for admin"); return; }
        int idx=-1; for(int i=0;i<g_l1_cred_n;i++) if(!strcmp(g_l1_creds[i].name,name) && g_l1_creds[i].role==0){ idx=i; break; }
        if(idx<0){
            int envhit=0; for(int i=0;i<g_l1_token_n;i++) if(!strcmp(g_l1_token_names[i],name)){ envhit=1; break; }
            if(envhit) l1_err(out,idraw,-32602,"kernel/token: env token use action=rotate");
            else { int other=0; for(int i=0;i<g_l1_cred_n;i++) if(!strcmp(g_l1_creds[i].name,name)){ other=1; break; }
                   if(other) l1_err(out,idraw,-32602,"kernel/token: rotate_client supports file client tokens only");
                   else l1_err(out,idraw,-32004,"kernel/token: token name not found"); }
            return;
        }
        char ntok[80];
        if(l1_gen_token(ntok,sizeof ntok)!=0){ l1_err(out,idraw,-32000,"kernel/token: urandom unavailable or short read"); return; }
        char oldh[65]={0};
        if(l1_client_file_rotate(name,ntok,oldh,sizeof oldh)!=0){ l1_err(out,idraw,-32000,"kernel/token: file client rotate failed (atomic rewrite)"); return; }
        long long nowm=(long long)now_ms();
        if(l1_cred_meta_set(name,nowm,0,0)!=0){ l1_err(out,idraw,-32000,"kernel/token: rotated but ttl meta update failed"); return; }
        snprintf(g_l1_creds[idx].val,160,"%s",ntok); g_l1_creds[idx].created_ms=nowm; g_l1_creds[idx].expires_ms=0; g_l1_creds[idx].ttl_ms=0;
        int sre=l1_slim_tokens_sync(ntok); const char *srs=(sre==0?"updated":(sre>0?"skipped":"failed"));
        char nh[65]; l1_sha256_hex(ntok,strlen(ntok),nh);
        char det[256]; snprintf(det,sizeof det,"name=%s old_fp=%.16s new_fp=%.16s source=file slim_sync=%s",name,oldh,nh,srs);
        l1_audit_append("auth","kernel/token","","changed","client_token_rotated",det);
        SB r; sb_init(&r); sb_put(&r,"{\"ok\":true,\"action\":\"rotate_client\",\"name\":"); sb_json_str(&r,name); sb_put(&r,",\"new_token\":"); sb_json_str(&r,ntok); sb_put(&r,",\"created_ms\":"); sb_puti(&r,(long)nowm); sb_put(&r,",\"source\":\"file\",\"slim_sync\":"); sb_json_str(&r,srs); sb_put(&r,"}"); l1_reply_obj(out,idraw,r.p); sb_free(&r); return;
    }
    if(!strcmp(action,"rotate")){
        char name[64]=""; json_str(sc,e,"name",name,sizeof name);
        if(!name[0]){ l1_err(out,idraw,-32602,"kernel/token: name required"); return; }
        if(!strcmp(name,"admin")){ l1_err(out,idraw,-32602,"kernel/token: use action=rotate_admin for admin"); return; }
        int idx=-1; for(int i=0;i<g_l1_token_n;i++) if(!strcmp(g_l1_token_names[i],name)){ idx=i; break; }
        if(idx<0){
            int filehit=0; for(int i=0;i<g_l1_cred_n;i++) if(!strcmp(g_l1_creds[i].name,name)){ filehit=1; break; }
            if(filehit) l1_err(out,idraw,-32602,"kernel/token: env token use this action; file client token use action=rotate_client");
            else l1_err(out,idraw,-32004,"kernel/token: token name not found");
            return;
        }
        char ntok[80];
        if(l1_gen_token(ntok,sizeof ntok)!=0){ l1_err(out,idraw,-32000,"kernel/token: urandom unavailable or short read"); return; }
        char oldh[65]; l1_sha256_hex(g_l1_token_vals[idx],strlen(g_l1_token_vals[idx]),oldh);
        if(l1_rotate_override_set(name,ntok)!=0){ l1_err(out,idraw,-32000,"kernel/token: cannot persist env token override"); return; }
        long long nowm=(long long)now_ms();
        snprintf(g_l1_token_vals[idx],96,"%s",ntok);
        g_l1_tok_created_ms[idx]=nowm; g_l1_tok_expires_ms[idx]=0; g_l1_tok_ttl_ms[idx]=0;
        l1_cred_meta_set(name,nowm,0,0);
        char nh[65]; l1_sha256_hex(ntok,strlen(ntok),nh);
        char det[224]; snprintf(det,sizeof det,"name=%s old_fp=%.16s new_fp=%.16s source=env_override",name,oldh,nh);
        l1_audit_append("auth","kernel/token","","changed","token_rotated",det);
        SB r; sb_init(&r); sb_put(&r,"{\"ok\":true,\"action\":\"rotate\",\"name\":"); sb_json_str(&r,name); sb_put(&r,",\"new_token\":"); sb_json_str(&r,ntok); sb_put(&r,",\"created_ms\":"); sb_puti(&r,(long)nowm); sb_put(&r,",\"source\":\"env_override\"}"); l1_reply_obj(out,idraw,r.p); sb_free(&r); return;
    }
    if(!strcmp(action,"revoke")||!strcmp(action,"unrevoke")){
        char name[64]=""; json_str(sc,e,"name",name,sizeof name);
        if(!name[0]){ l1_err(out,idraw,-32602,"kernel/token: name required"); return; }
        if(!strcmp(name,"admin")){ l1_err(out,idraw,-32602,"kernel/token: refusing to revoke admin via API"); return; }
        int idx=-1; for(int i=0;i<g_l1_cred_n;i++) if(!strcmp(g_l1_creds[i].name,name)){ idx=i; break; }
        const char *envval=NULL; for(int i=0;i<g_l1_token_n;i++) if(!strcmp(g_l1_token_names[i],name)){ envval=g_l1_token_vals[i]; break; }
        if(idx<0 && !envval){ l1_err(out,idraw,-32004,"kernel/token: token name not found"); return; }
        const char *rawv = envval ? envval : g_l1_creds[idx].val;
        char h[65]; l1_sha256_hex(rawv,strlen(rawv),h);
        char p[320]; lc_state_path(p,sizeof p,"token_revoked.txt");
        if(!strcmp(action,"revoke")){
            if(l1_token_revoke_append(rawv)!=0){ l1_err(out,idraw,-32000,"kernel/token: cannot persist revoke file"); return; }
            l1_audit_append("auth","kernel/token","","changed","token_revoked",name);
        } else {
            /* unrevoke: rewrite without matching fp via safe_save (flock+fsync+verify) */
            char buf[65536]; size_t bo=0; FILE *fi=fopen(p,"r");
            if(fi){ char line[160]; while(fgets(line,sizeof line,fi)){ if(strncmp(line,h,64)!=0 && bo+strlen(line)<sizeof buf-1){ size_t ll=strlen(line); memcpy(buf+bo,line,ll); bo+=ll; } } fclose(fi); }
            if(lc_safe_save(p,buf,bo)!=0){ l1_err(out,idraw,-32000,"kernel/token: cannot persist unrevoke file"); return; }
            l1_audit_append("auth","kernel/token","","changed","token_unrevoked",name);
        }
        SB r; sb_init(&r); sb_put(&r,"{\"ok\":true,\"action\":"); sb_json_str(&r,action); sb_put(&r,",\"name\":"); sb_json_str(&r,name); sb_put(&r,",\"fp\":"); sb_json_str(&r,h); sb_put(&r,"}"); l1_reply_obj(out,idraw,r.p); sb_free(&r); return;
    }
    SB r; sb_init(&r); l1_tokens_json(&r); l1_reply_obj(out,idraw,r.p); sb_free(&r);
}
static void do_kernel_sandbox(const char *body, size_t blen, SB *out, const char *idraw){
    const char *sc=body; size_t sn=blen; l1_res_obj(body,blen,&sc,&sn); const char *e=sc+sn;
    char action[32]="status"; json_str(sc,e,"action",action,sizeof action);
    if(!action[0]) json_str(body,body+blen,"action",action,sizeof action);
    if(!strcmp(action,"status")){ SB r; sb_init(&r); sbx_json(&r); l1_reply_obj(out,idraw,r.p); sb_free(&r); return; }
    if(!strcmp(action,"set")){
        char ms[32]=""; json_str(sc,e,"mode",ms,sizeof ms);
        SbxCfg ob=g_sbx; int ocm=g_sbx_client_mode, orm=g_sbx_readonly_mode; char oov[512]; snprintf(oov,sizeof oov,"%s",g_sbx_overrides);
        SbxCfg nb=g_sbx; int ncm=g_sbx_client_mode, nrm=g_sbx_readonly_mode; char nov[512]; snprintf(nov,sizeof nov,"%s",g_sbx_overrides);
        int changed=0;
        if(ms[0]){ int v=sbx_mode_parse(ms); if(v<0){ l1_err(out,idraw,-32602,"kernel/sandbox: mode must be off|standard|strict"); return; } nb.mode=v; if(v){ int cs=nb.cpu_s,as=nb.as_mb,ds=nb.data_mb,mm=nb.mmap_mb,np=nb.nproc,nf=nb.nofile,fs=nb.fsize_mb,sc2=nb.seccomp,ud=nb.uid,ns=nb.ns,tm=nb.total_mem_mb; nb.cpu_s=10; nb.as_mb=1024; nb.data_mb=512; nb.mmap_mb=128; nb.nproc=64; nb.nofile=256; nb.fsize_mb=64; nb.seccomp=0; nb.uid=-1; nb.ns=0; nb.total_mem_mb=tm; (void)cs;(void)as;(void)ds;(void)mm;(void)np;(void)nf;(void)fs;(void)sc2;(void)ud;(void)ns; if(v==1){ nb.cpu_s=10; nb.as_mb=16384; nb.data_mb=4096; nb.mmap_mb=0; nb.nproc=0; nb.nofile=0; nb.fsize_mb=64; nb.seccomp=0; nb.uid=-1; nb.ns=0; } else if(v==2){ nb.cpu_s=2; nb.as_mb=16384; nb.data_mb=64; nb.mmap_mb=128; nb.nproc=16; nb.nofile=64; nb.fsize_mb=16; nb.seccomp=3; nb.uid=65534; nb.ns=1; } } changed=1; }
        int v;
        if((v=json_int(sc,e,"cpu_s",-999))!=-999) { if(v<0||v>3600){ l1_err(out,idraw,-32602,"kernel/sandbox: cpu_s out of range 0..3600"); return; } nb.cpu_s=v; changed=1; }
        if((v=json_int(sc,e,"as_mb",-999))!=-999) { if(v<0||v>65536){ l1_err(out,idraw,-32602,"kernel/sandbox: as_mb out of range 0..65536"); return; } nb.as_mb=v; changed=1; }
        if((v=json_int(sc,e,"data_mb",-999))!=-999) { if(v<0||v>65536){ l1_err(out,idraw,-32602,"kernel/sandbox: data_mb out of range 0..65536"); return; } nb.data_mb=v; changed=1; }
        if((v=json_int(sc,e,"mmap_mb",-999))!=-999) { if(v<0||v>65536){ l1_err(out,idraw,-32602,"kernel/sandbox: mmap_mb out of range 0..65536"); return; } nb.mmap_mb=v; changed=1; }
        if((v=json_int(sc,e,"nproc",-999))!=-999) { if(v<0||v>4096){ l1_err(out,idraw,-32602,"kernel/sandbox: nproc out of range 0..4096"); return; } nb.nproc=v; changed=1; }
        if((v=json_int(sc,e,"nofile",-999))!=-999) { if(v<0||v>65535){ l1_err(out,idraw,-32602,"kernel/sandbox: nofile out of range 0..65535"); return; } nb.nofile=v; changed=1; }
        if((v=json_int(sc,e,"fsize_mb",-999))!=-999) { if(v<0||v>65536){ l1_err(out,idraw,-32602,"kernel/sandbox: fsize_mb out of range 0..65536"); return; } nb.fsize_mb=v; changed=1; }
        if((v=json_int(sc,e,"uid",-999))!=-999) { if(v!=-1 && (v<10000||v>65535)){ l1_err(out,idraw,-32602,"kernel/sandbox: uid must be -1 or 10000..65535"); return; } nb.uid=v; changed=1; }
        if((v=json_int(sc,e,"ns",-999))!=-999) { if(v!=0&&v!=1){ l1_err(out,idraw,-32602,"kernel/sandbox: ns must be 0 or 1"); return; } nb.ns=v; changed=1; }
        if((v=json_int(sc,e,"total_mem_mb",-999))!=-999) { if(v<0||v>65536){ l1_err(out,idraw,-32602,"kernel/sandbox: total_mem_mb out of range 0..65536"); return; } nb.total_mem_mb=v; changed=1; }
        char ss[32]=""; json_str(sc,e,"seccomp",ss,sizeof ss);
        if(ss[0]){ int sv=sbx_seccomp_parse(ss); if(sv<0){ l1_err(out,idraw,-32602,"kernel/sandbox: seccomp must be off|net|danger|all"); return; } nb.seccomp=sv; changed=1; }
        else if((v=json_int(sc,e,"seccomp",-999))!=-999 && v>=0 && v<=3){ nb.seccomp=v; changed=1; }
        char ms2[32]="";
        json_str(sc,e,"client_mode",ms2,sizeof ms2);
        if(ms2[0]){ if(!strcasecmp(ms2,"inherit")) ncm=-1; else { int rv=sbx_mode_parse(ms2); if(rv<0){ l1_err(out,idraw,-32602,"kernel/sandbox: client_mode must be inherit|off|standard|strict"); return; } ncm=rv; } changed=1; }
        ms2[0]=0; json_str(sc,e,"readonly_mode",ms2,sizeof ms2);
        if(ms2[0]){ if(!strcasecmp(ms2,"inherit")) nrm=-1; else { int rv=sbx_mode_parse(ms2); if(rv<0){ l1_err(out,idraw,-32602,"kernel/sandbox: readonly_mode must be inherit|off|standard|strict"); return; } nrm=rv; } changed=1; }
        char ov[512]=""; json_str(sc,e,"tool_overrides",ov,sizeof ov);
        if(ov[0] || strstr(body,"\"tool_overrides\"")){ for(char *q=ov; *q; q++) if((unsigned char)*q<0x20){ l1_err(out,idraw,-32602,"kernel/sandbox: tool_overrides contains control characters"); return; } snprintf(nov,sizeof nov,"%s",ov); changed=1; }
        if(!changed){ l1_err(out,idraw,-32602,"kernel/sandbox: set requires mode or config fields"); return; }
        g_sbx=nb; g_sbx_client_mode=ncm; g_sbx_readonly_mode=nrm; snprintf(g_sbx_overrides,sizeof g_sbx_overrides,"%s",nov);
        if(sbx_save()!=0){
            g_sbx=ob; g_sbx_client_mode=ocm; g_sbx_readonly_mode=orm; snprintf(g_sbx_overrides,sizeof g_sbx_overrides,"%s",oov);
            sbx_select(g_l1_role,"kernel/sandbox");
            l1_audit_append("sandbox_config","kernel/sandbox","","error","sandbox_config_save_failed","persist failed; in-memory config reverted");
            l1_err(out,idraw,-32000,"kernel/sandbox: persist failed; config reverted");
            return;
        }
        sbx_select(g_l1_role,"kernel/sandbox");
        char det[480]; snprintf(det,sizeof det,"mode=%s seccomp=%d cpu=%d as_mb=%d data_mb=%d mmap_mb=%d nproc=%d nofile=%d fsize_mb=%d uid=%d ns=%d total_mem_mb=%d client_mode=%s readonly_mode=%s tool_overrides=%s",g_sbx.mode==2?"strict":(g_sbx.mode==1?"standard":"off"),g_sbx.seccomp,g_sbx.cpu_s,g_sbx.as_mb,g_sbx.data_mb,g_sbx.mmap_mb,g_sbx.nproc,g_sbx.nofile,g_sbx.fsize_mb,g_sbx.uid,g_sbx.ns,g_sbx.total_mem_mb,g_sbx_client_mode<0?"inherit":sbx_mode_name(g_sbx_client_mode),g_sbx_readonly_mode<0?"inherit":sbx_mode_name(g_sbx_readonly_mode),g_sbx_overrides);
        l1_audit_append("sandbox_config","kernel/sandbox","","changed","sandbox_config_set",det);
        SB r; sb_init(&r); sbx_json(&r); l1_reply_obj(out,idraw,r.p); sb_free(&r); return;
    }
    l1_err(out,idraw,-32602,"kernel/sandbox: unknown action (status|set)");
}
static int l2exec_save(void);
static void l2exec_json(SB *o);
static void do_kernel_l2(const char *body, size_t blen, SB *out, const char *idraw){
    const char *sc=body; size_t sn=blen; l1_res_obj(body,blen,&sc,&sn); const char *e=sc+sn;
    char action[32]="status"; json_str(sc,e,"action",action,sizeof action);
    if(!action[0]) json_str(body,body+blen,"action",action,sizeof action);
    if(!L1S){ l1_err(out,idraw,-32000,"kernel/l2: state unavailable"); return; }
    if(!strcmp(action,"status")){
        SB r; sb_init(&r); l2exec_json(&r); l1_reply_obj(out,idraw,r.p); sb_free(&r); return;
    }
    if(!strcmp(action,"set_enforce")){
        int en=json_int(sc,e,"enabled",-1); if(en<0) en=json_int(body,body+blen,"enabled",-1);
        if(en<0){ l1_err(out,idraw,-32602,"kernel/l2: enabled (0|1) required"); return; }
        int old=(int)L1S->l2exec_enabled; __sync_lock_test_and_set(&L1S->l2exec_enabled,en?1:0);
        if(l2exec_save()!=0){ __sync_lock_test_and_set(&L1S->l2exec_enabled,old); l1_audit_append("l2_policy","kernel/l2","","error","l2_save_failed","set_enforce persist failed; reverted"); l1_err(out,idraw,-32000,"kernel/l2: persist failed; change reverted"); return; }
        char det[96]; snprintf(det,sizeof det,"from=%d to=%d",old,(int)L1S->l2exec_enabled);
        l1_audit_append("l2_policy","kernel/l2","","changed","l2_enforce_toggled",det);
        SB r; sb_init(&r); l2exec_json(&r); l1_reply_obj(out,idraw,r.p); sb_free(&r); return;
    }
    if(!strcmp(action,"set_rule")){
        char id[48]="",tool[128]="",act[24]=""; json_str(sc,e,"id",id,sizeof id); json_str(sc,e,"tool",tool,sizeof tool); json_str(sc,e,"rule_action",act,sizeof act); if(!act[0]) json_str(sc,e,"policy_action",act,sizeof act);
        if(!id[0]||!tool[0]||!l2exec_action_ok(act)){ l1_err(out,idraw,-32602,"kernel/l2: id, tool, action(deny|throttle|revoke|quarantine_session) required"); return; }
        int idx=-1,freei=-1; for(int i=0;i<LK_L1_MAX_L2RULES;i++){ if(L1S->l2rule[i].used && !strcmp(L1S->l2rule[i].id,id)) idx=i; if(!L1S->l2rule[i].used && freei<0) freei=i; }
        if(idx<0) idx=freei; if(idx<0){ l1_err(out,idraw,-32000,"kernel/l2: rule table full"); return; }
        L1L2RuleConf oldr=L1S->l2rule[idx]; int oldn=L1S->l2exec_rules_n;
        L1L2RuleConf *r=&L1S->l2rule[idx]; r->used=1; snprintf(r->id,sizeof r->id,"%s",id); snprintf(r->tool,sizeof r->tool,"%s",tool); snprintf(r->action,sizeof r->action,"%s",act); r->hits=0; r->actions_taken=0;
        int n=0; for(int i=0;i<LK_L1_MAX_L2RULES;i++) if(L1S->l2rule[i].used) n++; L1S->l2exec_rules_n=n;
        if(l2exec_save()!=0){ L1S->l2rule[idx]=oldr; L1S->l2exec_rules_n=oldn; l1_audit_append("l2_policy","kernel/l2","","error","l2_save_failed","set_rule persist failed; reverted"); l1_err(out,idraw,-32000,"kernel/l2: persist failed; change reverted"); return; }
        char det[200]; snprintf(det,sizeof det,"id=%s action=%s tool=%s",id,act,tool); l1_audit_append("l2_policy","kernel/l2","","changed","l2_rule_set",det);
        SB r2; sb_init(&r2); l2exec_json(&r2); l1_reply_obj(out,idraw,r2.p); sb_free(&r2); return;
    }
    if(!strcmp(action,"del_rule")){
        char id[48]=""; json_str(sc,e,"id",id,sizeof id); int idx=-1;
        for(int i=0;i<LK_L1_MAX_L2RULES;i++) if(L1S->l2rule[i].used && !strcmp(L1S->l2rule[i].id,id)) idx=i;
        if(idx<0){ l1_err(out,idraw,-32004,"kernel/l2: rule not found"); return; }
        L1L2RuleConf oldr=L1S->l2rule[idx]; int oldn=L1S->l2exec_rules_n;
        memset(&L1S->l2rule[idx],0,sizeof(L1S->l2rule[idx]));
        if(l2exec_save()!=0){ L1S->l2rule[idx]=oldr; L1S->l2exec_rules_n=oldn; l1_audit_append("l2_policy","kernel/l2","","error","l2_save_failed","del_rule persist failed; reverted"); l1_err(out,idraw,-32000,"kernel/l2: persist failed; change reverted"); return; }
        char det[80]; snprintf(det,sizeof det,"id=%s",id); l1_audit_append("l2_policy","kernel/l2","","changed","l2_rule_del",det);
        SB r2; sb_init(&r2); l2exec_json(&r2); l1_reply_obj(out,idraw,r2.p); sb_free(&r2); return;
    }
    if(!strcmp(action,"unquarantine")){
        char sess[96]=""; json_str(sc,e,"session",sess,sizeof sess);
        if(!sess[0]||!l2exec_quar_del(sess)){ l1_err(out,idraw,-32004,"kernel/l2: session not quarantined"); return; }
        if(l2exec_save()!=0){ l2exec_quar_add(sess,NULL); l1_audit_append("l2_enforce","kernel/l2","","error","l2_save_failed","unquarantine persist failed; reverted"); l1_err(out,idraw,-32000,"kernel/l2: persist failed; change reverted"); return; }
        __sync_fetch_and_add(&L1S->l2exec_unquarantined,1);
        char det[128]; snprintf(det,sizeof det,"session=%s",sess); l1_audit_append("l2_enforce","kernel/l2","","changed","session_unquarantined",det);
        SB r2; sb_init(&r2); l2exec_json(&r2); l1_reply_obj(out,idraw,r2.p); sb_free(&r2); return;
    }
    if(!strcmp(action,"unthrottle")){
        char sess[96]=""; json_str(sc,e,"session",sess,sizeof sess); int ti=l2exec_thr_find(sess);
        if(ti>=0) L1S->l2thr_until[ti]=0;
        l1_audit_append("l2_enforce","kernel/l2","","changed","session_unthrottled",sess);
        SB r2; sb_init(&r2); l2exec_json(&r2); l1_reply_obj(out,idraw,r2.p); sb_free(&r2); return;
    }
    l1_err(out,idraw,-32602,"kernel/l2: unknown action (status|set_enforce|set_rule|del_rule|unquarantine|unthrottle)");
}
static void l1_quota_panel_json(SB *o); /* fwd */
static void l1_quota_item_json(SB *o, int i){
    L1QuotaRule *r=&L1S->quota[i];
    sb_put(o,"{\"index\":"); sb_puti(o,i);
    sb_put(o,",\"kind\":"); sb_json_str(o,r->kind);
    sb_put(o,",\"subject\":"); sb_json_str(o,r->subject);
    sb_put(o,",\"per_min\":"); sb_puti(o,r->per_min);
    sb_put(o,",\"budget_calls\":"); sb_puti(o,r->budget_calls);
    sb_put(o,",\"max_concurrency\":"); sb_puti(o,r->max_concurrency);
    sb_put(o,",\"total_calls\":"); sb_puti(o,r->total_calls);
    sb_put(o,",\"window_calls\":"); sb_puti(o,r->window_calls);
    sb_put(o,",\"denied_calls\":"); sb_puti(o,r->denied_calls);
    sb_put(o,",\"active\":"); sb_puti(o,l1_active_count_raw(1,i));
    sb_put(o,",\"created_ms\":"); sb_puti(o,r->created_ms);
    sb_put(o,"}");
}
static void l1_quota_status_json(SB *o){
    if(!L1S){ sb_put(o,"{\"ok\":false,\"error\":\"l1 state unavailable\"}"); return; }
    sb_put(o,"{\"ok\":true,\"version\":"); sb_json_str(o,CORE_VER);
    sb_put(o,",\"request\":{\"client\":"); sb_json_str(o,g_l1_client);
    sb_put(o,",\"session\":"); sb_json_str(o,g_l1_session);
    sb_put(o,",\"namespace\":"); sb_json_str(o,g_l1_ns_req);
    sb_put(o,",\"role\":"); sb_puti(o,g_l1_role);
    sb_put(o,"},\"counters\":{\"checks\":"); sb_puti(o,L1S->quota_checks);
    sb_put(o,",\"allowed\":"); sb_puti(o,L1S->quota_allowed);
    sb_put(o,",\"denied\":"); sb_puti(o,L1S->quota_denied);
    sb_put(o,",\"rate_denied\":"); sb_puti(o,L1S->quota_rate_denied);
    sb_put(o,",\"budget_denied\":"); sb_puti(o,L1S->quota_budget_denied);
    sb_put(o,",\"concurrency_denied\":"); sb_puti(o,L1S->quota_concurrency_denied);
    sb_put(o,",\"ns_quota_denied\":"); sb_puti(o,L1S->ns_quota_denied);
    sb_put(o,"},\"active_slots\":{\"used\":"); sb_puti(o,l1_active_slots_used());
    sb_put(o,",\"capacity\":"); sb_puti(o,LK_L1_MAX_ACTIVE);
    sb_put(o,"},\"rule_capacity\":"); sb_puti(o,LK_L1_MAX_QUOTA);
    sb_put(o,",\"rules\":[");
    int first=1;
    for(int i=0;i<LK_L1_MAX_QUOTA && i<L1S->quota_rules_n;i++) if(L1S->quota[i].used){
        if(!first) sb_putc(o,','); first=0; l1_quota_item_json(o,i);
    }
    sb_put(o,"],\"namespaces\":[");
    first=1;
    for(int i=0;i<LK_L1_MAX_NS;i++) if(L1S->ns[i].used){
        L1Namespace *ns=&L1S->ns[i];
        if(!first) sb_putc(o,','); first=0;
        sb_put(o,"{\"name\":"); sb_json_str(o,ns->name);
        sb_put(o,",\"quota_per_min\":"); sb_puti(o,ns->quota_per_min);
        sb_put(o,",\"quota_calls\":"); sb_puti(o,ns->quota_calls);
        sb_put(o,",\"quota_concurrency\":"); sb_puti(o,ns->quota_concurrency);
        sb_put(o,",\"active\":"); sb_puti(o,l1_active_count_raw(2,i));
        sb_put(o,",\"total_calls\":"); sb_puti(o,ns->total_calls);
        sb_put(o,",\"denied_calls\":"); sb_puti(o,ns->denied_calls);
        sb_put(o,"}");
    }
    sb_put(o,"]}");
}
/* v1.22: 配额/调度观测面板（HTTP GET /quota/panel，只读 JSON；不修改规则/不杀进程） */
static void l1_quota_panel_json(SB *o){
    if(!L1S){ sb_put(o,"{\"ok\":false,\"error\":\"l1 state unavailable\"}"); return; }
    long nowm=now_ms();
    while(__sync_lock_test_and_set(&L1S->ns_lock,1)) sched_yield();
    long checks=L1S->quota_checks, allowed=L1S->quota_allowed, denied=L1S->quota_denied;
    sb_put(o,"{\"ok\":true,\"version\":"); sb_json_str(o,CORE_VER);
    sb_put(o,",\"panel\":\"quota_scheduler\",\"window_ms\":60000,\"lease_ttl_ms\":3600000");
    sb_put(o,",\"summary\":{\"checks\":"); sb_puti(o,checks);
    sb_put(o,",\"allowed\":"); sb_puti(o,allowed);
    sb_put(o,",\"denied\":"); sb_puti(o,denied);
    sb_put(o,",\"deny_rate_x100\":"); sb_puti(o, checks>0 ? (denied*10000/checks) : 0);
    sb_put(o,",\"rate_denied\":"); sb_puti(o,L1S->quota_rate_denied);
    sb_put(o,",\"budget_denied\":"); sb_puti(o,L1S->quota_budget_denied);
    sb_put(o,",\"concurrency_denied\":"); sb_puti(o,L1S->quota_concurrency_denied);
    sb_put(o,",\"ns_quota_denied\":"); sb_puti(o,L1S->ns_quota_denied);
    sb_put(o,",\"active_slots\":"); sb_puti(o,l1_active_slots_used());
    sb_put(o,",\"active_capacity\":"); sb_puti(o,LK_L1_MAX_ACTIVE);
    sb_put(o,",\"rule_capacity\":"); sb_puti(o,LK_L1_MAX_QUOTA);
    sb_put(o,",\"auth_role_denied\":"); sb_puti(o,L1S->auth_role_denied);
    sb_put(o,",\"auth_revoked_denied\":"); sb_puti(o,L1S->auth_revoked_denied);
    sb_put(o,"},\"rules\":[");
    int first=1;
    for(int i=0;i<LK_L1_MAX_QUOTA && i<L1S->quota_rules_n;i++){
        L1QuotaRule *r=&L1S->quota[i]; if(!r->used) continue;
        if(!first) sb_putc(o,','); first=0;
        sb_put(o,"{\"index\":"); sb_puti(o,i);
        sb_put(o,",\"kind\":"); sb_json_str(o,r->kind);
        sb_put(o,",\"subject\":"); sb_json_str(o,r->subject);
        sb_put(o,",\"per_min\":"); sb_puti(o,r->per_min);
        sb_put(o,",\"window_calls\":"); sb_puti(o,r->window_calls);
        sb_put(o,",\"per_min_util_x100\":"); sb_puti(o, r->per_min>0 ? (r->window_calls*10000/r->per_min) : 0);
        sb_put(o,",\"budget_calls\":"); sb_puti(o,r->budget_calls);
        sb_put(o,",\"total_calls\":"); sb_puti(o,r->total_calls);
        sb_put(o,",\"budget_util_x100\":"); sb_puti(o, r->budget_calls>0 ? (r->total_calls*10000/r->budget_calls) : 0);
        sb_put(o,",\"denied_calls\":"); sb_puti(o,r->denied_calls);
        sb_put(o,",\"max_concurrency\":"); sb_puti(o,r->max_concurrency);
        sb_put(o,",\"active\":"); sb_puti(o,l1_active_count_raw(1,i));
        sb_put(o,",\"concurrency_util_x100\":"); sb_puti(o, r->max_concurrency>0 ? (l1_active_count_raw(1,i)*10000/r->max_concurrency) : 0);
        sb_put(o,"}");
    }
    sb_put(o,"],\"namespaces\":[");
    first=1;
    for(int i=0;i<LK_L1_MAX_NS;i++){
        L1Namespace *ns=&L1S->ns[i]; if(!ns->used) continue;
        if(!first) sb_putc(o,','); first=0;
        sb_put(o,"{\"name\":"); sb_json_str(o,ns->name);
        sb_put(o,",\"quota_per_min\":"); sb_puti(o,ns->quota_per_min);
        sb_put(o,",\"window_calls\":"); sb_puti(o,ns->window_calls);
        sb_put(o,",\"per_min_util_x100\":"); sb_puti(o, ns->quota_per_min>0 ? (ns->window_calls*10000/ns->quota_per_min) : 0);
        sb_put(o,",\"quota_calls\":"); sb_puti(o,ns->quota_calls);
        sb_put(o,",\"total_calls\":"); sb_puti(o,ns->total_calls);
        sb_put(o,",\"denied_calls\":"); sb_puti(o,ns->denied_calls);
        sb_put(o,",\"quota_concurrency\":"); sb_puti(o,ns->quota_concurrency);
        sb_put(o,",\"active\":"); sb_puti(o,l1_active_count_raw(2,i));
        sb_put(o,",\"concurrency_util_x100\":"); sb_puti(o, ns->quota_concurrency>0 ? (l1_active_count_raw(2,i)*10000/ns->quota_concurrency) : 0);
        sb_put(o,"}");
    }
    sb_put(o,"],\"leases\":[");
    first=1;
    for(int i=0;i<LK_L1_MAX_ACTIVE;i++){
        L1ActiveSlot *a=&L1S->active[i]; if(!a->used) continue;
        if(!first) sb_putc(o,','); first=0;
        sb_put(o,"{\"pid\":"); sb_puti(o,a->pid);
        sb_put(o,",\"start_ticks\":"); sb_puti(o,(long)a->start_ticks);
        sb_put(o,",\"owner\":"); sb_json_str(o,a->owner_kind==1?"rule":"namespace");
        sb_put(o,",\"owner_idx\":"); sb_puti(o,a->owner_idx);
        sb_put(o,",\"age_ms\":"); sb_puti(o,a->acquire_ms>0 && nowm>=a->acquire_ms ? nowm-a->acquire_ms : 0);
        sb_put(o,"}");
    }
    sb_put(o,"]}");
    __sync_lock_release(&L1S->ns_lock);
}
static int l1_quota_kind_ok(const char *k){
    return !strcmp(k,"client")||!strcmp(k,"session")||!strcmp(k,"namespace");
}
static int lc_quota_save_locked(void);
static void do_kernel_quota(const char *body, size_t blen, SB *out, const char *idraw){
    if(!L1S){ l1_err(out,idraw,-32000,"kernel/quota: state unavailable"); return; }
    const char *sc=body; size_t sn=blen; l1_res_obj(body,blen,&sc,&sn);
    const char *e=sc+sn;
    char action[32]="status"; json_str(sc,e,"action",action,sizeof action);
    if(!action[0]) json_str(body,body+blen,"action",action,sizeof action);
    if(!action[0]) snprintf(action,sizeof action,"status");
    if(!strcmp(action,"status")||!strcmp(action,"list")){
        SB r; sb_init(&r); l1_quota_status_json(&r); l1_reply_obj(out,idraw,r.p); sb_free(&r); return;
    }
    if(!strcmp(action,"panel")){
        SB r; sb_init(&r); l1_quota_panel_json(&r); l1_reply_obj(out,idraw,r.p); sb_free(&r); return;
    }
    if(!strcmp(action,"set")||!strcmp(action,"delete")){
        char kind[16]="", subject[64]="";
        json_str(sc,e,"kind",kind,sizeof kind); json_str(sc,e,"subject",subject,sizeof subject);
        if(!kind[0]) json_str(sc,e,"dimension",kind,sizeof kind);
        if(!subject[0]) json_str(sc,e,"name",subject,sizeof subject);
        if(!l1_quota_kind_ok(kind)){ l1_err(out,idraw,-32602,"kernel/quota: kind must be client|session|namespace"); return; }
        if(!subject[0] || strlen(subject)>=sizeof subject){ l1_err(out,idraw,-32602,"kernel/quota: subject required (<=63)"); return; }
        if(!strcmp(action,"delete")){
            while(__sync_lock_test_and_set(&L1S->ns_lock,1)) sched_yield();
            int idx=-1;
            for(int i=0;i<LK_L1_MAX_QUOTA;i++) if(L1S->quota[i].used && !strcmp(L1S->quota[i].kind,kind) && !strcmp(L1S->quota[i].subject,subject)){ idx=i; break; }
            if(idx<0){ __sync_lock_release(&L1S->ns_lock); l1_err(out,idraw,-32004,"kernel/quota: rule not found"); return; }
            L1QuotaRule oldr=L1S->quota[idx];
            memset(&L1S->quota[idx],0,sizeof(L1QuotaRule));
            if(lc_quota_save_locked()!=0){ L1S->quota[idx]=oldr; __sync_lock_release(&L1S->ns_lock); l1_audit_append("policy","quota","","error","quota_save_failed","delete persist failed; reverted"); l1_err(out,idraw,-32000,"kernel/quota: persist failed; change reverted"); return; }
            __sync_lock_release(&L1S->ns_lock);
            char det[160]; snprintf(det,sizeof det,"kind=%s subject=%s",kind,subject);
            l1_audit_append("policy","quota","","changed","quota_delete",det);
            SB r; sb_init(&r); l1_quota_status_json(&r); l1_reply_obj(out,idraw,r.p); sb_free(&r); return;
        }
        long per_min=(long)json_int(sc,e,"per_min",-1), budget=(long)json_int(sc,e,"budget_calls",-1), conc=(long)json_int(sc,e,"max_concurrency",-1);
        if(per_min<-1||budget<-1||conc<-1){ l1_err(out,idraw,-32602,"kernel/quota: limits must be >=0"); return; }
        while(__sync_lock_test_and_set(&L1S->ns_lock,1)) sched_yield();
        int idx=-1; int oldn=L1S->quota_rules_n;
        for(int i=0;i<LK_L1_MAX_QUOTA;i++) if(L1S->quota[i].used && !strcmp(L1S->quota[i].kind,kind) && !strcmp(L1S->quota[i].subject,subject)){ idx=i; break; }
        int wasnew=0;
        if(idx<0){
            for(int i=0;i<LK_L1_MAX_QUOTA;i++) if(!L1S->quota[i].used){ idx=i; break; }
            if(idx<0){ __sync_lock_release(&L1S->ns_lock); l1_err(out,idraw,-32001,"kernel/quota: rule table full"); return; }
            memset(&L1S->quota[idx],0,sizeof(L1QuotaRule)); wasnew=1;
            L1QuotaRule *r=&L1S->quota[idx]; r->used=1; snprintf(r->kind,sizeof r->kind,"%s",kind); snprintf(r->subject,sizeof r->subject,"%s",subject);
            r->created_ms=wall_ms(); if(idx+1>(int)L1S->quota_rules_n) L1S->quota_rules_n=idx+1;
        }
        L1QuotaRule oldr=L1S->quota[idx];
        L1QuotaRule *r=&L1S->quota[idx];
        if(per_min>=0) r->per_min=per_min; if(budget>=0) r->budget_calls=budget; if(conc>=0) r->max_concurrency=conc;
        char det[192]; snprintf(det,sizeof det,"kind=%s subject=%s per_min=%ld budget_calls=%ld max_concurrency=%ld",r->kind,r->subject,r->per_min,r->budget_calls,r->max_concurrency);
        if(lc_quota_save_locked()!=0){ if(wasnew) memset(&L1S->quota[idx],0,sizeof(L1QuotaRule)); else L1S->quota[idx]=oldr; L1S->quota_rules_n=oldn; __sync_lock_release(&L1S->ns_lock); l1_audit_append("policy","quota","","error","quota_save_failed","set persist failed; reverted"); l1_err(out,idraw,-32000,"kernel/quota: persist failed; change reverted"); return; }
        __sync_lock_release(&L1S->ns_lock);
        l1_audit_append("policy","quota","","changed","quota_set",det);
        SB rj; sb_init(&rj); sb_put(&rj,"{\"ok\":true,\"item\":"); l1_quota_item_json(&rj,idx); sb_put(&rj,"}"); l1_reply_obj(out,idraw,rj.p); sb_free(&rj); return;
    }
    if(!strcmp(action,"clear")){
        while(__sync_lock_test_and_set(&L1S->ns_lock,1)) sched_yield();
        L1QuotaRule *oldq=malloc(sizeof L1S->quota); int oldn=L1S->quota_rules_n; if(oldq) memcpy(oldq,L1S->quota,sizeof L1S->quota);
        memset(L1S->quota,0,sizeof L1S->quota); L1S->quota_rules_n=0;
        if(lc_quota_save_locked()!=0){ if(oldq){ memcpy(L1S->quota,oldq,sizeof L1S->quota); L1S->quota_rules_n=oldn; } free(oldq); __sync_lock_release(&L1S->ns_lock); l1_audit_append("policy","quota","","error","quota_save_failed","clear persist failed; reverted"); l1_err(out,idraw,-32000,"kernel/quota: persist failed; change reverted"); return; }
        free(oldq);
        __sync_lock_release(&L1S->ns_lock);
        l1_audit_append("policy","quota","","changed","quota_clear","all quota rules cleared");
        SB r; sb_init(&r); l1_quota_status_json(&r); l1_reply_obj(out,idraw,r.p); sb_free(&r); return;
    }
    l1_err(out,idraw,-32602,"kernel/quota: unknown action (status|list|panel|set|delete|clear)");
}
static void do_kernel_audit(const char *body, size_t blen, SB *out, const char *idraw){
    if(!L1S){ l1_err(out,idraw,-32000,"kernel/audit: state unavailable"); return; }
    const char *sc=body; size_t sn=blen; l1_res_obj(body,blen,&sc,&sn);
    const char *e=sc+sn;
    char action[32]="verify"; json_str(sc,e,"action",action,sizeof action);
    if(!action[0]) json_str(body,body+blen,"action",action,sizeof action);
    if(!action[0]) snprintf(action,sizeof action,"verify");
    if(!strcmp(action,"verify")){
        char eh[80]="", sq[32]=""; json_str(sc,e,"expect_hash",eh,sizeof eh); json_str(sc,e,"expect_seq",sq,sizeof sq);
        long es=-1; if(sq[0]){ char *ep=NULL; long v=strtol(sq,&ep,10); if(ep && !*ep && v>=0) es=v; }
        SB r; sb_init(&r); l1_audit_verify_json(&r,eh,es); l1_reply_obj(out,idraw,r.p); sb_free(&r); return;
    }
    if(!strcmp(action,"head")){ SB r; sb_init(&r); l1_audit_head_json(&r); l1_reply_obj(out,idraw,r.p); sb_free(&r); return; }
    if(!strcmp(action,"status")){
        SB r; sb_init(&r); sb_put(&r,"{\"ok\":true,\"version\":"); sb_json_str(&r,CORE_VER);
        sb_put(&r,",\"path\":"); sb_json_str(&r,L1S->audit_path);
        sb_put(&r,",\"records\":"); sb_puti(&r,L1S->audit_records);
        sb_put(&r,",\"file_records\":"); sb_puti(&r,L1S->audit_file_records);
        sb_put(&r,",\"errors\":"); sb_puti(&r,L1S->audit_errors);
        sb_put(&r,",\"ok_count\":"); sb_puti(&r,L1S->audit_ok);
        sb_put(&r,",\"degraded\":"); sb_put(&r,L1S->audit_degraded?"true":"false");
        sb_put(&r,",\"verifies\":"); sb_puti(&r,L1S->audit_verifies);
        sb_put(&r,",\"verify_fail\":"); sb_puti(&r,L1S->audit_verify_fail);
        sb_put(&r,"}");
        l1_reply_obj(out,idraw,r.p); sb_free(&r); return;
    }
    l1_err(out,idraw,-32602,"kernel/audit: unknown action (verify|head|status)");
}
static void do_kernel_l1(const char *body, size_t blen, SB *out, const char *idraw){
    (void)body; (void)blen;
    if(!L1S){ l1_err(out,idraw,-32000,"kernel/l1: state unavailable"); return; }
    SB r; sb_init(&r); l1_status_json(&r); l1_reply_obj(out,idraw,r.p); sb_free(&r);
}

/* 初始状态（main 在 fork 前调用；子进程共享） */

/* v1.23: quota rules persistence 0600 */
static int lc_quota_save_locked(void){
    char p[320]; lc_state_path(p,sizeof p,"quota_rules.conf");
    if(!L1S) return -1;
    char buf[16384]; size_t bo=0;
    for(int i=0;i<LK_L1_MAX_QUOTA && bo<sizeof buf-256;i++){
        L1QuotaRule *r=&L1S->quota[i]; if(!r->used) continue;
        int n=snprintf(buf+bo,sizeof buf-bo,"%s\t%s\t%ld\t%ld\t%ld\t%ld\n",r->kind,r->subject,r->per_min,r->budget_calls,r->max_concurrency,r->created_ms);
        if(n>0) bo+=(size_t)n;
    }
    if(bo>=sizeof buf) return -1;
    int rc=lc_safe_save(p,buf,bo);
    if(rc!=0) l1_audit_append("policy","quota","","error","quota_save_failed","quota_rules.conf persist failed");
    return rc;
}
/* ---------- v1.25.0 L2 策略执行：持久化/查询 ---------- */
static int l2exec_save(void){
    if(!L1S) return -1;
    char p[320]; lc_state_path(p,sizeof p,"l2_exec.conf");
    char buf[16384]; size_t o=0;
    int n=snprintf(buf+o,sizeof buf-o,"enforce=%d\n",L1S->l2exec_enabled?1:0); if(n>0) o+=(size_t)n;
    for(int i=0;i<LK_L1_MAX_L2RULES && o<sizeof buf-256;i++){
        L1L2RuleConf *r=&L1S->l2rule[i]; if(!r->used) continue;
        n=snprintf(buf+o,sizeof buf-o,"rule=%s\t%s\t%s\t%ld\t%ld\n",r->id,r->tool,r->action,r->hits,r->actions_taken);
        if(n>0) o+=(size_t)n;
    }
    for(int i=0;i<L1S->l2quar_n && i<LK_L1_MAX_L2SESS && o<sizeof buf-160;i++){
        n=snprintf(buf+o,sizeof buf-o,"quarantine=%s\n",L1S->l2quar[i]); if(n>0) o+=(size_t)n;
    }
    if(o<=0 || o>=sizeof buf) return -1;
    return lc_safe_save(p,buf,o);
}
static void l2exec_seed_defaults(void){
    if(!L1S) return;
    L1S->l2exec_enabled=0;
    struct { const char *id,*tool,*act; } d[] = {
        {"exec_orphan","tx_exec,shell_exec,exec_cmd,run_shell","deny"},
        {"opencap_sensitive","file_write_text,file_delete,file_remove","deny"},
        {"cap_deny","kernel/exec,kernel/shell","quarantine_session"}
    };
    int k=0;
    for(int i=0;i<3 && k<LK_L1_MAX_L2RULES;i++,k++){
        L1L2RuleConf *r=&L1S->l2rule[k]; memset(r,0,sizeof *r); r->used=1;
        snprintf(r->id,sizeof r->id,"%s",d[i].id); snprintf(r->tool,sizeof r->tool,"%s",d[i].tool); snprintf(r->action,sizeof r->action,"%s",d[i].act);
    }
    L1S->l2exec_rules_n=k;
}
static void l2exec_load(void){
    if(!L1S) return;
    char p[320]; lc_state_path(p,sizeof p,"l2_exec.conf");
    int lk=lc_lock_open(p,LOCK_SH);
    FILE *f=fopen(p,"r");
    if(!f){ l2exec_seed_defaults(); if(lk>=0){ flock(lk,LOCK_UN); close(lk); } return; }
    char line[400]; while(fgets(line,sizeof line,f)){
        char *nl=strchr(line,'\n'); if(nl) *nl=0;
        if(!strncmp(line,"enforce=",8)){ L1S->l2exec_enabled=atoi(line+8)?1:0; }
        else if(!strncmp(line,"rule=",5)){
            char *f1=strchr(line+5,'\t'); if(!f1) continue; *f1++=0;
            char *f2=strchr(f1,'\t'); if(!f2) continue; *f2++=0;
            char *f3=strchr(f2,'\t'); long hits=0,taken=0;
            if(f3){ *f3++=0; sscanf(f3,"%ld\t%ld",&hits,&taken); }
            if(!l2exec_action_ok(f2)) continue;
            int idx=-1; for(int i=0;i<LK_L1_MAX_L2RULES;i++) if(!L1S->l2rule[i].used){ idx=i; break; }
            if(idx<0) continue;
            L1L2RuleConf *r=&L1S->l2rule[idx]; memset(r,0,sizeof *r); r->used=1;
            snprintf(r->id,sizeof r->id,"%s",line+5); snprintf(r->tool,sizeof r->tool,"%s",f1); snprintf(r->action,sizeof r->action,"%s",f2); r->hits=hits; r->actions_taken=taken;
            if(idx+1>(int)L1S->l2exec_rules_n) L1S->l2exec_rules_n=idx+1;
        } else if(!strncmp(line,"quarantine=",11)){
            if(line[11] && L1S->l2quar_n<LK_L1_MAX_L2SESS) snprintf(L1S->l2quar[L1S->l2quar_n++],96,"%s",line+11);
        }
    }
    fclose(f);
    if(lk>=0){ flock(lk,LOCK_UN); close(lk); }
}
static void l2exec_json(SB *o){
    sb_put(o,"{\"enabled\":"); sb_put(o,(L1S&&L1S->l2exec_enabled)?"true":"false");
    sb_put(o,",\"mode\":"); sb_json_str(o,(L1S&&L1S->l2exec_enabled)?"enforce":"observe-only");
    sb_put(o,",\"kills\":0,\"rules\":[");
    int first=1;
    if(L1S) for(int i=0;i<LK_L1_MAX_L2RULES;i++){
        L1L2RuleConf *r=&L1S->l2rule[i]; if(!r->used) continue;
        if(!first) sb_putc(o,','); first=0;
        sb_put(o,"{\"id\":"); sb_json_str(o,r->id); sb_put(o,",\"tool\":"); sb_json_str(o,r->tool); sb_put(o,",\"action\":"); sb_json_str(o,r->action);
        sb_put(o,",\"hits\":"); sb_puti(o,(long)r->hits); sb_put(o,",\"actions_taken\":"); sb_puti(o,(long)r->actions_taken); sb_put(o,"}");
    }
    sb_put(o,"],\"quarantined\":[");
    if(L1S) for(int i=0;i<L1S->l2quar_n && i<LK_L1_MAX_L2SESS;i++){ if(i) sb_putc(o,','); sb_json_str(o,L1S->l2quar[i]); }
    sb_put(o,"],\"counters\":{\"hits\":"); sb_puti(o,L1S?L1S->l2exec_hits:0);
    sb_put(o,",\"observe\":"); sb_puti(o,L1S?L1S->l2exec_observe:0);
    sb_put(o,",\"applied\":"); sb_puti(o,L1S?L1S->l2exec_applied:0);
    sb_put(o,",\"denied\":"); sb_puti(o,L1S?L1S->l2exec_denied:0);
    sb_put(o,",\"throttled\":"); sb_puti(o,L1S?L1S->l2exec_throttled:0);
    sb_put(o,",\"throttle_denied\":"); sb_puti(o,L1S?L1S->l2exec_throttle_denied:0);
    sb_put(o,",\"revoked\":"); sb_puti(o,L1S?L1S->l2exec_revoked:0);
    sb_put(o,",\"quarantined\":"); sb_puti(o,L1S?L1S->l2exec_quarantined:0);
    sb_put(o,",\"unquarantined\":"); sb_puti(o,L1S?L1S->l2exec_unquarantined:0);
    sb_put(o,",\"whitelist_denied\":"); sb_puti(o,L1S?L1S->l2exec_whitelist_denied:0);
    sb_put(o,",\"kills\":0}}");
}
static void lc_quota_load(void){
    if(!L1S) return;
    char p[320]; lc_state_path(p,sizeof p,"quota_rules.conf"); FILE *f=fopen(p,"r"); if(!f) return;
    char line[256]; while(fgets(line,sizeof line,f)){
        char kind[16]={0},sub[64]={0}; long pm=0,bg=0,cc=0,cr=0;
        if(sscanf(line,"%15[^\t]\t%63[^\t]\t%ld\t%ld\t%ld\t%ld",kind,sub,&pm,&bg,&cc,&cr)<2) continue;
        if(!l1_quota_kind_ok(kind)) continue;
        int idx=-1; for(int i=0;i<LK_L1_MAX_QUOTA;i++) if(!L1S->quota[i].used){ idx=i; break; }
        if(idx<0) break;
        L1QuotaRule *r=&L1S->quota[idx]; memset(r,0,sizeof *r); r->used=1;
        snprintf(r->kind,sizeof r->kind,"%s",kind); snprintf(r->subject,sizeof r->subject,"%s",sub);
        r->per_min=pm; r->budget_calls=bg; r->max_concurrency=cc; r->created_ms=cr>0?cr:wall_ms();
        if(idx+1>(int)L1S->quota_rules_n) L1S->quota_rules_n=idx+1;
    }
    fclose(f);
}
static void l1_init_state(void){
    L1S=(L1State*)mmap(NULL,sizeof(L1State),PROT_READ|PROT_WRITE,MAP_SHARED|MAP_ANONYMOUS,-1,0);
    if(L1S==MAP_FAILED){ L1S=NULL; return; }
    memset((void*)L1S,0,sizeof(L1State));
    L1S->magic=LK_L1_MAGIC;
    const char *ev=getenv("LEMON_CAP_ENFORCE");
    L1S->cap_enabled = (ev && (!strcmp(ev,"1")||!strcasecmp(ev,"true")||!strcasecmp(ev,"enforce"))) ? 1 : 0;
    const char *dc=getenv("LEMON_CAP_DEFAULT");
    L1S->cap_default_class = l1_parse_class(dc, LK_CAP_RO);
    const char *ap=getenv("LEMON_L1_AUDIT");
    if(!ap || !*ap) ap="/data/lemonbrain/logs/l1_audit.jsonl";
    snprintf(L1S->audit_path,sizeof L1S->audit_path,"%s",ap);
    l1_mkdir_parents(L1S->audit_path);
    l1_init_auth_config();
    lc_quota_load();
    l2exec_load();
    g_l1_client[0]=0; snprintf(g_l1_client,sizeof g_l1_client,"local");
    g_l1_token_fp[0]=0; g_l1_session[0]=0; g_l1_ns_req[0]=0;
}

static void do_kernel_search(const char *body, size_t blen, SB *out, const char *idraw){
    const char *e = body + blen;
    char qraw[384] = "";
    int limit = 10;
    const char *pv=NULL; size_t pl=0;
    if(json_find(body,e,"params",&pv,&pl)){
        if(!json_str(pv,pv+pl,"query",qraw,sizeof qraw)) json_str(pv,pv+pl,"q",qraw,sizeof qraw);
        limit = json_int(pv,pv+pl,"limit",10);
    }
    if(!qraw[0]) json_str(body,e,"query",qraw,sizeof qraw);
    if(limit < 1) limit = 1;
    if(limit > SR_MAX) limit = SR_MAX;
    const char *qs = skip_ws(qraw, qraw+strlen(qraw));
    char ql[384]; snprintf(ql,sizeof ql,"%s",qs);
    size_t qlen = strlen(ql);
    while(qlen && (ql[qlen-1]==' '||ql[qlen-1]=='\t')) ql[--qlen]=0;
    for(size_t i=0;i<qlen;i++) ql[i] = (char)tolower((unsigned char)ql[i]);
    sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out, idraw && *idraw ? idraw : "null");
    if(!ql[0]){
        sb_put(out,",\"error\":{\"code\":-32602,\"message\":\"kernel/search: missing query\"}}");
        return;
    }
    char toks[8][48]; int nt = 0;
    { const char *p = ql; while(*p && nt < 8){ while(*p==' '||*p=='\t') p++; if(!*p) break; const char *s0=p; while(*p && *p!=' ' && *p!='\t') p++; size_t l=(size_t)(p-s0); if(l>47) l=47; memcpy(toks[nt], s0, l); toks[nt][l]=0; nt++; } }
    g_sr_n = 0;
    /* v1.17.0 (S4): 预计算查询 need 位图；任何可命中项都必须通过字节存在性预滤 */
    unsigned long long need_q[4]; sr_mask_need(need_q, ql, qlen);
    unsigned long long need_t[8][4]; unsigned char need_tok_ok[8];
    for(int i=0;i<nt;i++){ size_t tl=strlen(toks[i]); sr_mask_need(need_t[i], toks[i], tl);
        unsigned long long z[4]={0,0,0,0}; need_tok_ok[i]=(tl>0 && !(need_t[i][0]==0&&need_t[i][1]==0&&need_t[i][2]==0&&need_t[i][3]==0)); (void)z; }
    for(int i=0;i<TN;i++){
        const char *nm = TL[i].name, *ct = TL[i].cat, *ds = TL[i].desc;
        if(g_l1_ns_req[0] && !l1_ns_allow_tool(nm)) continue;
        int may = sr_mask_sub(need_q, TL[i].mk_name, TL[i].mk_cat, TL[i].mk_desc);
        for(int k=0; !may && k<nt; k++) if(need_tok_ok[k] && sr_mask_sub(need_t[k], TL[i].mk_name, TL[i].mk_cat, TL[i].mk_desc)) may=1;
        if(!may) continue;
        int sc = sr_score(nm, ct, ds, ql, toks, nt);
        if(sc>0){ ToolStat *st = stat_find(nm); sr_offer(nm, 1, ct, ds, sc, st?st->calls:0); }
    }
    if(UP_ENABLED){
        /* v1.13.1 (A-P2-02): TTL 过期检查前移——v1.13.0 只有 up_tools_get() 负责刷新，
         * 索引命中时 arr=NULL 永远走不到，只发 kernel/search 上游清单就永不刷新 */
        if(M && !(M->up_ok && now_ms() - M->up_ts < UP_TTL_MS)) up_tools_refresh_shared();
        /* v1.13.0: 索引优先（省掉 473KB malloc+memcpy 与每请求 418 个对象的 JSON 重解析）
         * v1.13.1 (A-P2-01): 读侧严格 seqlock——奇数代际显式拒读；扫完复核代际未变，变了回滚重试/退老路 */
        int used_idx = 0;
        if(UI && M && M->up_ok){
            static SrHit sr_bak[SR_MAX];
            for(int attempt=0; attempt<4 && !used_idx; attempt++){
                long g1 = M->up_gen;
                if(!g1 || (g1 & 1)){ sched_yield(); continue; }          /* odd: 刷新写进行中，拒读 */
                if(UI->gen != g1 || UI->n <= 0) break;                   /* 代际对不上：退老路解析 JSON */
                __sync_synchronize();
                memcpy(sr_bak, g_sr, sizeof g_sr);
                int nbak = g_sr_n;
                int un = UI->n; if(un > UPIDX_MAX) un = UPIDX_MAX;
                for(int i=0;i<un;i++){
                    const char *nm = UI->e[i].name, *ds = UI->e[i].desc;
                    if(!nm[0] || reg_find(nm)) continue;
                    if(g_l1_ns_req[0] && !l1_ns_allow_tool(nm)) continue;
                    int sc = sr_score(nm, "", ds, ql, toks, nt);
                    if(sc > 0){
                        ToolStat *st = stat_find(nm);
                        sr_offer(nm, 0, "", ds, sc, st?st->calls:0);
                    }
                }
                __sync_synchronize();
                if(M->up_gen == g1 && UI->gen == g1){ used_idx = 1; break; }
                memcpy(g_sr, sr_bak, sizeof g_sr); g_sr_n = nbak;        /* 读到撕裂：回滚本轮得分 */
                sched_yield();
            }
            if(used_idx) __sync_fetch_and_add(&M->sr_upidx_hit,1);
        }
        if(!used_idx && M) __sync_fetch_and_add(&M->sr_upidx_miss,1);
        char *arr = used_idx ? NULL : up_tools_get();
        if(arr){
            size_t al = strlen(arr);
            const char *p = arr;
            p = skip_ws(p, arr+al);
            if(p < arr+al && *p=='[') p++;
            for(;;){
                p = skip_ws(p, arr+al);
                if(p >= arr+al || *p==']') break;
                const char *ms = p;
                p = skip_value(p, arr+al);
                size_t ml = (size_t)(p - ms);
                char nm[128] = "", ds[512] = "";
                if(json_str(ms, ms+ml, "name", nm, sizeof nm) && !reg_find(nm)){
                    if(!(g_l1_ns_req[0] && !l1_ns_allow_tool(nm))){
                        if(!json_str(ms, ms+ml, "description", ds, sizeof ds)) ds[0]=0;
                        int sc = sr_score(nm, "", ds, ql, toks, nt);
                        if(sc > 0){
                            ToolStat *st = stat_find(nm);
                            sr_offer(nm, 0, "", ds, sc, st?st->calls:0);
                        }
                    }
                }
                p = skip_ws(p, arr+al);
                if(p < arr+al && *p==',') p++;
            }
            free(arr);
        }
    }
    if(M) __sync_fetch_and_add(&M->sr_calls,1);
    int n = g_sr_n < limit ? g_sr_n : limit;
    sb_put(out,",\"result\":{\"query\":"); sb_json_str(out, ql);
    sb_put(out,",\"count\":"); sb_puti(out, n);
    sb_put(out,",\"matches\":[");
    for(int i=0;i<n;i++){
        if(i) sb_putc(out,',');
        SrHit *h = &g_sr[i];
        sb_put(out,"{\"name\":"); sb_json_str(out,h->name);
        sb_put(out,",\"local\":"); sb_put(out, h->local?"true":"false");
        if(h->cat[0]){ sb_put(out,",\"cat\":"); sb_json_str(out,h->cat); }
        char dclip[201]; size_t dl = strlen(h->desc);
        size_t cut = dl>160 ? utf8_clip(h->desc,160) : dl;
        if(cut>200) cut=200;
        memcpy(dclip,h->desc,cut); dclip[cut]=0;
        sb_put(out,",\"desc\":"); sb_json_str(out,dclip);
        sb_put(out,",\"score\":"); sb_puti(out,h->score);
        sb_put(out,",\"calls\":"); sb_puti(out,h->calls);
        sb_put(out,"}");
    }
    sb_put(out,"]}}");
}

/* ============================================================
 * v1.12.0 新功能：批量调用 kernel/batch + 在线基准 kernel/bench
 * ============================================================ */
static void bench_stat(long *v, int n, long *o_min, long *o_p50, long *o_p95, long *o_max, long *o_avg){
    long t[256];
    *o_min=*o_p50=*o_p95=*o_max=*o_avg=0;
    if(n <= 0 || !v) return;
    if(n > 256) n = 256;
    long sum = 0;
    for(int i=0;i<n;i++){ t[i]=v[i]; sum += v[i]; }
    for(int i=1;i<n;i++){ long k=t[i]; int j=i-1; while(j>=0 && t[j]>k){ t[j+1]=t[j]; j--; } t[j+1]=k; }
    *o_min = t[0]; *o_max = t[n-1]; *o_avg = sum/n;
    int k50 = (int)(((long)n*50+99)/100)-1; if(k50<0) k50=0; if(k50>=n) k50=n-1;
    int k95 = (int)(((long)n*95+99)/100)-1; if(k95>=n) k95=n-1;
    *o_p50 = t[k50]; *o_p95 = t[k95];
}
static void sb_bench_group(SB *o, const char *name, long *us, int n, int ok){
    long mn=0,p50=0,p95=0,mx=0,av=0;
    bench_stat(us,n,&mn,&p50,&p95,&mx,&av);
    sb_put(o,"\""); sb_put(o,name); sb_put(o,"\":{\"ok\":");  sb_puti(o,ok>0?1:0);
    sb_put(o,",\"n\":");      sb_puti(o,n);
    sb_put(o,",\"min_us\":"); sb_puti(o,mn);
    sb_put(o,",\"p50_us\":"); sb_puti(o,p50);
    sb_put(o,",\"p95_us\":"); sb_puti(o,p95);
    sb_put(o,",\"max_us\":"); sb_puti(o,mx);
    sb_put(o,",\"avg_us\":"); sb_puti(o,av);
    sb_put(o,"}");
}
/* 执行一个工具（与 tools/call 同语义）：ok=1 成功，code=退出码（-1 表示未执行） */
static void batch_exec_one(const char *nm, const char *ar, size_t al, SB *text, int *ok, int *code){
    *ok = 0; *code = -1;
    if(!name_valid(nm)){ sb_put(text,"unknown tool: invalid name"); return; }
    Tool *t = reg_find(nm);
    if(t){
        if(t->required && *t->required){
            char miss[256];
            if(req_missing(ar,al,t->required,miss,sizeof miss)){
                char m2[420];
                snprintf(m2,sizeof m2,"missing required argument(s): %s",miss);
                sb_put(text,m2);
                return;
            }
        }
        if(ar && al>1) args_collect(ar,al); else args_reset();
        if(strncmp(t->cmd,"@builtin:",9)==0){
            sb_put(text,"builtin tool: call it directly (not supported inside kernel/batch)");
            args_reset();
            return;
        }
        SB cm; sb_init(&cm);
        subst_cmd(t->cmd,&cm);
        int c = exec_tpl(cm.p, t->timeout, text);
        sb_free(&cm);
        args_reset();
        *ok = 1; *code = c;
        return;
    }
    if(UP_ENABLED){
        SB u; sb_init(&u);
        int rc = up_call(nm, ar, al, &u, UP_TIMEOUT);
        if(rc == 0){ if(u.p && u.len) sb_putn(text,u.p,u.len); *ok = 1; *code = 0; }
        else sb_put(text, (u.p && u.len) ? u.p : "upstream unavailable");
        sb_free(&u);
        return;
    }
    sb_put(text,"unknown tool");
}

/* ============================================================
 * v1.15.0 (M3): Tasks 扩展（MCP 2026-07-28 · io.modelcontextprotocol/tasks）
 *   并入线上 v1.9.0 维护线语义：客户端 _meta 声明扩展 + 单次调用传 async=1
 *   → 返回 resultType:"task"；detached worker 执行完把终态原子落盘；
 *   tasks/get 轮询，tasks/update / tasks/cancel 确认。
 *   老客户端不声明扩展 → 永远走同步，行为零变化。
 * ============================================================ */
static const char *tasks_dir(void){
    const char *d = getenv("LEMON_TASKS_DIR");   /* 便于本地回归隔离；生产走 TASKS_DIR */
    return (d && *d) ? d : TASKS_DIR;
}
static void tasks_dir_ensure(void){ mkdir(tasks_dir(),0775); }

static int task_id_ok(const char *id){
    if(!id || !*id) return 0;
    size_t n=0;
    for(const char *p=id; *p; p++){
        if(++n>64) return 0;
        if(!isalnum((unsigned char)*p) && *p!='-') return 0;
    }
    return n>0;
}

static void task_write_raw(const char *id, const char *json){
    if(!task_id_ok(id) || !json) return;
    tasks_dir_ensure();
    char tmp[512], dst[512];
    snprintf(tmp,sizeof tmp,"%s/.%s.tmp",tasks_dir(),id);
    snprintf(dst,sizeof dst,"%s/%s.json",tasks_dir(),id);
    int fd=open(tmp,O_WRONLY|O_CREAT|O_TRUNC,0664);
    if(fd<0) return;
    if(write_all(fd,json,strlen(json))<0){ close(fd); unlink(tmp); return; }
    fsync(fd); close(fd);
    if(rename(tmp,dst)!=0) unlink(tmp);
}

/* v1.16.0 (B4): ISO 8601 UTC 毫秒时间串（SEP-2663 createdAt/lastUpdatedAt）；旧 *Ms 数值字段保留兼容 */
static void iso8601_utc_ms(long ms, char *out, size_t n){
    time_t sec = (time_t)(ms / 1000);
    int milli = (int)(ms % 1000);
    if(milli < 0){ milli += 1000; sec -= 1; }
    struct tm tmv;
    gmtime_r(&sec, &tmv);
    snprintf(out, n, "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ",
             tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday,
             tmv.tm_hour, tmv.tm_min, tmv.tm_sec, milli);
}

static void task_write_start(const char *id, long created, long created_wall){
    SB j; sb_init(&j);
    char ca[40], ua[40];
    long upd = now_ms();
    iso8601_utc_ms(created_wall, ca, sizeof ca);
    iso8601_utc_ms(wall_ms(), ua, sizeof ua);
    sb_put(&j,"{\"taskId\":"); sb_json_str(&j,id);
    sb_put(&j,",\"status\":\"working\",\"statusMessage\":\"task is working\",\"ttlMs\":"); sb_puti(&j,TASK_TTL_MS);
    sb_put(&j,",\"pollIntervalMs\":"); sb_puti(&j,TASK_POLL_MS);
    sb_put(&j,",\"createdAt\":"); sb_json_str(&j,ca);
    sb_put(&j,",\"lastUpdatedAt\":"); sb_json_str(&j,ua);
    sb_put(&j,",\"createdAtMs\":"); sb_puti(&j,created);
    sb_put(&j,",\"updatedAtMs\":"); sb_puti(&j,upd);
    sb_put(&j,"}");
    task_write_raw(id,j.p);
    sb_free(&j);
}

/* 终态落盘：completed=有 result；failed=有 error；cancelled=协作取消 */
static void task_write_final(const char *id, long created, long created_wall, const char *text, int code, int cancelled){
    int failed = (!cancelled) && (code<0 || code==124 || code==125);
    SB j; sb_init(&j);
    const char *stmsg = cancelled ? "task cancelled" : (failed ? (code==124 ? "task timed out" : (code<0 ? "task exec failed" : "task killed by signal")) : "task completed");
    char ca[40], ua[40];
    long upd = now_ms();
    iso8601_utc_ms(created_wall, ca, sizeof ca);
    iso8601_utc_ms(wall_ms(), ua, sizeof ua);
    sb_put(&j,"{\"taskId\":"); sb_json_str(&j,id);
    sb_put(&j,",\"status\":");
    sb_put(&j, cancelled ? "\"cancelled\"" : (failed ? "\"failed\"" : "\"completed\""));
    sb_put(&j,",\"statusMessage\":"); sb_json_str(&j,stmsg);
    sb_put(&j,",\"ttlMs\":"); sb_puti(&j,TASK_TTL_MS);
    sb_put(&j,",\"pollIntervalMs\":"); sb_puti(&j,TASK_POLL_MS);
    sb_put(&j,",\"createdAt\":"); sb_json_str(&j,ca);
    sb_put(&j,",\"lastUpdatedAt\":"); sb_json_str(&j,ua);
    sb_put(&j,",\"createdAtMs\":"); sb_puti(&j,created);
    sb_put(&j,",\"updatedAtMs\":"); sb_puti(&j,upd);
    if(!cancelled && failed){
        sb_put(&j,",\"error\":{\"code\":-32000,\"message\":");
        sb_json_str(&j, stmsg);
        sb_put(&j,"}");
    } else if(!cancelled){
        sb_put(&j,",\"result\":{\"content\":[{\"type\":\"text\",\"text\":");
        sb_json_str(&j, text?text:"");
        sb_put(&j,"}],\"isError\":");
        sb_put(&j, code==0?"false":"true");
        sb_put(&j,"}");
    }
    sb_put(&j,"}");
    task_write_raw(id,j.p);
    sb_free(&j);
}

/* detached worker：关掉继承的客户端 fd（否则客户端等不到 EOF），独立进程组执行 */
static void task_spawn(const char *id, long created, long created_wall, const char *cmd, int timeout_ms){
    if(!task_id_ok(id) || !cmd || !*cmd) return;
    pid_t pid = fork();
    if(pid<0) return;
    if(pid==0){
        setsid();
        for(int fd=3; fd<256; fd++) close(fd);
        int dn = open("/dev/null",O_RDWR);
        if(dn>=0){ dup2(dn,0); if(dn>2) close(dn); }
        if(timeout_ms < 1000) timeout_ms = 1000;
        SB o; sb_init(&o);
        int code = 0;
        run_sh(cmd, timeout_ms, &o, &code);
        char cpath[512];
        snprintf(cpath,sizeof cpath,"%s/%s.cancel",tasks_dir(),id);
        int cancelled = (access(cpath,F_OK)==0);
        SB text; sb_init(&text);
        if(code>=0){
            sb_put(&text,"[exit="); sb_puti(&text,code); sb_put(&text,"]\n");
            if(o.len) sb_putn(&text,o.p,o.len);
        } else sb_put(&text,"exec failed");
        task_write_final(id, created, created_wall, text.p, code, cancelled);
        sb_free(&text);
        sb_free(&o);
        _exit(0);
    }
}

/* v1.15.0 (M5): resources/read 的 ui://kernel/status 面板（并入线上 v1.9.0 线的 MCP App 资源） */
static void sb_resource_status_html(SB *h){
    sb_put(h,"<!doctype html><html><head><meta charset=\"utf-8\"><title>小柠檬内核</title><style>");
    sb_put(h,"body{font:14px system-ui;background:#0b0f14;color:#d7e2ea;margin:0;padding:16px}h1{font-size:18px;margin:0 0 12px}");
    sb_put(h,".k{color:#7ad3ff;font-size:12px}.row{display:flex;gap:12px;flex-wrap:wrap}");
    sb_put(h,".box{background:#121a22;border-radius:10px;padding:10px 14px;min-width:104px}.n{font-size:22px;font-weight:700}</style></head><body>");
    sb_put(h,"<h1>小柠檬内核 <span id=v></span></h1><div class=row id=r></div><script>");
    sb_put(h,"async function j(u){const r=await fetch(u);return r.json()}");
    sb_put(h,"(async()=>{try{const h=await j('/healthz'),m=await j('/metrics');");
    sb_put(h,"document.getElementById('v').textContent=h.version+' / '+h.protocol;");
    sb_put(h,"const it=[['工具',h.tools],['本地',m.local_tools],['请求',m.requests],['失败',m.failures],['调用',m.calls],['上游',m.upstream_calls]];");
    sb_put(h,"document.getElementById('r').innerHTML=it.map(a=>'<div class=box><div class=k>'+a[0]+'</div><div class=n>'+a[1]+'</div></div>').join('');");
    sb_put(h,"}catch(e){document.getElementById('r').textContent='加载失败: '+e}})();</script></body></html>");
}

/* ============================================================
 * v1.17.0 (L1-a): LEMON_CONFORMANCE_PROFILE=1 专用固定夹具
 * 默认关闭：不改变生产工具数/路由/legacy 字节契约；仅在独立验证端口开启。
 * ============================================================ */
static int g_conf_profile = -1;
static int g_conf_sse = 0;
static int g_conf_raw = 0;
static int conf_on(void){
    if(g_conf_profile < 0){
        const char *v = getenv("LEMON_CONFORMANCE_PROFILE");
        g_conf_profile = (v && strcmp(v,"1")==0) ? 1 : 0;
    }
    return g_conf_profile;
}
static const char CONF_PNG_B64[] = "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNkYAAAAAYAAjCB0C8AAAAASUVORK5CYII=";
static const char CONF_WAV_B64[] = "UklGRiQAAABXQVZFZm10IBAAAAABAAEAQB8AAEAfAAABAAgAZGF0YQAAAAA=";

static unsigned long long conf_fnv(const char *s){
    unsigned long long h = 1469598103934665603ULL;
    for(const unsigned char *p=(const unsigned char*)s; *p; p++){
        h ^= (unsigned long long)*p; h *= 1099511628211ULL;
    }
    return h;
}
static void conf_state_make(char *out, size_t n, const char *ctx, int round){
    char pay[256];
    snprintf(pay,sizeof pay,"cs1|%s|%d",ctx,round);
    unsigned long long h = conf_fnv(pay) ^ 0x9e3779b97f4a7c15ULL;
    snprintf(out,n,"cs1.%d.%016llx",round,h);
}
static int conf_state_ok(const char *st, const char *ctx){
    if(!st || strncmp(st,"cs1.",4)!=0) return 0;
    int round = -1; unsigned long long h = 0;
    if(sscanf(st,"cs1.%d.%16llx",&round,&h)!=2) return 0;
    if(round<0 || round>8) return 0;
    char ex[128]; conf_state_make(ex,sizeof ex,ctx,round);
    return strcmp(ex,st)==0;
}
/* 返回 1=已处理 */
static int conf_find_mjson(const char *obj, size_t len, const char *key, const char **vs, size_t *vl){
    return json_find(obj, obj+len, key, vs, vl);
}
static int conf_caps_has(const char *body, const char *e, const char *cap){
    const char *pv=NULL; size_t pl=0;
    if(!json_find(body,e,"params",&pv,&pl)) return 0;
    const char *mv=NULL; size_t ml=0;
    if(!json_find(pv,pv+pl,"_meta",&mv,&ml)) return 0;
    const char *cv=NULL; size_t cl=0;
    if(!json_find(mv,mv+ml,"io.modelcontextprotocol/clientCapabilities",&cv,&cl)) return 0;
    char pat[64]; snprintf(pat,sizeof pat,"\"%s\"",cap);
    return memmem(cv,cl,pat,strlen(pat))!=NULL;
}
static void conf_err(SB *out, const char *idraw, int code, const char *msg){
    sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,idraw[0]?idraw:"null");
    sb_put(out,",\"error\":{\"code\":"); sb_puti(out,code);
    sb_put(out,",\"message\":"); sb_json_str(out,msg); sb_put(out,"}}");
}
/* 构造 InputRequiredResult：
 * kind 0=elicitation(user_name/name), 1=sampling(capital), 2=roots, 3=multiple(3 keys),
 * 4=capabilities(sampling-only), 5=multi_round round0(name)/round1(color),
 * 6=request_state(confirm), 7=tampered(ok), 8=prompt(context) */
static void conf_ir(SB *out, const char *idraw, int kind, int round, const char *ctx){
    char st[128]; conf_state_make(st,sizeof st,ctx,round);
    sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,idraw[0]?idraw:"null");
    sb_put(out,",\"result\":{\"resultType\":\"input_required\",\"requestState\":"); sb_json_str(out,st);
    sb_put(out,",\"inputRequests\":{");
    int first = 1;
#define CONF_IR_ADD(keyname, meth, paramsjson) do { \
        if(!first) sb_putc(out,','); first=0; \
        sb_json_str(out,keyname); sb_put(out,":{\"method\":"); sb_json_str(out,meth); \
        sb_put(out,",\"params\":"); sb_put(out,paramsjson); sb_put(out,"}"); \
    } while(0)
    const char *ELIC_NAME = "{\"message\":\"What is your name?\",\"requestedSchema\":{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\"}},\"required\":[\"name\"]}}";
    const char *ELIC_COLOR = "{\"message\":\"What is your favorite color?\",\"requestedSchema\":{\"type\":\"object\",\"properties\":{\"color\":{\"type\":\"string\"}},\"required\":[\"color\"]}}";
    const char *ELIC_CONFIRM = "{\"message\":\"Please confirm\",\"requestedSchema\":{\"type\":\"object\",\"properties\":{\"ok\":{\"type\":\"boolean\"}}}}";
    const char *ELIC_CTX = "{\"message\":\"Provide context\",\"requestedSchema\":{\"type\":\"object\",\"properties\":{\"context\":{\"type\":\"string\"}}}}";
    const char *SAMP = "{\"messages\":[{\"role\":\"user\",\"content\":{\"type\":\"text\",\"text\":\"What is the capital of France?\"}}],\"maxTokens\":100}";
    if(kind==0) CONF_IR_ADD("user_name","elicitation/create",ELIC_NAME);
    else if(kind==1) CONF_IR_ADD("capital","sampling/createMessage",SAMP);
    else if(kind==2) CONF_IR_ADD("roots","roots/list","{}");
    else if(kind==3){
        CONF_IR_ADD("user_name","elicitation/create",ELIC_NAME);
        CONF_IR_ADD("capital","sampling/createMessage",SAMP);
        CONF_IR_ADD("roots","roots/list","{}");
    } else if(kind==4){
        CONF_IR_ADD("capital","sampling/createMessage",SAMP);
    } else if(kind==5){
        if(round==0) CONF_IR_ADD("name","elicitation/create",ELIC_NAME);
        else CONF_IR_ADD("color","elicitation/create",ELIC_COLOR);
    } else if(kind==6) CONF_IR_ADD("confirm","elicitation/create",ELIC_CONFIRM);
    else if(kind==7) CONF_IR_ADD("ok","elicitation/create",ELIC_CONFIRM);
    else if(kind==8) CONF_IR_ADD("context","elicitation/create",ELIC_CTX);
#undef CONF_IR_ADD
    sb_put(out,"}}}");
}
/* 校验 inputResponses 某键值是否为对象；返回 1=是对象，0=不是 */
static int conf_resp_obj(const char *ir, size_t irl, const char *key, const char **vs, size_t *vl){
    return json_find(ir, ir+irl, key, vs, vl) && *vl>1 && (*vs)[0]=='{';
}
/* 检测 inputResponses 是否合法 JSON 对象 */
static int conf_ir_obj(const char *body, size_t blen, const char **ir, size_t *irl){
    const char *pv=NULL; size_t pl=0;
    if(!json_find(body,body+blen,"params",&pv,&pl)) return 0;
    if(!json_find(pv,pv+pl,"inputResponses",ir,irl)) return 0;
    return (*irl>0 && (*ir)[0]=='{') ? 1 : -1; /* -1 存在但非对象/null */
}
/* 处理 L1-a tools/call 夹具；返回 1=已处理 */
static int conf_tool_call(const char *body, size_t blen, const char *e, const char *name,
                          const char *pv, size_t pl, const char *ar, size_t al,
                          SB *out, const char *idraw){
    const char *prog = NULL; size_t progl = 0;
    char ptoken[128]="";
    if(json_find(pv,pv+pl,"_meta",&prog,&progl)) json_str(prog,prog+progl,"progressToken",ptoken,sizeof ptoken);
    const char *rstate = NULL; size_t rstatel = 0;
    char rstateb[256]="";
    if(json_find(pv,pv+pl,"requestState",&rstate,&rstatel)){
        json_str(pv,pv+pl,"requestState",rstateb,sizeof rstateb);
    }
    const char *ir=NULL; size_t irl=0;
    int irok = conf_ir_obj(body,blen,&ir,&irl);
    /* 简单内容夹具 */
    if(!strcmp(name,"test_simple_text")){
        sb_result_text(out,idraw,"This is a simple text response for testing.",0); return 1;
    }
    if(!strcmp(name,"test_error_handling")){
        sb_result_text(out,idraw,"This is an error response for testing.",1); return 1;
    }
    if(!strcmp(name,"json_schema_2020_12_tool")){
        sb_result_text(out,idraw,"json_schema_2020_12_tool ok",0); return 1;
    }
    if(!strcmp(name,"test_missing_capability")){
        if(!conf_caps_has(body,e,"sampling")){
            g_http_code = 400;
            sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,idraw[0]?idraw:"null");
            sb_put(out,",\"error\":{\"code\":-32021,\"message\":\"Missing required client capability: sampling\",\"data\":{\"requiredCapabilities\":{\"sampling\":{}}}}}");
            return 1;
        }
        sb_result_text(out,idraw,"sampling capability declared",0); return 1;
    }
    if(!strcmp(name,"test_image_content")){
        sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,idraw[0]?idraw:"null");
        sb_put(out,",\"result\":{\"content\":[{\"type\":\"image\",\"mimeType\":\"image/png\",\"data\":\"");
        sb_put(out,CONF_PNG_B64); sb_put(out,"\"}]}}"); return 1;
    }
    if(!strcmp(name,"test_audio_content")){
        sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,idraw[0]?idraw:"null");
        sb_put(out,",\"result\":{\"content\":[{\"type\":\"audio\",\"mimeType\":\"audio/wav\",\"data\":\"");
        sb_put(out,CONF_WAV_B64); sb_put(out,"\"}]}}"); return 1;
    }
    if(!strcmp(name,"test_embedded_resource")){
        sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,idraw[0]?idraw:"null");
        sb_put(out,",\"result\":{\"content\":[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded-resource\",\"mimeType\":\"text/plain\",\"text\":\"This is an embedded resource content.\"}}]}}");
        return 1;
    }
    if(!strcmp(name,"test_multiple_content_types")){
        sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,idraw[0]?idraw:"null");
        sb_put(out,",\"result\":{\"content\":[{\"type\":\"text\",\"text\":\"Multiple content types test:\"},{\"type\":\"image\",\"mimeType\":\"image/png\",\"data\":\"");
        sb_put(out,CONF_PNG_B64);
        sb_put(out,"\"},{\"type\":\"resource\",\"resource\":{\"uri\":\"test://mixed-content-resource\",\"mimeType\":\"application/json\",\"text\":\"{\\\"test\\\":\\\"data\\\",\\\"value\\\":123}\"}}]}}");
        return 1;
    }
    if(!strcmp(name,"test_tool_with_progress")){
        if(ptoken[0]){
            g_conf_sse = 1; g_conf_raw = 1;
            int vals[3] = {0,50,100};
            for(int i=0;i<3;i++){
                sb_put(out,"data: {\"jsonrpc\":\"2.0\",\"method\":\"notifications/progress\",\"params\":{\"progressToken\":");
                sb_json_str(out,ptoken); sb_put(out,",\"progress\":"); sb_puti(out,vals[i]);
                sb_put(out,",\"total\":100}}\n\n");
            }
            sb_put(out,"data: {\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,idraw[0]?idraw:"null");
            sb_put(out,",\"result\":{\"resultType\":\"complete\",\"content\":[{\"type\":\"text\",\"text\":\"Progress tool done.\"}]}}\n\n");
            return 1;
        }
        sb_result_text(out,idraw,"Progress tool done.",0); return 1;
    }
    /* --- InputRequiredResult 家族 --- */
    const char *irkey = NULL;
    const char *irctx = name;
    if(!strcmp(name,"test_input_required_result_elicitation")) irkey="user_name";
    else if(!strcmp(name,"test_input_required_result_sampling")) irkey="capital";
    else if(!strcmp(name,"test_input_required_result_list_roots")) irkey="roots";
    else if(!strcmp(name,"test_input_required_result_request_state")) irkey="confirm";
    else if(!strcmp(name,"test_input_required_result_capabilities")) irkey="capital";
    else if(!strcmp(name,"test_input_required_result_tampered_state")) irkey="ok";
    else if(!strcmp(name,"test_input_required_result_multiple_inputs")) irkey=NULL;
    else if(!strcmp(name,"test_input_required_result_multi_round")) irkey=(irok==1 && memmem(ir,irl,"\"marker\":\"r2\"",14))?"color":"name";
    else return 0;
    /* 非法 inputResponses（存在但非对象）→ JSON-RPC error，绝不静默完成 */
    if(irok < 0){
        conf_err(out,idraw,-32602,"Invalid params: inputResponses must be an object");
        return 1;
    }
    int kind = 0;
    if(!strcmp(name,"test_input_required_result_elicitation")) kind=0;
    else if(!strcmp(name,"test_input_required_result_sampling")) kind=1;
    else if(!strcmp(name,"test_input_required_result_list_roots")) kind=2;
    else if(!strcmp(name,"test_input_required_result_multiple_inputs")) kind=3;
    else if(!strcmp(name,"test_input_required_result_capabilities")) kind=4;
    else if(!strcmp(name,"test_input_required_result_multi_round")) kind=5;
    else if(!strcmp(name,"test_input_required_result_request_state")) kind=6;
    else if(!strcmp(name,"test_input_required_result_tampered_state")) kind=7;
    /* R1：没有 inputResponses → 返回 InputRequiredResult */
    if(irok != 1){
        conf_ir(out,idraw,kind,0,irctx);
        return 1;
    }
    /* 篡改校验：带 requestState 且不合法 → -32602（tampered-state 核心断言） */
    if(rstateb[0] && strcmp(name,"test_input_required_result_multi_round")!=0){
        if(!conf_state_ok(rstateb,irctx)){
            conf_err(out,idraw,-32602,"Invalid params: tampered requestState");
            return 1;
        }
    }
    if(kind==3){ /* multiple_inputs: 需三键齐全且均为对象 */
        const char *vs=NULL; size_t vl=0;
        if(!conf_resp_obj(ir,irl,"user_name",&vs,&vl) || !conf_resp_obj(ir,irl,"capital",&vs,&vl) || !conf_resp_obj(ir,irl,"roots",&vs,&vl)){
            conf_ir(out,idraw,kind,0,irctx); return 1;
        }
        sb_result_text(out,idraw,"All inputs received.",0); return 1;
    }
    if(kind==5){ /* multi_round */
        int round = (rstateb[0] && strstr(rstateb,"cs1.1.")==rstateb) ? 1 : 0;
        if(round==0){
            const char *vs=NULL; size_t vl=0;
            if(!conf_state_ok(rstateb,irctx) || !conf_resp_obj(ir,irl,"name",&vs,&vl)){
                if(!conf_resp_obj(ir,irl,"name",&vs,&vl)){ conf_ir(out,idraw,kind,0,irctx); return 1; }
                conf_err(out,idraw,-32602,"Invalid params: bad requestState"); return 1;
            }
            conf_ir(out,idraw,kind,1,irctx); return 1;
        } else {
            const char *vs=NULL; size_t vl=0;
            if(!conf_state_ok(rstateb,irctx)){ conf_err(out,idraw,-32602,"Invalid params: bad requestState"); return 1; }
            if(!conf_resp_obj(ir,irl,"color",&vs,&vl)){ conf_ir(out,idraw,kind,1,irctx); return 1; }
            sb_result_text(out,idraw,"Multi-round complete.",0); return 1;
        }
    }
    {
        const char *vs=NULL; size_t vl=0;
        if(!conf_resp_obj(ir,irl,irkey,&vs,&vl)){
            /* missing-input-response 探测：缺键 → 再次 InputRequiredResult，而非 complete/error */
            if(json_find(ir,ir+irl,irkey,&vs,&vl)){
                /* 键存在但值不是对象（如数字）→ error */
                conf_err(out,idraw,-32602,"Invalid params: inputResponses value must be an object");
                return 1;
            }
            conf_ir(out,idraw,kind,0,irctx); return 1;
        }
        /* 值对象校验：elicitation 需 action:"accept" 且有 content；sampling/roots 结构宽松 */
        if(kind==0 || kind==6 || kind==7){
            if(memmem(vs,vl,"\"accept\"",8)==NULL){
                conf_err(out,idraw,-32602,"Invalid params: elicitation response missing accept action");
                return 1;
            }
        }
    }
    if(kind==6) sb_result_text(out,idraw,"state-ok",0);
    else if(kind==7) sb_result_text(out,idraw,"State valid; complete.",0);
    else if(kind==4) sb_result_text(out,idraw,"Capability-scoped input complete.",0);
    else if(kind==1) sb_result_text(out,idraw,"The capital of France is Paris.",0);
    else if(kind==2) sb_result_text(out,idraw,"Roots received.",0);
    else sb_result_text(out,idraw,"Complete.",0);
    return 1;
}
/* prompts/get 支持 L1-a 固定夹具 + test_input_required_result_prompt；返回 1=已处理 */
static int conf_prompt_get(const char *body, size_t blen, const char *e, SB *out, const char *idraw){
    const char *pv=NULL; size_t pl=0; char name[128]=""; char a1[256]="", a2[256]=""; char uriarg[256]="";
    if(json_find(body,e,"params",&pv,&pl)){
        json_str(pv,pv+pl,"name",name,sizeof name);
        const char *av=NULL; size_t al=0;
        if(json_find(pv,pv+pl,"arguments",&av,&al)){
            json_str(av,av+al,"arg1",a1,sizeof a1);
            json_str(av,av+al,"arg2",a2,sizeof a2);
            json_str(av,av+al,"resourceUri",uriarg,sizeof uriarg);
        }
    }
    if(!strcmp(name,"test_input_required_result_prompt")){
        const char *ir=NULL; size_t irl=0;
        int irok = conf_ir_obj(body,blen,&ir,&irl);
        if(irok<0){ conf_err(out,idraw,-32602,"Invalid params: inputResponses must be an object"); return 1; }
        if(irok!=1){ conf_ir(out,idraw,8,0,"prompt"); return 1; }
        const char *vs=NULL; size_t vl=0;
        if(!conf_resp_obj(ir,irl,"context",&vs,&vl)){ conf_ir(out,idraw,8,0,"prompt"); return 1; }
        if(memmem(vs,vl,"\"accept\"",8)==NULL){ conf_err(out,idraw,-32602,"Invalid params: invalid elicitation response"); return 1; }
        sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,idraw[0]?idraw:"null");
        sb_put(out,",\"result\":{\"messages\":[{\"role\":\"user\",\"content\":{\"type\":\"text\",\"text\":\"Prompt complete with context.\"}}],\"ttlMs\":300000,\"cacheScope\":\"private\"}}");
        return 1;
    }
    sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,idraw[0]?idraw:"null");
    if(!strcmp(name,"test_simple_prompt")){
        sb_put(out,",\"result\":{\"messages\":[{\"role\":\"user\",\"content\":{\"type\":\"text\",\"text\":\"Hello from the simple prompt.\"}}],\"ttlMs\":300000,\"cacheScope\":\"private\"}}");
    } else if(!strcmp(name,"test_prompt_with_arguments")){
        char txt[600]; snprintf(txt,sizeof txt,"arg1=%s, arg2=%s",a1,a2);
        sb_put(out,",\"result\":{\"messages\":[{\"role\":\"user\",\"content\":{\"type\":\"text\",\"text\":"); sb_json_str(out,txt);
        sb_put(out,"}}],\"ttlMs\":300000,\"cacheScope\":\"private\"}}");
    } else if(!strcmp(name,"test_prompt_with_embedded_resource")){
        const char *rr = uriarg[0]?uriarg:"test://example-resource";
        sb_put(out,",\"result\":{\"messages\":[{\"role\":\"user\",\"content\":{\"type\":\"resource\",\"resource\":{\"uri\":");
        sb_json_str(out,rr);
        sb_put(out,",\"mimeType\":\"text/plain\",\"text\":\"Embedded resource body.\"}}}],\"ttlMs\":300000,\"cacheScope\":\"private\"}}");
    } else if(!strcmp(name,"test_prompt_with_image")){
        sb_put(out,",\"result\":{\"messages\":[{\"role\":\"user\",\"content\":{\"type\":\"image\",\"mimeType\":\"image/png\",\"data\":\"");
        sb_put(out,CONF_PNG_B64); sb_put(out,"\"}}],\"ttlMs\":300000,\"cacheScope\":\"private\"}}");
    } else {
        sb_put(out,",\"error\":{\"code\":-32602,\"message\":\"Unknown prompt\"}}");
    }
    return 1;
}

/* ---------- v1.32.0 security hardening: anonymous fail-closed + sensitive path guard ---------- */
static int l1_anon_method_allowed(const char *m){
    if(!m || !*m) return 0;
    return !strcmp(m,"initialize") || !strcmp(m,"notifications/initialized") ||
           !strcmp(m,"ping") || !strcmp(m,"server/discover") || !strcmp(m,"tools/list");
}
static int l1_anon_tool_allowed(const char *n){
    if(!n || !*n) return 0;
    return !strcmp(n,"health") || !strcmp(n,"healthz") || !strcmp(n,"version") || !strcmp(n,"get_version");
}
static int l1_args_sensitive(const char *args, size_t alen){
    if(!args || alen==0) return 0;
    size_t cap=alen*3+32; char *b=(char*)malloc(cap); if(!b) return 1;
    size_t o=0;
    for(size_t i=0;i<alen && o+4<cap;i++){
        unsigned char c=(unsigned char)args[i];
        if(c=='\\' && i+2<alen){
            char d=args[i+1];
            if(d=='/' || d=='\\'){ b[o++]='/'; i++; continue; }
            if((d=='u'||d=='U') && i+5<alen){
                char h1=args[i+2],h2=args[i+3],h3=args[i+4],h4=args[i+5];
                if(h1=='0'&&h2=='0'&&h3=='2'&&(h4=='f'||h4=='F')){ b[o++]='/'; i+=5; continue; }
            }
            if(d=='n'||d=='r'||d=='t'){ b[o++]=' '; i++; continue; }
            b[o++]=(char)c; continue;
        }
        if(c=='%' && i+2<alen){
            int h1=args[i+1],h2=args[i+2];
            int v1=(h1>='0'&&h1<='9')?h1-'0':(h1>='a'&&h1<='f')?h1-'a'+10:(h1>='A'&&h1<='F')?h1-'A'+10:-1;
            int v2=(h2>='0'&&h2<='9')?h2-'0':(h2>='a'&&h2<='f')?h2-'a'+10:(h2>='A'&&h2<='F')?h2-'A'+10:-1;
            if(v1>=0 && v2>=0){ b[o++]=(char)((v1<<4)|v2); i+=2; continue; }
        }
        b[o++]=(char)c;
    }
    b[o]=0;
    for(size_t i=0;i<o;i++) b[i]=(char)tolower((unsigned char)b[i]);
    static const char *pats[]={
        ".l1_admin_token",".l1_client_tokens","l1_admin_token","l1_client_tokens",
        ".l1_", "token_revoked", "token_ttl.conf", "l2_exec.conf", "sandbox.conf",
        "lemoncore.c", "/data/adb", "lemon_core", "/data/lemonbrain", "lemonbrain",
        "watch_audit", "l1_audit", "audit.jsonl", "quota_rules.conf",
        "l2_state", "l1_state", NULL
    };
    int hit=0;
    for(int i=0;pats[i];i++) if(strstr(b,pats[i])){ hit=1; break; }
    free(b);
    return hit;
}
static int l1_args_confirm(const char *args, size_t alen){
    if(!args || alen==0) return 0;
    int v=0;
    if(l1_json_bool(args,args+alen,"confirm",&v) && v) return 1;
    if(l1_json_bool(args,args+alen,"confirmed",&v) && v) return 1;
    char s[32]=""; if(json_str(args,args+alen,"confirm",s,sizeof s) && (!strcmp(s,"1")||!strcasecmp(s,"true")||!strcasecmp(s,"yes"))) return 1;
    return 0;
}
static int l1_sensitive_path_gate(const char *tool, const char *args, size_t alen, char *msg, size_t mn){
    if(!l1_args_sensitive(args,alen)) return 1;
    if(g_l1_role==2){
        if(l1_args_confirm(args,alen)){
            l1_audit_append("sensitive_path",tool?tool:"unknown","","allowed","admin_confirmed","admin confirmed sensitive path access");
            return 1;
        }
        l1_audit_append("sensitive_path",tool?tool:"unknown","","denied","admin_confirm_required","admin confirmation required for sensitive path access");
        if(msg&&mn) snprintf(msg,mn,"[confirm required] sensitive path access requires admin confirm=true");
        return 0;
    }
    if(L1S){ __sync_fetch_and_add(&L1S->sensitive_path_denied,1); __sync_fetch_and_add(&L1S->auth_role_denied,1); }
    l1_audit_append("sensitive_path",tool?tool:"unknown","","denied","sensitive_path_denied","non-admin role denied sensitive path access");
    if(msg&&mn) snprintf(msg,mn,"[denied] sensitive path access denied for non-admin role");
    return 0;
}
static int l1_ro_action_allowed(const char *method, const char *body, size_t blen){
    if(!strcmp(method,"kernel/l1")) return 1;
    if(!strcmp(method,"kernel/bench")) return 0;
    const char *sc=body; size_t sn=blen;
    l1_res_obj(body,blen,&sc,&sn);
    char action[32]=""; json_str(sc,sc+sn,"action",action,sizeof action);
    if(!action[0]) json_str(body,body+blen,"action",action,sizeof action);
    if(!strcmp(method,"kernel/capability")){
        if(!action[0]) snprintf(action,sizeof action,"status");
        return !strcmp(action,"status")||!strcmp(action,"list")||!strcmp(action,"validate")||!strcmp(action,"check");
    }
    if(!strcmp(method,"kernel/namespace")){
        if(!action[0]) snprintf(action,sizeof action,"list");
        return !strcmp(action,"list")||!strcmp(action,"status")||!strcmp(action,"get");
    }
    if(!strcmp(method,"kernel/audit")){
        if(!action[0]) snprintf(action,sizeof action,"verify");
        return !strcmp(action,"verify")||!strcmp(action,"head")||!strcmp(action,"status");
    }
    if(!strcmp(method,"kernel/atcb")){
        if(!action[0]) snprintf(action,sizeof action,"status");
        return !strcmp(action,"status")||!strcmp(action,"processes")||!strcmp(action,"snapshot")||!strcmp(action,"transitions");
    }
    if(!strcmp(method,"kernel/quota")){
        if(!action[0]) snprintf(action,sizeof action,"status");
        return !strcmp(action,"status")||!strcmp(action,"list")||!strcmp(action,"panel");
    }
    if(!strcmp(method,"kernel/token")){
        if(!action[0]) snprintf(action,sizeof action,"status");
        return !strcmp(action,"status")||!strcmp(action,"list");
    }
    return 0;
}
static void jsonrpc_handle(const char *body, size_t blen, SB *out, int *has_resp){
    g_conf_sse = 0; g_conf_raw = 0;
    g_l2_prechecked = 0; g_l2_prechecked_tool[0] = 0;
    const char *e = body+blen;
    char method[128] = "";
    char idraw[128] = "";
    json_raw(body,e,"id",idraw,sizeof idraw);
    json_str(body,e,"method",method,sizeof method);
    M->requests++;
    *has_resp = 1;
    /* v1.15.0 (M3): 2026-07-28 Tasks 扩展 —— 客户端在 _meta 里声明扩展后才允许返回 task 结果 */
    g_client_tasks = (strstr(body,"io.modelcontextprotocol/tasks") != NULL);
    {
        const char *w = skip_ws(body,e);
        if(w>=e || *w!='{'){ err_bump(&M->err_not_json); sb_error(out,idraw,-32700,"parse error: not a JSON object"); return; }
    }
    sbx_select(g_l1_role, method);
    /* v1.32.0 (P0 hotfix): fail closed for anonymous / invalid credentials. */
    if(g_l1_role < 0){
        if(L1S) __sync_fetch_and_add(&L1S->anon_calls,1);
        int allow_discovery = (g_l1_allow_anon_ro && l1_anon_method_allowed(method));
        char anon_tool[128]="";
        if(g_l1_allow_anon_ro && !strcmp(method,"tools/call")){
            const char *pv0=NULL; size_t pl0=0;
            if(json_find(body,e,"params",&pv0,&pl0)) json_str(pv0,pv0+pl0,"name",anon_tool,sizeof anon_tool);
            if(l1_anon_tool_allowed(anon_tool)){
                char tx[160]; snprintf(tx,sizeof tx,"lemoncore v%s status=ok tools=%d",CORE_VER,TN);
                sb_result_text(out,idraw[0]?idraw:"null",tx,0);
                return;
            }
        }
        if(allow_discovery && !strcmp(method,"tools/list")){
            sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,idraw[0]?idraw:"null");
            sb_put(out,",\"result\":{\"tools\":[],\"_meta\":{\"restricted\":true,\"reason\":\"anonymous_readonly\",\"tool_count\":"); sb_puti(out,TN);
            sb_put(out,"},\"ttlMs\":"); sb_puti(out,TL_TTL_MS); sb_put(out,",\"cacheScope\":\"private\"}}");
            return;
        }
        if(!allow_discovery){
            if(L1S){ __sync_fetch_and_add(&L1S->anon_denied,1); __sync_fetch_and_add(&L1S->auth_denied,1); }
            l1_audit_append("auth",method[0]?method:"unknown","","denied",
                            g_l1_auth_raw[0]?"invalid_or_revoked_token":"anonymous_denied",
                            "unauthenticated request denied (fail-closed)");
            M->failures++;
            g_http_code = 401;
            sb_error(out,idraw,-32005,"unauthorized: bearer token required");
            return;
        }
    }
    /* v1.28: L2 policy is evaluated before admin-method authorization so method-level rules
     * (e.g. cap_deny on kernel/shell, kernel/execd) are reachable and can quarantine a session. */
    if(strcmp(method,"tools/call")!=0 && g_l1_role>=0){
        char l2msg[512];
        if(!l2exec_tool_gate(method,l2msg,sizeof l2msg)){
            M->failures++;
            l1_err(out,idraw,-32003,l2msg);
            return;
        }
    }
    if(l1_method_needs_admin(method)){
        if(g_l1_role<1){
            if(L1S) __sync_fetch_and_add(&L1S->auth_denied,1);
            l1_audit_append("auth",method,"","denied","admin_auth_required","admin/readonly bearer token required");
            l1_err(out,idraw,-32005,"unauthorized: admin bearer token required");
            return;
        }
        if(g_l1_role==1 && !l1_ro_action_allowed(method,body,blen)){
            if(L1S) __sync_fetch_and_add(&L1S->auth_role_denied,1);
            l1_audit_append("auth",method,"","denied","readonly_role_denied","readonly role cannot perform mutating operation");
            l1_err(out,idraw,-32005,"forbidden: readonly role cannot perform mutating operation");
            return;
        }
    }

    /* v1.15.0 (M3): tasks/get | tasks/update | tasks/cancel（并入线上 v1.9.0） */
    if(strcmp(method,"tasks/get")==0 || strcmp(method,"tasks/update")==0 || strcmp(method,"tasks/cancel")==0){
        char tid[96]="";
        const char *pv=NULL; size_t pl=0;
        if(json_find(body,e,"params",&pv,&pl)) json_str(pv,pv+pl,"taskId",tid,sizeof tid);
        if(!task_id_ok(tid)){ sb_error(out,idraw,-32602,"invalid or missing taskId"); return; }
        if(strcmp(method,"tasks/cancel")==0){
            char cp[512]; snprintf(cp,sizeof cp,"%s/%s.cancel",tasks_dir(),tid);
            FILE *f=fopen(cp,"wb");
            if(f){ fputs("1",f); fclose(f); }
            sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,idraw[0]?idraw:"null");
            sb_put(out,",\"result\":{}}");
            return;
        }
        if(strcmp(method,"tasks/update")==0){
            char ip[512]; snprintf(ip,sizeof ip,"%s/%s.input",tasks_dir(),tid);
            FILE *f=fopen(ip,"wb");
            if(f){
                const char *ir=NULL; size_t il=0;
                if(json_find(pv,pv+pl,"inputResponses",&ir,&il)) fwrite(ir,1,il,f);
                fclose(f);
            }
            sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,idraw[0]?idraw:"null");
            sb_put(out,",\"result\":{}}");
            return;
        }
        char path[512]; snprintf(path,sizeof path,"%s/%s.json",tasks_dir(),tid);
        size_t fl=0; char *tj=read_file(path,&fl);
        if(!tj){ sb_error(out,idraw,-32004,"task not found"); return; }
        sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,idraw[0]?idraw:"null");
        sb_put(out,",\"result\":"); sb_putn(out,tj,fl); sb_put(out,"}");
        free(tj);
        return;
    }
    /* v1.15.0 (M5): resources/list | resources/read（MCP App: ui://kernel/status 状态面板） */
    if(strcmp(method,"prompts/list")==0 && conf_on()){
        if(!idraw[0]){ *has_resp=0; return; }
        sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,idraw[0]?idraw:"null");
        sb_put(out,",\"result\":{\"prompts\":[{\"name\":\"test_simple_prompt\",\"description\":\"Simple prompt\",\"arguments\":[]},{\"name\":\"test_prompt_with_arguments\",\"description\":\"Parameterized prompt\",\"arguments\":[{\"name\":\"arg1\",\"required\":true},{\"name\":\"arg2\",\"required\":true}]},{\"name\":\"test_prompt_with_embedded_resource\",\"description\":\"Embedded resource prompt\",\"arguments\":[]},{\"name\":\"test_prompt_with_image\",\"description\":\"Image prompt\",\"arguments\":[]},{\"name\":\"test_input_required_result_prompt\",\"description\":\"Input required prompt\",\"arguments\":[]}],\"ttlMs\":300000,\"cacheScope\":\"private\"}}");
        return;
    }
    if(strcmp(method,"prompts/get")==0 && conf_on()){
        conf_prompt_get(body, blen, e, out, idraw); return;
    }
    if(strcmp(method,"completion/complete")==0 && conf_on()){
        if(!idraw[0]){ *has_resp=0; return; }
        sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,idraw[0]?idraw:"null");
        sb_put(out,",\"result\":{\"completion\":{\"values\":[\"testValue1\",\"testValue2\"],\"total\":2,\"hasMore\":false}}}");
        return;
    }
    if(strcmp(method,"resources/templates/list")==0 && conf_on()){
        if(!idraw[0]){ *has_resp=0; return; }
        sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,idraw[0]?idraw:"null");
        sb_put(out,",\"result\":{\"resourceTemplates\":[{\"uriTemplate\":\"test://template/{id}/data\",\"name\":\"template-data\",\"description\":\"Per-id template\",\"mimeType\":\"application/json\",\"arguments\":[{\"name\":\"id\",\"required\":true}]}],\"ttlMs\":300000,\"cacheScope\":\"private\"}}");
        return;
    }
    if(strcmp(method,"resources/list")==0){
        if(!idraw[0]){ *has_resp=0; return; }
        sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,idraw[0]?idraw:"null");
        /* v1.15.0 (R2): 规范 2026-07-28 CacheableResult 只允许 cacheScope="public"|"private"（线上 v1.9.0 的 "server" 非法） */
        if(conf_on()){
            sb_put(out,",\"result\":{\"resources\":[{\"uri\":\"ui://kernel/status\",\"name\":\"内核状态面板\",\"description\":\"实时拉 healthz/metrics 的内核状态卡\",\"mimeType\":\"text/html\",\"_meta\":{\"ui\":{\"resourceUri\":\"ui://kernel/status\"}}},{\"uri\":\"test://static-text\",\"name\":\"static-text\",\"description\":\"static text fixture\",\"mimeType\":\"text/plain\"},{\"uri\":\"test://static-binary\",\"name\":\"static-binary\",\"description\":\"static binary fixture\",\"mimeType\":\"image/png\"}],\"ttlMs\":300000,\"cacheScope\":\"public\"}}");
        } else {
            sb_put(out,",\"result\":{\"resources\":[{\"uri\":\"ui://kernel/status\",\"name\":\"内核状态面板\",\"description\":\"实时拉 healthz/metrics 的内核状态卡\",\"mimeType\":\"text/html\",\"_meta\":{\"ui\":{\"resourceUri\":\"ui://kernel/status\"}}}],\"ttlMs\":300000,\"cacheScope\":\"public\"}}");
        }
        return;
    }
    if(strcmp(method,"resources/read")==0){
        char uri[256]="";
        { const char *pv=NULL; size_t pl=0;
          if(json_find(body,e,"params",&pv,&pl)) json_str(pv,pv+pl,"uri",uri,sizeof uri); }
        if(conf_on() && strcmp(uri,"test://static-text")==0){
            sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,idraw[0]?idraw:"null");
            sb_put(out,",\"result\":{\"contents\":[{\"uri\":\"test://static-text\",\"mimeType\":\"text/plain\",\"text\":\"This is the content of the static text resource.\"}],\"ttlMs\":60000,\"cacheScope\":\"public\"}}");
            return;
        }
        if(conf_on() && strcmp(uri,"test://static-binary")==0){
            sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,idraw[0]?idraw:"null");
            sb_put(out,",\"result\":{\"contents\":[{\"uri\":\"test://static-binary\",\"mimeType\":\"image/png\",\"blob\":\"");
            sb_put(out,CONF_PNG_B64);
            sb_put(out,"\"}],\"ttlMs\":60000,\"cacheScope\":\"public\"}}");
            return;
        }
        if(conf_on() && strncmp(uri,"test://template/",16)==0){
            const char *p = uri+16; const char *q = strstr(p,"/data");
            if(q && q[5]==0 && q>p){
                char idv[128]; size_t idl=(size_t)(q-p); if(idl>=sizeof idv) idl=sizeof idv-1;
                memcpy(idv,p,idl); idv[idl]=0;
                char txt[512]; snprintf(txt,sizeof txt,"{\"id\":\"%s\",\"templateTest\":true,\"data\":\"Data for ID: %s\"}",idv,idv);
                sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,idraw[0]?idraw:"null");
                sb_put(out,",\"result\":{\"contents\":[{\"uri\":"); sb_json_str(out,uri);
                sb_put(out,",\"mimeType\":\"application/json\",\"text\":"); sb_json_str(out,txt);
                sb_put(out,"}],\"ttlMs\":60000,\"cacheScope\":\"public\"}}");
                return;
            }
        }
        if(strncmp(uri,"ui://kernel/status",18)!=0 || uri[18]!=0){
            /* v1.15.0 (R3): 2026-07-28 现代模式 ResourceNotFound 用 -32602 + data.uri（SEP-2164）；
             * legacy 保持线上 v1.9.0 的 -32002 兼容老客户端 */
            if(g_modern){
                sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,idraw[0]?idraw:"null");
                sb_put(out,",\"error\":{\"code\":-32602,\"message\":\"Resource not found: 仅支持 ui://kernel/status\",\"data\":{\"uri\":");
                sb_json_str(out,uri);
                sb_put(out,"}}}");
            } else sb_error(out,idraw,-32002,"unknown resource uri: 仅支持 ui://kernel/status");
            return;
        }
        SB h; sb_init(&h);
        sb_resource_status_html(&h);
        sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,idraw[0]?idraw:"null");
        sb_put(out,",\"result\":{\"contents\":[{\"uri\":\"ui://kernel/status\",\"mimeType\":\"text/html\",\"text\":");
        sb_json_str(out,h.p);
        sb_put(out,"}],\"ttlMs\":60000,\"cacheScope\":\"public\"}}");   /* v1.15.0 (R2) */
        sb_free(&h);
        return;
    }

    if(strcmp(method,"initialize")==0 && !g_modern){
        char clientproto[64]="";
        {
            const char *pvv=NULL; size_t pvl=0;
            if(json_find(body,e,"params",&pvv,&pvl))
                json_str(pvv,pvv+pvl,"protocolVersion",clientproto,sizeof clientproto);
            if(!clientproto[0]) json_str(body,e,"protocolVersion",clientproto,sizeof clientproto);
        }
        int total = TN + up_unique_count();
        char sid[40];
        snprintf(sid,sizeof sid,"%lx",(unsigned long)(now_ms()));
        sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out, idraw[0]?idraw:"null");
        const char *pvReply = PROTOCOL_VERSION;
        /* v1.15.0 (M7): 回显表加 2026-07-28（与线上 v1.9.0 的 initialize 协商语义对齐） */
        if(clientproto[0] && (!strcmp(clientproto,"2024-11-05") || !strcmp(clientproto,"2025-03-26") || !strcmp(clientproto,"2025-06-18") || !strcmp(clientproto,"2025-11-25") || !strcmp(clientproto,"2026-07-28"))) pvReply = clientproto;
        sb_put(out,",\"result\":{\"protocolVersion\":"); sb_json_str(out,pvReply);
        /* v1.15.0 (M7): capabilities 增补 resources + tasks 扩展（并自线上 v1.9.0） */
        sb_put(out,",\"capabilities\":{\"tools\":{},\"resources\":{},\"extensions\":{\"io.modelcontextprotocol/tasks\":{}}},\"serverInfo\":{\"name\":"); sb_json_str(out,CORE_NAME);
        sb_put(out,",\"version\":"); sb_json_str(out,CORE_VER);
        sb_put(out,"},\"tools\":"); sb_puti(out,total);
        sb_put(out,",\"local_tools\":"); sb_puti(out,TN);
        sb_put(out,",\"sessionId\":"); sb_json_str(out,sid);
        sb_put(out,",\"clientProtocol\":"); sb_json_str(out,clientproto);
        sb_put(out,",\"protocolMatched\":");
        sb_put(out, (clientproto[0]==0 || strcmp(clientproto,pvReply)==0) ? "true":"false");
        sb_put(out,"}}");
        return;
    }
    if(strcmp(method,"notifications/initialized")==0){ *has_resp=0; return; }
    if(strcmp(method,"server/discover")==0){
        /* v1.14.0 (F3): 2026-07-28 必须实现的服务发现；legacy 调用也回（旧客户端忽略未知字段即可）
         * v1.15.0 (M8): 与线上 v1.9.0 兼容字段取并集（protocolVersion/protocolVersions/serverInfo/
         *               capabilities.resources+tasks+extensions/instructions/tools） */
        if(!idraw[0]){ *has_resp=0; return; }
        sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,idraw);
        sb_put(out,",\"result\":{\"resultType\":\"complete\",\"supportedVersions\":[" SUPPORTED_PROTOCOLS_JSON "]");
        sb_put(out,",\"protocolVersion\":"); sb_json_str(out,PROTOCOL_VERSION_MODERN);
        sb_put(out,",\"protocolVersions\":[" SUPPORTED_PROTOCOLS_JSON "]");
        sb_put(out,",\"serverInfo\":{\"name\":"); sb_json_str(out,CORE_NAME);
        sb_put(out,",\"version\":"); sb_json_str(out,CORE_VER);
        if(conf_on()) sb_put(out,"},\"capabilities\":{\"tools\":{},\"resources\":{},\"prompts\":{},\"completion\":{},\"extensions\":{\"io.modelcontextprotocol/tasks\":{},\"io.modelcontextprotocol/apps\":{}}}");
        else sb_put(out,"},\"capabilities\":{\"tools\":{},\"resources\":{},\"extensions\":{\"io.modelcontextprotocol/tasks\":{},\"io.modelcontextprotocol/apps\":{}}}");
        sb_put(out,",\"_meta\":{\"io.modelcontextprotocol/serverInfo\":{\"name\":");
        sb_json_str(out,CORE_NAME);
        sb_put(out,",\"version\":"); sb_json_str(out,CORE_VER);
        sb_put(out,"}},\"instructions\":");
        sb_json_str(out,"Edge MCP kernel (小柠檬内核): local shell tools + upstream Java tool bridge. Call tools/list (params.all=true for the full list; cursor/limit for paging) to enumerate tools, then tools/call to invoke one. Long-running non-builtin tools: send _meta with io.modelcontextprotocol/tasks and arguments.async=1 to get a taskId, then poll tasks/get.");
        sb_put(out,",\"tools\":"); sb_puti(out,TN);
        sb_put(out,",\"ttlMs\":"); sb_puti(out,TL_TTL_MS);
        sb_put(out,",\"cacheScope\":\"public\"}}");
        return;
    }
    if(strcmp(method,"ping")==0 && !g_modern){
        if(idraw[0]){
            sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,idraw);
            sb_put(out,",\"result\":{}}");
        } else *has_resp=0;
        return;
    }
    if(strcmp(method,"tools/list")==0){
        SB tl; sb_init(&tl);
        int _all=0, off=0, lim=0;
        {
            const char *pv=NULL; size_t pl=0; char alls[16]="", curs[32]="";
            if(json_find(body,e,"params",&pv,&pl)){
                json_str(pv,pv+pl,"all",alls,sizeof alls);
                /* v1.15.0 (M4): 并入线上 v1.9.0 的 cursor/limit 分页 */
                json_str(pv,pv+pl,"cursor",curs,sizeof curs);
                lim = json_int(pv,pv+pl,"limit",0);
                if(lim<0) lim=0;
                if(lim>500) lim=500;
                off = curs[0] ? atoi(curs) : 0;
                if(off<0) off=0;
            }
            _all = (alls[0]=='1'||alls[0]=='t'||alls[0]=='T');
            if(!_all){
                const char *ap = strstr(body,"\"all\"");
                if(ap && ap<e){
                    ap += 5;
                    while(*ap==' ') ap++;
                    if(*ap==':'){ ap++; while(*ap==' ') ap++; }
                    if(!strncmp(ap,"true",4)||*ap=='1') _all=1;
                }
            }
        }
        int total = sb_tools_list(&tl,_all,off,lim);
        int has_next = (lim>0 && total>off && total-off>lim);
        sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,idraw[0]?idraw:"null");
        sb_put(out,",\"result\":");
        {
            size_t tlen = tl.len;
            if(tlen && tl.p[tlen-1]=='}') tlen--;   /* 去掉 result 对象的尾 } 便于追加字段 */
            sb_putn(out,tl.p,tlen);
            if(has_next){
                char cur[32]; snprintf(cur,sizeof cur,"%d",off+lim);
                sb_put(out,",\"nextCursor\":"); sb_json_str(out,cur);
            }
            /* v1.14.0 (F4): 2026-07-28 CacheableResult —— 现代结果追加 ttlMs / cacheScope；legacy 不加（T1/T2） */
            if(g_modern){
                sb_put(out,",\"ttlMs\":"); sb_puti(out,TL_TTL_MS);
                sb_put(out,",\"cacheScope\":\"public\"");
            }
        }
        sb_put(out,"}}");
        sb_free(&tl);
        return;
    }
    if(strcmp(method,"tools/call")==0){
        char name[512]="";
        const char *pv=NULL; size_t pl=0;
        const char *ar=NULL; size_t al=0;
        if(json_find(body,e,"params",&pv,&pl)){
            json_str(pv,pv+pl,"name",name,sizeof name);
            /* v1.15.0 (M6): 并入线上 v1.9.0 —— legacy 请求凡带 Mcp-Name 头且与 body name 不符 → 400 -32020
             * （现代模式的强制校验已在 handle_conn 完成，此处仅 legacy 路径；比较用哨兵解码版） */
            if(!g_modern && g_mcp_name[0] && name[0] && !mcp_name_hdr_match(g_mcp_name,name)){
                M->failures++; g_http_code = 400;
                err_bump(&M->err_header_mismatch);
                sb_error(out,idraw,-32020,"Mcp-Name header mismatch with body name");
                return;
            }
            json_find(pv,pv+pl,"arguments",&ar,&al);
        }
        if(conf_on() && conf_tool_call(body, blen, e, name, pv, pl, ar, al, out, idraw)) return;
        M->calls++; long _t0 = now_ms();
        /* 261128修: 空/畸形 name 不转发上游(8790 对空 name 无响应会挂起超时) */
        if(!name_valid(name)){
            M->failures++;
            err_bump(&M->err_invalid_name);
            err_sample(name, -32602, now_ms()-_t0);
            sb_result_text(out,idraw,"unknown tool: invalid name",1);
            return;
        }
        {
            char spmsg[512];
            if(!l1_sensitive_path_gate(name,ar,al,spmsg,sizeof spmsg)){
                M->failures++;
                err_sample(name,-32003,now_ms()-_t0);
                sb_result_text(out,idraw,spmsg,1);
                return;
            }
        }
        if(g_l1_auth_required && g_l1_role<0){
            if(L1S) __sync_fetch_and_add(&L1S->auth_denied,1);
            l1_audit_append("auth","tools/call",name,"denied","invalid_or_revoked_token","bearer token invalid, revoked or expired");
            M->failures++;
            sb_result_text(out,idraw,"[unauthorized] invalid, revoked or expired token",1);
            return;
        }
        sbx_select(g_l1_role,name);
        /* v1.28: L2 policy precedes the read-only whitelist, so deny/quarantine rules on
         * non-RO tools are reachable; whitelist remains layer 2 fallback for non-matching tools. */
        if(g_l1_role>=0){
            char l2msg[512];
            if(!l2exec_tool_gate(name,l2msg,sizeof l2msg)){
                M->failures++;
                err_sample(name,-32003,now_ms()-_t0);
                sb_result_text(out,idraw,l2msg,1);
                return;
            }
            snprintf(g_l2_prechecked_tool,sizeof g_l2_prechecked_tool,"%s",name);
            g_l2_prechecked=1;
        }
        if(g_l1_auth_required && g_l1_role<=1 && !l1_client_tool_allowed(name)){
            if(L1S){ __sync_fetch_and_add(&L1S->auth_client_tool_denied,1); __sync_fetch_and_add(&L1S->l2exec_whitelist_denied,1); }
            if(L1S) __sync_fetch_and_add(&L1S->auth_role_denied,1);
            l1_audit_append("tool_call",name,"client_role","denied","client_tool_not_in_readonly_whitelist","client/readonly role limited to read-only tool whitelist");
            M->failures++;
            sb_result_text(out,idraw,"[denied] client/readonly role limited to read-only whitelist",1);
            return;
        }
        {
            char l1msg[512];
            if(!l1_pre_tool_gate(name,l1msg,sizeof l1msg)){
                M->failures++;
                err_sample(name,-32003,now_ms()-_t0);
                sb_result_text(out,idraw,l1msg,1);
                return;
            }
        }
        /* #418：每次调用重置分流上下文；maxChars>0 覆盖，=0 全量，缺省 4096 */
        snprintf(g_slim_tool, sizeof g_slim_tool, "%s", name);
        g_slim_max = (ar && al>1) ? json_find_num(ar, al, "maxChars") : -1;
        Tool *t = reg_find(name);
        /* v1.15.0 (M2): MRTR-lite —— 请求头 Mcp-Accept-Input-Required 含 "1" 且本地工具缺必填参数
         * → resultType:"input_required" + inputRequests(elicitation) + requestState（线上 v1.9.0 语义） */
        if(t && g_accept_mrtr && t->required && *t->required){
            char missing[256] = "";
            if(req_missing(ar, al, t->required, missing, sizeof missing) && missing[0]){
                /* v1.15.0 (R6): 现代模式下 elicitation 需要客户端在 _meta.clientCapabilities 里声明；
                 * 未声明 → 400 + -32021 MissingRequiredClientCapability（legacy 无声明通道，保持 v1.9.0 行为） */
                if(g_modern){
                    int has_elic = 0;
                    const char *pv2=NULL; size_t pl2=0;
                    if(json_find(body,e,"params",&pv2,&pl2)){
                        const char *mv=NULL; size_t ml=0;
                        if(json_find(pv2,pv2+pl2,"_meta",&mv,&ml)){
                            const char *cv=NULL; size_t cl=0;
                            if(json_find(mv,mv+ml,"io.modelcontextprotocol/clientCapabilities",&cv,&cl)
                               && cl>1 && cv[0]=='{' && memmem(cv,cl,"\"elicitation\"",13)!=NULL) has_elic = 1;
                        }
                    }
                    if(!has_elic){
                        g_http_code = 400;
                        sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,idraw[0]?idraw:"null");
                        sb_put(out,",\"error\":{\"code\":-32021,\"message\":\"Missing required client capability: elicitation\",\"data\":{\"requiredCapabilities\":{\"elicitation\":{}}}}}");
                        return;
                    }
                }
                sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,idraw[0]?idraw:"null");
                sb_put(out,",\"result\":{\"resultType\":\"input_required\",\"inputRequests\":{");
                char mc[256]; snprintf(mc,sizeof mc,"%s",missing);
                char *sv=NULL, *tk=strtok_r(mc,",",&sv);
                int fst=1;
                while(tk){
                    if(!fst) sb_putc(out,',');
                    fst=0;
                    sb_json_str(out,tk);
                    sb_put(out,":{\"type\":\"elicitation\",\"message\":\"缺少必填参数: ");
                    sb_put(out,tk);
                    sb_put(out,"\",\"schema\":{\"type\":\"string\"}}");
                    tk=strtok_r(NULL,",",&sv);
                }
                sb_put(out,"},\"requestState\":");
                char st[400];
                snprintf(st,sizeof st,"%s|%s|%lx",name,missing,(unsigned long)now_ms());
                sb_json_str(out,st);
                sb_put(out,"}}");
                return;
            }
        }
        if(t){
            if(t->required && *t->required){
                char miss[256];
                if(req_missing(ar, al, t->required, miss, sizeof miss)){
                    M->failures++;
                    err_bump(&M->err_missing_required);
                    err_sample(name, -32602, now_ms()-_t0);
                    char m2[420];
                    /* v1.15.0 (M13): 前置校验的缺参回包补 "[exit=1] " 前缀，与工具脚本自身输出的 [exit=N] 约定一致；
                     * 只读工具冒烟(SEG4D)据此归为 USAGE(缺参) 而非 FAIL(执行失败)。语义不变：仍 isError=true、仍不执行工具。 */
                    snprintf(m2, sizeof m2, "[exit=1] missing required argument(s): %s", miss);
                    stat_bump(name, now_ms()-_t0, 1, 0);
                    sb_result_text(out,idraw,m2,1);
                    return;
                }
            }
            if(ar && al>1) args_collect(ar,al); else args_reset();
            /* v1.15.0 (M3): Tasks 扩展 —— 客户端已声明扩展 + arguments.async==1（非内建）→ 后台任务句柄 */
            if(g_client_tasks && ar && al>1 && strncmp(t->cmd,"@builtin:",9)!=0 && json_int(ar,ar+al,"async",0)==1){
                SB cmd; sb_init(&cmd);
                subst_cmd(t->cmd,&cmd);
                char tid[64];
                snprintf(tid,sizeof tid,"%lx%x",(unsigned long)now_ms(),(unsigned)(getpid()&0xffff));
                args_reset();
                tasks_dir_ensure();
                long tcreated = now_ms(), tcreated_wall = wall_ms();
                task_write_start(tid,tcreated,tcreated_wall);
                task_spawn(tid,tcreated,tcreated_wall,cmd.p,t->timeout);
                sb_free(&cmd);
                sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,idraw[0]?idraw:"null");
                sb_put(out,",\"result\":{\"resultType\":\"task\",\"taskId\":");
                sb_json_str(out,tid);
                sb_put(out,",\"status\":\"working\",\"ttlMs\":"); sb_puti(out,TASK_TTL_MS);
                sb_put(out,",\"pollIntervalMs\":"); sb_puti(out,TASK_POLL_MS);
                sb_put(out,"}}");
                return;
            }
            if(strncmp(t->cmd,"@builtin:",9)==0){
                pilot_dispatch(t->cmd+9,out,idraw);
                args_reset();
                stat_bump(name, now_ms()-_t0, 0, 0);
                lat_record(now_ms()-_t0);
                return;
            }
            SB cmd; sb_init(&cmd);
            subst_cmd(t->cmd,&cmd);
            SB o; sb_init(&o);
            int code;
            /* v1.13.0: 纯 C 直通优先（只读文件类工具 / mem_stat），命中即不 fork；
             * 未命中或条件不满足时 blt_* 返回 0，仍走原来的 execd → run_sh 路径。 */
            int bt = blt_tool(name,&o,&code);
            if(!bt && blt_cat(cmd.p,&o,&code)){
                bt = 1;
                if(M) __sync_fetch_and_add(&M->bt_cat,1);
            }
            if(!bt && blt_eval(cmd.p,&o,&code)){
                bt = 1;
                if(M) __sync_fetch_and_add(&M->bt_seq,1);
            }
            if(!bt) code = exec_tpl(cmd.p,t->timeout,&o);   /* v1.12.0: 常驻执行器优先，失败自动回退 run_sh */
            long _el = now_ms()-_t0;
            stat_bump(name, _el, code<0, (code<0 && _el >= (long)t->timeout) ? 1 : 0);
            lat_record(_el);
            sb_free(&cmd);
            args_reset();
            if(code<0){
                M->failures++;
                __sync_fetch_and_add(&M->err_exec,1);
                err_sample(name, code, _el);
                /* v1.13.1 (A-P3-07): 本地执行失败分支也按长度输出，内嵌 NUL 不再截断 */
                if(o.p) sb_result_textn(out,idraw,o.p,o.len,1);
                else    sb_result_text(out,idraw,"exec failed",1);
            } else {
                SB text; sb_init(&text);
                sb_put(&text,"[exit="); sb_puti(&text,code); sb_put(&text,"]\n");
                if(o.len) sb_putn(&text,o.p,o.len);
                sb_result_textn(out,idraw,text.p,text.len,0);   /* v1.13.0: 带长度，内嵌 NUL 不再截断 */
                sb_free(&text);
            }
            sb_free(&o);
            return;
        }
        if(UP_ENABLED){
            SB text; sb_init(&text);
            int rc = up_call(name, ar, al, &text, UP_TIMEOUT);
            long _eu = now_ms()-_t0;
            stat_bump(name, _eu, rc!=0, (rc!=0 && _eu >= (long)UP_TIMEOUT) ? 1 : 0);
            lat_record(_eu);
            if(rc==0) sb_result_textn(out,idraw,text.p,text.len,0);   /* v1.13.1 (A-P3-07): 上游成功结果按长度输出 */
            else if(rc==2){ M->failures++;
                if(g_up_unknown || (text.p && strstr(text.p,"unknown tool"))){
                    __sync_fetch_and_add(&M->err_unknown_tool,1);
                    err_sample(name, -32601, _eu);
                    char sug2[256]; did_you_mean(name, sug2, sizeof sug2);
                    if(sug2[0]){
                        SB t2; sb_init(&t2); sb_put(&t2,text.p); sb_put(&t2,"；相似工具: "); sb_put(&t2,sug2);
                        sb_result_text(out,idraw,t2.p,1); sb_free(&t2);
                    } else sb_result_text(out,idraw,text.p,1);
                } else sb_result_text(out,idraw,text.p,1);
            }
            else {
                M->failures++;
                __sync_fetch_and_add(&M->err_upstream,1);
                err_sample(name, -32603, _eu);
                char m[900]; char sug[256];
                did_you_mean(name, sug, sizeof sug);
                if(sug[0]) snprintf(m,sizeof m,"unknown tool: %s (本地 %d 个工具，上游也不可用；相似工具: %s)",name,TN,sug);
                else snprintf(m,sizeof m,"unknown tool: %s (本地 %d 个工具，上游也不可用)",name,TN);
                sb_result_text(out,idraw,m,1);
            }
            sb_free(&text);
            return;
        }
        {
            __sync_fetch_and_add(&M->err_unknown_tool,1);
            err_sample(name, -32601, now_ms()-_t0);
            char m[512]; char sug[256];
            did_you_mean(name, sug, sizeof sug);
            if(sug[0]) snprintf(m,sizeof m,"unknown tool: %s (本地 %d 个工具；相似工具: %s)",name,TN,sug);
            else snprintf(m,sizeof m,"unknown tool: %s (本地 %d 个工具)",name,TN);
            sb_result_text(out,idraw,m,1);
        }
        return;
    }
    if(strcmp(method,"kernel/reload")==0){
        int before = TN;
        long _rt0 = now_ms();
        reg_clear();
        registry_load();
        tl_cache_build();                 /* v1.12.0: 工具清单变了，预构建缓存一起换代 */
        M->last_reload_ms = now_ms()-_rt0;
        M->last_reload_at = now_ms();
        __sync_fetch_and_add(&M->reloads,1);
        FILE *f = fopen(RELOAD_FLAG,"w");
        if(f){ fputs("1",f); fclose(f); }
        sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,idraw[0]?idraw:"null");
        sb_put(out,",\"result\":{\"before\":"); sb_puti(out,before);
        sb_put(out,",\"removed\":"); sb_puti(out, before>TN ? before-TN : 0);
        sb_put(out,",\"added\":"); sb_puti(out, TN>before ? TN-before : 0);
        sb_put(out,",\"total\":"); sb_puti(out,TN);
        sb_put(out,",\"load_ms\":"); sb_puti(out,M->last_reload_ms);
        sb_put(out,",\"report\":[\"小柠檬内核 reload: ");
        sb_puti(out,TN);
        sb_put(out," tools (was ");
        sb_puti(out,before);
        sb_put(out,")\"]}}");
        return;
    }
    if(strcmp(method,"kernel/upstream")==0){
        sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,idraw[0]?idraw:"null");
        sb_put(out,",\"result\":{\"enabled\":"); sb_put(out,UP_ENABLED?"true":"false");
        sb_put(out,",\"host\":"); sb_json_str(out,UP_HOST);
        sb_put(out,",\"port\":"); sb_puti(out,UP_PORT);
        sb_put(out,",\"local_tools\":"); sb_puti(out,TN);
        sb_put(out,"}}");
        return;
    }
    if(strcmp(method,"kernel/diag")==0){
        sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,idraw[0]?idraw:"null");
        sb_put(out,",\"result\":{\"version\":"); sb_json_str(out,CORE_VER);
        sb_put(out,",\"build\":"); sb_json_str(out,CORE_BUILD);
        sb_put(out,",\"pid\":"); sb_puti(out,(long)M->main_pid);
        sb_put(out,",\"uptime_s\":"); sb_puti(out,(now_ms()-M->start_ms)/1000);
        sb_put(out,",\"local_tools\":"); sb_puti(out,TN);
        sb_put(out,",\"upstream_enabled\":"); sb_put(out,UP_ENABLED?"true":"false");
        sb_put(out,",\"upstream_port\":"); sb_puti(out,UP_PORT);
        sb_put(out,",\"requests\":"); sb_puti(out,M->requests);
        sb_put(out,",\"calls\":"); sb_puti(out,M->calls);
        sb_put(out,",\"failures\":"); sb_puti(out,M->failures);
        sb_put(out,",\"timeouts\":"); sb_puti(out,M->timeouts);
        sb_put(out,",\"bad_requests\":"); sb_puti(out,M->bad_requests);
        sb_put(out,",\"errors_by_class\":"); sb_errors_by_class(out);
        sb_put(out,",\"latency\":"); sb_latency(out);
        sb_put(out,",\"rss_kb\":"); sb_puti(out,proc_rss_kb((long)M->main_pid));
        sb_put(out,",\"fds\":"); sb_puti(out,proc_fd_count((long)M->main_pid));
        sb_put(out,",\"conns_peak\":"); sb_puti(out,M->conns_peak);
        sb_put(out,",\"reloads\":"); sb_puti(out,M->reloads);
        sb_put(out,",\"last_reload_ms\":"); sb_puti(out,M->last_reload_ms);
        sb_put(out,",\"upstream_refresh\":{"); sb_put(out,"\"ok\":"); sb_puti(out,M->up_refresh_ok);
        sb_put(out,",\"fail\":"); sb_puti(out,M->up_refresh_fail);
        sb_put(out,",\"ms\":"); sb_puti(out,M->up_refresh_ms);
        sb_put(out,",\"gen_repair\":"); sb_puti(out,M->up_gen_repair); sb_put(out,"}");
        { int tc = 0; for(int i=0;i<TSTAT_N;i++) if(M->ts[i].name[0] && M->ts[i].calls) tc++;
          sb_put(out,",\"tools_called\":"); sb_puti(out,tc); }
        sb_put(out,",\"exec_pool\":{\"mode\":"); sb_json_str(out,"resident");
        sb_put(out,",\"hit\":");      sb_puti(out,M->ex_hit);
        sb_put(out,",\"fallback\":"); sb_puti(out,M->ex_fb);
        sb_put(out,",\"error\":");    sb_puti(out,M->ex_err);
        sb_put(out,",\"spawned\":");  sb_puti(out,M->ex_spawned);
        sb_put(out,"}");
        sb_put(out,",\"tl_cache\":{\"lean_bytes\":"); sb_puti(out,(long)g_tl_clen[0]);
        sb_put(out,",\"all_bytes\":"); sb_puti(out,(long)g_tl_clen[1]);
        sb_put(out,",\"lean_n\":"); sb_puti(out,g_tl_cn[0]);
        sb_put(out,",\"all_n\":"); sb_puti(out,g_tl_cn[1]);
        sb_put(out,",\"age_s\":"); sb_puti(out, g_tl_built ? (now_ms()-g_tl_built)/1000 : -1);
        sb_put(out,"}");
        /* v1.13.0: 纯 C 直通 + 检索索引观测 */
        sb_put(out,",\"bltin\":{\"enabled\":"); sb_put(out, bltin_on()?"true":"false");
        sb_put(out,",\"cat\":"); sb_puti(out,M->bt_cat);
        sb_put(out,",\"mem\":"); sb_puti(out,M->bt_mem);
        sb_put(out,",\"seq\":"); sb_puti(out,M->bt_seq);
        sb_put(out,"}");
        sb_put(out,",\"search\":{\"calls\":"); sb_puti(out,M->sr_calls);
        sb_put(out,",\"upidx_hit\":"); sb_puti(out,M->sr_upidx_hit);
        sb_put(out,",\"upidx_miss\":"); sb_puti(out,M->sr_upidx_miss);
        sb_put(out,",\"upidx_n\":"); sb_puti(out, UI?UI->n:-1);
        sb_put(out,",\"upidx_cap\":"); sb_puti(out,UPIDX_MAX);
        sb_put(out,"}");
        sb_put(out,"}}");
        return;
    }
    if(strcmp(method,"kernel/tool_info")==0){
        char tn2[256] = "";
        const char *pv3=NULL; size_t pl3=0;
        if(json_find(body,e,"params",&pv3,&pl3)) json_str(pv3,pv3+pl3,"name",tn2,sizeof tn2);
        if(!tn2[0]) json_str(body,e,"name",tn2,sizeof tn2);
        Tool *ti = tn2[0] ? reg_find(tn2) : NULL;
        if(tn2[0] && g_l1_ns_req[0] && !l1_ns_allow_tool(tn2)){
            sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,idraw[0]?idraw:"null");
            sb_put(out,",\"result\":{\"name\":"); sb_json_str(out,tn2);
            sb_put(out,",\"local\":false,\"found\":false,\"denied\":true,\"reason\":\"namespace_tool_denied\"}}");
            return;
        }
        sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,idraw[0]?idraw:"null");
        sb_put(out,",\"result\":{\"name\":"); sb_json_str(out,tn2);
        sb_put(out,",\"local\":"); sb_put(out, ti?"true":"false");
        sb_put(out,",\"found\":"); sb_put(out, (ti || (UP_ENABLED && tn2[0])) ? "true":"false");
        if(ti){
            sb_put(out,",\"cat\":"); sb_json_str(out,ti->cat);
            sb_put(out,",\"timeout_ms\":"); sb_puti(out,ti->timeout);
            sb_put(out,",\"required\":"); sb_json_str(out,ti->required);
            sb_put(out,",\"params\":"); sb_json_str(out,ti->params);
        }
        ToolStat *ts2 = stat_find(tn2);
        if(ts2){
            sb_put(out,",\"calls\":"); sb_puti(out,ts2->calls);
            sb_put(out,",\"errors\":"); sb_puti(out,ts2->errors);
            sb_put(out,",\"timeouts\":"); sb_puti(out,ts2->timeouts);
            sb_put(out,",\"avg_ms\":"); sb_puti(out, ts2->calls ? ts2->total_ms/ts2->calls : 0);
            sb_put(out,",\"max_ms\":"); sb_puti(out,ts2->max_ms);
            sb_put(out,",\"last_ago_s\":"); sb_puti(out, ts2->last_ms_at ? (now_ms()-ts2->last_ms_at)/1000 : -1);
            sb_put(out,",\"last_err_ago_s\":"); sb_puti(out, ts2->last_err_at ? (now_ms()-ts2->last_err_at)/1000 : -1);
            { long r50=0,r95=0,rmx=0; int rn=0; stat_pct(ts2,&r50,&r95,&rmx,&rn);
              sb_put(out,",\"recent_n\":"); sb_puti(out,rn);
              sb_put(out,",\"recent_p50_ms\":"); sb_puti(out,r50);
              sb_put(out,",\"recent_p95_ms\":"); sb_puti(out,r95); }
        }
        sb_put(out,"}}");
        return;
    }
    if(strcmp(method,"kernel/health")==0){
        char hb[512];
        long up = (now_ms()-M->start_ms)/1000;
        snprintf(hb,sizeof hb,
            "[小柠檬内核] v%s uptime=%lds tools=%d conns=%ld reqs=%ld calls=%ld failures=%ld upstream=%ld",
            CORE_VER,up,TN,M->conns,M->requests,M->calls,M->failures,M->upstream);
        sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out,idraw[0]?idraw:"null");
        sb_put(out,",\"result\":{\"content\":[{\"type\":\"text\",\"text\":");
        sb_json_str(out,hb);
        sb_put(out,"}],\"isError\":false}}");
        return;
    }
    if(strcmp(method,"kernel/execd")==0){
        char js[3072];
        int got = execd_stats(js,sizeof js);
        sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out, idraw[0]?idraw:"null");
        sb_put(out,",\"result\":");
        if(got) sb_putn(out,js,strlen(js));
        else {
            sb_put(out,"{\"running\":false,\"sh\":"); sb_json_str(out, sh_path());
            sb_put(out,",\"sock\":"); sb_json_str(out, execd_sock_path());
            sb_put(out,",\"hint\":\"execd 默认关闭（真机实测无净收益，见 README）；LEMON_EXECD=1 开启，LEMON_NO_EXEC=1 强制关闭\"}");
        }
        sb_put(out,"}");
        return;
    }
    if(strcmp(method,"kernel/bench")==0){
        int n = 10, mode = 3; char cmd[256] = "";
        const char *pv=NULL; size_t pl=0;
        if(json_find(body,e,"params",&pv,&pl)){
            n = json_int(pv,pv+pl,"n",10);
            json_str(pv,pv+pl,"cmd",cmd,sizeof cmd);
            char md[16]="";
            json_str(pv,pv+pl,"mode",md,sizeof md);
            if(!strcmp(md,"execd")) mode = 1;
            else if(!strcmp(md,"sh")) mode = 2;
        }
        if(n < 1) n = 1;
        if(n > 200) n = 200;
        if(!cmd[0]) snprintf(cmd,sizeof cmd,"cat /proc/uptime");
        int bench_default = (!strcmp(cmd,"cat /proc/uptime") || !strcmp(cmd,"/bin/cat /proc/uptime"));
        int bench_admin = (l1_admin_auth_enabled() && l1_role_valid_admin(g_l1_auth_raw));
        if(!bench_default){
            l1_audit_append("kernel_bench",cmd,"dangerous","denied","bench_cmd_not_allowed","custom bench cmd disabled (whitelist: cat /proc/uptime)");
            l1_err(out,idraw,-32003,"kernel/bench: custom cmd denied (only default read-only benchmark allowed)");
            return;
        }
        if(!bench_admin){
            char bmsg[256]; if(!l1_pre_tool_gate("kernel/bench",bmsg,sizeof bmsg)){
                l1_err(out,idraw,-32003,(bmsg[0]?bmsg:"kernel/bench denied by policy")); return;
            }
        } else {
            l1_audit_append("kernel_bench",cmd,"readonly","allowed","admin_default_bench","default read-only bench by admin");
        }
        long *us_e = (long*)calloc((size_t)n,sizeof(long));
        long *us_s = (long*)calloc((size_t)n,sizeof(long));
        int ok_e = 0, ok_s = 0, bad_e = 0, bad_s = 0;
        if(us_e && us_s){
            if(mode != 2){
                for(int i=0;i<n;i++){
                    SB o; sb_init(&o); int code = -1;
                    long u0 = now_us();
                    int r = execd_run(cmd, 8000, &o, &code);
                    long u1 = now_us();
                    sb_free(&o);
                    if(r && code == 0) us_e[ok_e++] = u1-u0; else bad_e++;
                }
            }
            if(mode != 1){
                for(int i=0;i<n;i++){
                    SB o; sb_init(&o); int code = -1;
                    long u0 = now_us();
                    run_sh(cmd, 8000, &o, &code);
                    long u1 = now_us();
                    sb_free(&o);
                    us_s[ok_s++] = u1-u0;
                }
            }
        }
        l1_quota_release();
        sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out, idraw[0]?idraw:"null");
        sb_put(out,",\"result\":{\"cmd\":"); sb_json_str(out,cmd);
        sb_put(out,",\"requested_n\":"); sb_puti(out,n);
        sb_put(out,",\"sh\":"); sb_json_str(out, sh_path());
        if(mode != 2){ sb_put(out,","); sb_bench_group(out,"execd",us_e,ok_e,ok_e>0); }
        if(mode != 1){ sb_put(out,","); sb_bench_group(out,"shell",us_s,ok_s,ok_s>0); }
        if(bad_e || bad_s){ sb_put(out,",\"nonzero_exit\":{\"execd\":"); sb_puti(out,bad_e);
                            sb_put(out,",\"shell\":"); sb_puti(out,bad_s); sb_put(out,"}"); }
        if(mode == 3 && ok_e > 0 && ok_s > 0){
            long mn=0,e50=0,p95=0,mx=0,av=0, s50=0;
            bench_stat(us_e,ok_e,&mn,&e50,&p95,&mx,&av);
            bench_stat(us_s,ok_s,&mn,&s50,&p95,&mx,&av);
            sb_put(out,",\"p50_speedup_x100\":"); sb_puti(out, e50>0 ? (s50*100)/e50 : 0);
        }
        sb_put(out,"}}");
        free(us_e); free(us_s);
        return;
    }
    if(strcmp(method,"kernel/batch")==0){
        const char *pv=NULL; size_t pl=0;
        const char *arr=NULL; size_t alen=0;
        int limit = 2048, maxn = 32;
        if(json_find(body,e,"params",&pv,&pl)){
            json_find(pv,pv+pl,"calls",&arr,&alen);
            limit = json_int(pv,pv+pl,"limit",2048);
            maxn  = json_int(pv,pv+pl,"max",32);
        }
        if(!arr) json_find(body,e,"calls",&arr,&alen);
        if(limit < 128) limit = 128;
        if(limit > 65536) limit = 65536;
        if(maxn < 1) maxn = 1;
        if(maxn > 64) maxn = 64;
        sb_put(out,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(out, idraw[0]?idraw:"null");
        if(!arr){
            sb_put(out,",\"error\":{\"code\":-32602,\"message\":\"kernel/batch: missing calls[]\"}}");
            return;
        }
        long t0 = now_ms();
        SB res; sb_init(&res);
        const char *p = skip_ws(arr,arr+alen);
        if(p<arr+alen && *p=='[') p++;
        int cnt=0, okc=0, failc=0, first=1, dropped=0;
        sb_put(&res,"[");
        for(;;){
            p = skip_ws(p,arr+alen);
            if(p>=arr+alen || *p==']') break;
            if(cnt >= maxn){ dropped++; p = skip_value(p,arr+alen); p = skip_ws(p,arr+alen); if(p<arr+alen && *p==',') p++; continue; }
            const char *ms = p;
            p = skip_value(p,arr+alen);
            size_t ml = (size_t)(p-ms);
            char nm[256] = ""; const char *ar2=NULL; size_t al2=0;
            json_str(ms,ms+ml,"tool",nm,sizeof nm);
            if(!nm[0]) json_str(ms,ms+ml,"name",nm,sizeof nm);
            json_find(ms,ms+ml,"arguments",&ar2,&al2);
            long _t = now_ms();
            SB text; sb_init(&text);
            int ok=0, code=-1;
            char l1msg[512]; l1msg[0]=0;
            sbx_select(g_l1_role,nm);
            if(g_l1_auth_required && g_l1_role<0){
                if(L1S) __sync_fetch_and_add(&L1S->auth_denied,1);
                l1_audit_append("auth","kernel/batch",nm,"denied","invalid_or_revoked_token","batch item bearer token invalid, revoked or expired");
                snprintf(l1msg,sizeof l1msg,"[unauthorized] invalid, revoked or expired token");
                sb_put(&text,l1msg); ok=0; code=-32005;
            } else {
                int l2ok=1; char l2msg[512]; l2msg[0]=0;
                if(g_l1_role>=0 && !l2exec_tool_gate(nm,l2msg,sizeof l2msg)) l2ok=0;
                if(!l2ok){ sb_put(&text,l2msg); ok=0; code=-32003; }
                else if(!l1_sensitive_path_gate(nm,ar2,al2,l1msg,sizeof l1msg)){ sb_put(&text,l1msg); ok=0; code=-32003; }
                else if(g_l1_auth_required && g_l1_role<=1 && !l1_client_tool_allowed(nm)){
                    if(L1S){ __sync_fetch_and_add(&L1S->auth_client_tool_denied,1); __sync_fetch_and_add(&L1S->l2exec_whitelist_denied,1); __sync_fetch_and_add(&L1S->auth_role_denied,1); }
                    l1_audit_append("tool_call",nm,"client_role","denied","client_tool_not_in_readonly_whitelist","batch item denied: client/readonly role limited to read-only whitelist");
                    snprintf(l1msg,sizeof l1msg,"[denied] client/readonly role limited to read-only whitelist");
                    sb_put(&text,l1msg); ok=0; code=-32003;
                } else {
                    snprintf(g_l2_prechecked_tool,sizeof g_l2_prechecked_tool,"%s",nm); g_l2_prechecked=1;
                    if(!l1_pre_tool_gate(nm,l1msg,sizeof l1msg)){ sb_put(&text,l1msg); ok=0; code=-32003; }
                    else { batch_exec_one(nm,ar2,al2,&text,&ok,&code); l1_quota_release(); }
                    g_l2_prechecked=0; g_l2_prechecked_tool[0]=0;
                }
            }
            long el = now_ms()-_t;
            if(ok) okc++; else failc++;
            M->calls++;
            stat_bump(nm, el, ok?0:1, 0);
            lat_record(el);
            size_t tl2 = text.len; int cut = 0;
            if(tl2 > (size_t)limit){ tl2 = utf8_clip(text.p,(size_t)limit); cut = 1; }
            if(text.p) text.p[tl2] = 0;
            if(!first) sb_putc(&res,','); first = 0;
            sb_put(&res,"{\"tool\":");     sb_json_str(&res,nm);
            sb_put(&res,",\"ok\":");       sb_put(&res, ok?"true":"false");
            sb_put(&res,",\"exit\":");     sb_puti(&res,code);
            sb_put(&res,",\"ms\":");       sb_puti(&res,el);
            sb_put(&res,",\"truncated\":"); sb_put(&res, cut?"true":"false");
            sb_put(&res,",\"text\":");     sb_json_str(&res, text.p?text.p:"");
            sb_put(&res,"}");
            sb_free(&text);
            cnt++;
            p = skip_ws(p,arr+alen);
            if(p<arr+alen && *p==',') p++;
        }
        sb_put(&res,"]");
        sb_put(out,",\"result\":{\"count\":"); sb_puti(out,cnt);
        sb_put(out,",\"ok\":"); sb_puti(out,okc);
        sb_put(out,",\"fail\":"); sb_puti(out,failc);
        if(dropped){ sb_put(out,",\"dropped\":"); sb_puti(out,dropped); sb_put(out,",\"max_calls\":"); sb_puti(out,maxn); }
        sb_put(out,",\"elapsed_ms\":"); sb_puti(out, now_ms()-t0);
        sb_put(out,",\"results\":"); sb_putn(out,res.p,res.len);
        sb_put(out,"}}");
        sb_free(&res);
        return;
    }
    if(strcmp(method,"kernel/search")==0){ do_kernel_search(body,blen,out,idraw); return; }
    if(strcmp(method,"kernel/watch")==0){ do_kernel_watch(body,blen,out,idraw); return; }
    if(strcmp(method,"kernel/capability")==0){ do_kernel_capability(body,blen,out,idraw); return; }
    if(strcmp(method,"kernel/namespace")==0){ do_kernel_namespace(body,blen,out,idraw); return; }
    if(strcmp(method,"kernel/audit")==0){ do_kernel_audit(body,blen,out,idraw); return; }
    if(strcmp(method,"kernel/atcb")==0){ do_kernel_atcb(body,blen,out,idraw); return; }
    if(strcmp(method,"kernel/l1")==0){ do_kernel_l1(body,blen,out,idraw); return; }
    if(strcmp(method,"kernel/quota")==0){ do_kernel_quota(body,blen,out,idraw); return; }
    if(strcmp(method,"kernel/token")==0){ do_kernel_token(body,blen,out,idraw); return; }
    if(strcmp(method,"kernel/sandbox")==0){ do_kernel_sandbox(body,blen,out,idraw); return; }
    if(strcmp(method,"kernel/l2")==0){ do_kernel_l2(body,blen,out,idraw); return; }
    /* 未知/缺失方法：与 Java 一致 —— 无 id 视为通知不回，有 id 才回 -32601 */
    if(!idraw[0]){ *has_resp = 0; return; }
    {
        char mm[256];
        snprintf(mm,sizeof mm,"method not found: %s",method);
        err_bump(&M->err_unknown_method);
        sb_error(out,idraw,-32601,mm);
        if(g_modern) g_k404 = 1;   /* v1.14.0 (F3): 现代模式未实现方法 → HTTP 404 + -32601 */
    }
}
/* ============================================================
 * HTTP 层 —— 与 Java 内核行为严格对齐
 *   · 每响应 Connection: close 并立即关连接（Java 亦然，客户端按 EOF 读）
 *   · Content-Type: application/json; charset=utf-8 + CORS 三头
 *   · 路由: OPTIONS / GET /healthz* /metrics /version / POST / 其他 404
 *   · Expect: 100-continue 支持（大 body 客户端友好）
 *   · 增量式 chunked 解码，精确终止块判定
 *   · 连接 30s 读超时（对齐 Java setSoTimeout(30000)）
 * ============================================================ */
static const char *status_msg(int code){
    switch(code){
        case 200: return "OK";
        case 202: return "Accepted";
        case 204: return "No Content";
        case 400: return "Bad Request";      /* v1.13.0 */
        case 401: return "Unauthorized";     /* v1.32.0 */
        case 403: return "Forbidden";        /* v1.14.0 */
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 413: return "Payload Too Large";
        case 414: return "URI Too Long";     /* v1.13.0 */
        case 503: return "Service Unavailable";
        default:  return "Error";
    }
}

static void respond(int fd, int code, const char *body, size_t blen){
    char head[512];
    /* v1.15.0 (M10): 现代（2026-07-28）响应附带协议版本头；legacy 响应不加（不谎称 2026-07-28） */
    int hlen = snprintf(head,sizeof head,
        "HTTP/1.1 %d %s\r\n"
        "Content-Type: application/json; charset=utf-8\r\n"
        "Content-Length: %zu\r\n"
        "Access-Control-Allow-Origin: *\r\n"
        "Access-Control-Allow-Methods: POST, GET, OPTIONS\r\n"
        "Access-Control-Allow-Headers: Content-Type, Accept, MCP-Protocol-Version, Mcp-Method, Mcp-Name, Authorization\r\n"
        "%s"
        "Connection: close\r\n\r\n",
        code, status_msg(code), blen,
        g_modern ? "MCP-Protocol-Version: 2026-07-28\r\n" : "");
    if(hlen>0) write_all(fd,head,(size_t)hlen);
    if(blen) write_all(fd,body,blen);
}

static void respond_sse(int fd, const char *body, size_t blen){
    char head[512];
    int hlen = snprintf(head,sizeof head,
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: text/event-stream\r\n"
        "Cache-Control: no-cache\r\n"
        "Content-Length: %zu\r\n"
        "Access-Control-Allow-Origin: *\r\n"
        "MCP-Protocol-Version: 2026-07-28\r\n"
        "Connection: close\r\n\r\n", blen);
    if(hlen>0) write_all(fd,head,(size_t)hlen);
    if(blen) write_all(fd,body,blen);
}

/* 增量式 chunked 解码：0=完整, -1=数据未齐, -2=格式错误
 * v1.11.0: 新增 *used 出参 = 本轮已完整吃掉的前缀长度（只推进到最后一个完整 chunk 之后）。
 * 调用方必须从 b+used 继续喂剩余数据，否则已解析的块会被重复追加（v1.10.0 的 bug：
 * 每次从缓冲区头重放并 sb_putn 到同一个 body，跨 read 的大请求体会被重复拼接）。 */
static int try_decode_chunked(const char *b, size_t n, SB *out, size_t *used){
    const char *p = b, *e = b+n;
    size_t done = 0, base = out->len;      /* base = 上一个已提交块的末尾（未提交内容要回滚） */
    if(used) *used = 0;
    for(;;){
        const char *le = (const char*)memchr(p,'\n',(size_t)(e-p));
        if(!le){ if(used) *used = done; return -1; }
        char szb[24];
        size_t sl = (size_t)(le-p);
        if(sl && p[sl-1]=='\r') sl--;
        if(sl==0 || sl>=sizeof szb){ if(used) *used = done; return -2; }
        memcpy(szb,p,sl); szb[sl]=0;
        char *semi = strchr(szb,';');
        if(semi) *semi=0;
        char *endp = NULL;
        unsigned long csz = strtoul(szb,&endp,16);
        if(endp==szb || *endp){ if(used) *used = done; return -2; }
        const char *datap = le+1;
        if(csz==0){
            p = datap;
            if((size_t)(e-p)>=2 && p[0]=='\r' && p[1]=='\n') p+=2;
            else if((size_t)(e-p)>=1 && p[0]=='\n') p++;
            else { if(used) *used = done; return -1; }
            if(used) *used = (size_t)(p-b);
            return 0;
        }
        if((size_t)(e-datap) < csz){ if(used) *used = done; return -1; }
        sb_putn(out,datap,csz);
        p = datap + csz;
        if(!((size_t)(e-p)>=2 && p[0]=='\r' && p[1]=='\n')
           && !((size_t)(e-p)>=1 && p[0]=='\n')){
            out->len = base; if(out->p) out->p[base]=0;   /* 尾 CRLF 未到：回滚本块，防止重复追加 */
            if(used) *used = done;
            return -1;
        }
        p += ((size_t)(e-p)>=2 && p[0]=='\r' && p[1]=='\n') ? 2 : 1;
        base = out->len;                     /* 本块已完整提交 */
        done = (size_t)(p-b);
    }
}

/* 读到 header 结束，返回 header 长度；0=失败 */
static size_t read_headers(int fd, SB *in){
    for(;;){
        char *sep = strstr(in->p,"\r\n\r\n");
        if(sep) return (size_t)(sep - in->p);
        if(in->len > (1u*1024*1024)) return 0;
        char buf[16384];
        ssize_t n = read(fd,buf,sizeof buf);
        if(n<0){ if(errno==EINTR) continue; return 0; }
        if(n==0) return 0;
        sb_putn(in,buf,(size_t)n);
    }
}

static void handle_conn(int fd){
    sbx_load();   /* v1.26: 每请求重读 sandbox.conf，使 kernel/sandbox API 配置跨 fork 请求生效（首次加载 env） */
    /* v1.13.0: 小响应不再等 delayed ACK（延迟 40ms 的经典坑） */
    { int one = 1; setsockopt(fd,IPPROTO_TCP,TCP_NODELAY,&one,sizeof one); }
    SB in; sb_init(&in);
    size_t hlen = read_headers(fd,&in);
    if(!hlen){ sb_free(&in); return; }
    size_t boff = hlen + 4;

    char mline[1024];
    size_t i = 0;
    int line_too_long = 0;
    for(; i<hlen; i++){
        if(in.p[i]=='\r' || in.p[i]=='\n') break;
        if(i >= sizeof mline - 1){ line_too_long = 1; break; }
        mline[i] = in.p[i];
    }
    if(line_too_long){
        /* v1.13.0: 以前静默截断到 1023 字节，超长请求行会被截成另一条路由 —— 现在明确 414 */
        err_bump(&M->err_line_too_long);          /* v1.13.1 (A-P3-06): 原子累加 cls+bad_requests */
        static const char m414[] = "{\"error\":\"request line too long\"}";
        respond(fd,414,m414,sizeof m414-1);
        sb_free(&in); return;
    }
    mline[i] = 0;
    char method[16] = "", path[1024] = "";
    {
        char *sp = strchr(mline,' ');
        if(!sp){
            err_bump(&M->err_bad_reqline);        /* v1.13.1 (A-P3-06) */
            static const char m400[] = "{\"error\":\"bad request line\"}";
            respond(fd,400,m400,sizeof m400-1);
            sb_free(&in); return;
        }
        *sp = 0;
        if(strlen(mline) >= sizeof method){
            /* v1.13.0: 方法名超 15 字节以前被 snprintf 静默截断
             * v1.13.1: 单独记 method_too_long（A-P3-05），改走原子 err_bump（A-P3-06） */
            err_bump(&M->err_method_too_long);
            static const char m400b[] = "{\"error\":\"method too long\"}";
            respond(fd,400,m400b,sizeof m400b-1);
            sb_free(&in); return;
        }
        snprintf(method,sizeof method,"%s",mline);
        char *sp2 = strchr(sp+1,' ');
        if(sp2) *sp2 = 0;
        snprintf(path,sizeof path,"%s", sp+1);
    }
    size_t clen = 0; int chunked = 0, expect100 = 0;
    int cl_seen = 0, te_seen = 0, cl_bad = 0;   /* v1.13.0: 严格校验用 */
    /* v1.14.0: Origin / MCP-Protocol-Version / Mcp-Method / Mcp-Name 头捕获 */
    char h_origin[256] = "", h_pv[40] = "", h_mm[160] = "", h_mn[768] = "";
    char h_l1_client[96] = "", h_l1_sess[96] = "", h_l1_ns[64] = "", h_l1_auth[512] = "";
    int h_origin_seen = 0, h_origin_bad = 0;
    int h_pv_seen = 0, h_pv_bad = 0;
    int h_mm_seen = 0, h_mm_bad = 0;
    int h_mn_seen = 0, h_mn_bad = 0;
    int h_mrtr = 0;   /* v1.15.0: Mcp-Accept-Input-Required 含 "1" */
    /* v1.15.0: 请求级上下文复位（fork-per-conn 下本就隔离，这里显式兜底） */
    g_modern = 0; g_k404 = 0; g_http_code = 0; g_accept_mrtr = 0; g_client_tasks = 0; g_mcp_name[0] = 0;
    l1_set_request_sources("","","","");
    {
        const char *p = in.p, *e = in.p + hlen;
        while(p < e){
            const char *le = (const char*)memchr(p,'\n',(size_t)(e-p));
            if(!le) le = e;
            size_t ll = (size_t)(le-p);
            if(ll && p[ll-1]=='\r') ll--;
            if(ll>14 && strncasecmp(p,"Content-Length:",15)==0){
                /* v1.13.0: 旧版 strtoul 静默接受 "abc"→0、"12x"→12、重复头取最后一个。
                 * 现在：只允许纯十进制；重复且不一致、非数字、超 MAX_BODY 一律 400/413。 */
                if(ll - 15 > 20){
                    /* v1.13.1 (A-P3-01): 以前把 CL 值截到 39 字符再校验，40 个 0 + 垃圾串可把非法头绕过成"合法"；
                     * 合法 CL 头连空白一起也不会超过 20 字符，超了直接判非法 */
                    cl_bad = 1;
                } else {
                char b[40]; size_t t = ll-15;
                memcpy(b,p+15,t); b[t]=0;
                char *q = b;
                while(*q==' '||*q=='\t') q++;
                char *qe = q + strlen(q);
                while(qe>q && (qe[-1]==' '||qe[-1]=='\t')) *--qe = 0;
                if(!*q) cl_bad = 1;
                else {
                    for(char *r=q; *r; r++){ if(*r<'0'||*r>'9'){ cl_bad = 1; break; } }
                    if(!cl_bad){
                        unsigned long long v = strtoull(q,NULL,10);
                        if(cl_seen && v != (unsigned long long)clen) cl_bad = 1;
                        else if(v > (unsigned long long)MAX_BODY) cl_bad = 2;
                        else { clen = (size_t)v; cl_seen = 1; }
                    }
                }
                }
            }
            if(ll>17 && strncasecmp(p,"Transfer-Encoding:",18)==0 && ci_contains(p+18,ll-18,"chunked")){ chunked = 1; te_seen = 1; }
            if(ll>6 && strncasecmp(p,"Expect:",7)==0 && ci_contains(p+7,ll-7,"100-continue")) expect100 = 1;
            if(ll>7 && strncasecmp(p,"Origin:",7)==0){
                const char *v = p+7; size_t vn = ll-7;
                while(vn && (*v==' '||*v=='\t')){ v++; vn--; }
                while(vn && (v[vn-1]==' '||v[vn-1]=='\t')) vn--;
                if(!h_origin_seen){
                    if(vn < sizeof h_origin){ memcpy(h_origin,v,vn); h_origin[vn]=0; }
                    else h_origin_bad = 1;
                    h_origin_seen = 1;
                } else if(vn != strlen(h_origin) || memcmp(h_origin,v,vn)!=0) h_origin_bad = 1;
            }
            if(ll>21 && strncasecmp(p,"MCP-Protocol-Version:",21)==0){
                const char *v = p+21; size_t vn = ll-21;
                while(vn && (*v==' '||*v=='\t')){ v++; vn--; }
                while(vn && (v[vn-1]==' '||v[vn-1]=='\t')) vn--;
                if(!h_pv_seen){
                    if(vn>0 && vn < sizeof h_pv){ memcpy(h_pv,v,vn); h_pv[vn]=0; }
                    else h_pv_bad = 1;
                    h_pv_seen = 1;
                } else if(vn != strlen(h_pv) || memcmp(h_pv,v,vn)!=0) h_pv_bad = 1;
            }
            if(ll>11 && strncasecmp(p,"Mcp-Method:",11)==0){
                const char *v = p+11; size_t vn = ll-11;
                while(vn && (*v==' '||*v=='\t')){ v++; vn--; }
                while(vn && (v[vn-1]==' '||v[vn-1]=='\t')) vn--;
                if(!h_mm_seen){
                    if(vn>0 && vn < sizeof h_mm){ memcpy(h_mm,v,vn); h_mm[vn]=0; }
                    else h_mm_bad = 1;
                    h_mm_seen = 1;
                } else if(vn != strlen(h_mm) || memcmp(h_mm,v,vn)!=0) h_mm_bad = 1;
            }
            if(ll>9 && strncasecmp(p,"Mcp-Name:",9)==0){
                const char *v = p+9; size_t vn = ll-9;
                while(vn && (*v==' '||*v=='\t')){ v++; vn--; }
                while(vn && (v[vn-1]==' '||v[vn-1]=='\t')) vn--;
                if(!h_mn_seen){
                    if(vn>0 && vn < sizeof h_mn){ memcpy(h_mn,v,vn); h_mn[vn]=0; }
                    else h_mn_bad = 1;
                    h_mn_seen = 1;
                } else if(vn != strlen(h_mn) || memcmp(h_mn,v,vn)!=0) h_mn_bad = 1;
            }
            if(ll>26 && strncasecmp(p,"Mcp-Accept-Input-Required:",26)==0 && ci_contains(p+26,ll-26,"1")) h_mrtr = 1;   /* v1.15.0 (M2) */
            if(ll>15 && strncasecmp(p,"X-Lemon-Client:",15)==0){ const char *v=p+15; size_t vn=ll-15; while(vn&&(*v==' '||*v=='\t')){v++;vn--;} while(vn&&(v[vn-1]==' '||v[vn-1]=='\t')) vn--; if(vn>=sizeof h_l1_client) vn=sizeof h_l1_client-1; if(vn){ memcpy(h_l1_client,v,vn); h_l1_client[vn]=0; } }
            if(ll>16 && strncasecmp(p,"X-Lemon-Session:",16)==0){ const char *v=p+16; size_t vn=ll-16; while(vn&&(*v==' '||*v=='\t')){v++;vn--;} while(vn&&(v[vn-1]==' '||v[vn-1]=='\t')) vn--; if(vn>=sizeof h_l1_sess) vn=sizeof h_l1_sess-1; if(vn){ memcpy(h_l1_sess,v,vn); h_l1_sess[vn]=0; } }
            if(ll>15 && strncasecmp(p,"Mcp-Session-Id:",15)==0){ const char *v=p+15; size_t vn=ll-15; while(vn&&(*v==' '||*v=='\t')){v++;vn--;} while(vn&&(v[vn-1]==' '||v[vn-1]=='\t')) vn--; if(vn>=sizeof h_l1_sess) vn=sizeof h_l1_sess-1; if(vn){ memcpy(h_l1_sess,v,vn); h_l1_sess[vn]=0; } }
            if(ll>18 && strncasecmp(p,"X-Lemon-Namespace:",18)==0){ const char *v=p+18; size_t vn=ll-18; while(vn&&(*v==' '||*v=='\t')){v++;vn--;} while(vn&&(v[vn-1]==' '||v[vn-1]=='\t')) vn--; if(vn>=sizeof h_l1_ns) vn=sizeof h_l1_ns-1; if(vn){ memcpy(h_l1_ns,v,vn); h_l1_ns[vn]=0; } }
            if(ll>14 && strncasecmp(p,"Authorization:",14)==0){ const char *v=p+14; size_t vn=ll-14; while(vn&&(*v==' '||*v=='\t')){v++;vn--;} while(vn&&(v[vn-1]==' '||v[vn-1]=='\t')) vn--; if(vn>=sizeof h_l1_auth) vn=sizeof h_l1_auth-1; if(vn){ memcpy(h_l1_auth,v,vn); h_l1_auth[vn]=0; } }
            p = le+1;
        }
    }
    /* v1.15.0 (M2/M6): 把请求头交给 jsonrpc_handle 用（legacy Mcp-Name 校验 / MRTR） */
    g_accept_mrtr = h_mrtr;
    if(h_mn_seen && !h_mn_bad && h_mn[0]) snprintf(g_mcp_name,sizeof g_mcp_name,"%s",h_mn);
    l1_set_request_sources(h_l1_client,h_l1_sess,h_l1_ns,h_l1_auth);
    /* v1.20: 把请求归属标签传给本连接后续 exec 子进程，供 ATCB environ 归属读取（不传 token 原文） */
    setenv("LEMON_CLIENT",g_l1_client,1);
    setenv("LEMON_SESSION_ID",g_l1_session,1);
    setenv("LEMON_L1_NS",g_l1_ns_req,1);
    setenv("LEMON_TOKEN_FP",g_l1_token_fp,1);
    setenv("LEMON_SOURCE",g_l1_client,1);
    if(cl_bad || (te_seen && cl_seen)){
        /* 同时带 Transfer-Encoding 与 Content-Length 是经典请求走私形态，直接拒 */
        if(cl_bad == 2) err_bump(&M->err_cl_too_large);   /* v1.13.1 (A-P3-05): 413 单独归类；A-P3-06: 原子 err_bump */
        else            err_bump(&M->err_bad_cl);
        if(cl_bad == 2){
            static const char m413[] = "{\"error\":\"content-length too large\"}";
            respond(fd,413,m413,sizeof m413-1);
        } else {
            static const char m400c[] = "{\"error\":\"bad content-length\"}";
            respond(fd,400,m400c,sizeof m400c-1);
        }
        sb_free(&in); return;
    }

    /* v1.14.0 (F1): Origin 校验 —— 2025-06-18 / 2025-11-25 / 2026-07-28 均要求
     * 非法 Origin 回 403 Forbidden（防 DNS rebinding / 跨站页面打本地端口）。
     * 无 Origin（curl/urllib/本地脚本）放行；回环主机 Origin 放行；其余拒绝；
     * 可选逃生阀：环境变量 LEMON_ALLOWED_ORIGINS=<origin1,origin2 | *>。 */
    if(h_origin_seen && (h_origin_bad || !origin_allowed(h_origin))){
        err_bump(&M->err_bad_origin);
        static const char m403[] = "{\"jsonrpc\":\"2.0\",\"id\":null,\"error\":{\"code\":-32600,\"message\":\"forbidden: origin not allowed\"}}";
        respond(fd,403,m403,sizeof m403-1);
        sb_free(&in); return;
    }
    /* v1.14.0 (F2): MCP-Protocol-Version 头校验 —— 不支持的版本立即 400 + -32022
     * （UnsupportedProtocolVersion，data 带 supported 与 requested）；没带头保持旧行为。 */
    /* v1.16.0 (B1): POST 的 -32022 延后到读完 body 再回（保留请求 JSON-RPC id）；非 POST 保持原行为 */
    if(strcmp(method,"POST")!=0 && h_pv_seen && (h_pv_bad || !protover_known(h_pv))){
        err_bump(&M->err_bad_protover);
        SB eb; sb_init(&eb);
        sb_put(&eb,"{\"jsonrpc\":\"2.0\",\"id\":null,\"error\":{\"code\":-32022,\"message\":\"Unsupported protocol version\",\"data\":{\"supported\":[" SUPPORTED_PROTOCOLS_JSON "],\"requested\":");
        sb_json_str(&eb, h_pv_bad ? "(invalid)" : h_pv);
        sb_put(&eb,"}}}");
        respond(fd,400,eb.p,eb.len);
        sb_free(&eb); sb_free(&in); return;
    }

    if(strcmp(method,"OPTIONS")==0){ respond(fd,204,"",0); sb_free(&in); return; }

    if(strcmp(method,"GET")==0){
        if(l1_http_path_protected(path) && l1_auth_role_of(g_l1_auth_raw)!=2){
            if(L1S) __sync_fetch_and_add(&L1S->auth_denied,1);
            static const char m401[] = "{\"ok\":false,\"error\":\"unauthorized\",\"reason\":\"admin_bearer_required\",\"auth\":\"bearer\"}";
            respond(fd,401,m401,sizeof m401-1); sb_free(&in); return;
        }
        SB o; sb_init(&o);
        if(!strncmp(path,"/healthz",8) && (path[8]==0 || path[8]=='?')){
            sb_put(&o,"{\"status\":\"ok\",\"server\":"); sb_json_str(&o,CORE_NAME);
            sb_put(&o,",\"version\":"); sb_json_str(&o,CORE_VER);
            sb_put(&o,",\"protocol\":"); sb_json_str(&o,PROTOCOL_VERSION);
            sb_put(&o,",\"tools\":"); sb_puti(&o,TN);
            sb_put(&o,",\"upstream\":"); sb_put(&o,UP_ENABLED?"true":"false");
            sb_put(&o,",\"uptime_s\":"); sb_puti(&o,(now_ms()-M->start_ms)/1000);
            sb_put(&o,",\"pid\":"); sb_puti(&o,(long)M->main_pid);
            sb_put(&o,",\"rss_kb\":"); sb_puti(&o,proc_rss_kb((long)M->main_pid));
            sb_put(&o,"}");
            respond(fd,200,o.p,o.len);
        } else if(!strncmp(path,"/readyz",7) && (path[7]==0 || path[7]=='?')){
            int upt = up_unique_count();
            int ready = (TN>0) && (!UP_ENABLED || upt>0);
            sb_put(&o,"{\"ready\":"); sb_put(&o, ready?"true":"false");
            sb_put(&o,",\"local_tools\":"); sb_puti(&o,TN);
            sb_put(&o,",\"upstream_tools\":"); sb_puti(&o,upt);
            sb_put(&o,",\"version\":"); sb_json_str(&o,CORE_VER);
            sb_put(&o,",\"pid\":"); sb_puti(&o,(long)M->main_pid);
            sb_put(&o,",\"uptime_s\":"); sb_puti(&o,(now_ms()-M->start_ms)/1000);
            sb_put(&o,"}");
            respond(fd, ready?200:503, o.p, o.len);
        } else if(!strncmp(path,"/metrics",8) && (path[8]==0 || path[8]=='?')){
            sb_put(&o,"{\"server\":"); sb_json_str(&o,CORE_NAME);
            sb_put(&o,",\"version\":"); sb_json_str(&o,CORE_VER);
            sb_put(&o,",\"protocol\":"); sb_json_str(&o,PROTOCOL_VERSION);
            sb_put(&o,",\"uptime_ms\":"); sb_puti(&o, now_ms()-M->start_ms);
            sb_put(&o,",\"requests\":"); sb_puti(&o, M->requests);
            sb_put(&o,",\"failures\":"); sb_puti(&o, M->failures);
            long mc = M->calls; long mtot = 0;
            for(int i=0;i<TSTAT_N;i++) mtot += M->ts[i].total_ms;
            sb_put(&o,",\"avg_ms\":"); sb_puti(&o, mc>0 ? mtot/mc : 0);
            sb_put(&o,",\"tools\":"); sb_puti(&o,TN);
            sb_put(&o,",\"local_tools\":"); sb_puti(&o,TN);
            sb_put(&o,",\"calls\":"); sb_puti(&o, M->calls);
            sb_put(&o,",\"upstream_calls\":"); sb_puti(&o, M->upstream);
            sb_put(&o,",\"timeouts\":"); sb_puti(&o, M->timeouts);
            sb_put(&o,",\"bad_requests\":"); sb_puti(&o, M->bad_requests);
            sb_put(&o,",\"errors_by_class\":"); sb_errors_by_class(&o);
            sb_put(&o,",\"latency\":"); sb_latency(&o);
            sb_put(&o,",\"upstream_cache\":{\"ok\":"); sb_put(&o, M->up_ok?"true":"false");
            sb_put(&o,",\"age_ms\":"); sb_puti(&o, M->up_ok ? (now_ms()-M->up_ts) : -1);
            sb_put(&o,",\"bytes\":"); sb_puti(&o, M->up_len);
            sb_put(&o,",\"gen\":"); sb_puti(&o, M->up_gen);
            sb_put(&o,",\"refresh_ok\":"); sb_puti(&o, M->up_refresh_ok);
            sb_put(&o,",\"refresh_fail\":"); sb_puti(&o, M->up_refresh_fail);
            sb_put(&o,",\"refresh_ms\":"); sb_puti(&o, M->up_refresh_ms);
            sb_put(&o,",\"gen_repair\":"); sb_puti(&o, M->up_gen_repair);
            sb_put(&o,",\"lease_owner\":"); sb_puti(&o, M->up_ref_owner);
            sb_put(&o,"}");
            sb_put(&o,",\"conns\":"); sb_puti(&o, M->conns);
            sb_put(&o,",\"conns_peak\":"); sb_puti(&o, M->conns_peak);
            sb_put(&o,",\"reloads\":"); sb_puti(&o, M->reloads);
            sb_put(&o,",\"last_reload_ms\":"); sb_puti(&o, M->last_reload_ms);
            sb_put(&o,",\"last_reload_ago_s\":"); sb_puti(&o, M->last_reload_at ? (now_ms()-M->last_reload_at)/1000 : -1);
            { long te=0; int tc2=0;
              for(int i=0;i<TSTAT_N;i++){ if(M->ts[i].name[0] && M->ts[i].calls){ tc2++; te += M->ts[i].errors; } }
              sb_put(&o,",\"tools_called\":"); sb_puti(&o,tc2);
              sb_put(&o,",\"tool_errors\":"); sb_puti(&o,te);
              sb_put(&o,",\"rss_kb\":"); sb_puti(&o,proc_rss_kb((long)M->main_pid));
              sb_put(&o,",\"fds\":"); sb_puti(&o,proc_fd_count((long)M->main_pid)); }
            sb_put(&o,",\"exec_pool\":{\"mode\":"); sb_json_str(&o,"resident");
            sb_put(&o,",\"hit\":");      sb_puti(&o,M->ex_hit);
            sb_put(&o,",\"fallback\":"); sb_puti(&o,M->ex_fb);
            sb_put(&o,",\"error\":");    sb_puti(&o,M->ex_err);
            sb_put(&o,",\"spawned\":");  sb_puti(&o,M->ex_spawned);
            sb_put(&o,"}");
            sb_put(&o,",\"bltin\":{\"enabled\":"); sb_put(&o, bltin_on()?"true":"false");
            sb_put(&o,",\"cat\":"); sb_puti(&o,M->bt_cat);
            sb_put(&o,",\"mem\":"); sb_puti(&o,M->bt_mem);
            sb_put(&o,",\"seq\":"); sb_puti(&o,M->bt_seq);
            sb_put(&o,"}");
            sb_put(&o,",\"search\":{\"calls\":"); sb_puti(&o,M->sr_calls);
            sb_put(&o,",\"upidx_hit\":"); sb_puti(&o,M->sr_upidx_hit);
            sb_put(&o,",\"upidx_miss\":"); sb_puti(&o,M->sr_upidx_miss);
            sb_put(&o,",\"upidx_n\":"); sb_puti(&o, UI?UI->n:-1);
            sb_put(&o,"}");
            l1_put_metrics(&o);
            sb_put(&o,",\"sandbox_memory\":"); sbx_mem_json(&o);
            sb_put(&o,",\"tools_top\":[");
            int idx[12];
            for(int k=0;k<12;k++) idx[k]=-1;
            for(int i=0;i<TSTAT_N;i++){
                if(!M->ts[i].name[0] || !M->ts[i].calls) continue;
                for(int k=0;k<12;k++){
                    if(idx[k]<0){ idx[k]=i; break; }
                    if(M->ts[i].total_ms > M->ts[idx[k]].total_ms){
                        for(int q=11;q>k;q--) idx[q]=idx[q-1];
                        idx[k]=i; break;
                    }
                }
            }
            int tf = 1;
            for(int k=0;k<12;k++){
                if(idx[k]<0) break;
                ToolStat *st = &M->ts[idx[k]];
                if(!st->calls) continue;
                if(!tf) sb_putc(&o,','); tf = 0;
                sb_put(&o,"{\"name\":"); sb_json_str(&o,st->name);
                sb_put(&o,",\"calls\":"); sb_puti(&o,st->calls);
                sb_put(&o,",\"errors\":"); sb_puti(&o,st->errors);
                sb_put(&o,",\"timeouts\":"); sb_puti(&o,st->timeouts);
                sb_put(&o,",\"avg_ms\":"); sb_puti(&o, st->calls ? st->total_ms/st->calls : 0);
                sb_put(&o,",\"max_ms\":"); sb_puti(&o,st->max_ms);
                sb_put(&o,"}");
            }
            sb_put(&o,"]");
            {   /* v1.11.0: 最近 8 条错误样本（谁、什么码、多久、多慢） */
                sb_put(&o,",\"errors_recent\":[");
                int ef = 1;
                long idx = M->esamp_i;
                for(int k=0;k<8;k++){
                    long pos = (idx - 1 - k) & 7;
                    ErrSamp *es = &M->esamp[pos];
                    if(!es->ts) continue;
                    if(!ef) sb_putc(&o,','); ef = 0;
                    sb_put(&o,"{\"tool\":"); sb_json_str(&o,es->tool);
                    sb_put(&o,",\"code\":"); sb_puti(&o,es->code);
                    sb_put(&o,",\"ms\":"); sb_puti(&o,es->ms);
                    sb_put(&o,",\"ago_s\":"); sb_puti(&o,(now_ms()-es->ts)/1000);
                    sb_put(&o,"}");
                }
                sb_put(&o,"]");
            }
            sb_put(&o,"}");
            respond(fd,200,o.p,o.len);
        } else if(!strncmp(path,"/watch",6) && (path[6]==0 || path[6]=='?')){
            if(g_l1_role!=2){
                const char *ap=strstr(path,"action=");
                if(ap && strncmp(ap+7,"status",6)!=0){
                    err_bump(&M->err_route_404);
                    if(L1S) __sync_fetch_and_add(&L1S->auth_role_denied,1);
                    static const char m403w[]="{\"error\":\"forbidden: admin bearer required for watch detail\"}";
                    respond(fd,403,m403w,sizeof m403w-1); sb_free(&o); sb_free(&in); return;
                }
            }
            do_http_watch(path,&o);
            respond(fd,200,o.p,o.len);
        } else if(!strncmp(path,"/capabilities",13) && (path[13]==0 || path[13]=='?')){
            do_http_capabilities(path,&o);
            respond(fd,200,o.p,o.len);
        } else if(!strncmp(path,"/namespaces",11) && (path[11]==0 || path[11]=='?')){
            do_http_namespaces(path,&o);
            respond(fd,200,o.p,o.len);
        } else if(!strncmp(path,"/audit/verify",13) && (path[13]==0 || path[13]=='?')){
            do_http_audit_verify(path,&o);
            respond(fd,200,o.p,o.len);
        } else if(!strncmp(path,"/audit/head",11) && (path[11]==0 || path[11]=='?')){
            do_http_audit_head(path,&o);
            respond(fd,200,o.p,o.len);
        } else if(!strncmp(path,"/audit",6) && (path[6]==0 || path[6]=='?')){
            do_http_audit(path,&o);
            respond(fd,200,o.p,o.len);
        } else if(!strncmp(path,"/atcb",5) && (path[5]==0 || path[5]=='?')){
            do_http_atcb(path,&o);
            respond(fd,200,o.p,o.len);
        } else if(!strncmp(path,"/quota/panel",12) && (path[12]==0 || path[12]=='?')){
            l1_quota_panel_json(&o);
            respond(fd,200,o.p,o.len);
        } else if(!strncmp(path,"/quota",6) && (path[6]==0 || path[6]=='?')){
            l1_quota_status_json(&o);
            respond(fd,200,o.p,o.len);
        } else if(!strncmp(path,"/tokens",7) && (path[7]==0 || path[7]=='?')){
            l1_tokens_json(&o);
            respond(fd,200,o.p,o.len);
        } else if(!strncmp(path,"/l2/enforce",11) && (path[11]==0 || path[11]=='?')){
            l2exec_json(&o); respond(fd,200,o.p,o.len);
        } else if(!strncmp(path,"/sandbox",8) && (path[8]==0 || path[8]=='?')){
            sbx_json(&o); respond(fd,200,o.p,o.len);
        } else if(!strncmp(path,"/l1",3) && (path[3]==0 || path[3]=='?')){
            do_http_l1(path,&o);
            respond(fd,200,o.p,o.len);
        } else if(!strncmp(path,"/stats",6) && (path[6]==0 || path[6]=='?')){
            char q[192] = "";
            int sort_mode = 0;
            const char *qp = strchr(path,'?');
            if(qp){
                const char *tp = strstr(qp,"tool=");
                if(tp){
                    tp += 5;
                    size_t qn = strcspn(tp,"&");
                    if(qn > sizeof q - 1) qn = sizeof q - 1;
                    memcpy(q, tp, qn); q[qn] = 0;
                }
                const char *sp2 = strstr(qp,"sort=");   /* v1.12.0: sort=calls|slow|errors */
                if(sp2){
                    sp2 += 5;
                    if(!strncmp(sp2,"slow",4) || !strncmp(sp2,"avg",3)) sort_mode = 1;
                    else if(!strncmp(sp2,"err",3)) sort_mode = 2;
                }
            }
            if(!q[0]){
                int nc=0; for(int i=0;i<TSTAT_N;i++) if(M->ts[i].name[0] && M->ts[i].calls) nc++;
                sb_put(&o,"{\"count\":"); sb_puti(&o,nc);
                sb_put(&o,",\"sort\":"); sb_json_str(&o, sort_mode==1?"slow":(sort_mode==2?"errors":"calls"));
                sb_put(&o,",\"top\":[");
                int cidx[10]; for(int k=0;k<10;k++) cidx[k]=-1;
                for(int i=0;i<TSTAT_N;i++){
                    if(!M->ts[i].name[0] || !M->ts[i].calls) continue;
                    for(int k=0;k<10;k++){
                        if(cidx[k]<0){ cidx[k]=i; break; }
                        if(stats_key(&M->ts[i],sort_mode) > stats_key(&M->ts[cidx[k]],sort_mode)){
                            for(int q2=9;q2>k;q2--) cidx[q2]=cidx[q2-1];
                            cidx[k]=i; break;
                        }
                    }
                }
                int tf=1;
                for(int k=0;k<10;k++){
                    if(cidx[k]<0) break;
                    ToolStat *cs = &M->ts[cidx[k]];
                    if(!tf) sb_putc(&o,',');
                    tf=0;
                    sb_put(&o,"{\"name\":"); sb_json_str(&o,cs->name);
                    sb_put(&o,",\"calls\":"); sb_puti(&o,cs->calls);
                    sb_put(&o,",\"errors\":"); sb_puti(&o,cs->errors);
                    sb_put(&o,",\"timeouts\":"); sb_puti(&o,cs->timeouts);
                    sb_put(&o,",\"avg_ms\":"); sb_puti(&o, cs->calls?cs->total_ms/cs->calls:0);
                    sb_put(&o,",\"max_ms\":"); sb_puti(&o,cs->max_ms);
                    sb_put(&o,",\"last_ago_s\":"); sb_puti(&o, cs->last_ms_at?(now_ms()-cs->last_ms_at)/1000:-1);
                    sb_put(&o,"}");
                }
                sb_put(&o,"]}");
                respond(fd,200,o.p,o.len);
                sb_free(&o); sb_free(&in);
                return;
            }
            url_decode(q);                       /* v1.11.0: %E6%88%AA%E5%B1%8F → 截屏 */
            ToolStat *st = q[0] ? stat_find(q) : NULL;
            sb_put(&o,"{\"tool\":"); sb_json_str(&o,q);
            if(!st){
                sb_put(&o,",\"found\":false}");
            } else {
                sb_put(&o,",\"found\":true,\"calls\":"); sb_puti(&o,st->calls);
                sb_put(&o,",\"errors\":"); sb_puti(&o,st->errors);
                sb_put(&o,",\"timeouts\":"); sb_puti(&o,st->timeouts);
                sb_put(&o,",\"avg_ms\":"); sb_puti(&o, st->calls ? st->total_ms/st->calls : 0);
                sb_put(&o,",\"max_ms\":"); sb_puti(&o,st->max_ms);
                sb_put(&o,",\"last_ago_s\":"); sb_puti(&o, st->last_ms_at ? (now_ms()-st->last_ms_at)/1000 : -1);
                sb_put(&o,",\"last_err_ago_s\":"); sb_puti(&o, st->last_err_at ? (now_ms()-st->last_err_at)/1000 : -1);
                { long r50=0,r95=0,rmx=0; int rn=0; stat_pct(st,&r50,&r95,&rmx,&rn);
                  sb_put(&o,",\"recent_n\":"); sb_puti(&o,rn);
                  sb_put(&o,",\"recent_p50_ms\":"); sb_puti(&o,r50);
                  sb_put(&o,",\"recent_p95_ms\":"); sb_puti(&o,r95); }
                sb_put(&o,"}");
            }
            respond(fd,200,o.p,o.len);
        } else if(!strncmp(path,"/version",8) && (path[8]==0 || path[8]=='?')){
            sb_put(&o,"{\"server\":"); sb_json_str(&o,CORE_NAME);
            sb_put(&o,",\"version\":"); sb_json_str(&o,CORE_VER);
            sb_put(&o,",\"build\":"); sb_json_str(&o,CORE_BUILD);
            sb_put(&o,",\"protocol\":"); sb_json_str(&o,PROTOCOL_VERSION);
            sb_put(&o,",\"supportedProtocols\":[" SUPPORTED_PROTOCOLS_JSON "]");
            sb_put(&o,",\"modernProtocol\":"); sb_json_str(&o,PROTOCOL_VERSION_MODERN);
            sb_put(&o,"}");
            respond(fd,200,o.p,o.len);
        } else {
            err_bump(&M->err_route_404);
            respond(fd,404,"",0);
        }
        sb_free(&o); sb_free(&in);
        return;
    }

    if(strcmp(method,"POST")!=0){ err_bump(&M->err_route_404); respond(fd,404,"",0); sb_free(&in); return; }

    if(!chunked && clen > MAX_BODY){
        const char *e413 = "{\"jsonrpc\":\"2.0\",\"id\":null,\"error\":{\"code\":-32600,\"message\":\"body too large\"}}";
        err_bump(&M->err_body_too_large);
        respond(fd,413,e413,strlen(e413));
        sb_free(&in);
        return;
    }
    if(expect100) write_all(fd,"HTTP/1.1 100 Continue\r\n\r\n",25);

    SB body; sb_init(&body);
    if(chunked){
        size_t coff = 0;                       /* 已完整解码并提交的字节数 */
        for(;;){
            size_t used = 0;
            int rc = try_decode_chunked(in.p+boff+coff, in.len-boff-coff, &body, &used);
            coff += used;
            if(rc == 0) break;                 /* 收到 0 长度块，请求体结束 */
            if(rc == -2) break;                /* 畸形块：交给 JSON 解析按 parse error 报 */
            if(in.len > MAX_BODY) break;
            char buf[16384];
            ssize_t n = read(fd,buf,sizeof buf);
            if(n<0){ if(errno==EINTR) continue; break; }
            if(n==0) break;
            sb_putn(&in,buf,(size_t)n);
        }
    } else {
        while(in.len - boff < clen){
            char buf[16384];
            ssize_t n = read(fd,buf,sizeof buf);
            if(n<0){ if(errno==EINTR) continue; break; }
            if(n==0) break;
            sb_putn(&in,buf,(size_t)n);
            if(in.len > MAX_BODY) break;
        }
        size_t avail = (in.len > boff) ? (in.len-boff) : 0;
        sb_putn(&body, in.p+boff, avail<clen?avail:clen);
    }
    if(body.len > MAX_BODY){
        const char *e413 = "{\"jsonrpc\":\"2.0\",\"id\":null,\"error\":{\"code\":-32600,\"message\":\"body too large\"}}";
        err_bump(&M->err_body_too_large);
        respond(fd,413,e413,strlen(e413));
        sb_free(&body); sb_free(&in);
        return;
    }
    /* v1.16.0 (B1): POST 请求带不支持/畸形协议版本头 → 400 + -32022，并回显 body JSON-RPC id */
    if(h_pv_seen && (h_pv_bad || !protover_known(h_pv))){
        err_bump(&M->err_bad_protover);
        char pv_id[128] = "";
        if(body.len) json_raw(body.p, body.p+body.len, "id", pv_id, sizeof pv_id);
        SB eb; sb_init(&eb);
        sb_put(&eb,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(&eb, pv_id[0]?pv_id:"null");
        sb_put(&eb,",\"error\":{\"code\":-32022,\"message\":\"Unsupported protocol version\",\"data\":{\"supported\":[" SUPPORTED_PROTOCOLS_JSON "],\"requested\":");
        sb_json_str(&eb, h_pv_bad ? "(invalid)" : h_pv);
        sb_put(&eb,"}}}");
        respond(fd,400,eb.p,eb.len);
        sb_free(&eb); sb_free(&body); sb_free(&in); return;
    }

    SB out; sb_init(&out);
    int has_resp = 1;
    g_modern = 0; g_k404 = 0; g_http_code = 0;
    /* v1.14.0 (F3): dual-era 判定 —— 仅当带 MCP-Protocol-Version: 2026-07-28 头，或
     * body params._meta["io.modelcontextprotocol/protocolVersion"]=="2026-07-28" 才进现代路径；
     * 其余请求（legacy）逐字段保持旧行为。 */
    {
        const char *bp = body.len ? body.p : "";
        const char *be = bp + body.len;
        int hdr_modern = (h_pv_seen && !h_pv_bad && strcmp(h_pv, PROTOCOL_VERSION_MODERN)==0);
        int body_modern = 0, has_bmeta_pv = 0;
        char bmeta_pv[48] = "";
        if(body.len){
            const char *pv=NULL; size_t pl=0;
            if(json_find(bp, be, "params", &pv, &pl)){
                const char *mv=NULL; size_t ml=0;
                if(json_find(pv, pv+pl, "_meta", &mv, &ml)){
                    if(json_str(mv, mv+ml, "io.modelcontextprotocol/protocolVersion", bmeta_pv, sizeof bmeta_pv)) has_bmeta_pv = 1;
                }
            }
            if(has_bmeta_pv && strcmp(bmeta_pv, PROTOCOL_VERSION_MODERN)==0) body_modern = 1;
        }
        if(hdr_modern || body_modern){
            char idraw[128] = "", mmeth[128] = "";
            json_raw(bp, be, "id", idraw, sizeof idraw);
            json_str(bp, be, "method", mmeth, sizeof mmeth);
            /* v1.16.0 (B1/B2/B3): 2026-07-28 现代请求 params._meta 结构校验（SEP-2575）：
             * 缺失 _meta / _meta.io.modelcontextprotocol/protocolVersion /
             * _meta.io.modelcontextprotocol/clientCapabilities 一律 400 + -32602 Invalid params。
             * 头-体不一致仍归 -32020 Header Mismatch（下方 herr）。
             * 兼容逃生阀：LEMON_STRICT_META=0 可关闭本段校验（默认开启）。 */
            const char *sm = getenv("LEMON_STRICT_META");
            int strict_meta = !(sm && (sm[0]=='0' || sm[0]=='n' || sm[0]=='N'));
            const char *mv_meta = NULL; size_t ml_meta = 0;
            if(strict_meta){
                const char *merr = NULL;
                const char *pv = NULL; size_t pl = 0;
                if(!body.len || !json_find(bp, be, "params", &pv, &pl) || pl<2 || pv[0]!='{') merr = "Invalid params: missing params._meta";
                else if(!json_find(pv, pv+pl, "_meta", &mv_meta, &ml_meta) || ml_meta<2 || mv_meta[0]!='{') merr = "Invalid params: missing params._meta";
                if(!merr){
                    char tmp_pv[48] = "";
                    if(!json_str(mv_meta, mv_meta+ml_meta, "io.modelcontextprotocol/protocolVersion", tmp_pv, sizeof tmp_pv) || !tmp_pv[0])
                        merr = "Invalid params: missing _meta.io.modelcontextprotocol/protocolVersion";
                }
                if(merr){
                    err_bump(&M->err_invalid_meta);
                    SB eb; sb_init(&eb);
                    sb_put(&eb,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(&eb, idraw[0]?idraw:"null");
                    sb_put(&eb,",\"error\":{\"code\":-32602,\"message\":"); sb_json_str(&eb,merr);
                    sb_put(&eb,"}}");
                    respond(fd,400,eb.p,eb.len);
                    sb_free(&eb); sb_free(&body); sb_free(&in);
                    return;
                }
            }
            char herr[320] = "";
            if(!h_pv_seen && !h_pv_bad)          snprintf(herr,sizeof herr,"Header mismatch: missing MCP-Protocol-Version header");
            else if(!has_bmeta_pv)               snprintf(herr,sizeof herr,"Header mismatch: missing _meta.io.modelcontextprotocol/protocolVersion in body");
            else if(strcmp(bmeta_pv, h_pv)!=0)   snprintf(herr,sizeof herr,"Header mismatch: MCP-Protocol-Version header value does not match body _meta value");
            else if(h_mm_bad || !h_mm_seen)      snprintf(herr,sizeof herr,"Header mismatch: missing Mcp-Method header");
            else if(strcmp(h_mm, mmeth)!=0)      snprintf(herr,sizeof herr,"Header mismatch: Mcp-Method header value does not match body method");
            if(!herr[0] && strcmp(mmeth,"tools/call")==0){
                char mname[160] = "";
                const char *pv=NULL; size_t pl=0;
                if(json_find(bp, be, "params", &pv, &pl)) json_str(pv, pv+pl, "name", mname, sizeof mname);
                if(h_mn_bad || !h_mn_seen)            snprintf(herr,sizeof herr,"Header mismatch: missing Mcp-Name header");
                else if(!mcp_name_hdr_match(h_mn, mname)) snprintf(herr,sizeof herr,"Header mismatch: Mcp-Name header value does not match body params.name");
            }
            /* v1.15.0 (R4): 2026-07-28 规定 resources/read 也必须带 Mcp-Name（取自 params.uri；可 base64 哨兵） */
            if(!herr[0] && strcmp(mmeth,"resources/read")==0){
                char muri[256] = "";
                const char *pv=NULL; size_t pl=0;
                if(json_find(bp, be, "params", &pv, &pl)) json_str(pv, pv+pl, "uri", muri, sizeof muri);
                if(h_mn_bad || !h_mn_seen)            snprintf(herr,sizeof herr,"Header mismatch: missing Mcp-Name header");
                else if(!mcp_name_hdr_match(h_mn, muri)) snprintf(herr,sizeof herr,"Header mismatch: Mcp-Name header value does not match body params.uri");
            }
            if(herr[0]){
                err_bump(&M->err_header_mismatch);
                SB eb; sb_init(&eb);
                sb_put(&eb,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(&eb, idraw[0]?idraw:"null");
                sb_put(&eb,",\"error\":{\"code\":-32020,\"message\":"); sb_json_str(&eb,herr);
                sb_put(&eb,"}}");
                respond(fd,400,eb.p,eb.len);
                sb_free(&eb); sb_free(&body); sb_free(&in);
                return;
            }
            /* v1.16.0 (B3): clientCapabilities 必须为对象（在头-体一致性之后校验，保留 -32020 优先级） */
            if(strict_meta && mv_meta){
                const char *cv = NULL; size_t cl = 0;
                if(!json_find(mv_meta, mv_meta+ml_meta, "io.modelcontextprotocol/clientCapabilities", &cv, &cl) || cl<2 || cv[0]!='{'){
                    err_bump(&M->err_invalid_meta);
                    SB eb; sb_init(&eb);
                    sb_put(&eb,"{\"jsonrpc\":\"2.0\",\"id\":"); sb_put(&eb, idraw[0]?idraw:"null");
                    sb_put(&eb,",\"error\":{\"code\":-32602,\"message\":\"Invalid params: missing _meta.io.modelcontextprotocol/clientCapabilities\"}}");
                    respond(fd,400,eb.p,eb.len);
                    sb_free(&eb); sb_free(&body); sb_free(&in);
                    return;
                }
            }
            g_modern = 1;
        }
    }
    if(body.len == 0){
        err_bump(&M->err_empty_body);
        sb_put(&out,"{\"jsonrpc\":\"2.0\",\"id\":null,\"error\":{\"code\":-32700,\"message\":\"parse error: empty body\"}}");
    } else {
        jsonrpc_handle(body.p, body.len, &out, &has_resp);
    }
    /* v1.14.0 (F3): 现代结果必须带 resultType:"complete"。仅当 result 对象尚不以它开头时，
     * 在顶层 "result":{ 之后注入（discover 自己已带则跳过，不会重复键）。 */
    if(g_modern && has_resp && out.len && !g_conf_raw){
        char *rp = strstr(out.p, "\"result\":{");
        if(rp){
            const char *after = rp + 10;   /* strlen("\"result\":{") == 10 */
            if(strncmp(after,"\"resultType\":\"",14)!=0){
                int empty_obj = (*after == '}');
                SB o2; sb_init(&o2);
                sb_putn(&o2, out.p, (size_t)(after - out.p));
                sb_put(&o2, empty_obj ? "\"resultType\":\"complete\"" : "\"resultType\":\"complete\",");
                sb_putn(&o2, after, out.len - (size_t)(after - out.p));
                sb_free(&out); out = o2;
            }
        }
        /* v1.15.0 (R5): 每个现代结果 _meta 里自带 serverInfo（2026-07-28 SHOULD；discover 已自带则跳过） */
        if(strstr(out.p, "\"io.modelcontextprotocol/serverInfo\"")==NULL){
            char *rp2 = strstr(out.p, "\"result\":{");
            if(rp2){
                const char *after2 = rp2 + 10;
                SB o3; sb_init(&o3);
                sb_putn(&o3, out.p, (size_t)(after2 - out.p));
                int okp = 0;
                if(strncmp(after2,"\"resultType\":\"",14)==0){
                    const char *q = strchr(after2+14, '"');
                    if(q){
                        sb_putn(&o3, after2, (size_t)(q - after2 + 1));
                        sb_put(&o3, ",\"_meta\":{\"io.modelcontextprotocol/serverInfo\":{\"name\":");
                        sb_json_str(&o3,CORE_NAME);
                        sb_put(&o3, ",\"version\":"); sb_json_str(&o3,CORE_VER);
                        sb_put(&o3, "}}");
                        after2 = q + 1;
                        if(*after2 == ',') after2++;
                        if(*after2 != '}') sb_put(&o3, ",");   /* 仅当后面还有成员时补逗号 */
                        okp = 1;
                    }
                }
                if(okp){
                    sb_putn(&o3, after2, out.len - (size_t)(after2 - out.p));
                    sb_free(&out); out = o3;
                } else sb_free(&o3);
            }
        }
    }
    if(has_resp && out.len && g_conf_sse) respond_sse(fd, out.p, out.len);
    else if(has_resp && out.len) respond(fd, g_http_code ? g_http_code : (g_k404 ? 404 : 200), out.p, out.len);
    else respond(fd,202,"",0);
    sb_free(&out); sb_free(&body); sb_free(&in);
}

/* ============================================================
 * 主循环：fork-per-connection（崩溃隔离）+ v4/v6 双栈回环监听
 * ============================================================ */
static int listen_v4(int port){
    int fd = socket(AF_INET,SOCK_STREAM,0);
    if(fd<0) return -1;
    int one = 1;
    setsockopt(fd,SOL_SOCKET,SO_REUSEADDR,&one,sizeof one);
    fcntl(fd,F_SETFD,FD_CLOEXEC);
    struct sockaddr_in sa; memset(&sa,0,sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    sa.sin_port = htons((uint16_t)port);
    if(bind(fd,(struct sockaddr*)&sa,sizeof sa)<0){ close(fd); return -1; }
    if(listen(fd,512)<0){ close(fd); return -1; }
    return fd;
}

static int listen_v6(int port){
    int fd = socket(AF_INET6,SOCK_STREAM,0);
    if(fd<0) return -1;
    int one = 1;
    setsockopt(fd,SOL_SOCKET,SO_REUSEADDR,&one,sizeof one);
    setsockopt(fd,IPPROTO_IPV6,IPV6_V6ONLY,&one,sizeof one);
    fcntl(fd,F_SETFD,FD_CLOEXEC);
    struct sockaddr_in6 sa; memset(&sa,0,sizeof sa);
    sa.sin6_family = AF_INET6;
    sa.sin6_addr = in6addr_loopback;
    sa.sin6_port = htons((uint16_t)port);
    if(bind(fd,(struct sockaddr*)&sa,sizeof sa)<0){ close(fd); return -1; }
    if(listen(fd,512)<0){ close(fd); return -1; }
    return fd;
}

int main(int argc, char **argv){
    /* v1.12.0: 常驻执行器模式（由内核按需拉起，独立进程/双 fork/单实例） */
    if(argc > 1 && !strcmp(argv[1],"--execd")) return execd_main();
    /* v1.12.0: 目录可被环境变量覆盖（本地回归测试用；真机不设即走默认路径） */
    { const char *ev = getenv("LEMON_PLUGIN_DIR"); if(ev && *ev) PLUGIN_DIR = ev; }
    { const char *ev = getenv("LEMON_LEGACY_DIR"); if(ev && *ev) LEGACY_DIR = ev; }
    for(int _ai=1;_ai<argc;_ai++){
        if(!strcmp(argv[_ai],"--version")||!strcmp(argv[_ai],"-v")){
            printf("lemoncore v%s native MCP kernel (aarch64)\n",CORE_VER);
            return 0;
        }
        if(!strcmp(argv[_ai],"--help")||!strcmp(argv[_ai],"-h")){
            printf("lemoncore v%s\n用法:\n  lemoncore [PORT] [UP_PORT] [UP_ENABLED]\n  lemoncore --version | --help\n",CORE_VER);
            return 0;
        }
    }
    if(argc>1){ PORT = atoi(argv[1]);
        if(PORT<=0||PORT>65535){ fprintf(stderr,"[lemoncore] 非法端口: %s (合法范围 1-65535)\n",argv[1]); return 1; } }
    if(argc>2){ UP_PORT = atoi(argv[2]);
        if(UP_PORT<0||UP_PORT>65535){ fprintf(stderr,"[lemoncore] 非法上游端口: %s\n",argv[2]); return 1; } }
    if(argc>3) UP_ENABLED = atoi(argv[3]);
    signal(SIGCHLD, on_sigchld);
    signal(SIGPIPE,SIG_IGN);
    M = (Metrics*)mmap(NULL,sizeof(Metrics),PROT_READ|PROT_WRITE,MAP_SHARED|MAP_ANONYMOUS,-1,0);
    if(M==MAP_FAILED){ perror("mmap"); return 1; }
    memset((void*)M,0,sizeof(Metrics));
    M->start_ms = now_ms();
    M->main_pid = getpid();
    /* v1.13.0: 上游检索索引共享内存（fork 后全员可见；只有刷新者写，代际与 up_gen 对齐） */
    UI = (UpIdx*)mmap(NULL,sizeof(UpIdx),PROT_READ|PROT_WRITE,MAP_SHARED|MAP_ANONYMOUS,-1,0);
    if(UI==MAP_FAILED){ UI=NULL; fprintf(stderr,"[lemoncore] upidx mmap failed, search falls back to JSON parse\n"); }
    else memset((void*)UI,0,sizeof(UpIdx));
    l1_init_state();
    sbx_load();
    watch_init_state();
    registry_load();
    toolout_reap(60);
    tl_cache_build();                    /* v1.12.0: tools/list 本地段预构建（fork 后 COW 共享） */
    {   /* v1.12.0: 预热常驻执行器；失败只影响首次调用快慢，不影响正确性。
         * 执行器默认关闭（实测在 Android 上无净收益），关闭时不拉起 daemon。 */
        char js[512];
        int want = exd_enabled();
        if(want && execd_stats(js,sizeof js)) fprintf(stderr,"[lemoncore] execd warm ok: %s\n",js);
        else if(want) fprintf(stderr,"[lemoncore] execd warm skipped (lazy spawn on demand)\n");
        else fprintf(stderr,"[lemoncore] execd off (default; LEMON_EXECD=1 to enable)\n");
        g_exd_spawn_tried = 0;           /* 允许连接子进程在 daemon 退出后重新拉起 */
    }

    int l4 = listen_v4(PORT);
    int l6 = listen_v6(PORT);
    if(l4<0 && l6<0){
        fprintf(stderr,"[lemoncore] bind failed on port %d\n",PORT);
        return 1;
    }
    fprintf(stderr,"[lemoncore] v%s native port=%d v4=%s v6=%s tools=%d upstream=%d:%s\n",
            CORE_VER, PORT, l4>=0?"on":"off", l6>=0?"on":"off",
            TN, UP_PORT, UP_ENABLED?"on":"off");

    if(g_watch_wanted) g_watch_pid = watch_spawn_daemon();

    long kids = 0;
    for(;;){
        pid_t rp; int rst;
        while((rp=waitpid(-1,&rst,WNOHANG)) > 0){
            if(rp == g_watch_pid){ g_watch_pid = -1; g_watch_last_spawn_ms = now_ms(); }
            else kids--;
        }
        if(g_watch_wanted && g_watch_pid < 0 && now_ms()-g_watch_last_spawn_ms > 1000){
            pid_t wp = watch_spawn_daemon();
            if(wp > 0) g_watch_pid = wp;
        }
        FILE *rf = fopen(RELOAD_FLAG,"r");
        if(rf){ fclose(rf); unlink(RELOAD_FLAG); reg_clear(); registry_load(); tl_cache_build(); }

        struct pollfd lp[2];
        int n = 0;
        if(l4>=0){ lp[n].fd=l4; lp[n].events=POLLIN; lp[n].revents=0; n++; }
        if(l6>=0){ lp[n].fd=l6; lp[n].events=POLLIN; lp[n].revents=0; n++; }
        if(n==0) break;
        int pr = poll(lp,(nfds_t)n,1000);
        if(pr<=0) continue;
        int cfd = -1;
        for(int k=0;k<n && cfd<0;k++){
            if(lp[k].revents & POLLIN) cfd = accept(lp[k].fd,NULL,NULL);
        }
        if(cfd<0) continue;
        if(kids >= MAX_CHILDREN){
            err_bump(&M->err_overload_503);
            respond(cfd,503,"",0);   /* 过载保护：快速失败，绝不挂起客户端 */
            close(cfd);
            continue;
        }

        struct timeval tv; tv.tv_sec=30; tv.tv_usec=0;
        setsockopt(cfd,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof tv);
        setsockopt(cfd,SOL_SOCKET,SO_SNDTIMEO,&tv,sizeof tv);
        { int nd=1; setsockopt(cfd,IPPROTO_TCP,TCP_NODELAY,&nd,sizeof nd); }
        fcntl(cfd,F_SETFD,FD_CLOEXEC);

        kids++;
        pid_t pid = fork();
        if(pid==0){
            if(l4>=0) close(l4);
            if(l6>=0) close(l6);
            M->conns++;
            { long cp = M->conns_peak; if(kids > cp) M->conns_peak = kids; }
            handle_conn(cfd);
            close(cfd);
            _exit(0);
        }
        if(pid<0){ kids--; close(cfd); usleep(10000); continue; }
        close(cfd);
    }
    return 0;
}

