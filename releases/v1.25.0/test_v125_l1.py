#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""LemonCore v1.25.0 L1.0 原语本地验收：capability / namespace / 审计哈希链 / ATCB。"""
import argparse, base64, hashlib, json, os, shutil, subprocess, sys, tempfile, time
from http.client import HTTPConnection

HERE=os.path.dirname(os.path.abspath(__file__))
FX=os.path.join(HERE,"_fix1140")
ap=argparse.ArgumentParser()
ap.add_argument("--bin", default=os.path.join(FX,"lemoncore_v119"))
ap.add_argument("--port", type=int, default=19129)
A=ap.parse_args()

PASS=[0,0]; FAILS=[]
def report(ok,name,detail=""):
    PASS[0 if ok else 1]+=1
    print(("  PASS  " if ok else "  FAIL  ")+name+(("  | "+str(detail)[:500]) if detail and not ok else ""))
    if not ok: FAILS.append(name)

def req(port, method, path, body=None, headers=None):
    c=HTTPConnection("127.0.0.1",port,timeout=10)
    h=dict(headers or {})
    if body is not None:
        if isinstance(body,(dict,list)): body=json.dumps(body,ensure_ascii=False)
        if isinstance(body,str): body=body.encode()
        h.setdefault("Content-Type","application/json")
    c.request(method,path,body=body,headers=h)
    r=c.getresponse(); data=r.read(); code=r.status; c.close()
    return code,data

def jget(port,path):
    try:
        c,b=req(port,"GET",path); return c,(json.loads(b) if b else None)
    except Exception as e: return 0,{"_err":str(e)}

RID=[0]
def mcp(port,method,params=None,headers=None):
    RID[0]+=1
    body={"jsonrpc":"2.0","id":RID[0],"method":method}
    if params is not None: body["params"]=params
    c,b=req(port,"POST","/mcp",body,headers)
    try: j=json.loads(b)
    except Exception: j={"_raw":b[:300].decode("utf-8","replace")}
    return c,j

def call(port,tool,args=None,headers=None):
    return mcp(port,"tools/call",{"name":tool,"arguments":args or {}},headers)

def km(port,method,args=None,headers=None):
    return mcp(port,method,args or {},headers)

def wait_health(port):
    for _ in range(100):
        c,d=jget(port,"/healthz")
        if c==200 and d and d.get("status")=="ok": return d
        time.sleep(0.05)
    return {}

def audit_lines(path):
    out=[]
    with open(path,"r",encoding="utf-8") as f:
        for ln in f:
            ln=ln.strip()
            if ln: out.append(json.loads(ln))
    return out

def check_chain_standard(path):
    """用 Python hashlib 独立验证 SHA-256 与链式结构。"""
    prev="0"*64; ok=True; n=0; detail=""
    with open(path,"r",encoding="utf-8") as f:
        for ln in f:
            ln=ln.rstrip("\n")
            if not ln: continue
            n+=1
            marker=',"prev_hash":"'
            i=ln.rfind(marker)
            if i<0: return False,n,"no prev marker"
            body=ln[:i]
            tail=ln[i+len(marker):]
            try:
                j=json.loads(ln)
            except Exception as e: return False,n,"json:"+str(e)
            if j.get("seq")!=n: return False,n,"seq"
            if j.get("prev_hash")!=prev: return False,n,"prev mismatch at %d"%n
            calc=hashlib.sha256((prev+"\n"+body).encode()).hexdigest()
            if calc!=j.get("entry_hash"): return False,n,"sha mismatch at %d"%n
            prev=j["entry_hash"]
    return ok,n,detail or "ok"

def main():
    tmp=tempfile.mkdtemp(prefix="lemon_l1_")
    plug=os.path.join(tmp,"plugins"); os.makedirs(plug)
    for fn in os.listdir(os.path.join(FX,"plugins")):
        if fn.endswith(".json"): shutil.copy(os.path.join(FX,"plugins",fn),plug)
    for d in ("legacy","mem","tasks","logs"):
        os.makedirs(os.path.join(tmp,d),exist_ok=True)
    audit=os.path.join(tmp,"logs","l1_audit.jsonl")
    env=dict(os.environ)
    env.update({"LEMON_PLUGIN_DIR":plug,"LEMON_LEGACY_DIR":os.path.join(tmp,"legacy"),
                "LEMON_MEM_DIR":os.path.join(tmp,"mem"),"LEMON_TASKS_DIR":os.path.join(tmp,"tasks"),
                "LEMON_BLTIN":"0","LEMON_EXECD":"0",
                "LEMON_WATCH_INTERVAL_MS":"200","LEMON_WATCH_BPF":"0","LEMON_ATCB_EXIT_RETAIN_MS":"0",
                "LEMON_WATCH_AUDIT":os.path.join(tmp,"watch_audit.jsonl"),
                "LEMON_L1_AUDIT":audit})
    logf=open(os.path.join(tmp,"server.err"),"wb")
    srv=subprocess.Popen([A.bin,str(A.port),"8790","0"],env=env,stdout=subprocess.DEVNULL,stderr=logf)
    try:
        hd=wait_health(A.port)
        report(hd.get("version")=="1.25.0","S1 /healthz version=1.25.0",hd)
        c,v=jget(A.port,"/version"); report(c==200 and v.get("version")=="1.25.0","S1b /version 1.25.0",v)

        # ---- 默认状态 ----
        c,cap=jget(A.port,"/capabilities")
        ok=(c==200 and cap and cap.get("ok") is True and cap.get("enabled") is False and cap.get("enforce") is False
            and cap.get("default_class")=="readonly" and cap.get("rule_count")==0 and cap.get("tool_override_count")==0)
        report(ok,"S2 /capabilities 默认 cap 未启用/默认 readonly/规则0",cap)
        c,met=jget(A.port,"/metrics"); l1m=(met or {}).get("l1") or {}
        report(c==200 and isinstance(l1m,dict) and l1m.get("cap_enforce") is False and l1m.get("namespaces")==0
               and l1m.get("cap_checks")==0 and l1m.get("audit_records")==0 and l1m.get("kills")==0,
               "S2b /metrics.l1 初始计数",l1m)
        c,ns=jget(A.port,"/namespaces"); report(c==200 and ns.get("ok") and ns.get("count")==0,"S3 /namespaces 初始空",ns)
        c,av=jget(A.port,"/audit/verify")
        report(c==200 and av.get("valid") is True and av.get("records")==0,"S4 /audit/verify 空文件 valid",av)
        c,l1=jget(A.port,"/l1")
        report(c==200 and l1.get("ok") and "capability" in l1 and "namespaces" in l1 and "audit" in l1 and "atcb" in l1,
               "S4b /l1 汇总含 capability/namespaces/audit/atcb",list((l1 or {}).keys()))
        c,wv=jget(A.port,"/watch")
        report(c==200 and wv.get("mode")=="observe" and wv.get("enforce") is False and wv.get("kill_enabled") is False
               and ((wv.get("bpf") or {}).get("atcb") or {}).get("tracked",0)>0,"S4c /watch 仍 observe-only 且 atcb 汇总存在",(wv.get("bpf") or {}).get("atcb"))

        # ---- 默认 observe-only 兼容 + 审计链标准 SHA-256 ----
        c,r=call(A.port,"t_echo",{"msg":"hello"})
        txt=json.dumps(r,ensure_ascii=False)
        report(c==200 and not r.get("result",{}).get("isError") and "hello" in txt,"S5 cap 默认关闭 t_echo 照常执行(observe-only)",r)
        c,cap=jget(A.port,"/capabilities")
        ct=cap.get("counters",{})
        ct=cap.get("counters",{})
        report(ct.get("checks")==1 and ct.get("would_deny")==1 and ct.get("denied")==0 and ct.get("allowed")==1,
               "S5b 计数 checks=1 would_deny=1 denied=0 allowed=1",ct)
        c,av=jget(A.port,"/audit/verify")
        report(av.get("valid") is True and av.get("records",0)>=1,"S5c /audit/verify valid records>=1",av)
        okc,n,det=check_chain_standard(audit)
        report(okc,"S5d Python hashlib 独立校验 SHA-256 哈希链 records=%d"%n,det)
        lines=audit_lines(audit); last=lines[-1]
        report(last.get("kind")=="tool_call" and last.get("tool")=="t_echo" and last.get("decision")=="allowed_would_deny"
               and last.get("source",{}).get("client")=="local","S5e 审计字段 kind/tool/decision/source",
               last)

        # ---- 来源归属 + token 只存指纹 ----
        hdr={"X-Lemon-Client":"agent-7","X-Lemon-Session":"sess-42","Authorization":"Bearer supersecret-token-xyz"}
        c,r=call(A.port,"t_cat",{},hdr)
        report(c==200 and not r.get("result",{}).get("isError"),"S6 带头调用 t_cat 成功",r)
        lines=audit_lines(audit); last=lines[-1]
        tfp=hashlib.sha256(b"supersecret-token-xyz").hexdigest()[:16]
        src=last.get("source",{})
        report(src.get("client")=="agent-7" and src.get("session")=="sess-42" and src.get("token_fp")==tfp,
               "S6b 审计 source=client/session/token_fp(SHA-256前16)",src)
        raw=open(audit,encoding="utf-8").read()
        report("supersecret-token-xyz" not in raw and tfp in raw,"S6c 审计不落 token 原文，仅落指纹",tfp)
        c,ca=km(A.port,"kernel/capability",{"action":"check","tool":"t_cat"},hdr)
        res=ca.get("result") or {}
        report(res.get("class")=="readonly" and res.get("would_allow") is True and res.get("source",{}).get("client")=="agent-7",
               "S6d kernel/capability check 返回 class/would_allow/来源",res)

        # ---- namespace 逻辑隔离（cap 仍 observe） ----
        c,r=km(A.port,"kernel/namespace",{"action":"create","name":"safe","max_class":"readwrite",
                                         "allow":"t_cat,t_big","quota_calls":2})
        item=(r.get("result") or {}).get("item") or {}
        report(c==200 and item.get("name")=="safe" and item.get("max_class")=="readwrite" and item.get("quota_calls")==2,
               "N1 kernel/namespace create safe max=readwrite allow=t_cat,t_big quota=2",r)
        c,r=km(A.port,"kernel/namespace",{"action":"create","name":"ro2","max_class":"readonly"})
        report((r.get("result") or {}).get("ok") is True,"N2 create ro2",r)
        c,ns=jget(A.port,"/namespaces"); report(ns.get("count")==2,"N2b /namespaces count=2",ns)
        c,r=mcp(A.port,"tools/list",{},{"X-Lemon-Namespace":"safe"})
        tools=[t.get("name") for t in ((r.get("result") or {}).get("tools") or [])]
        report("t_cat" in tools and "t_big" in tools and "t_echo" not in tools and "t_fail" not in tools,
               "N3 namespace 工具视图只返回 allow 列表内工具",tools)
        c,r=call(A.port,"t_echo",{},{"X-Lemon-Namespace":"safe"})
        tx=json.dumps(r,ensure_ascii=False)
        report(r.get("result",{}).get("isError") is True and "does not allow tool" in tx,"N4 工具视图外调用被拒(namespace_tool_denied)",r)
        c,r=call(A.port,"t_cat",{},{"X-Lemon-Namespace":"safe"})
        report(not r.get("result",{}).get("isError"),"N5 namespace safe 第1次 t_cat 允许",r)
        c,r=call(A.port,"t_cat",{},{"X-Lemon-Namespace":"safe"})
        report(not r.get("result",{}).get("isError"),"N5b namespace safe 第2次 t_cat 允许(总配额2)",r)
        c,r=call(A.port,"t_cat",{},{"X-Lemon-Namespace":"safe"})
        tx=json.dumps(r,ensure_ascii=False)
        report(r.get("result",{}).get("isError") is True and "quota_calls" in tx,"N6 第3次超过 quota_calls=2 被拒",r)
        c,r=call(A.port,"t_cat",{},{"X-Lemon-Namespace":"ghost"})
        tx=json.dumps(r,ensure_ascii=False)
        report(r.get("result",{}).get("isError") is True and "namespace not found" in tx,"N7 未知 namespace 被拒",r)
        c,r=call(A.port,"t_echo",{},{"X-Lemon-Namespace":"ro2"})
        tx=json.dumps(r,ensure_ascii=False)
        report(r.get("result",{}).get("isError") is True and "does not allow tool" in tx,"N8 ro2 max_class=readonly 拒绝 RW 工具",r)
        c,met=jget(A.port,"/metrics"); l1m=met.get("l1") or {}
        report(l1m.get("namespaces")==2 and l1m.get("ns_quota_denied",0)>=1 and l1m.get("ns_tool_denied",0)>=2,
               "N9 /metrics.l1 namespace 拒绝计数",l1m)
        c,r=km(A.port,"kernel/namespace",{"action":"delete","name":"ro2"})
        report((r.get("result") or {}).get("deleted")=="ro2","N10 delete ro2",r)

        # ---- capability enforce + per-source 规则 + 显式拒绝 ----
        c,r=km(A.port,"kernel/capability",{"action":"set_enforce","enabled":True})
        report((r.get("result") or {}).get("enabled") is True,"C1 set_enforce true",r)
        c,r=call(A.port,"t_echo",{})
        tx=json.dumps(r,ensure_ascii=False)
        report(r.get("result",{}).get("isError") is True and "[capability denied]" in tx and "class_readwrite_exceeds_grant_readonly" in tx,
               "C2 enforce 后默认 grant=readonly 拒绝 t_echo(RW)",r)
        c,r=call(A.port,"t_cat",{})
        report(not r.get("result",{}).get("isError"),"C3 enforce 后 t_cat(RO) 允许",r)

        # per-source allow: client agent-7 可调用 t_echo (readwrite)
        c,r=km(A.port,"kernel/capability",{"action":"add_rule","effect":"allow","source_kind":"client",
                                          "source":"agent-7","tool":"t_echo","class":"readwrite"})
        rules=(r.get("result") or {}).get("rules") or []
        report(len(rules)==1 and rules[0].get("source_kind")=="client" and rules[0].get("max_class")=="readwrite",
               "C4 add_rule allow client=agent-7 tool=t_echo class=readwrite",r)
        c,r=call(A.port,"t_echo",{},{"X-Lemon-Client":"agent-7"})
        report(not r.get("result",{}).get("isError"),"C5 agent-7 按 per-source 规则允许 t_echo",r)
        c,r=call(A.port,"t_echo",{},{"X-Lemon-Client":"other"})
        report(r.get("result",{}).get("isError") is True,"C6 其他来源仍被拒 t_echo",r)
        # explicit deny_all for client evil
        c,r=km(A.port,"kernel/capability",{"action":"add_rule","effect":"deny_all","source_kind":"client","source":"evil"})
        report(len(((r.get("result") or {}).get("rules") or []))==2,"C7 add_rule deny_all client=evil",r)
        c,r=call(A.port,"t_cat",{},{"X-Lemon-Client":"evil"})
        tx=json.dumps(r,ensure_ascii=False)
        report(r.get("result",{}).get("isError") is True and "explicit_deny_all" in tx,"C8 evil 显式 deny_all 连 RO 也拒",r)
        # explicit deny_tool t_cat any
        c,r=km(A.port,"kernel/capability",{"action":"add_rule","effect":"deny","tool":"t_cat"})
        report(len(((r.get("result") or {}).get("rules") or []))==3,"C9 add_rule deny tool=t_cat",r)
        c,r=call(A.port,"t_cat",{})
        tx=json.dumps(r,ensure_ascii=False)
        report(r.get("result",{}).get("isError") is True and "explicit_deny_tool" in tx,"C10 deny_tool 显式拒绝 t_cat",r)
        c,cap=jget(A.port,"/capabilities")
        ct=cap.get("counters",{})
        report(ct.get("denied",0)>=4 and cap.get("rule_count")==3,"C11 /capabilities denied/rule_count 计数",cap)

        # tool override
        c,r=km(A.port,"kernel/capability",{"action":"set_tool_class","tool":"t_big","class":"readonly"})
        ov=(r.get("result") or {}).get("tool_overrides") or []
        report(len(ov)==1 and ov[0].get("tool")=="t_big" and ov[0].get("class")=="readonly","C12 set_tool_class t_big=readonly",r)
        c,r=km(A.port,"kernel/capability",{"action":"check","tool":"t_big"})
        res=r.get("result") or {}
        report(res.get("class")=="readonly","C13 override 后 check t_big class=readonly",res)
        c,r=km(A.port,"kernel/capability",{"action":"clear_tool_classes"})
        report((r.get("result") or {}).get("tool_override_count")==0,"C14 clear_tool_classes",r)
        c,r=km(A.port,"kernel/capability",{"action":"clear_rules"})
        report((r.get("result") or {}).get("rule_count")==0,"C15 clear_rules",r)
        c,r=call(A.port,"t_cat",{})
        report(not r.get("result",{}).get("isError"),"C16 clear_rules 后 t_cat 恢复允许",r)
        c,r=call(A.port,"t_echo",{})
        report(r.get("result",{}).get("isError") is True,"C17 clear_rules 后 t_echo 仍按默认 RO 拒绝",r)
        c,r=km(A.port,"kernel/capability",{"action":"set_enforce","enabled":False})
        report((r.get("result") or {}).get("enabled") is False,"C18 set_enforce false 恢复 observe-only",r)
        c,r=call(A.port,"t_echo",{})
        report(not r.get("result",{}).get("isError"),"C19 observe-only 恢复后 t_echo 成功",r)

        # ---- 审计哈希链篡改检测 ----
        c,r=km(A.port,"kernel/audit",{"action":"verify"})
        res=r.get("result") or {}
        report(res.get("valid") is True and res.get("records",0)>=10,"A1 kernel/audit verify valid",res)
        raw=open(audit,encoding="utf-8").read()
        backup=raw
        lines=raw.splitlines(True)
        # 篡改中间一行 decision 内容（保持长度不变换字符）
        mid=len(lines)//2
        orig=lines[mid]
        hi=orig.find('"entry_hash":"')
        assert hi>0
        pos=hi+len('"entry_hash":"')
        ch=orig[pos]
        lines[mid]=orig[:pos]+("b" if ch!="b" else "c")+orig[pos+1:]
        open(audit,"w",encoding="utf-8").write("".join(lines))
        c,av=jget(A.port,"/audit/verify")
        report(c==200 and av.get("valid") is False and av.get("broken_at",0)>0 and "mismatch" in av.get("reason",""),
               "A2 篡改中间审计行 → valid=false + broken_at + hash mismatch",av)
        open(audit,"w",encoding="utf-8").write(backup)
        c,av=jget(A.port,"/audit/verify")
        report(av.get("valid") is True and av.get("verified")==av.get("records"),"A3 还原审计文件 → 再次 valid",av)

        # ---- ATCB 生命周期/祖先链/来源/资源 ----
        child_env=dict(os.environ); child_env.update({"LEMON_SOURCE":"unit-src","LEMON_NAMESPACE":"ns-x","LEMON_SESSION_ID":"sess-atcb"})
        p=subprocess.Popen(["sleep","12"],env=child_env)
        pid=p.pid
        found=None; deadline=time.time()+7
        while time.time()<deadline:
            c,d=jget(A.port,"/atcb?action=processes&limit=2000")
            if c==200 and d:
                for it in (d.get("snapshot") or {}).get("items",[]):
                    if it.get("pid")==pid: found=it; break
            if found and found.get("source")=="unit-src": break
            time.sleep(0.15)
        ok=(found is not None and found.get("comm","").startswith("sleep") and found.get("lifecycle") in ("running","discovered")
            and found.get("origin")=="agent" or (found and found.get("source")=="unit-src"))
        if found:
            ok=(found.get("lifecycle") in ("running","discovered") and found.get("source")=="unit-src"
                and found.get("namespace")=="ns-x" and found.get("origin")=="agent"
                and found.get("ppid")==os.getpid() and os.getpid() in (found.get("ancestors") or [])
                and found.get("threads",0)>=1 and found.get("vsize_kb",0)>0)
        report(bool(ok),"T1 ATCB 进程项含 lifecycle/source/namespace/origin/ancestors/threads/vsize",found and {k:found.get(k) for k in ("pid","ppid","pgid","comm","lifecycle","origin","source","namespace","ancestors","threads","vsize_kb","rss_peak_kb","sid")})
        c,d=jget(A.port,"/atcb?action=status"); at=(d or {}).get("atcb") or {}
        report(c==200 and at.get("tracked",0)>0 and at.get("transitions_total",0)>0 and at.get("capacity")==2048
               and at.get("rss_total_kb",0)>0 and at.get("threads_total",0)>0,"T2 /atcb status 汇总计数与容量",at)
        c,met=jget(A.port,"/metrics"); l1m=met.get("l1") or {}
        report(l1m.get("atcb_tracked")==at.get("tracked") and l1m.get("atcb_transitions_total")==at.get("transitions_total"),
               "T3 /metrics.l1 atcb 与 /atcb 一致",(l1m.get("atcb_tracked"),l1m.get("atcb_transitions_total"),at.get("tracked"),at.get("transitions_total")))
        c,r=km(A.port,"kernel/atcb",{"action":"status"})
        report((r.get("result") or {}).get("ok") is True,"T4 kernel/atcb status",r)
        c,r=jget(A.port,"/atcb?action=transitions&limit=50")
        tr=(r or {}).get("recent_transitions") or {}
        items=tr.get("items") or []
        report(c==200 and tr.get("total",0)>0 and len(items)>0 and all("from" in x and "to" in x for x in items),
               "T5 /atcb transitions 环形转移记录",tr.get("total"))
        # 结束子进程，检查 REAPED 转移（等待 watch 采样）
        p.kill(); p.wait(timeout=3)
        reaped=None; deadline=time.time()+4
        while time.time()<deadline:
            c,r=jget(A.port,"/atcb?action=transitions&limit=200")
            for it in ((r or {}).get("recent_transitions") or {}).get("items",[]):
                if it.get("pid")==pid and it.get("to")=="reaped": reaped=it; break
            if reaped: break
            time.sleep(0.15)
        report(reaped is not None,"T6 子进程退出后 ATCB 记录 → reaped 转移",reaped)
        c,d=jget(A.port,"/watch?action=processes&limit=500")
        wp=None
        for it in ((d or {}).get("processes") or {}).get("items",[]) if isinstance((d or {}).get("processes"),dict) else []:
            if it.get("pid")==pid: wp=it
        # /watch?action=processes 顶层字段兼容；只验证默认 /watch 仍含原有结构
        c,w0=jget(A.port,"/watch")
        report(c==200 and w0.get("ok") and (w0.get("observer") or {}).get("kills")==0 and w0.get("enforce") is False,
               "T7 /watch 仍 observe-only kills=0",w0.get("observer"))
        c,av=jget(A.port,"/audit/verify")
        report(av.get("valid") is True,"T8 全流程结束审计链仍 valid",av)

    finally:
        try: srv.terminate(); srv.wait(timeout=3)
        except Exception:
            try: srv.kill()
            except Exception: pass
        logf.close()
        print("== L1 RESULT: PASS=%d FAIL=%d"%(PASS[0],PASS[1]))
        if FAILS: print("FAILED:","; ".join(FAILS))
        print("tmp:",tmp)
    sys.exit(1 if FAILS else 0)

if __name__=="__main__":
    main()