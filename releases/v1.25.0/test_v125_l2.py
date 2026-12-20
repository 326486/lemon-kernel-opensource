#!/usr/bin/env python3
import argparse,json,os,shutil,subprocess,tempfile,time
from http.client import HTTPConnection
HERE=os.path.dirname(os.path.abspath(__file__)); FX=os.path.join(HERE,"_fix1140")
ap=argparse.ArgumentParser(); ap.add_argument("--bin",default=os.path.join(FX,"lemoncore_v125")); ap.add_argument("--port",type=int,default=19925); A=ap.parse_args()
P=[0,0]; F=[]
def rep(ok,name,detail=""):
    P[0 if ok else 1]+=1; print(("  PASS  " if ok else "  FAIL  ")+name+((" | "+str(detail)[:400]) if detail and not ok else ""))
    if not ok: F.append(name)
def req(method,path,body=None,headers=None):
    c=HTTPConnection("127.0.0.1",A.port,timeout=10); h=dict(headers or {})
    if body is not None:
        if not isinstance(body,(str,bytes)): body=json.dumps(body)
        if isinstance(body,str): body=body.encode()
        h.setdefault("Content-Type","application/json")
    c.request(method,path,body=body,headers=h); r=c.getresponse(); d=r.read(); c.close(); return r.status, (json.loads(d) if d else None)
def jget(p):
    try: return req("GET",p)
    except Exception as e: return 0,{"_err":str(e)}
RID=[0]
def mcp(method,params=None,headers=None):
    RID[0]+=1; return req("POST","/mcp",{"jsonrpc":"2.0","id":RID[0],"method":method,"params":params or {}},headers)
def call(tool,headers=None,args=None): return mcp("tools/call",{"name":tool,"arguments":args or {}},headers)
def km(act,headers=None,**kw):
    d={"action":act}; d.update(kw); c,j=mcp("kernel/l2",d,headers); return c,j

def main():
    tmp=tempfile.mkdtemp(prefix="lemon_l2exec_"); plug=os.path.join(tmp,"plugins"); os.makedirs(plug); legacy=os.path.join(tmp,"legacy"); os.makedirs(legacy)
    for fn in os.listdir(os.path.join(FX,"plugins")): shutil.copy(os.path.join(FX,"plugins",fn),plug)
    for d in ("mem","tasks","logs","state"): os.makedirs(os.path.join(tmp,d),exist_ok=True)
    af=os.path.join(tmp,"state",".l1_admin_token"); open(af,"w").write("adm-v125\n"); os.chmod(af,0o600)
    cf=os.path.join(tmp,"state",".l1_client_tokens"); open(cf,"w").write("dev=tokdev125\nother=tokother125\n"); os.chmod(cf,0o600)
    audit=os.path.join(tmp,"logs","l1_audit.jsonl")
    env=dict(os.environ); env.update({"LEMON_PLUGIN_DIR":plug,"LEMON_LEGACY_DIR":legacy,"LEMON_MEM_DIR":os.path.join(tmp,"mem"),"LEMON_TASKS_DIR":os.path.join(tmp,"tasks"),"LEMON_LOG_DIR":os.path.join(tmp,"logs"),"LEMON_BLTIN":"0","LEMON_EXECD":"0","LEMON_WATCH_INTERVAL_MS":"500","LEMON_WATCH_BPF":"0","LEMON_ATCB_EXIT_RETAIN_MS":"0","LEMON_WATCH_AUDIT":os.path.join(tmp,"logs","watch_audit.jsonl"),"LEMON_L1_AUDIT":audit,"LEMON_STATE_DIR":os.path.join(tmp,"state"),"LEMON_L1_ADMIN_FILE":af,"LEMON_L1_CLIENT_TOKENS_FILE":cf,"LEMON_L1_SOURCE_AUTH":"1","LEMON_CAP_ENFORCE":"1","LEMON_CAP_DEFAULT":"readonly"})
    logf=open(os.path.join(tmp,"server.err"),"wb"); srv=subprocess.Popen([A.bin,str(A.port),"8790","0"],env=env,stdout=subprocess.DEVNULL,stderr=logf)
    try:
        for _ in range(100):
            c,d=jget("/healthz")
            if c==200 and d and d.get("status")=="ok": break
            time.sleep(0.05)
        hd=d; rep(hd.get("version")=="1.25.0","S1 version 1.25.0",hd)
        adm={"Authorization":"Bearer adm-v125"}; dev={"Authorization":"Bearer tokdev125","X-Lemon-Session":"sess-dev"}
        c,j=jget("/l2/enforce"); rep(c==200 and j.get("enabled") is False and j.get("mode")=="observe-only","S2 default observe-only",j)
        rep(len(j.get("rules",[]))>=3,"S2b default rules seeded",j)
        # O1 observe: default rule exec_orphan matches tx_exec (admin)
        c,j=call("t_echo",adm); c0,j0=call("t_echo",dev)
        c,j=mcp("tools/call",{"name":"tx_exec","arguments":{"cmd":"echo hi"}},adm); txt=json.dumps(j,ensure_ascii=False)
        c,j=jget("/l2/enforce"); rep(j["counters"]["observe"]>=1 and j["counters"]["applied"]==0,"O1 observe hit does not block",j)
        # D1 deny enforce: rule on t_cat action deny, enable
        c,j=km("set_rule",adm,id="r_cat_deny",tool="t_cat",rule_action="deny"); rep(c==200 and any(r["id"]=="r_cat_deny" for r in j.get("result",{}).get("rules",[])),"D0 set_rule deny",j)
        c,j=km("set_enforce",adm,enabled=1); rep(j.get("result",{}).get("enabled") is True,"D0b enforce on",j)
        c,j=call("t_cat",dev); txt=json.dumps(j,ensure_ascii=False); rep("l2 policy r_cat_deny" in txt and "action=deny" in txt,"D1 deny blocks",txt)
        c,m=jget("/metrics"); le=m.get("l1",{}).get("l2exec",m.get("l2exec",{})); rep(le.get("denied",0)>=1 and le.get("applied",0)>=1,"D2 metrics counters",le)
        c,ej=jget("/l2/enforce"); rep(ej["counters"]["denied"]>=1,"D3 query counters",ej["counters"])
        # T1 throttle
        c,j=km("set_rule",adm,id="r_cat_thr",tool="t_cat",rule_action="throttle"); c,j=km("del_rule",adm,id="r_cat_deny")
        c,j=call("t_cat",dev); txt=json.dumps(j,ensure_ascii=False); rep("throttle" in txt,"T1 throttle blocks first hit",txt)
        c,j=call("t_cat",dev); txt=json.dumps(j,ensure_ascii=False); rep("throttled" in txt and "retry_after_ms" in txt,"T2 throttle window blocks second",txt)
        c,ej=jget("/l2/enforce"); rep(ej["counters"]["throttled"]>=1 and ej["counters"]["throttle_denied"]>=1,"T3 throttle counters",ej["counters"])
        c,j=km("unthrottle",adm,session="sess-dev"); c,j=km("del_rule",adm,id="r_cat_thr")
        # Q1 quarantine_session
        c,j=km("set_rule",adm,id="r_cat_q",tool="t_cat",rule_action="quarantine_session")
        c,j=call("t_cat",dev); txt=json.dumps(j,ensure_ascii=False); rep("quarantine_session" in txt,"Q1 first hit quarantines",txt)
        c,ej=jget("/l2/enforce"); rep("sess-dev" in ej.get("quarantined",[]),"Q2 session listed",ej)
        c,j=km("del_rule",adm,id="r_cat_q")
        c,j=call("t_cat",dev); txt=json.dumps(j,ensure_ascii=False); rep("quarantine_session active" in txt,"Q3 quarantined blocks even after rule removed",txt)
        c,j=km("unquarantine",adm,session="sess-dev"); c,j=call("t_cat",dev); rep("hello" in json.dumps(j,ensure_ascii=False) or "ok" in json.dumps(j,ensure_ascii=False) or not json.loads(json.dumps(j)).get("result",{}).get("isError",False),"Q4 unquarantine restores",j)
        # R1 revoke client token
        c,j=km("set_rule",adm,id="r_cat_rev",tool="t_cat",rule_action="revoke")
        c,j=call("t_cat",dev); txt=json.dumps(j,ensure_ascii=False); rep("revoke" in txt and "tokdev" not in txt,"R1 revoke blocks",txt)
        c,j=call("t_cat",dev); rep(c==401 or (isinstance(j,dict) and (j.get("error") or "unauthorized" in json.dumps(j))),"R2 revoked token rejected",(c,str(j)[:200]))
        # audit check
        lines=[json.loads(l) for l in open(audit) if l.strip()]
        kinds=[x.get("kind") for x in lines]; reasons=[x.get("reason") for x in lines]
        rep("l2_enforce" in kinds and "policy_deny" in reasons and "policy_revoke" in reasons and "policy_quarantine_session" in reasons,"A1 audit records l2_enforce types/reasons",(len(lines),set(kinds),set(reasons)))
        # S1 restart persistence: reload config enforce=1 & quarantine? add quar again and restart
        c,j=km("unquarantine",adm,session="sess-dev") if False else (0,None)
        c,j=km("set_rule",adm,id="r_persist",tool="t_echo",rule_action="deny"); c,j=km("set_enforce",adm,enabled=1)
        srv.terminate(); srv.wait(timeout=5)
        logf2=open(os.path.join(tmp,"server2.err"),"wb"); srv=subprocess.Popen([A.bin,str(A.port),"8790","0"],env=env,stdout=subprocess.DEVNULL,stderr=logf2)
        for _ in range(100):
            c,d=jget("/healthz")
            if c==200 and d and d.get("status")=="ok": break
            time.sleep(0.05)
        c,ej=jget("/l2/enforce"); ids=[r["id"] for r in ej.get("rules",[])]; rep(ej.get("enabled") is True and "r_persist" in ids,"P1 enforce/rules persisted after restart",ej)
        c,j=call("t_echo",adm); txt=json.dumps(j,ensure_ascii=False); rep("r_persist" in txt and "deny" in txt,"P2 persisted rule enforced after restart",txt)
        # kills 0 always
        c,m=jget("/metrics"); le=m.get("l1",{}).get("l2exec",{}); rep(le.get("kills",0)==0,"K1 kills=0",le)
        print("== L2EXEC RESULT: PASS=%d FAIL=%d =="%(P[0],P[1]))
    finally:
        try: srv.terminate(); srv.wait(timeout=3)
        except Exception: pass
if __name__=="__main__": main()
