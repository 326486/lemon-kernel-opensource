#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v1.28.0 新能力与审计修复验收：管理面鉴权 / 来源认证 / ns 绑定与过滤 / bench 收敛 / policy validate / audit verify 锚点 / watchd 终态与权限"""
import argparse, hashlib, json, os, shutil, stat, subprocess, sys, tempfile, time
from http.client import HTTPConnection
HERE=os.path.dirname(os.path.abspath(__file__)); FX=os.path.join(HERE,"_fix1140")
ap=argparse.ArgumentParser(); ap.add_argument("--bin",default=os.path.join(FX,"lemoncore_v128")); ap.add_argument("--port",type=int,default=19250)
A=ap.parse_args()
PASS=[0,0]; FAILS=[]
def rep(ok,name,detail=""):
    PASS[0 if ok else 1]+=1
    print(("  PASS  " if ok else "  FAIL  ")+name+(("  | "+str(detail)[:400]) if detail and not ok else ""))
    if not ok: FAILS.append(name)
def req(port,method,path,body=None,headers=None):
    c=HTTPConnection("127.0.0.1",port,timeout=10); h=dict(headers or {})
    if body is not None:
        if isinstance(body,(dict,list)): body=json.dumps(body,ensure_ascii=False)
        if isinstance(body,str): body=body.encode()
        h.setdefault("Content-Type","application/json")
    c.request(method,path,body=body,headers=h); r=c.getresponse(); d=r.read(); code=r.status; c.close(); return code,d
def jget(port,path,hdr=None):
    try: c,b=req(port,"GET",path,headers=hdr); return c,(json.loads(b) if b else None)
    except Exception as e: return 0,{"_err":str(e)}
RID=[0]
def mcp(port,method,params=None,headers=None):
    RID[0]+=1; body={"jsonrpc":"2.0","id":RID[0],"method":method}
    if params is not None: body["params"]=params
    c,b=req(port,"POST","/mcp",body,headers)
    try: j=json.loads(b)
    except Exception: j={"_raw":b[:300].decode("utf-8","replace")}
    return c,j
def km(port,method,args=None,headers=None): return mcp(port,method,args or {},headers)
def call(port,tool,args=None,headers=None): return mcp(port,"tools/call",{"name":tool,"arguments":args or {}},headers)
def wait_health(port):
    for _ in range(120):
        c,d=jget(port,"/healthz")
        if c==200 and d and d.get("status")=="ok": return d
        time.sleep(0.05)
    return {}
def last_audit(tmp):
    ap=os.path.join(tmp,"logs","l1_audit.jsonl"); line=""
    try:
        with open(ap,encoding="utf-8") as f:
            for x in f:
                if x.strip(): line=x
        return json.loads(line)
    except Exception: return {}
def mkdirs(tmp):
    plug=os.path.join(tmp,"plugins"); os.makedirs(plug)
    for fn in os.listdir(os.path.join(FX,"plugins")):
        if fn.endswith(".json"): shutil.copy(os.path.join(FX,"plugins",fn),plug)
    for d in ("legacy","mem","tasks","logs"): os.makedirs(os.path.join(tmp,d),exist_ok=True)
    return plug
def start(port,extras,tmp):
    plug=os.path.join(tmp,"plugins")
    env=dict(os.environ); env.update({"LEMON_PLUGIN_DIR":plug,"LEMON_LEGACY_DIR":os.path.join(tmp,"legacy"),"LEMON_MEM_DIR":os.path.join(tmp,"mem"),"LEMON_TASKS_DIR":os.path.join(tmp,"tasks"),"LEMON_BLTIN":"0","LEMON_EXECD":"0","LEMON_WATCH_INTERVAL_MS":"150","LEMON_WATCH_BPF":"0","LEMON_WATCH_AUDIT":os.path.join(tmp,"logs","watch_audit.jsonl"),"LEMON_L1_AUDIT":os.path.join(tmp,"logs","l1_audit.jsonl")})
    env.update(extras)
    logf=open(os.path.join(tmp,"server.err"),"ab")
    p=subprocess.Popen([A.bin,str(port),"8790","0"],env=env,stdout=subprocess.DEVNULL,stderr=logf)
    hd=wait_health(port); return p,hd
def main():
    tmp=tempfile.mkdtemp(prefix="lemon_v121_"); mkdirs(tmp)
    AT="admintok_v121"; H={"Authorization":"Bearer "+AT}; H7={"Authorization":"Bearer tok7"}; HE={"Authorization":"Bearer tokevil"}
    p1=None; p2=None
    try:
        # ===== S1: 严格管理鉴权 + 来源令牌 + 无 ns 绑定 =====
        p1,hd=start(A.port,{"LEMON_L1_ADMIN_TOKEN":AT,"LEMON_L1_CLIENT_TOKENS":"agent-7=tok7,evil=tokevil","LEMON_L1_SOURCE_AUTH":"1"},tmp)
        rep(hd.get("version")=="1.28.0","S1 version=1.28.0",hd)
        # 未鉴权管理面
        for path in ("/capabilities","/namespaces","/audit","/audit/verify","/audit/head","/l1","/atcb"):
            c,d=jget(A.port,path)
            rep(c==401 and isinstance(d,dict) and d.get("error")=="unauthorized","G1 无 token GET %s → 401"%path,(c,d))
        c,d=jget(A.port,"/metrics"); rep(c==200 and isinstance(d.get("l1"),dict) and d["l1"].get("auth_admin")=="bearer","G1b /metrics 兼容开放且显示 auth_admin=bearer",c)
        c,d=jget(A.port,"/watch"); rep(c==200 and d.get("ok") is True and (d.get("observer") or {}).get("kills")==0,"G1c /watch 兼容开放且 kills=0",c)
        c,r=mcp(A.port,"kernel/capability",{"action":"status"},None); rep(c==200 and (r.get("error") or {}).get("code")==-32005,"G2 MCP 无 token kernel/capability → -32005",r)
        c,r=mcp(A.port,"kernel/bench",{"n":2},None); rep(c==200 and (r.get("error") or {}).get("code")==-32005,"G2b MCP 无 token kernel/bench → -32005",r)
        c,r=mcp(A.port,"kernel/capability",{"action":"status"},{"Authorization":"Bearer wrong"}); rep((r.get("error") or {}).get("code")==-32005,"G2c 错误 token → -32005",r)
        c,r=km(A.port,"kernel/capability",{"action":"status"},H); rep(c==200 and (r.get("result") or {}).get("ok") is True,"G2d 正确 admin token 放行",r)
        # 来源认证：valid token -> verified client；自声明头忽略
        c,r=call(A.port,"t_cat",{},H7); au=last_audit(tmp); src=au.get("source") or {}
        rep((not (r.get("result") or {}).get("isError")) and src.get("client")=="agent-7" and len(src.get("token_fp",""))==16,"F1 有效 client token → 审计来源 client=agent-7 + token_fp16",src)
        c,r=call(A.port,"t_cat",{},{"X-Lemon-Client":"agent-7","Authorization":"Bearer bogus"}); au=last_audit(tmp); src=au.get("source") or {}
        rep(src.get("client")=="anonymous" and src.get("token_fp")=="","F2 伪造 client+错误 token → 审计来源清空(不可匹配规则)",src)
        c,r=call(A.port,"t_cat",{},{"X-Lemon-Client":"agent-7"}); au=last_audit(tmp); src=au.get("source") or {}
        rep(src.get("client")=="anonymous" and src.get("token_fp")=="","F2b 仅伪造头无 token → 审计来源清空",src)
        # enforce + rule + spoof 不命中
        c,r=km(A.port,"kernel/capability",{"action":"set_enforce","enabled":True},H); rep((r.get("result") or {}).get("ok") is True,"P1 set_enforce=true",r)
        c,r=km(A.port,"kernel/capability",{"action":"add_rule","effect":"allow","source_kind":"client","source":"agent-7","tool":"t_echo","class":"readwrite"},H); rep((r.get("result") or {}).get("ok") is True,"P2 add_rule allow agent-7 t_echo RW",r)
        c,r=km(A.port,"kernel/capability",{"action":"add_rule","effect":"deny_all","source_kind":"client","source":"evil"},H); rep((r.get("result") or {}).get("ok") is True,"P2b add_rule deny_all evil",r)
        c,r=km(A.port,"kernel/capability",{"action":"add_rule","effect":"deny","tool":"t_cat"},H); rep((r.get("result") or {}).get("ok") is True,"P2c add_rule deny t_cat",r)
        c,r=call(A.port,"t_echo",{"msg":"x"},H7); rep((r.get("result") or {}).get("isError") is True and "whitelist" in json.dumps(r,ensure_ascii=False),"F3 v1.24 client 调 RW 工具被只读白名单拒绝",r)
        c,r=call(A.port,"t_echo",{"msg":"x"},{"Authorization":"Bearer bogus","X-Lemon-Client":"agent-7","X-Lemon-Token-Fp":"deadbeef"}); rep((r.get("result") or {}).get("isError") is True,"F3b 伪造来源头+错误 token 不能命中 allow",r)
        c,r=call(A.port,"t_echo",{"msg":"x"},HE); rep((r.get("result") or {}).get("isError") is True and "denied" in json.dumps(r,ensure_ascii=False).lower(),"F3c evil token 被拒绝",r)
        c,r=call(A.port,"t_cat",{},H7); rep((r.get("result") or {}).get("isError") is True,"P3 显式 deny t_cat 生效",r)
        # policy validate
        c,r=km(A.port,"kernel/capability",{"action":"validate"},H); pc=(r.get("result") or {}).get("policy_check") or {}
        rep(pc.get("ok") is True and pc.get("errors")==[] and isinstance(pc.get("warnings"),list),"V1 policy validate 机读 ok/errors/warnings",pc)
        c,r=km(A.port,"kernel/capability",{"action":"add_rule","effect":"allow","source_kind":"client","source":"agent-7","tool":"t_echo","class":"super"},H); rep((r.get("result") or {}).get("ok") is not True,"V2 非法 class 规则被拒",r)
        c,r=km(A.port,"kernel/capability",{"action":"validate"},H); pc=(r.get("result") or {}).get("policy_check") or {}
        rep(pc.get("ok") is True and pc.get("errors")==[],"V2b 非法 add_rule 不污染规则表",pc)
        c,r=km(A.port,"kernel/capability",{"action":"clear_rules"},H); rep((r.get("result") or {}).get("ok") is True,"V3 clear_rules 清空测试规则",r)
        # bench 收敛
        try: os.unlink("/tmp/v121_bench_pwn")
        except Exception: pass
        c,r=mcp(A.port,"kernel/bench",{"n":2,"cmd":"/bin/sh -c 'echo pwn > /tmp/v121_bench_pwn'"},H); tx=json.dumps(r,ensure_ascii=False)
        rep(not os.path.exists("/tmp/v121_bench_pwn") and "denied" in tx,"B1 admin Bearer 也不能绕过 bench 白名单(白名单未含自定义 cmd)",r)
        c,r=mcp(A.port,"kernel/bench",{"n":2},H); rep((r.get("result") or {}).get("ok") is True or "uptime" in json.dumps(r),"B2 admin 默认 bench 允许",r)
        # namespace create 默认 readonly / 名称校验 / 配额
        c,r=km(A.port,"kernel/namespace",{"action":"create","name":"defns"},H); item=(r.get("result") or {}).get("item") or {}
        rep(item.get("max_class")=="readonly","N1 创建 ns 缺省 max_class=readonly",r)
        c,r=km(A.port,"kernel/namespace",{"action":"create","name":"bad ns!"},H); rep((r.get("result") or {}).get("ok") is not True,"N2 非法 ns 名被拒",r)
        c,r=km(A.port,"kernel/namespace",{"action":"create","name":"q1","max_class":"readwrite","allow":"t_cat","quota_calls":2},H); rep((r.get("result") or {}).get("ok") is True,"N3 创建 q1 quota=2",r)
        for i in range(2):
            c,r=call(A.port,"t_cat",{},{"X-Lemon-Namespace":"q1"}); rep(not (r.get("result") or {}).get("isError"),"N4 q1 第%d次允许"%(i+1),r)
        c,r=call(A.port,"t_cat",{},{"X-Lemon-Namespace":"q1"}); rep((r.get("result") or {}).get("isError") is True,"N4b q1 第3次拒",r)
        c,ns=jget(A.port,"/namespaces",H); arr=(ns or {}).get("items") or []
        q1=[x for x in arr if x.get("name")=="q1"]
        rep(bool(q1) and q1[0].get("total_calls")==2,"N5 配额拒绝不消耗 total_calls(仍为2)",q1)
        # search/tool_info 过滤
        c,r=km(A.port,"kernel/search",{"query":"echo"},H); tx=json.dumps(r,ensure_ascii=False); rep("t_echo" in tx,"N6 无 ns 时 search 仍可见 t_echo",r)
        c,r=km(A.port,"kernel/search",{"query":"echo"},dict(H,**{"X-Lemon-Namespace":"q1"})); tx=json.dumps(r,ensure_ascii=False)
        rep("t_echo" not in tx,"N7 q1 只 allow t_cat → search 过滤掉 t_echo",tx[:300])
        c,r=km(A.port,"kernel/tool_info",{"name":"t_echo"},dict(H,**{"X-Lemon-Namespace":"q1"})); res=r.get("result") or {}
        rep(res.get("found") is False and res.get("denied") is True,"N8 q1 下 tool_info t_echo → found=false denied=true",r)
        c,r=km(A.port,"kernel/tool_info",{"name":"t_cat"},dict(H,**{"X-Lemon-Namespace":"q1"})); res=r.get("result") or {}
        rep(res.get("found") is True and res.get("denied") is not True,"N8b q1 下 tool_info t_cat → found=true",r)
        # audit verify/head/anchor
        c,d=jget(A.port,"/audit/head",H); rep(c==200 and d.get("last_seq",0)>=1 and len(d.get("last_hash",""))==64,"A1 /audit/head 返回 last_seq/last_hash",d)
        hseq=d.get("last_seq"); hhash=d.get("last_hash")
        c,v=jget(A.port,"/audit/verify?expect_seq=%s&expect_hash=%s"%(hseq,hhash),H)
        rep(c==200 and v.get("valid") is True and v.get("anchored") is True and v.get("expect_ok") is True,"A2 verify 外部锚点匹配 valid",v)
        c,v=jget(A.port,"/audit/verify?expect_seq=999999",H); rep(c==200 and v.get("valid") is False and v.get("reason_code")=="anchor_mismatch","A3 expect_seq 不匹配 anchor_mismatch",v)
        c,v=jget(A.port,"/audit/verify?expect_hash="+"0"*64,H); rep(v.get("valid") is False and v.get("reason_code")=="anchor_mismatch","A3b expect_hash 不匹配 anchor_mismatch",v)
        c,v=jget(A.port,"/audit/verify?expect_seq=abc",H); rep((v or {}).get("ok") is False,"A3c 非法 expect_seq 拒绝",v)
        c,r=km(A.port,"kernel/audit",{"action":"head"},H); rep((r.get("result") or {}).get("last_seq")==hseq,"A4 kernel/audit head 一致",r)
        c,r=km(A.port,"kernel/audit",{"action":"verify","expect_seq":hseq,"expect_hash":hhash},H); rep((r.get("result") or {}).get("valid") is True,"A4b kernel/audit verify 锚点一致",r)
        c,d=jget(A.port,"/audit/verify",H)
        rep(d.get("records",0)>=1 and d.get("verified")==d.get("records"),"A5 verify 后 verified==records",d)
        # 权限 0600
        apath=os.path.join(tmp,"logs","l1_audit.jsonl"); wpath=os.path.join(tmp,"logs","watch_audit.jsonl")
        rep(stat.S_IMODE(os.stat(apath).st_mode)==0o600,"A6 l1_audit.jsonl 权限 0600",oct(os.stat(apath).st_mode))
        # ===== S2: 来源绑定 namespace 强制 =====
        tmp2=tempfile.mkdtemp(prefix="lemon_v121b_"); mkdirs(tmp2); port2=A.port+1
        p2,hd2=start(port2,{"LEMON_L1_ADMIN_TOKEN":AT,"LEMON_L1_CLIENT_TOKENS":"agent-7=tok7,evil=tokevil","LEMON_L1_SOURCE_AUTH":"1","LEMON_L1_NS_BINDINGS":"agent-7=safe","LEMON_L1_DEFAULT_NS":"defns"},tmp2)
        c,r=km(port2,"kernel/namespace",{"action":"create","name":"safe","max_class":"readwrite","allow":"t_cat,t_big","quota_calls":5},H)
        c,r=km(port2,"kernel/namespace",{"action":"create","name":"defns","max_class":"readonly"},H)
        c,r=km(port2,"kernel/namespace",{"action":"create","name":"evilns","max_class":"readwrite","allow":"t_echo"},H)
        c,r=call(port2,"t_echo",{},dict(H7,**{"X-Lemon-Client":"evil","X-Lemon-Namespace":"evilns"})); rep((r.get("result") or {}).get("isError") is True,"NB1 绑定优先：agent-7 伪造 evil/evilns 仍按 safe 拒 t_echo",r)
        au=last_audit(tmp2); src=au.get("source") or {}
        rep(src.get("client")=="agent-7" and src.get("namespace")=="safe","NB1b 审计归属 agent-7 + namespace=safe",src)
        c,r=call(port2,"t_echo",{},dict(H7,**{"X-Lemon-Namespace":"safe"})); rep((r.get("result") or {}).get("isError") is True,"NB2 safe 不允许 t_echo 被拒",r)
        c,r=call(port2,"t_cat",{},dict(H7,**{"X-Lemon-Namespace":"ghost"})); rep(not (r.get("result") or {}).get("isError"),"NB3 忽略伪造 ghost 头，按绑定 safe 放行 t_cat",r)
        c,r=km(port2,"kernel/capability",{"action":"status"},H); src=(r.get("result") or {}).get("request_source") or {}
        rep(src.get("client")=="admin" and src.get("namespace")=="defns","NB4 admin 未绑定 → 落 DEFAULT_NS=defns",src)
        # watch audit 0600 + atcb 字段
        time.sleep(0.6); c,w=jget(port2,"/watch")
        obs=(w.get("observer") or {})
        rep(obs.get("kills")==0 and (w.get("bpf") or {}).get("atcb",{}).get("evictions_total",0)==0,"W1 watch 运行 kills=0 evictions=0",w.get("bpf"))
        if os.path.exists(wpath): rep(stat.S_IMODE(os.stat(wpath).st_mode)==0o600,"W2 watch_audit 0600",oct(os.stat(wpath).st_mode))
        else: rep(False,"W2 watch_audit 存在",wpath)
    finally:
        for p in (p1,p2):
            if p:
                p.terminate()
                try: p.wait(timeout=3)
                except Exception: p.kill()
    print("== V120 NEW RESULT: PASS=%d FAIL=%d"%tuple(PASS))
    if FAILS: print("FAILED:", "; ".join(FAILS))
    print("tmp:", tmp)
    return 1 if FAILS else 0
if __name__=="__main__": sys.exit(main())
