#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""LemonCore v1.18.0 本地回归（真二进制 + 真 HTTP 原始套接字，可控制任意请求头）

v1.18.0 = v1.14.0 主线 + 并入线上 v1.9.0 维护线能力（M2 MRTR / M3 tasks / M4 分页 / M5 resources /
M6 legacy Mcp-Name / M7 initialize / M8 discover 并集 / M9 kernel_info / M10 响应头）；
A27 起旧基线改为 v1.14.0 二进制（旧行为相差的仅 M6/M7/M9 三处，按规约归一化）。

覆盖：
  A 基础路由与 legacy 兼容（响应字段与 v1.13.1 基线逐字节对比）
  B F1 Origin 校验（403 / 回环放行 / null 拒绝 / 伪造前缀拒绝 / 重复头 / LEMON_ALLOWED_ORIGINS）
  C F2 MCP-Protocol-Version 头校验（400 + -32022 + data.supported/requested / 重复冲突 / 超长）
  D F3 2026-07-28 dual-era 现代模式（server/discover / resultType / ttlMs+cacheScope /
        Mcp-Method / Mcp-Name / base64 哨兵 / -32020 / 404+-32601 / initialize,ping 现代即未实现）
  E 现代-遗留互不污染（现代请求后 legacy 输出仍与 v1.13.1 逐字节一致）
  F /metrics errors_by_class 三个新计数
  G 并入线上 v1.9.0 线能力：MRTR / tasks 扩展 / resources / 分页 / kernel_info / 并集字段
  H 现代-遗留互不污染（并入后）

用法: python3 test_v1140_regress.py [--new BIN] [--old BIN] [--no-old]
"""
import argparse, base64, hashlib, json, os, re, shutil, socket, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
FX = os.path.join(HERE, "_fix1140")
PLUG = os.path.join(FX, "plugins")
LEGA = os.path.join(FX, "legacy")
MEMD = os.path.join(FX, "mem")
TASKD = os.path.join(FX, "tasks115")

ap = argparse.ArgumentParser()
ap.add_argument("--new", default=os.path.join(FX, "lemoncore_v118"))
ap.add_argument("--old", default=os.path.join(FX, "lemoncore_v115"))
ap.add_argument("--no-old", action="store_true")
ap.add_argument("--tag", default="")
A = ap.parse_args()

P_NEW, P_OLD, P_ENV, P_ASAN, P_STRICT = 8914, 8913, 8915, 8916, 8917
PN = P_NEW
if A.tag == "asan":
    PN = P_ASAN

PASS = [0, 0]
FAILS = []

def report(ok, name, detail=""):
    PASS[0 if ok else 1] += 1
    print(("  PASS  " if ok else "  FAIL  ") + name + (("  | " + str(detail)[:400]) if detail and not ok else ""))
    if not ok:
        FAILS.append(name)

# ---------------- fixtures ----------------
def make_fixtures():
    os.makedirs(PLUG, exist_ok=True)
    os.makedirs(LEGA, exist_ok=True)
    os.makedirs(MEMD, exist_ok=True)
    tools = {
        "t_echo": {"name": "t_echo", "cat": "test", "desc": "echo hello", "cmd": "echo hello"},
        "t_fail": {"name": "t_fail", "cat": "test", "desc": "fail 7", "cmd": "echo bad; exit 7"},
        "t_big":  {"name": "t_big",  "cat": "test", "desc": "big output", "cmd": "head -c 6000 /dev/zero | tr '\\0' 'x'"},
        "t_cat":  {"name": "t_cat",  "cat": "test", "desc": "cat arg", "cmd": "echo got:$S"},
        "t_req":  {"name": "t_req",  "cat": "test", "desc": "needs who arg", "params": "who:string:who to greet", "required": "who", "cmd": "echo hi:$who"},
        "t_slow": {"name": "t_slow", "cat": "test", "desc": "slow task", "cmd": "sleep 4; echo slowdone"},
    }
    for k, v in tools.items():
        with open(os.path.join(PLUG, k + ".json"), "w", encoding="utf-8") as f:
            json.dump(v, f, ensure_ascii=False)

# ---------------- raw HTTP ----------------
def raw(port, req: bytes, wait=20.0):
    s = socket.create_connection(("127.0.0.1", port), timeout=6)
    s.sendall(req)
    s.settimeout(wait)
    out = b""
    try:
        while True:
            b = s.recv(65536)
            if not b:
                break
            out += b
    except socket.timeout:
        pass
    finally:
        s.close()
    head, _, body = out.partition(b"\r\n\r\n")
    htxt = head.decode("latin1")
    m = re.match(r"HTTP/1\.[01] (\d{3})", htxt)
    code = int(m.group(1)) if m else 0
    return code, body.decode("utf-8", "replace"), htxt

def post(port, body, headers=None, path="/", wait=20.0):
    if not isinstance(body, (bytes, bytearray)):
        if not isinstance(body, str):
            body = json.dumps(body, ensure_ascii=False)
        body = body.encode("utf-8")
    hs = {"Content-Type": "application/json", "Content-Length": str(len(body))}
    if headers:
        hs.update(headers)
    htxt = "".join("%s: %s\r\n" % (k, v) for k, v in hs.items())
    req = ("POST %s HTTP/1.1\r\nHost: 127.0.0.1\r\n%sConnection: close\r\n\r\n" % (path, htxt)).encode("utf-8") + body
    return raw(port, req, wait)

def get(port, path, headers=None):
    hs = {"Host": "127.0.0.1"}
    if headers:
        hs.update(headers)
    htxt = "".join("%s: %s\r\n" % (k, v) for k, v in hs.items())
    req = ("GET %s HTTP/1.1\r\n%sConnection: close\r\n\r\n" % (path, htxt)).encode("utf-8")
    return raw(port, req)

def jd(body):
    try:
        return json.loads(body)
    except Exception:
        return None

META = {
    "io.modelcontextprotocol/protocolVersion": "2026-07-28",
    "io.modelcontextprotocol/clientInfo": {"name": "regress", "version": "1.0"},
    "io.modelcontextprotocol/clientCapabilities": {},
}

def mpost(port, method, params=None, mid=1, mname=None, hdr_over=None, drop_hdr=(), raw_body=None, path="/"):
    """现代请求：MCP-Protocol-Version + Mcp-Method (+ Mcp-Name) + params._meta"""
    p = dict(params or {})
    p["_meta"] = META
    body = {"jsonrpc": "2.0", "id": mid, "method": method, "params": p}
    hs = {"MCP-Protocol-Version": "2026-07-28", "Mcp-Method": method}
    if mname is not None:
        hs["Mcp-Name"] = mname
    if method == "tools/call" and mname is None:
        hs["Mcp-Name"] = p.get("name", "")
    if hdr_over:
        for k, v in hdr_over.items():
            if v is None:
                hs.pop(k, None)
            else:
                hs[k] = v
    code, b, h = post(port, raw_body if raw_body is not None else body, hs, path=path)
    return code, b, h

# ---------------- servers ----------------
procs = []
def start(binpath, port, extra_env=None):
    env = dict(os.environ)
    env.update({"LEMON_PLUGIN_DIR": PLUG, "LEMON_LEGACY_DIR": LEGA, "LEMON_MEM_DIR": MEMD,
                "LEMON_TASKS_DIR": TASKD, "LEMON_BLTIN": "0", "LEMON_EXECD": "0",
                "LEMON_WATCH_AUDIT": os.path.join(FX, "watch_audit_regress.jsonl")})
    env.pop("LEMON_ALLOWED_ORIGINS", None)
    if extra_env:
        env.update(extra_env)
    if A.tag == "asan":
        env["ASAN_OPTIONS"] = "detect_leaks=0:halt_on_error=0:abort_on_error=0"
        env["UBSAN_OPTIONS"] = "print_stacktrace=1:halt_on_error=0"
        logf = open(os.path.join(FX, "asan_server_%d.log" % port), "wb")
        p = subprocess.Popen([binpath, str(port), "8790", "0"], env=env, stdout=subprocess.DEVNULL, stderr=logf)
    else:
        p = subprocess.Popen([binpath, str(port), "8790", "0"], env=env,
                             stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    procs.append(p)
    for _ in range(80):
        try:
            c, _, _ = get(port, "/healthz")
            if c == 200:
                return p
        except Exception:
            pass
        time.sleep(0.1)
    raise RuntimeError("server did not start: %s on %d" % (binpath, port))

# ---------------- tests ----------------
def main():
    make_fixtures()
    shutil.rmtree(TASKD, ignore_errors=True)
    os.makedirs(TASKD, exist_ok=True)
    start(A.new, PN)
    start(A.new, P_ENV, {"LEMON_ALLOWED_ORIGINS": "https://app.example.com, http://foo.test:8080"})
    start(A.new, P_STRICT, {"LEMON_STRICT_META": "0"})
    has_old = False
    if not A.no_old and os.path.exists(A.old) and PN != P_ASAN:
        start(A.old, P_OLD); has_old = True

    # ===== A 基础 + legacy =====
    print("== A. 基础路由 / legacy 兼容")
    c, b, _ = get(PN, "/version")
    d = jd(b) or {}
    report(c == 200 and d.get("version") == "1.28.0", "A1 /version version=1.28.0", b)
    report(d.get("protocol") == "2025-06-18", "A2 /version protocol 仍 2025-06-18", b)
    sp = d.get("supportedProtocols") or []
    report(sp == ["2026-07-28", "2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05"], "A3 supportedProtocols 顺序正确", sp)
    report(d.get("modernProtocol") == "2026-07-28", "A4 modernProtocol=2026-07-28", b)

    c, b, _ = get(PN, "/healthz"); d = jd(b) or {}
    report(c == 200 and d.get("status") == "ok" and d.get("version") == "1.28.0" and d.get("protocol") == "2025-06-18", "A5 /healthz", b)
    c, b, _ = get(PN, "/readyz"); d = jd(b) or {}
    report(c == 200 and d.get("ready") is True, "A6 /readyz", b)
    c, b, _ = get(PN, "/metrics"); d = jd(b) or {}
    ec = d.get("errors_by_class") or {}
    report(c == 200 and all(k in ec for k in ("bad_origin", "bad_protocol_version", "header_mismatch", "invalid_meta")), "A7 /metrics errors_by_class 新字段在位(含 v1.16 invalid_meta)", list(ec))
    req = b"OPTIONS / HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n"
    c, b, h = raw(PN, req)
    report(c == 204, "A8 OPTIONS 204", c)
    report("MCP-Protocol-Version" in h and "Mcp-Method" in h and "Mcp-Name" in h and "Authorization" in h, "A9 CORS Allow-Headers 已扩展", h)

    # initialize
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {"protocolVersion": "2025-06-18"}})
    d = jd(b) or {}; r = d.get("result") or {}
    report(c == 200 and r.get("protocolVersion") == "2025-06-18" and d.get("result", {}).get("protocolMatched") is True, "A10 initialize 2025-06-18 照旧", b)
    report("resultType" not in r, "A11 legacy initialize 无 resultType", r.keys())
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {"protocolVersion": "2025-11-25"}})
    d = jd(b) or {}; r = d.get("result") or {}
    report(r.get("protocolVersion") == "2025-11-25" and r.get("protocolMatched") is True and r.get("clientProtocol") == "2025-11-25", "A12 initialize 2025-11-25 回显匹配", b)
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {"protocolVersion": "2099-01-01"}})
    r = (jd(b) or {}).get("result") or {}
    report(r.get("protocolVersion") == "2025-06-18" and r.get("protocolMatched") is False, "A13 initialize 未知版本回落 2025-06-18", b)
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {"protocolVersion": "2024-11-05"}})
    r = (jd(b) or {}).get("result") or {}
    report(r.get("protocolVersion") == "2024-11-05" and r.get("protocolMatched") is True, "A14 initialize 2024-11-05 照旧", b)

    c, b, _ = post(PN, {"jsonrpc": "2.0", "method": "notifications/initialized"})
    report(c == 202 and b == "", "A15 notifications/initialized → 202 空体", (c, b))

    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 7, "method": "ping"})
    report(c == 200 and b == '{"jsonrpc":"2.0","id":7,"result":{}}', "A16 legacy ping 原样", b)

    c, b1, _ = post(PN, {"jsonrpc": "2.0", "id": 2, "method": "tools/list", "params": {}})
    d = jd(b1) or {}; r = d.get("result") or {}
    report(c == 200 and r.get("local") == 12 and len(r.get("tools", [])) == 12 and "local" in r and "remote_added" in r and "total" in r and "upstream_enabled" in r, "A17 legacy tools/list 字段原样(12=6插件+6内建)", b1[:300])
    report("resultType" not in r and "ttlMs" not in r and "cacheScope" not in r, "A18 legacy tools/list 无 resultType/ttlMs", r.keys())
    report([t.get("name") for t in r.get("tools", [])] == ["t_big", "t_cat", "t_echo", "t_fail", "t_req", "t_slow", "pilot_perceive", "pilot_tap", "pilot_run", "pilot_skills", "pilot_audit", "kernel_info"], "A19 tools/list 确定性顺序(插件文件名字典序→内建)", [t.get("name") for t in r.get("tools", [])])
    c, b2, _ = post(PN, {"jsonrpc": "2.0", "id": 2, "method": "tools/list", "params": {}})
    report(b1 == b2, "A20 tools/list 幂等（两次逐字节相同）")

    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 3, "method": "tools/call", "params": {"name": "t_echo", "arguments": {}}})
    d = jd(b) or {}; r = d.get("result") or {}
    report(c == 200 and r.get("content", [{}])[0].get("text") == "[exit=0]\nhello\n" and r.get("isError") is False, "A21 legacy tools/call t_echo", b)
    report("resultType" not in r, "A22 legacy tools/call 无 resultType", r.keys())
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 3, "method": "tools/call", "params": {"name": "t_fail", "arguments": {}}})
    r = (jd(b) or {}).get("result") or {}
    report("[exit=7]" in r.get("content", [{}])[0].get("text", "") and r.get("isError") is False, "A23 legacy tools/call t_fail", b)
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 4, "method": "nope/nope", "params": {}})
    d = jd(b) or {}
    report(c == 200 and (d.get("error") or {}).get("code") == -32601, "A24 legacy 未知方法 → 200 + -32601", b)
    c, b, _ = post(PN, {"jsonrpc": "2.0", "method": "nope/nope"})
    report(c == 202 and b == "", "A25 legacy 未知通知 → 202 空体", (c, b))

    for hv in ("2025-03-26", "2025-06-18", "2025-11-25", "2024-11-05"):
        c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 9, "method": "ping"}, {"MCP-Protocol-Version": hv})
        report(c == 200 and '"result":{}' in b, "A26 legacy 版本头 %s 放行" % hv, (c, b))

    # 与 v1.13.1 基线逐字节对比（legacy）
    if has_old:
        def norm_counts(s):
            # v1.18.0 比 v1.14.0 多 1 个内建 kernel_info（M9）：11→12 的计数归一化
            s = re.sub(r'"local":\d+,"remote_added":0,"total":\d+', '"local":N,"remote_added":0,"total":N', s)
            s = re.sub(r'"tools":\d+,"local_tools":\d+', '"tools":N,"local_tools":N', s)
            s = re.sub(r'"tools":\d+,"upstream"', '"tools":N,"upstream"', s)
            s = re.sub(r'"local_tools":\d+,"upstream_tools":\d+', '"local_tools":N,"upstream_tools":N', s)
            s = re.sub(r'本地 \d+ 个工具', '本地 N 个工具', s)
            return s
        def both(name, obj, hdrs=None, norm=None):
            c1, b1, _ = post(P_OLD, obj, hdrs)
            c2, b2, _ = post(PN, obj, hdrs)
            if norm:
                b1n, b2n = norm(b1), norm(b2)
            else:
                b1n, b2n = b1, b2
            b1n, b2n = norm_counts(b1n), norm_counts(b2n)
            # 新端比 v1.14.0 多的内建 kernel_info 条目归一化去掉（旧端无此条目，no-op）
            b2n = re.sub(r',\{"name":"kernel_info",.*?\}\],"local":', '],"local":', b2n)
            report(c1 == c2 and b1n == b2n, "A27 逐字节同 v1.14.0: " + name, "old=%s new=%s" % (b1n[:160], b2n[:160]))
        # v1.18.0: 旧基线 = v1.14.0；legacy tools/list 唯一差异 = 新增内建 kernel_info（M9），归一化去掉后要求逐字节一致
        def norm_tl(s):
            s = re.sub(r',"required":"[^"]*"', '', s)   # M12: v1.15 并入线上顶层 required 字符串（纯增量），对 v1.14.0 比对时剥掉
            return re.sub(r',\{"name":"kernel_info",.*?\}\],"local":', '],"local":', s)
        both("tools/list (除 kernel_info 外逐字节同 v1.14.0)", {"jsonrpc": "2.0", "id": 2, "method": "tools/list", "params": {}}, norm=norm_tl)
        both("tools/list all (除 kernel_info 外逐字节同 v1.14.0)", {"jsonrpc": "2.0", "id": 2, "method": "tools/list", "params": {"all": True}}, norm=norm_tl)
        # 分页请求是新能力（v1.14.0 不认识 cursor/limit），不进逐字节对比
        both("tools/call t_echo", {"jsonrpc": "2.0", "id": 3, "method": "tools/call", "params": {"name": "t_echo", "arguments": {}}})
        both("tools/call t_fail", {"jsonrpc": "2.0", "id": 3, "method": "tools/call", "params": {"name": "t_fail", "arguments": {}}})
        both("tools/call missing", {"jsonrpc": "2.0", "id": 3, "method": "tools/call", "params": {"name": "no_such", "arguments": {}}})
        both("unknown method", {"jsonrpc": "2.0", "id": 4, "method": "nope/nope"})
        both("ping", {"jsonrpc": "2.0", "id": 7, "method": "ping"})
        both("kernel/tool_info", {"jsonrpc": "2.0", "id": 5, "method": "kernel/tool_info", "params": {"name": "t_echo"}},
             norm=lambda s: re.sub(r'"(calls|errors|timeouts|avg_ms|max_ms|last_ago_s|last_ms_at|recent_p50_ms|recent_p95_ms|recent_max_ms|recent_n|recent_ms)":-?\d+', r'"\1":X', s))
        # v1.18.0: initialize 唯一差异 = capabilities 增补 resources + tasks 扩展（M7），归一化后逐字节一致
        def norm_init(s):
            s = re.sub(r'"version":"1\.(?:1[345678]|19|20|21)\.[01]"', '"version":"V"', re.sub(r'"sessionId":"[0-9a-f]+"', '"sessionId":"X"', s))
            return s.replace('"capabilities":{"tools":{},"resources":{},"extensions":{"io.modelcontextprotocol/tasks":{}}}', '"capabilities":{"tools":{}}')
        both("initialize 2025-06-18 (除 capabilities 增补外逐字节同 v1.14.0)", {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {"protocolVersion": "2025-06-18"}}, norm=norm_init)
        both("tools/call t_big slim", {"jsonrpc": "2.0", "id": 3, "method": "tools/call", "params": {"name": "t_big", "arguments": {}}},
             norm=lambda s: re.sub(r'-p\d+-', '-pX-', s))
        both("tools/list 带 2025-06-18 头", {"jsonrpc": "2.0", "id": 2, "method": "tools/list", "params": {}}, {"MCP-Protocol-Version": "2025-06-18"}, norm=norm_tl)
        # GET 路由对比（去掉 uptime_s / pid / rss_kb 等时变字段）
        def norm_get(s):
            s = re.sub(r'"(uptime_s|uptime_ms|pid|rss_kb|age_ms|gen|refresh_ok|refresh_fail|refresh_ms)":-?\d+', r'"\1":X', s)
            return norm_counts(s)
        for pth in ("/healthz", "/readyz"):
            c1, b1, _ = get(P_OLD, pth); c2, b2, _ = get(PN, pth)
            n1 = re.sub(r'"version":"1\.(?:1[345678]|19|20|21)\.[01]"', '"version":"V"', norm_get(b1))
            n2 = re.sub(r'"version":"1\.(?:1[345678]|19|20|21)\.[01]"', '"version":"V"', norm_get(b2))
            report(c1 == c2 and n1 == n2, "A27 逐字节同 v1.14.0 GET " + pth, "old=%s new=%s" % (n1[:200], n2[:200]))
        # /metrics：旧键必须仍在且集合是超集（v1.16 新增 invalid_meta；旧端 v1.15 没有）
        c1, b1, _ = get(P_OLD, "/metrics"); c2, b2, _ = get(PN, "/metrics")
        d1 = jd(b1) or {}; d2 = jd(b2) or {}
        ec1 = set((d1.get("errors_by_class") or {}).keys()); ec2 = set((d2.get("errors_by_class") or {}).keys())
        report(c1 == c2 == 200 and set(d1.keys()) <= set(d2.keys()) and ec1 <= ec2 and (ec2 - ec1) <= {"invalid_meta"},
               "A27 /metrics 键集合与 v1.15.0 一致（仅允许新增 invalid_meta）", (sorted(ec2 - ec1), sorted(set(d2.keys()) - set(d1.keys()))))

    # ===== B F1 Origin =====
    print("== B. F1 Origin 校验")
    def metric(name):
        c, b, _ = get(PN, "/metrics"); d = jd(b) or {}
        return ((d.get("errors_by_class") or {}).get(name, -1))
    o0 = metric("bad_origin")
    for org in ("http://evil.example", "https://evil.example", "null", "http://localhost.evil.com",
                "http://127.0.0.1.evil.com", "http://127.0.0.2", "file://", "chrome-extension://abc"):
        c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 1, "method": "ping"}, {"Origin": org})
        report(c == 403 and '"forbidden' in b, "B1 Origin 拒绝 %s → 403" % org, (c, b[:120]))
    c, b, _ = get(PN, "/healthz", {"Origin": "http://evil.example"})
    report(c == 403, "B2 GET /healthz 带恶意 Origin → 403", c)
    c, b, _ = raw(PN, b"OPTIONS / HTTP/1.1\r\nHost: x\r\nOrigin: http://evil.example\r\nConnection: close\r\n\r\n")
    report(c == 403, "B3 OPTIONS 带恶意 Origin → 403", c)
    for org in ("http://localhost", "http://localhost:3000", "http://127.0.0.1:8788", "https://127.0.0.1", "http://[::1]:9000", "HTTP://LOCALHOST:1"):
        c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 1, "method": "ping"}, {"Origin": org})
        report(c == 200 and '"result":{}' in b, "B4 回环 Origin 放行 %s" % org, (c, b[:120]))
    c, b, _ = raw(PN, b"OPTIONS / HTTP/1.1\r\nHost: x\r\nOrigin: http://127.0.0.1:3000\r\nConnection: close\r\n\r\n")
    report(c == 204, "B5 回环 Origin 预检 OPTIONS → 204", c)
    # 重复且不一致的 Origin
    req = ("POST / HTTP/1.1\r\nHost: x\r\nOrigin: http://localhost\r\nOrigin: http://evil.example\r\n"
           "Content-Type: application/json\r\nContent-Length: 40\r\nConnection: close\r\n\r\n").encode() + b'{"jsonrpc":"2.0","id":1,"method":"ping"}\n  '
    c, b, _ = raw(PN, req)
    report(c == 403, "B6 重复且不一致 Origin → 403", (c, b[:100]))
    # 超长 Origin
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 1, "method": "ping"}, {"Origin": "http://localhost/" + "a" * 400})
    report(c == 403, "B7 超长(>255) Origin → 403", c)
    o1 = metric("bad_origin")
    report(o1 - o0 == 12, "B8 bad_origin 计数 +12（实际 +%d）" % (o1 - o0), (o0, o1))
    # 环境变量逃生阀（第二实例）
    c, b, _ = post(P_ENV, {"jsonrpc": "2.0", "id": 1, "method": "ping"}, {"Origin": "https://app.example.com"})
    report(c == 200, "B9 LEMON_ALLOWED_ORIGINS 第一条放行", (c, b[:100]))
    c, b, _ = post(P_ENV, {"jsonrpc": "2.0", "id": 1, "method": "ping"}, {"Origin": "http://foo.test:8080"})
    report(c == 200, "B10 LEMON_ALLOWED_ORIGINS 第二条(带空格 Trim)放行", (c, b[:100]))
    c, b, _ = post(P_ENV, {"jsonrpc": "2.0", "id": 1, "method": "ping"}, {"Origin": "https://other.example.com"})
    report(c == 403, "B11 不在白名单的 Origin 仍 403", (c, b[:100]))
    c, b, _ = post(P_ENV, {"jsonrpc": "2.0", "id": 1, "method": "ping"}, {"Origin": "https://app.example.com.evil.com"})
    report(c == 403, "B12 前缀相同但不同源 → 403", (c, b[:100]))

    # ===== C F2 版本头 =====
    print("== C. F2 MCP-Protocol-Version 头校验")
    v0 = metric("bad_protocol_version")
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 1, "method": "ping"}, {"MCP-Protocol-Version": "1900-01-01"})
    d = jd(b) or {}; e = d.get("error") or {}; dd = e.get("data") or {}
    report(c == 400 and e.get("code") == -32022 and dd.get("requested") == "1900-01-01"
           and dd.get("supported") == ["2026-07-28", "2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05"],
           "C1 不支持版本 → 400 + -32022 + data.supported/requested", b)
    report(d.get("id") == 1, "C1b POST -32022 回包保留请求 id（v1.16 修复）", b[:160])
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 1, "method": "ping"}, {"MCP-Protocol-Version": "../x"})
    report(c == 400 and ((jd(b) or {}).get("error") or {}).get("code") == -32022, "C2 畸形版本头 → 400 -32022", b)
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 1, "method": "ping"}, {"MCP-Protocol-Version": "2025-06-18" + "x" * 40})
    report(c == 400 and ((jd(b) or {}).get("error") or {}).get("code") == -32022, "C3 超长版本头值 → 400 -32022", (c, b))
    c, b, _ = get(PN, "/healthz", {"MCP-Protocol-Version": "1999-01-01"})
    report(c == 400 and "-32022" in b, "C4 GET 带不支持版本头 → 400 -32022", (c, b[:80]))
    nv = metric("bad_protocol_version")
    report(nv - v0 == 4, "C5 bad_protocol_version 计数 +4（实际 +%d）" % (nv - v0), (v0, nv))
    # 重复且冲突
    body = b'{"jsonrpc":"2.0","id":1,"method":"ping"}'
    req = ("POST / HTTP/1.1\r\nHost: x\r\nMCP-Protocol-Version: 2025-06-18\r\nMCP-Protocol-Version: 2025-11-25\r\n"
           "Content-Type: application/json\r\nContent-Length: %d\r\nConnection: close\r\n\r\n" % len(body)).encode() + body
    c, b, _ = raw(PN, req)
    report(c == 400 and "-32022" in b, "C6 重复冲突版本头 → 400 -32022", (c, b[:120]))
    # 重复但一致 → 放行
    req = ("POST / HTTP/1.1\r\nHost: x\r\nMCP-Protocol-Version: 2025-06-18\r\nMCP-Protocol-Version: 2025-06-18\r\n"
           "Content-Type: application/json\r\nContent-Length: %d\r\nConnection: close\r\n\r\n" % len(body)).encode() + body
    c, b, _ = raw(PN, req)
    report(c == 200 and '"result":{}' in b, "C7 重复一致版本头 → 200", (c, b[:120]))

    # ===== D F3 现代模式 =====
    print("== D. F3 2026-07-28 dual-era 现代模式")
    hm0 = metric("header_mismatch")
    im0 = metric("invalid_meta")

    # D1 server/discover
    c, b, _ = mpost(PN, "server/discover", {}, mid="disc-1")
    d = jd(b) or {}; r = d.get("result") or {}
    report(c == 200 and d.get("id") == "disc-1", "D1 discover 200 + id 回显", (c, b[:200]))
    report(r.get("resultType") == "complete" and b.count('"resultType"') == 1, "D2 discover resultType=complete 且不重复", b[:200])
    report(r.get("supportedVersions") == ["2026-07-28", "2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05"], "D3 discover supportedVersions", r.get("supportedVersions"))
    report("tools" in (r.get("capabilities") or {}), "D4 discover capabilities.tools", r.get("capabilities"))
    si = ((r.get("_meta") or {}).get("io.modelcontextprotocol/serverInfo") or {})
    report(si.get("name") == "小柠檬内核" and si.get("version") == "1.28.0", "D5 discover _meta.serverInfo", si)
    report(r.get("ttlMs") == 60000 and r.get("cacheScope") == "public" and isinstance(r.get("instructions"), str) and r.get("instructions"), "D6 discover ttlMs/cacheScope/instructions", (r.get("ttlMs"), r.get("cacheScope")))
    report(list(r.keys())[0] == "resultType", "D7 result 首键为 resultType", list(r.keys())[:3])

    # D2 modern tools/list
    c, bm, _ = mpost(PN, "tools/list", {}, mid=2)
    d = jd(bm) or {}; r = d.get("result") or {}
    report(c == 200 and r.get("resultType") == "complete" and bm.count('"resultType"') == 1, "D8 modern tools/list resultType=complete", bm[:200])
    report(r.get("ttlMs") == 60000 and r.get("cacheScope") == "public", "D9 modern tools/list ttlMs/cacheScope", (r.get("ttlMs"), r.get("cacheScope")))
    c, bl, _ = post(PN, {"jsonrpc": "2.0", "id": 2, "method": "tools/list", "params": {}})
    rl = (jd(bl) or {}).get("result") or {}
    report(r.get("tools") == rl.get("tools") and r.get("local") == rl.get("local") == 12 and r.get("total") == rl.get("total") == 12, "D10 modern/legacy tools 数组与计数一致", (r.get("local"), rl.get("local"), len(r.get("tools", [])), len(rl.get("tools", []))))
    report(list(r.keys())[0] == "resultType", "D11 modern tools/list result 首键 resultType", list(r.keys())[:3])
    c, bm2, _ = mpost(PN, "tools/list", {"all": True}, mid=3)
    r2 = (jd(bm2) or {}).get("result") or {}
    report(c == 200 and r2.get("resultType") == "complete" and len(r2.get("tools", [])) == 12, "D12 modern tools/list params.all=true", bm2[:160])

    # D3 modern tools/call
    c, bm, _ = mpost(PN, "tools/call", {"name": "t_echo", "arguments": {}}, mid=4, mname="t_echo")
    d = jd(bm) or {}; r = d.get("result") or {}
    report(c == 200 and r.get("resultType") == "complete" and r.get("content", [{}])[0].get("text") == "[exit=0]\nhello\n" and r.get("isError") is False, "D13 modern tools/call t_echo", bm[:240])
    report(bm.count('"resultType"') == 1 and list(r.keys())[0] == "resultType", "D14 modern tools/call resultType 仅一处且在首", r.keys())
    c, bm, _ = mpost(PN, "tools/call", {"name": "no_such", "arguments": {}}, mid=5, mname="no_such")
    r = (jd(bm) or {}).get("result") or {}
    lm = (jd(bl) or {})
    report(c == 200 and r.get("resultType") == "complete" and ("isError" in r), "D15 modern tools/call 未知工具仍为 result(type=complete)", bm[:240])
    # 大输出 slim 路径
    c, bm, _ = mpost(PN, "tools/call", {"name": "t_big", "arguments": {}}, mid=6, mname="t_big")
    r = (jd(bm) or {}).get("result") or {}
    t = r.get("content", [{}])[0].get("text", "")
    report(c == 200 and r.get("resultType") == "complete" and ("[slim]" in t or len(t) >= 6000), "D16 modern tools/call 大输出 slim 路径 + resultType", (bm[:200], len(t)))

    # D4 现代模式 kernel/* 结果也带 resultType
    c, b, _ = mpost(PN, "kernel/tool_info", {"name": "t_echo"}, mid=7)
    r = (jd(b) or {}).get("result") or {}
    report(c == 200 and r.get("resultType") == "complete" and r.get("local") is True and b.count('"resultType"') == 1, "D17 modern kernel/tool_info resultType", b[:200])
    c, b, _ = mpost(PN, "kernel/batch", {"calls": [{"tool": "t_echo", "arguments": {}}, {"tool": "t_fail", "arguments": {}}]}, mid=8)
    r = (jd(b) or {}).get("result") or {}
    report(c == 200 and r.get("resultType") == "complete" and r.get("count") == 2 and r.get("ok") == 2, "D18 modern kernel/batch resultType + 结果完整", b[:260])
    report(b.count('"resultType"') == 1, "D19 kernel/batch 不向内层结果注入 resultType", b.count('"resultType"'))

    # D5 现代模式未实现方法 → 404 + -32601
    for mth, expect in (("ping", "ping"), ("initialize", "initialize"), ("tools/frobnicate", "tools/frobnicate")):
        c, b, _ = mpost(PN, mth, {"protocolVersion": "2026-07-28"} if mth == "initialize" else {}, mid=10)
        d = jd(b) or {}; e = d.get("error") or {}
        report(c == 404 and e.get("code") == -32601 and ("method not found" in (e.get("message") or "")), "D20 modern %s → 404 + -32601" % mth, (c, b[:160]))

    # D6 头-体一致性 400 + -32020
    c, b, _ = mpost(PN, "tools/list", {}, mid=11, hdr_over={"MCP-Protocol-Version": None})
    report(c == 400 and ((jd(b) or {}).get("error") or {}).get("code") == -32020, "D21 现代 _meta 但缺 MCP-Protocol-Version 头 → 400 -32020", (c, b[:200]))
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 11, "method": "tools/list", "params": {}},
                   {"MCP-Protocol-Version": "2026-07-28", "Mcp-Method": "tools/list"})
    report(c == 400 and ((jd(b) or {}).get("error") or {}).get("code") == -32602, "D22 现代头但 body 无 _meta → 400 -32602(B1/B2)", (c, b[:200]))
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 11, "method": "tools/list", "params": {"_meta": {"io.modelcontextprotocol/protocolVersion": "2025-06-18"}}},
                   {"MCP-Protocol-Version": "2026-07-28", "Mcp-Method": "tools/list"})
    report(c == 400 and ((jd(b) or {}).get("error") or {}).get("code") == -32020, "D23 头 2026-07-28 但 _meta 2025-06-18 → 400 -32020", (c, b[:200]))
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 11, "method": "tools/list", "params": {"_meta": META}},
                   {"MCP-Protocol-Version": "2025-06-18", "Mcp-Method": "tools/list"})
    report(c == 400 and ((jd(b) or {}).get("error") or {}).get("code") == -32020, "D24 头 2025-06-18 但 _meta 2026-07-28 → 400 -32020", (c, b[:200]))
    c, b, _ = mpost(PN, "tools/list", {}, mid=11, hdr_over={"Mcp-Method": None})
    report(c == 400 and ((jd(b) or {}).get("error") or {}).get("code") == -32020, "D25 现代缺 Mcp-Method → 400 -32020", (c, b[:200]))
    c, b, _ = mpost(PN, "tools/list", {}, mid=11, hdr_over={"Mcp-Method": "tools/call"})
    report(c == 400 and ((jd(b) or {}).get("error") or {}).get("code") == -32020, "D26 Mcp-Method 与 body 不一致 → 400 -32020", (c, b[:200]))
    c, b, _ = mpost(PN, "tools/call", {"name": "t_echo", "arguments": {}}, mid=11, mname="t_echo", hdr_over={"Mcp-Name": None})
    report(c == 400 and ((jd(b) or {}).get("error") or {}).get("code") == -32020, "D27 tools/call 缺 Mcp-Name → 400 -32020", (c, b[:200]))
    c, b, _ = mpost(PN, "tools/call", {"name": "t_echo", "arguments": {}}, mid=11, mname="t_other")
    report(c == 400 and ((jd(b) or {}).get("error") or {}).get("code") == -32020, "D28 Mcp-Name 与 params.name 不一致 → 400 -32020", (c, b[:200]))
    # 错误响应 id 回显
    d = jd(b) or {}
    report(d.get("id") == 11, "D29 -32020 错误体回显请求 id", d.get("id"))
    # base64 哨兵
    b64ok = "=?base64?" + base64.b64encode(b"t_echo").decode() + "?="
    c, b, _ = mpost(PN, "tools/call", {"name": "t_echo", "arguments": {}}, mid=12, mname=b64ok)
    r = (jd(b) or {}).get("result") or {}
    report(c == 200 and r.get("resultType") == "complete" and r.get("content", [{}])[0].get("text") == "[exit=0]\nhello\n", "D30 Mcp-Name base64 哨兵解码后匹配", (c, b[:200]))
    b64bad = "=?base64?" + base64.b64encode(b"t_fail").decode() + "?="
    c, b, _ = mpost(PN, "tools/call", {"name": "t_echo", "arguments": {}}, mid=12, mname=b64bad)
    report(c == 400 and ((jd(b) or {}).get("error") or {}).get("code") == -32020, "D31 Mcp-Name base64 解出不一致 → 400 -32020", (c, b[:160]))
    c, b, _ = mpost(PN, "tools/call", {"name": "t_echo", "arguments": {}}, mid=12, mname="=?base64?!!!notb64?=")
    report(c == 400 and ((jd(b) or {}).get("error") or {}).get("code") == -32020, "D32 Mcp-Name 非法 base64 → 400 -32020", (c, b[:160]))
    # Mcp-Name 对非 tools/call 方法不强制
    c, b, _ = mpost(PN, "tools/list", {}, mid=13, hdr_over={"Mcp-Name": "whatever"})
    report(c == 200, "D33 非 tools/call 方法 Mcp-Name 不强制", (c, b[:120]))
    # B1/B2/B3：_meta 结构校验 -32602（conformance SEP-2575）
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 110, "method": "tools/list"},
                   {"MCP-Protocol-Version": "2026-07-28", "Mcp-Method": "tools/list"})
    d = jd(b) or {}; e = d.get("error") or {}
    report(c == 400 and e.get("code") == -32602 and "missing params._meta" in (e.get("message") or "") and d.get("id") == 110,
           "D34a0 现代请求无 params._meta → 400 -32602 + id 回显", (c, b[:200]))
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 111, "method": "tools/list",
                        "params": {"_meta": {"io.modelcontextprotocol/clientCapabilities": {}}}},
                   {"MCP-Protocol-Version": "2026-07-28", "Mcp-Method": "tools/list"})
    d = jd(b) or {}; e = d.get("error") or {}
    report(c == 400 and e.get("code") == -32602 and "protocolVersion" in (e.get("message") or "") and d.get("id") == 111,
           "D34a _meta 缺 protocolVersion → 400 -32602 + id 回显", (c, b[:200]))
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 112, "method": "tools/list",
                        "params": {"_meta": {"io.modelcontextprotocol/protocolVersion": "2026-07-28"}}},
                   {"MCP-Protocol-Version": "2026-07-28", "Mcp-Method": "tools/list"})
    d = jd(b) or {}; e = d.get("error") or {}
    report(c == 400 and e.get("code") == -32602 and "clientCapabilities" in (e.get("message") or "") and d.get("id") == 112,
           "D34b _meta 缺 clientCapabilities → 400 -32602 + id 回显", (c, b[:200]))
    c, b, _ = post(P_STRICT, {"jsonrpc": "2.0", "id": 113, "method": "tools/list",
                              "params": {"_meta": {"io.modelcontextprotocol/protocolVersion": "2026-07-28"}}},
                   {"MCP-Protocol-Version": "2026-07-28", "Mcp-Method": "tools/list"})
    report(c == 200 and (jd(b) or {}).get("result", {}).get("resultType") == "complete",
           "D34c LEMON_STRICT_META=0 逃生阀：缺 clientCapabilities 仍 200", (c, b[:160]))
    c, b, _ = mpost(PN, "server/discover", {}, mid=301, hdr_over={"MCP-Protocol-Version": "v999.0.0"})
    d = jd(b) or {}; e = d.get("error") or {}
    report(c == 400 and e.get("code") == -32022 and d.get("id") == 301,
           "D34d POST 不支持版本头 → 400 -32022 且保留请求 id=301", (c, b[:200]))
    im1 = metric("invalid_meta")
    report(im1 - im0 == 4, "D34e invalid_meta 计数 +4（D22/D34a0/D34a/D34b；实际 +%d）" % (im1 - im0), (im0, im1))
    hm1 = metric("header_mismatch")
    report(hm1 - hm0 == 9, "D34 header_mismatch 计数 +9（D22 改归 invalid_meta；实际 +%d）" % (hm1 - hm0), (hm0, hm1))

    # D7 现代通知 / 路径
    c, b, _ = mpost(PN, "notifications/initialized", {}, mid=None)
    report(c == 202, "D35 现代通知(带全套头与 _meta) → 202", (c, b[:80]))
    c, b, _ = mpost(PN, "tools/list", {}, mid=14, path="/mcp")
    report(c == 200 and (jd(b) or {}).get("result", {}).get("resultType") == "complete", "D36 POST /mcp 现代可用", (c, b[:120]))

    # ===== E legacy 不被现代污染（含旧工程）=====
    print("== E. 现代后 legacy 仍逐字节不变")
    c, bl2, _ = post(PN, {"jsonrpc": "2.0", "id": 2, "method": "tools/list", "params": {}})
    report(bl2 == bl, "E1 现代请求后 legacy tools/list 逐字节不变")
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 7, "method": "ping"})
    report(b == '{"jsonrpc":"2.0","id":7,"result":{}}', "E2 现代请求后 legacy ping 不带 resultType", b)
    # 现代请求体会把 _meta 放在 params 里：legacy 客户端带 _meta 但不写 modern 版本也不应触发现代
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 7, "method": "ping", "params": {"_meta": {"progressToken": 1}}})
    report(c == 200 and b == '{"jsonrpc":"2.0","id":7,"result":{}}', "E3 旧式 _meta(progressToken) 仍走 legacy", b)
    # 带有其它厂商前缀的 _meta 不误触发
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 7, "method": "ping", "params": {"_meta": {"io.modelcontextprotocol/protocolVersion": "2025-06-18"}}})
    report(c == 200 and b == '{"jsonrpc":"2.0","id":7,"result":{}}', "E4 _meta 版本写 2025-06-18 仍走 legacy", b)

    # ===== G 并入线上 v1.9.0 线能力 =====
    print("== G. 并入线上 v1.9.0 线能力（M2/M3/M4/M5/M8/M9）")

    # G1-G7 分页
    c, bfull, _ = post(PN, {"jsonrpc": "2.0", "id": 20, "method": "tools/list", "params": {}})
    full = (jd(bfull) or {}).get("result") or {}
    full_names = [t["name"] for t in full.get("tools", [])]
    report(len(full_names) == 12 and "nextCursor" not in full, "G1 全量 tools/list 无 nextCursor", full_names)
    got = []; cur = None; pages = 0; okp = True
    while True:
        params = {"limit": 3}
        if cur: params["cursor"] = cur
        c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 21, "method": "tools/list", "params": params})
        r = (jd(b) or {}).get("result") or {}
        ts = r.get("tools", [])
        okp = okp and c == 200 and len(ts) <= 3 and r.get("local") == 12 and r.get("total") == 12
        got += [t["name"] for t in ts]; pages += 1; cur = r.get("nextCursor")
        if not cur or pages > 10: break
    report(okp and pages == 4 and got == full_names and cur is None, "G2 cursor/limit 分页遍历 12 项与全量一致(4页)", (pages, got, cur))
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 21, "method": "tools/list", "params": {"limit": 3}})
    r = (jd(b) or {}).get("result") or {}
    report(r.get("nextCursor") == "3" and len(r.get("tools", [])) == 3, "G3 limit=3 → nextCursor=\"3\"", r.get("nextCursor"))
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 21, "method": "tools/list", "params": {"cursor": "9", "limit": 3}})
    r = (jd(b) or {}).get("result") or {}
    report(len(r.get("tools", [])) == 3 and "nextCursor" not in r, "G4 末页无 nextCursor", list(r.keys()))
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 21, "method": "tools/list", "params": {"limit": 5000}})
    r = (jd(b) or {}).get("result") or {}
    report(len(r.get("tools", [])) == 12 and "nextCursor" not in r, "G5 limit>500 截断为 500 → 全量")
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 21, "method": "tools/list", "params": {"cursor": "abc"}})
    r = (jd(b) or {}).get("result") or {}
    report(c == 200 and len(r.get("tools", [])) == 12, "G6 非数字 cursor 退化为 off=0 全量(同线上 v1.9.0 atoi 语义)", len(r.get("tools", [])))
    c, b, h = mpost(PN, "tools/list", {"limit": 3}, mid=30)
    r = (jd(b) or {}).get("result") or {}
    report(c == 200 and r.get("resultType") == "complete" and r.get("nextCursor") == "3" and r.get("ttlMs") == 60000 and r.get("cacheScope") == "public", "G7 modern tools/list 分页 + ttlMs/cacheScope", b[:200])

    # G8-G11 resources
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 31, "method": "resources/list", "params": {}})
    r = (jd(b) or {}).get("result") or {}
    rs = r.get("resources") or []
    report(c == 200 and len(rs) == 1 and rs[0].get("uri") == "ui://kernel/status" and rs[0].get("mimeType") == "text/html"
           and ((rs[0].get("_meta") or {}).get("ui") or {}).get("resourceUri") == "ui://kernel/status"
           and r.get("ttlMs") == 300000 and r.get("cacheScope") == "public", "G8 legacy resources/list(cacheScope 合法值 public, R2)", b[:260])
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 32, "method": "resources/read", "params": {"uri": "ui://kernel/status"}})
    r = (jd(b) or {}).get("result") or {}
    ct = (r.get("contents") or [{}])[0]
    report(c == 200 and ct.get("uri") == "ui://kernel/status" and ct.get("mimeType") == "text/html" and "小柠檬内核" in ct.get("text", "")
           and "/healthz" in ct.get("text", "") and "/metrics" in ct.get("text", "") and r.get("ttlMs") == 60000 and r.get("cacheScope") == "public",
           "G9 legacy resources/read 面板 HTML", b[:200])
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 33, "method": "resources/read", "params": {"uri": "ui://nope"}})
    report(c == 200 and ((jd(b) or {}).get("error") or {}).get("code") == -32002, "G10 resources/read 未知 uri → -32002", b[:160])
    c, b, _ = mpost(PN, "resources/list", {}, mid=34)
    r = (jd(b) or {}).get("result") or {}
    report(c == 200 and r.get("resultType") == "complete" and len(r.get("resources") or []) == 1, "G11 modern resources/list 带 resultType", b[:160])

    # G12-G15 initialize / discover 并集
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 40, "method": "initialize", "params": {"protocolVersion": "2026-07-28"}})
    r = (jd(b) or {}).get("result") or {}
    caps = r.get("capabilities") or {}
    report(c == 200 and r.get("protocolVersion") == "2026-07-28" and r.get("protocolMatched") is True, "G12 initialize 2026-07-28 回显匹配(M7)", b[:200])
    report("resources" in caps and "io.modelcontextprotocol/tasks" in (caps.get("extensions") or {}), "G13 initialize capabilities 含 resources/tasks 扩展", caps)
    c, b, _ = mpost(PN, "server/discover", {}, mid=41)
    r = (jd(b) or {}).get("result") or {}
    caps = r.get("capabilities") or {}
    exts = caps.get("extensions") or {}
    report(r.get("protocolVersion") == "2026-07-28" and r.get("protocolVersions") == r.get("supportedVersions") and (r.get("serverInfo") or {}).get("version") == "1.28.0" and r.get("tools") == 12, "G14 discover 并集：protocolVersion/protocolVersions/serverInfo/tools", b[:260])
    report("resources" in caps and "tasks" in caps and "io.modelcontextprotocol/tasks" in exts and "io.modelcontextprotocol/apps" in exts and r.get("resultType") == "complete" and r.get("ttlMs") == 60000 and r.get("cacheScope") == "public", "G15 discover 并集：capabilities/extensions/resultType/ttlMs", b[:300])

    # G16 kernel_info
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 45, "method": "tools/call", "params": {"name": "kernel_info", "arguments": {}}})
    r = (jd(b) or {}).get("result") or {}
    txt = (r.get("content") or [{}])[0].get("text", "")
    try: ki = json.loads(txt)
    except Exception: ki = {}
    report(c == 200 and r.get("isError") is False and ki.get("version") == "1.28.0" and ki.get("protocol") == "2026-07-28" and ki.get("tools") == 12 and ki.get("local_tools") == 12 and ki.get("tasks_extension") is True and ki.get("pagination") is True and isinstance(ki.get("uptime_ms"), int), "G16 kernel_info 内建直出元信息", txt[:260])

    # G17-G20 legacy Mcp-Name 不一致 400 -32020
    hm_before = metric("header_mismatch")
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 50, "method": "tools/call", "params": {"name": "t_echo", "arguments": {}}}, {"Mcp-Name": "t_other"})
    e = (jd(b) or {}).get("error") or {}
    report(c == 400 and e.get("code") == -32020 and "mismatch" in (e.get("message") or ""), "G17 legacy Mcp-Name 不匹配 → 400 -32020(M6)", (c, b[:160]))
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 50, "method": "tools/call", "params": {"name": "t_echo", "arguments": {}}}, {"Mcp-Name": "t_echo"})
    r = (jd(b) or {}).get("result") or {}
    report(c == 200 and r.get("content", [{}])[0].get("text") == "[exit=0]\nhello\n", "G18 legacy Mcp-Name 匹配 → 正常 200", b[:160])
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 50, "method": "tools/call", "params": {"name": "t_echo", "arguments": {}}}, {"Mcp-Name": "=?base64?" + base64.b64encode(b"t_echo").decode() + "?="})
    report(c == 200 and '"result"' in b, "G19 legacy Mcp-Name base64 哨兵同样可匹配", (c, b[:120]))
    hm_after = metric("header_mismatch")
    report(hm_after - hm_before == 1, "G20 legacy -32020 计入 header_mismatch (+%d)" % (hm_after - hm_before), (hm_before, hm_after))

    # G21-G25 MRTR-lite
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 60, "method": "tools/call", "params": {"name": "t_req", "arguments": {}}})
    r = (jd(b) or {}).get("result") or {}
    report(c == 200 and r.get("isError") is True and "missing required argument" in r.get("content", [{}])[0].get("text", ""), "G21 不带 MRTR 头：缺参仍走 v1.14 旧行为(isError)", b[:200])
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 61, "method": "tools/call", "params": {"name": "t_req", "arguments": {}}}, {"Mcp-Accept-Input-Required": "1"})
    r = (jd(b) or {}).get("result") or {}
    ir = r.get("inputRequests") or {}
    w = ir.get("who") or {}
    report(c == 200 and r.get("resultType") == "input_required" and w.get("type") == "elicitation" and "who" in (w.get("message") or "") and (w.get("schema") or {}).get("type") == "string"
           and (r.get("requestState") or "").startswith("t_req|who|") and b.count('"resultType"') == 1, "G22 MRTR 头 + 缺参 → input_required/elicitation/requestState(M2)", b[:300])
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 62, "method": "tools/call", "params": {"name": "t_req", "arguments": {"who": "tom"}}}, {"Mcp-Accept-Input-Required": "1"})
    r = (jd(b) or {}).get("result") or {}
    report(c == 200 and r.get("content", [{}])[0].get("text") == "[exit=0]\nhi:tom\n" and "resultType" not in r, "G23 MRTR 头 + 参数齐全 → 正常执行", b[:200])
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 62, "method": "tools/call", "params": {"name": "t_req", "arguments": {"who": "tom"}}}, {"Mcp-Accept-Input-Required": "0"})
    r = (jd(b) or {}).get("result") or {}
    report(c == 200 and r.get("content", [{}])[0].get("text") == "[exit=0]\nhi:tom\n" and "resultType" not in r, "G24 Mcp-Accept-Input-Required: 0 不触发 MRTR", b[:160])
    META_ELIC = {"io.modelcontextprotocol/protocolVersion": "2026-07-28", "io.modelcontextprotocol/clientInfo": {"name": "regress", "version": "1.0"},
                 "io.modelcontextprotocol/clientCapabilities": {"elicitation": {}}}
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 63, "method": "tools/call", "params": {"_meta": META_ELIC, "name": "t_req", "arguments": {}}},
                   {"MCP-Protocol-Version": "2026-07-28", "Mcp-Method": "tools/call", "Mcp-Name": "t_req", "Mcp-Accept-Input-Required": "1"})
    r = (jd(b) or {}).get("result") or {}
    report(c == 200 and r.get("resultType") == "input_required" and b.count('"resultType"') == 1 and ((r.get("_meta") or {}).get("io.modelcontextprotocol/serverInfo") or {}).get("version") == "1.28.0",
           "G25 modern MRTR（已声明 elicitation 能力）不重复注入 resultType + 带 serverInfo(R5)", b[:260])

    # G26-G36 Tasks 扩展
    def task_call(tool, args, ext=True):
        p = {"name": tool, "arguments": args}
        if ext:
            p["_meta"] = {"io.modelcontextprotocol/tasks": {}}
        c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 70, "method": "tools/call", "params": p})
        return c, b

    c, b = task_call("t_echo", {"async": 1})
    r = (jd(b) or {}).get("result") or {}
    tid = r.get("taskId") or ""
    report(c == 200 and r.get("resultType") == "task" and tid and r.get("status") == "working" and r.get("ttlMs") == 86400000 and r.get("pollIntervalMs") == 1500, "G26 tasks async=1 → resultType task 句柄(M3)", b[:220])
    final = None
    for _ in range(100):
        time.sleep(0.05)
        c2, b2, _ = post(PN, {"jsonrpc": "2.0", "id": 71, "method": "tasks/get", "params": {"taskId": tid}})
        rr = (jd(b2) or {}).get("result") or {}
        if rr.get("status") in ("completed", "failed", "cancelled"):
            final = rr; break
    txt = (((final or {}).get("result") or {}).get("content") or [{}])[0].get("text", "")
    report(bool(final) and final.get("status") == "completed" and txt == "[exit=0]\nhello\n" and ((final.get("result") or {}).get("isError")) is False, "G27 tasks/get 轮询到 completed 且结果正确", final)
    iso_re = re.compile(r"^\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}\.\d{3}Z$")
    report(bool(final) and bool(iso_re.match(str(final.get("createdAt", "")))) and bool(iso_re.match(str(final.get("lastUpdatedAt", ""))))
           and str(final.get("createdAt", "")).startswith(("2025-", "2026-", "2027-", "2028-", "2029-", "2030-"))
           and isinstance(final.get("createdAtMs"), int) and isinstance(final.get("updatedAtMs"), int) and bool(final.get("statusMessage")),
           "G27b tasks 对象含墙钟 ISO 8601 createdAt/lastUpdatedAt + statusMessage，并保留 *Ms 旧字段(B4)", final)
    report(os.path.exists(os.path.join(TASKD, tid + ".json")), "G28 终态原子落盘 <TASKS_DIR>/<id>.json")
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 72, "method": "tasks/get", "params": {"taskId": "deadbeef0001"}})
    report(c == 200 and ((jd(b) or {}).get("error") or {}).get("code") == -32004, "G29 tasks/get 不存在 → -32004", b[:140])
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 72, "method": "tasks/get", "params": {"taskId": "../x"}})
    report(((jd(b) or {}).get("error") or {}).get("code") == -32602, "G30 tasks/get 非法 taskId → -32602", b[:140])
    c, b = task_call("t_slow", {"async": 1})
    r = (jd(b) or {}).get("result") or {}
    tid2 = r.get("taskId") or ""
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 73, "method": "tasks/cancel", "params": {"taskId": tid2}})
    rr = (jd(b) or {}).get("result")
    report(c == 200 and rr == {} and os.path.exists(os.path.join(TASKD, tid2 + ".cancel")), "G31 tasks/cancel → result {} + 协作取消标志落盘", b[:140])
    final2 = None
    for _ in range(120):
        time.sleep(0.05)
        c2, b2, _ = post(PN, {"jsonrpc": "2.0", "id": 74, "method": "tasks/get", "params": {"taskId": tid2}})
        rr = (jd(b2) or {}).get("result") or {}
        if rr.get("status") in ("completed", "failed", "cancelled"):
            final2 = rr; break
    report(bool(final2) and final2.get("status") == "cancelled", "G32 被取消任务终态 = cancelled", final2)
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 75, "method": "tasks/update", "params": {"taskId": tid, "inputResponses": {"who": "jerry"}}})
    ok_in = False
    try:
        ok_in = json.loads(open(os.path.join(TASKD, tid + ".input"), encoding="utf-8").read()) == {"who": "jerry"}
    except Exception:
        pass
    report(c == 200 and (jd(b) or {}).get("result") == {} and ok_in, "G33 tasks/update → inputResponses 落盘 <id>.input", b[:140])
    c, b = task_call("t_echo", {"async": 1}, ext=False)
    r = (jd(b) or {}).get("result") or {}
    report(c == 200 and r.get("content", [{}])[0].get("text") == "[exit=0]\nhello\n" and "taskId" not in r, "G34 未声明 tasks 扩展时 async=1 仍同步执行(零影响老客户端)", b[:200])
    c, b = task_call("kernel_info", {"async": 1})
    r = (jd(b) or {}).get("result") or {}
    report(c == 200 and "taskId" not in r and "tasks_extension" in (r.get("content", [{}])[0].get("text", "")), "G35 内建工具不产生任务句柄", b[:160])
    META2 = dict(META); META2["io.modelcontextprotocol/tasks"] = {}
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 76, "method": "tools/call", "params": {"_meta": META2, "name": "t_echo", "arguments": {"async": 1}}},
                   {"MCP-Protocol-Version": "2026-07-28", "Mcp-Method": "tools/call", "Mcp-Name": "t_echo"})
    r = (jd(b) or {}).get("result") or {}
    report(c == 200 and r.get("resultType") == "task" and b.count('"resultType"') == 1, "G36 modern + tasks：resultType=task 不被重复注入", b[:200])
    shutil.rmtree(TASKD, ignore_errors=True); os.makedirs(TASKD, exist_ok=True)

    # ===== R 调研所得：2026-07-28 现代模式合规补齐（R2–R6） =====
    print("== R. 调研补齐：缓存枚举/ResourceNotFound/Mcp-Name(resources.read)/serverInfo/-32021")
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 90, "method": "resources/list", "params": {}})
    r = (jd(b) or {}).get("result") or {}
    report(r.get("cacheScope") == "public" and "server" not in [r.get("cacheScope")], "R1 legacy resources/list cacheScope=public(合法枚举)", r.get("cacheScope"))
    c, b, _ = mpost(PN, "resources/read", {"uri": "ui://kernel/status"}, mid=91, mname="ui://kernel/status")
    r = (jd(b) or {}).get("result") or {}
    si = ((r.get("_meta") or {}).get("io.modelcontextprotocol/serverInfo") or {})
    report(c == 200 and r.get("resultType") == "complete" and r.get("cacheScope") == "public" and si.get("name") == "小柠檬内核" and si.get("version") == "1.28.0" and len(r.get("contents") or []) == 1,
           "R2 modern resources/read(Mcp-Name=uri) → complete + serverInfo + public", b[:260])
    c, b, _ = mpost(PN, "resources/read", {"uri": "ui://nope"}, mid=92, mname="ui://nope")
    d = jd(b) or {}; e = d.get("error") or {}
    report(c == 200 and e.get("code") == -32602 and (e.get("data") or {}).get("uri") == "ui://nope", "R3 modern resources/read 未知 uri → -32602 + data.uri(SEP-2164)", b[:220])
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 93, "method": "resources/read", "params": {"uri": "ui://nope"}})
    report(((jd(b) or {}).get("error") or {}).get("code") == -32002, "R4 legacy resources/read 未知 uri 仍 -32002(线上 v1.9.0 兼容)", b[:160])
    c, b, _ = mpost(PN, "resources/read", {"uri": "ui://kernel/status"}, mid=94, hdr_over={"Mcp-Name": None})
    report(c == 400 and ((jd(b) or {}).get("error") or {}).get("code") == -32020, "R5 modern resources/read 缺 Mcp-Name → 400 -32020", (c, b[:160]))
    c, b, _ = mpost(PN, "resources/read", {"uri": "ui://kernel/status"}, mid=95, mname="ui://other")
    report(c == 400 and ((jd(b) or {}).get("error") or {}).get("code") == -32020, "R6 modern resources/read Mcp-Name 与 uri 不符 → 400 -32020", (c, b[:160]))
    b64u = "=?base64?" + base64.b64encode(b"ui://kernel/status").decode() + "?="
    c, b, _ = mpost(PN, "resources/read", {"uri": "ui://kernel/status"}, mid=96, mname=b64u)
    report(c == 200 and ((jd(b) or {}).get("result") or {}).get("resultType") == "complete", "R7 modern resources/read Mcp-Name base64 哨兵可匹配", (c, b[:120]))
    c, b, _ = mpost(PN, "tools/list", {}, mid=97)
    r = (jd(b) or {}).get("result") or {}
    si = ((r.get("_meta") or {}).get("io.modelcontextprotocol/serverInfo") or {})
    report(si.get("name") == "小柠檬内核" and si.get("version") == "1.28.0" and list(r.keys())[:2] == ["resultType", "_meta"], "R8 modern tools/list 结果带 _meta.serverInfo(R5)", list(r.keys())[:4])
    c, b, _ = mpost(PN, "server/discover", {}, mid=98)
    r = (jd(b) or {}).get("result") or {}
    report(b.count('"io.modelcontextprotocol/serverInfo"') == 1 and ((r.get("_meta") or {}).get("io.modelcontextprotocol/serverInfo") or {}).get("version") == "1.28.0", "R9 discover 的 _meta 不重复注入(单份 serverInfo)", b.count('"io.modelcontextprotocol/serverInfo"'))
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 99, "method": "tools/call", "params": {"_meta": META, "name": "t_req", "arguments": {}}},
                   {"MCP-Protocol-Version": "2026-07-28", "Mcp-Method": "tools/call", "Mcp-Name": "t_req", "Mcp-Accept-Input-Required": "1"})
    d = jd(b) or {}; e = d.get("error") or {}
    report(c == 400 and e.get("code") == -32021 and (e.get("data") or {}).get("requiredCapabilities") == {"elicitation": {}}, "R10 modern MRTR 未声明 elicitation 能力 → 400 -32021 + requiredCapabilities 对象(R6修正)", (c, b[:220]))
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 99, "method": "tools/call", "params": {"_meta": META_ELIC, "name": "t_req", "arguments": {}}},
                   {"MCP-Protocol-Version": "2026-07-28", "Mcp-Method": "tools/call", "Mcp-Name": "t_req", "Mcp-Accept-Input-Required": "1"})
    r = (jd(b) or {}).get("result") or {}
    report(c == 200 and r.get("resultType") == "input_required" and r.get("inputRequests", {}).get("who", {}).get("type") == "elicitation", "R11 modern MRTR 已声明 elicitation → input_required", b[:200])
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 99, "method": "tools/call", "params": {"name": "t_req", "arguments": {}}}, {"Mcp-Accept-Input-Required": "1"})
    r = (jd(b) or {}).get("result") or {}
    report(c == 200 and r.get("resultType") == "input_required", "R12 legacy MRTR 不要求 clientCapabilities(线上 v1.9.0 兼容)", b[:160])

    # ===== J 真机对拍 v1.9.0 后修正(M12) =====
    print("== J. M12: total 可见语义/分页边界 + 顶层 required 并集")
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 201, "method": "tools/list", "params": {}})
    r = (jd(b) or {}).get("result") or {}
    report(r.get("total") == len(r.get("tools", [])) == 12, "J1 legacy tools/list total == 可见条目数(12)", (r.get("total"), len(r.get("tools", []))))
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 202, "method": "tools/list", "params": {"all": True}})
    r = (jd(b) or {}).get("result") or {}
    report(r.get("total") == len(r.get("tools", [])) == 12, "J2 tools/list all total == 可见条目数(12)", (r.get("total"), len(r.get("tools", []))))
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 203, "method": "tools/list", "params": {"cursor": "10", "limit": 5}})
    r = (jd(b) or {}).get("result") or {}
    report(len(r.get("tools", [])) == 2 and "nextCursor" not in r and r.get("total") == 12, "J3 尾页(cursor=10 limit=5) 2 项且无 nextCursor(以可见数为边界)", (len(r.get("tools", [])), sorted(r.keys()), r.get("total")))
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 204, "method": "tools/list", "params": {"cursor": "12", "limit": 5}})
    r = (jd(b) or {}).get("result") or {}
    report(len(r.get("tools", [])) == 0 and "nextCursor" not in r, "J4 越界 cursor=12 → 0 项且不空转 nextCursor", (len(r.get("tools", [])), sorted(r.keys())))
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 205, "method": "tools/list", "params": {"limit": 5}})
    r = (jd(b) or {}).get("result") or {}
    report(r.get("nextCursor") == "5" and r.get("total") == 12, "J5 limit=5 → nextCursor=5 total=12", (r.get("nextCursor"), r.get("total")))
    tl = {t["name"]: t for t in (r.get("tools") or [])}
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 206, "method": "tools/list", "params": {"all": True}})
    tl = {t["name"]: t for t in ((jd(b) or {}).get("result") or {}).get("tools", [])}
    treq = tl.get("t_req") or {}
    report(treq.get("required") == "who" and (treq.get("inputSchema") or {}).get("required") == ["who"], "J6 顶层 required 字符串并集 + inputSchema.required 标准数组保留(t_req)", (treq.get("required"), (treq.get("inputSchema") or {}).get("required")))
    techo = tl.get("t_echo") or {}
    report("required" not in techo, "J7 无必填参数工具不输出顶层 required", sorted(techo.keys()))
    # 分页切片里 t_req 条目同样带顶层 required
    c, b, _ = post(PN, {"jsonrpc": "2.0", "id": 207, "method": "tools/list", "params": {"cursor": "0", "limit": 500}})
    r = (jd(b) or {}).get("result") or {}
    tj = {t["name"]: t for t in r.get("tools", [])}
    report(tj.get("t_req", {}).get("required") == "who" and "nextCursor" not in r, "J8 分页切片内条目同含顶层 required", tj.get("t_req", {}).get("required"))

    # ===== H 响应头(M10) =====
    print("== H. 现代/遗留响应头")
    c, b, h = mpost(PN, "server/discover", {}, mid=80)
    report("MCP-Protocol-Version: 2026-07-28" in h, "H1 现代响应附带 MCP-Protocol-Version: 2026-07-28 头(M10)", h[-200:])
    c, b, h = post(PN, {"jsonrpc": "2.0", "id": 80, "method": "ping"})
    report("MCP-Protocol-Version: 2026-07-28" not in h, "H2 legacy 响应不带该头(不谎称 2026-07-28；Allow-Headers 里的名不算)", h[-200:])

    print("\n== RESULT: PASS=%d FAIL=%d" % (PASS[0], PASS[1]))
    if FAILS:
        print("FAILED:", "; ".join(FAILS))
    return 0 if PASS[1] == 0 else 1

if __name__ == "__main__":
    rc = 1
    try:
        rc = main()
    finally:
        for p in procs:
            try:
                p.terminate()
            except Exception:
                pass
        time.sleep(0.2)
        for p in procs:
            try:
                p.kill()
            except Exception:
                pass
    sys.exit(rc)