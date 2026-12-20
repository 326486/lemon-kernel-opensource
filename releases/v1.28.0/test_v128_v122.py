#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v1.28.0 验收：L2 事件策略开关/环、ATCB 收敛字段、token 生命周期/只读分离、配额观测面板"""
import argparse, hashlib, json, os, shutil, stat, subprocess, sys, tempfile, threading, time
from http.client import HTTPConnection
HERE=os.path.dirname(os.path.abspath(__file__)); FX=os.path.join(HERE,"_fix1140")
ap=argparse.ArgumentParser(); ap.add_argument("--bin",default=os.path.join(FX,"lemoncore_v128")); ap.add_argument("--port",type=int,default=19690)
A=ap.parse_args(); PASS=[0,0]; FAILS=[]
def rep(ok,name,detail=""):
    PASS[0 if ok else 1]+=1; print(("  PASS  " if ok else "  FAIL  ")+name+(("  | "+str(detail)[:400]) if detail and not ok else ""))
    if not ok: FAILS.append(name)
def req(port,method,path,body=None,headers=None):
    c=HTTPConnection("127.0.0.1",port,timeout=15); h=dict(headers or {})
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
def is_err(r): return bool((r.get("result") or {}).get("isError")) or "error" in r
def wait_health(port):
    for _ in range(120):
        c,d=jget(port,"/healthz")
        if c==200 and d and d.get("status")=="ok": return d
        time.sleep(0.05)
    return {}
def mkdirs(tmp):
    plug=os.path.join(tmp,"plugins"); os.makedirs(plug)
    for fn in os.listdir(os.path.join(FX,"plugins")):
        if fn.endswith(".json"): shutil.copy(os.path.join(FX,"plugins",fn),plug)
    for d in ("legacy","mem","tasks","logs","state"): os.makedirs(os.path.join(tmp,d),exist_ok=True)
def start(port,extras,tmp):
    env=dict(os.environ); env.update({"LEMON_PLUGIN_DIR":os.path.join(tmp,"plugins"),"LEMON_LEGACY_DIR":os.path.join(tmp,"legacy"),"LEMON_MEM_DIR":os.path.join(tmp,"mem"),"LEMON_TASKS_DIR":os.path.join(tmp,"tasks"),"LEMON_BLTIN":"0","LEMON_EXECD":"0","LEMON_WATCH_INTERVAL_MS":"150","LEMON_WATCH_BPF":"0","LEMON_WATCH_AUDIT":os.path.join(tmp,"logs","watch_audit.jsonl"),"LEMON_L1_AUDIT":os.path.join(tmp,"logs","l1_audit.jsonl"),"LEMON_STATE_DIR":os.path.join(tmp,"state")}); env.update(extras)
    logf=open(os.path.join(tmp,"server.err"),"ab"); p=subprocess.Popen([A.bin,str(port),"8790","0"],env=env,stdout=subprocess.DEVNULL,stderr=logf)
    return p,wait_health(port)
def audits(tmp):
    out=[]
    try:
        for x in open(os.path.join(tmp,"logs","l1_audit.jsonl"),encoding="utf-8"):
            if x.strip(): out.append(json.loads(x))
    except Exception: pass
    return out
def watches(tmp):
    out=[]
    try:
        for x in open(os.path.join(tmp,"logs","watch_audit.jsonl"),encoding="utf-8"):
            if x.strip(): out.append(json.loads(x))
    except Exception: pass
    return out
def main():
    p=None; tmp=tempfile.mkdtemp(prefix="lemon_v122_"); mkdirs(tmp)
    open(os.path.join(tmp,"plugins","t_hold.json"),"w").write(json.dumps({"name":"t_hold","cat":"test","desc":"hold 0.6s","cmd":"sleep 0.6; echo hold"}))
    AT="admintok_v122"; H={"Authorization":"Bearer "+AT}; Tcl={"Authorization":"Bearer tokclient"}; Tro={"Authorization":"Bearer rotok1"}
    af=os.path.join(tmp,"admin.tok"); cf=os.path.join(tmp,"client.tok")
    open(af,"w").write(AT+"\n"); os.chmod(af,0o600)
    open(cf,"w").write("readonly:ro=tokro\nreadonly:ro2=rotok1\ncl=tokclient\n"); os.chmod(cf,0o600)
    try:
        p,hd=start(A.port,{"LEMON_L1_ADMIN_FILE":af,"LEMON_L1_CLIENT_TOKENS_FILE":cf,"LEMON_L1_SOURCE_AUTH":"1","LEMON_CAP_ENFORCE":"1","LEMON_CAP_DEFAULT":"readonly","LEMON_ATCB_EXIT_RETAIN_MS":"200","LEMON_ATCB_FLAGGED_MS":"500","LEMON_L2_POLICY":"0x1E0"},tmp)
        rep(hd.get("version")=="1.28.0","S1 version=1.28.0",hd)
        c,d=jget(A.port,"/watch")
        rep(c==200 and isinstance(d.get("l2"),dict) and d["l2"].get("enabled") is True and d["l2"].get("mask")==0x1E0,"L1 /watch l2 policy 默认 observe-only/默认 mask",d.get("l2"))
        at=(d.get("bpf") or {}).get("atcb") or d.get("atcb") or {}
        rep(all(k in at for k in ("flagged_stale","zombie_reaped","orphan_cleaned","recon_checks","recon_mismatch","flagged_threshold_ms")) and at.get("flagged_threshold_ms")==500,"A1 ATCB 收敛字段与 flagged 阈值",at)
        c,m=jget(A.port,"/metrics",H); l1=(m or {}).get("l1") or {}
        rep(all(k in l1 for k in ("l2_policy_enabled","l2_policy_mask","l2_events_total","l2_matched","l2_would_freeze","l2_unowned","l2_cap_deny","atcb_flagged_stale","atcb_zombie_reaped","atcb_orphan_cleaned","atcb_recon_checks","atcb_recon_mismatch","auth_revoked_denied")),"M1 /metrics v1.22 字段",[k for k in ("l2_policy_enabled","l2_matched","auth_revoked_denied","atcb_recon_checks") if k not in l1])
        # L2 policy runtime config
        c,r=km(A.port,"kernel/watch",{"action":"set_policy","policy":"exec_unowned,connect_unowned,exec_orphan,opencap_sensitive,exec_cap_deny"},H)
        l2=(r.get("result") or {}).get("l2") or {}
        rep((r.get("result") or {}).get("ok") is True and l2.get("mask")==0xE3 and l2.get("enabled") is True,"L2 kernel/watch set_policy 名称列表生效",r)
        c,r=km(A.port,"kernel/watch",{"action":"set_policy","policy":"all","enabled":False},H); l2=(r.get("result") or {}).get("l2") or {}
        rep(l2.get("enabled") is False and l2.get("mask")==0x1FF,"L3 set_policy all+enabled=false",l2)
        c,r=km(A.port,"kernel/watch",{"action":"set_policy","policy":"all"},H); l2=(r.get("result") or {}).get("l2") or {}
        rep(l2.get("enabled") is True and l2.get("mask")==0x1FF,"L4 set_policy all 恢复 enabled",l2)
        c,r=km(A.port,"kernel/watch",{"action":"set_policy","policy":"bogus_rule"},H)
        rep("error" in r and r.get("error",{}).get("code")==-32602,"L5 set_policy 非法规则拒绝",r)
        c,r=km(A.port,"kernel/watch",{"action":"l2","limit":5},H); l2d=(r.get("result") or {}).get("l2_policy") or {}
        rep((r.get("result") or {}).get("ok") is True and "recent" in l2d and l2d.get("mask")==0x1FF,"L6 /watch action=l2 返回策略与事件环",l2d)
        wa=watches(tmp); rep(any(x.get("kind")=="l2_policy_change" and x.get("to_mask")==0x1FF for x in wa),"L7 set_policy 写 watch_audit l2_policy_change",[x.get("kind") for x in wa][-5:])
        c,d=jget(A.port,"/watch?action=l2")
        rep(c==200 and (d.get("l2_policy") or {}).get("ring_capacity")==128,"L8 HTTP /watch?action=l2",d.get("l2_policy"))
        # source-level L2 wiring
        src=open(os.path.join(HERE,"LemonCore_v122.c"),encoding="utf-8").read()
        rep(all(x in src for x in ['w_l2_on_event("kill"','w_l2_on_event("connect"','w_l2_on_event(counter_off==1?"opencap":label','w_l2_cap_eval_hook','"would_freeze"']),"L9 五类事件接入 L2 且 enforce 只输出 would_freeze", "missing")
        rep("kill(" not in src.split("w_l2_on_event")[1][:4000],"L10 L2 策略路径无 kill 调用（源级）")
        # recon checks increase
        time.sleep(0.8); c,m=jget(A.port,"/metrics",H); l1b=(m or {}).get("l1") or {}
        rep(l1b.get("atcb_recon_checks",0) >= l1.get("atcb_recon_checks",0) and l1b.get("atcb_recon_checks",0) > 0,"A2 ATCB 持续 start_ticks 对账计数增长",(l1.get("atcb_recon_checks"),l1b.get("atcb_recon_checks")))
        # quota panel auth/read-only separation
        c,_=req(A.port,"GET","/quota/panel",None,None); rep(c==401,"P1 /quota/panel 无 token 401",c)
        c,pj=jget(A.port,"/quota/panel",H); rep(c==200 and pj.get("panel")=="quota_scheduler" and "summary" in pj and "rules" in pj and "namespaces" in pj and "leases" in pj,"P2 /quota/panel admin 200 字段齐全",pj)
        c,pj=jget(A.port,"/quota/panel",Tro); rep(c==200,"P3 /quota/panel readonly 可读 200",c)
        c,_=jget(A.port,"/quota/panel",Tcl); rep(c==401,"P4 /quota/panel client token 401（只读角色分离）",c)
        c,r=km(A.port,"kernel/quota",{"action":"set","kind":"client","subject":"cl","per_min":2,"budget_calls":3},H); rep((r.get("result") or {}).get("ok") is True,"P5 设置 client cl 规则",r)
        for i in range(2): call(A.port,"t_cat",{},Tcl)
        c,pj=jget(A.port,"/quota/panel",Tro); rr=next((x for x in pj.get("rules",[]) if x.get("kind")=="client" and x.get("subject")=="cl"),{})
        rep(rr.get("window_calls")==2 and rr.get("per_min_util_x100",0)>0 and rr.get("total_calls")==2,"P6 panel 反映真实命中/利用率",rr)
        c,r=km(A.port,"kernel/quota",{"action":"panel"},Tro); rep((r.get("result") or {}).get("ok") is True and (r.get("result") or {}).get("panel")=="quota_scheduler","P7 MCP kernel/quota panel readonly 允许",r)
        c,r=km(A.port,"kernel/quota",{"action":"set","kind":"client","subject":"x","per_min":1},Tro)
        rep("error" in r and r.get("error",{}).get("code")==-32005,"P8 readonly kernel/quota set 被拒绝 -32005",r)
        # token introspection + isolation
        c,_=jget(A.port,"/tokens",None); rep(c==401,"T1 /tokens 无 token 401",c)
        c,tj=jget(A.port,"/tokens",H); body=json.dumps(tj,ensure_ascii=False)
        names=[x.get("name") for x in (tj or {}).get("tokens",[])]
        rep(c==200 and "ro" in names and "admin" in names and AT not in body and "tokro" not in body and "rotok1" not in body and "tokclient" not in body,"T2 /tokens 仅元数据+指纹不泄露令牌值",names)
        c,tj2=jget(A.port,"/tokens",Tro); rep(c==200 and tj2.get("ok") is True,"T3 /tokens readonly 可读",c)
        c,_=jget(A.port,"/tokens",Tcl); rep(c==401,"T4 /tokens client token 401",c)
        c,r=km(A.port,"kernel/token",{"action":"status"},Tro); rep((r.get("result") or {}).get("ok") is True,"T5 MCP kernel/token readonly status 允许",r)
        c,r=km(A.port,"kernel/token",{"action":"status"},None); rep("error" in r and r.get("error",{}).get("code")==-32005,"T6 kernel/token 无 token -32005",r)
        # rotation/revocation real-time
        open(cf,"w").write("readonly:ro=tokro\nreadonly:ro2=rotok2\ncl=tokclient\n"); os.chmod(cf,0o600)
        c,_=jget(A.port,"/tokens",Tro); rep(c==401,"T7 旧 readonly token 改文件后即时 401 吊销",c)
        c,_=jget(A.port,"/tokens",{"Authorization":"Bearer rotok2"}); rep(c==200,"T8 新 readonly token 即时 200",c)
        c,m=jget(A.port,"/metrics",{"Authorization":"Bearer rotok2"}); l1c=(m or {}).get("l1") or {}
        rep(l1c.get("auth_revoked_denied",0)>=1,"T9 auth_revoked_denied 计数被拒旧令牌",l1c.get("auth_revoked_denied"))
        # invalid insecure mode fail closed
        os.chmod(cf,0o644); c,m=jget(A.port,"/metrics",H); l1d=(m or {}).get("l1") or {}
        rep(l1d.get("auth_client_file")=="insecure_mode","T10 client token 文件非0600 fail-closed",l1d.get("auth_client_file"))
        # HTTP /metrics includes l2 + panel pointer
        rep("quota_denied" in l1d and "l2_matched" in l1d,"T11 /metrics 保持 quota+l2 字段",list(l1d)[:5])
    finally:
        try:
            if p: p.terminate(); p.wait(timeout=5)
        except Exception: pass
        shutil.rmtree(tmp,ignore_errors=True)
    print(f"== V122 COMPAT NEW RESULT: PASS={PASS[0]} FAIL={PASS[1]}")
    if FAILS: print("FAILS:",FAILS)
    return 0 if PASS[1]==0 else 1
if __name__=="__main__": sys.exit(main())
