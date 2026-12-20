#!/usr/bin/env python3
import json,time
from http.client import HTTPConnection
PORT=8899; P=[0,0]; F=[]; OUT=[]
PROBE="/data/local/tmp/sbx_probe_v127"
H={"Authorization":"Bearer ADMINV128SHADOW"}; HC={"Authorization":"Bearer CLIENTV128SHADOW"}; HR={"Authorization":"Bearer READONLYV128SHADOW"}
RID=[0]
def rep(ok,name,detail=""):
    P[0 if ok else 1]+=1; OUT.append(("PASS" if ok else "FAIL")+" "+name+" | "+str(detail)[:500]); print(OUT[-1],flush=True)
    if not ok: F.append(name)
def req(method,path,body=None,headers=None):
    c=HTTPConnection("127.0.0.1",PORT,timeout=30); h=dict(headers or {})
    if body is not None:
        if not isinstance(body,(str,bytes)): body=json.dumps(body)
        if isinstance(body,str): body=body.encode()
        h.setdefault("Content-Type","application/json")
    try:
        c.request(method,path,body=body,headers=h); r=c.getresponse(); d=r.read(); c.close(); return r.status,(json.loads(d) if d else None)
    except Exception as e: return 0,{"_err":str(e)}
def mcp(method,params=None,headers=None):
    RID[0]+=1
    return req("POST","/mcp",{"jsonrpc":"2.0","id":RID[0],"method":method,"params":params or {}},headers)
def call(name,args,headers=None):
    t0=time.time(); code,j=mcp("tools/call",{"name":name,"arguments":args},headers); dt=time.time()-t0
    try: return code,j.get("result",{}).get("content",[{}])[0].get("text",""),j.get("result",{}).get("isError",False),j,dt
    except Exception: return code,json.dumps(j,ensure_ascii=False),False,j,dt
c,v=req("GET","/version"); rep(v.get("version")=="1.28.0","S1 version 1.28.0",v)
c,sb=req("GET","/sandbox",headers=H); rp=(sb or {}).get("role_policy") or {}
rep(sb.get("mode")=="off" and sb.get("enabled") is False and rp.get("client_mode")=="standard" and rp.get("readonly_mode")=="standard","S2 base off + role_policy client/readonly standard",sb)
c,r=mcp("kernel/sandbox",{"action":"status"},H); rep((r.get("result") or {}).get("role_policy",{}).get("client_mode")=="standard","S3 sandbox status via admin",r)
# admin off
c,t,e,j,dt=call("get_status_ro",{"cmd":"id -u"},H); rep(t.strip().split()[-1]=="0","A1 admin off runs root",t)
c,sb0=req("GET","/sandbox",headers=H); sp0=((sb0 or {}).get("counters") or {}).get("spawns",0)
rep(sp0==0,"A2 admin off no sandbox spawn",sp0)
# client standard read-only
c,t,e,j,dt=call("get_status_ro",{"cmd":"echo client_ok; ls /proc | wc -l"},HC); rep("client_ok" in t and not e,"C1 client normal read-only call works",t)
c,t,e,j,dt=call("get_status_ro",{"cmd":PROBE+" rlim"},HC); rep("cpu=10 as_mb=16384 data_mb=4096" in t and "nproc=16" not in t,"C2 client standard rlimits (cpu=10 as=16384 data=4096, nproc/nofile inherited)",t)
c,t,e,j,dt=call("get_status_ro",{"cmd":"cat /proc/self/status | grep Seccomp; id -u"},HC); rep("Seccomp:" in t and t.strip().split()[-1]=="0","C3 standard root+seccomp off",t)
c,t,e,j,dt=call("get_status_ro",{"cmd":PROBE+" socket"},HC); rep("socket_ok" in t,"C4 standard allows socket (not strict)",t)
c,t,e,j,dt=call("get_status_ro",{"cmd":PROBE+" mem 5000"},HC); rep(("malloc_ok" not in t) or e,"C5 standard 5GB touched malloc blocked by DATA cap (standard data=4096MB)",(e,t[:180]))
c,t,e,j,dt=call("get_status_ro",{"cmd":PROBE+" mem 32"},HC); rep("mallock" not in t and "malloc_ok" in t and "touched=1" in t,"C6 standard 32MB touched malloc allowed",t)
c,sb1=req("GET","/sandbox",headers=H); ct=sb1.get("counters") or {}; rep(ct.get("spawns",0)>=6 and ct.get("prepared",0)>=6,"C7 spawns/prepared increased",ct)
# readonly standard
c,t,e,j,dt=call("get_status_ro",{"cmd":"echo ro_ok"},HR); rep("ro_ok" in t and not e,"R1 readonly normal call works",t)
# tool override strict
c,r=mcp("kernel/sandbox",{"action":"set","tool_overrides":"get_status_ro:strict"},H); rep((r.get("result") or {}).get("role_policy",{}).get("tool_overrides")=="get_status_ro:strict","O1 set per-tool strict override",r)
c,t,e,j,dt=call("get_status_ro",{"cmd":PROBE+" rlim"},HC); rep("cpu=2 as_mb=16384 data_mb=64 nproc=16 nofile=64 fsize_mb=16" in t,"O2 strict rlimits applied to override tool",t)
c,t,e,j,dt=call("get_status_ro",{"cmd":"id -u"},HC); rep(t.strip().split()[-1]=="65534","O3 strict uid drop 65534",t)
c,t,e,j,dt=call("get_status_ro",{"cmd":PROBE+" socket"},HC); rep("socket_fail" in t and "errno=1" in t,"O4 strict seccomp net blocks socket",t)
c,t,e,j,dt=call("get_status_ro",{"cmd":PROBE+" mem 1024"},HC); rep(("malloc_ok" not in t) or e,"O5 strict 1GB touched malloc blocked",(e,t[:180]))
c,r=mcp("kernel/sandbox",{"action":"set","tool_overrides":""},H)
# reset quarantine state just in case
mcp("kernel/l2",{"action":"unquarantine","session":"qtest_v128"},H)
# L2 observe then enforce, deny before whitelist
c,r=mcp("kernel/l2",{"action":"set_enforce","enabled":0},H); rep((r.get("result") or {}).get("enabled") is False,"L1 observe-only baseline",r)
c,t,e,j,dt=call("file_write_text",{"x":1},HC); rep(e and "read-only whitelist" in t,"L2 observe: whitelist still blocks",t)
c,l2=req("GET","/l2/enforce",headers=H); rules={x.get("id"):x for x in (l2 or {}).get("rules",[])}; rep(rules.get("opencap_sensitive",{}).get("hits",0)>=1 and (l2.get("counters") or {}).get("observe",0)>=1,"L3 observe hit counted",l2.get("counters"))
c,r=mcp("kernel/l2",{"action":"set_enforce","enabled":1},H); rep((r.get("result") or {}).get("enabled") is True,"L4 enforce on",r)
c,t,e,j,dt=call("file_write_text",{"x":1},HC); rep(e and "opencap_sensitive" in t and "action=deny" in t,"L5 enforce deny hits before whitelist (policy_deny)",t)
c,l2=req("GET","/l2/enforce",headers=H); rules={x.get("id"):x for x in (l2 or {}).get("rules",[])}; ct=l2.get("counters") or {}
rep(rules.get("opencap_sensitive",{}).get("actions_taken",0)>=1 and ct.get("applied",0)>=1 and ct.get("denied",0)>=1,"L6 rule actions + counters",(rules.get("opencap_sensitive"),ct))
# quarantine via method cap_deny
HS={"Authorization":"Bearer CLIENTV128SHADOW","X-Lemon-Session":"qtest_v128"}
c,r=mcp("kernel/shell",{},HS); er=(r.get("error") or {}); rep(er.get("code")==-32003 and "quarantine_session" in er.get("message",""),"Q1 method cap_deny quarantine_session real trigger",r)
c,l2=req("GET","/l2/enforce",headers=H); rep("qtest_v128" in (l2 or {}).get("quarantined",[]) and (l2.get("counters") or {}).get("quarantined",0)>=1,"Q2 session quarantined + counter",l2.get("quarantined"))
c,t,e,j,dt=call("get_status_ro",{"cmd":"echo nope"},HS); rep(e and "quarantine_session" in t,"Q3 subsequent call denied quarantine_session chain",t)
c,l2=req("GET","/l2/enforce",headers=H); rep((l2.get("counters") or {}).get("denied",0)>=3,"Q4 quarantine denial counted",l2.get("counters"))
c,r=mcp("kernel/l2",{"action":"unquarantine","session":"qtest_v128"},H); rep(len(((r.get("result") or {}).get("quarantined")) or [])==0,"Q5 unquarantine",r)
c,t,e,j,dt=call("get_status_ro",{"cmd":"echo afterq"},HS); rep("afterq" in t and not e,"Q6 post-unquarantine works",t)
# audit chain/reasons and /metrics l2exec
c,m=req("GET","/metrics",headers=H); l1=(m or {}).get("l1") or {}; w=(m or {}).get("watch") or {}
l2m = w.get("l2exec") if isinstance(w,dict) and "l2exec" in w else (l1.get("l2exec") if isinstance(l1,dict) else None)
rep(isinstance(l2m,dict) and l2m.get("hits",0)>=4 and l2m.get("denied",0)>=3,"M1 metrics expose l2exec hits/denied",l2m)
c,av=req("GET","/audit/verify",headers=H); rep((av or {}).get("ok") is True and (av or {}).get("valid") is True,"AU1 audit chain valid",av)
al=open("/data/小柠檬资源/_tmp_lc/v128/shadow/audit.jsonl",encoding="utf-8",errors="ignore").read()
rep("policy_deny" in al and "policy_quarantine_session" in al and "quarantine_session" in al and "l2_policy_observe" in al,"AU2 audit reason chain present")
# rollback all to off (client default) and observe-only? keep enforce for test? reset clean
c,r=mcp("kernel/sandbox",{"action":"set","mode":"off","client_mode":"off","readonly_mode":"off","tool_overrides":""},H)
c,sb2=req("GET","/sandbox",headers=H); rep((sb2.get("role_policy") or {}).get("client_mode")=="off" and sb2.get("mode")=="off","RB1 rollback client/readonly off",sb2.get("role_policy"))
c,t,e,j,dt=call("get_status_ro",{"cmd":"echo rbok"},HC); rep("rbok" in t and not e,"RB2 rollback client works",t)
print("RESULT PASS=%d FAIL=%d"%(P[0],P[1]),flush=True)
if F: print("FAILED: "+", ".join(F),flush=True)
