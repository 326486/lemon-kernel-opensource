#!/usr/bin/env python3
import json,time,urllib.request,os
B="http://127.0.0.1:8899"; ADM={"Authorization":"Bearer adm-v125"}; DEV={"Authorization":"Bearer tokdev125","X-Lemon-Session":"sess-dev"}
P=0;F=0
def out(ok,name,detail=""):
    global P,F
    print(("PASS " if ok else "FAIL ")+name+(" | "+str(detail)[:200] if not ok else ""))
    if ok:P+=1
    else:F+=1
def call_raw(method,path,body=None,headers=None):
    data=None
    if body is not None: data=json.dumps(body).encode()
    h=dict(headers or {}); 
    if data: h.setdefault("Content-Type","application/json")
    r=urllib.request.Request(B+path,data=data,headers=h,method=method)
    try:
        with urllib.request.urlopen(r,timeout=10) as x: return x.status,json.loads(x.read() or b'{}')
    except Exception as e:
        try: return e.code,json.loads(e.read() or b'{}')
        except Exception: return 0,{"_err":str(e)}
def mcp(m,params=None,headers=None):
    return call_raw("POST","/mcp",{"jsonrpc":"2.0","id":1,"method":m,"params":params or {}},headers)
def call(tool,headers): return mcp("tools/call",{"name":tool,"arguments":{}},headers)
def l2(act,hdrs,**kw):
    d={"action":act}; d.update(kw); c,j=mcp("kernel/l2",d,hdrs); return c,j
def res(j):
    r=j.get("result",j); return r
c,j=call_raw("GET","/l2/enforce"); ej=res(j)
out(c==200 and ej.get("enabled") is False and len(ej.get("rules",[]))>=3,"shadow default observe-only",ej)
# observe hit: call t_cat as dev (RO whitelist)
c,j=call("t_cat",DEV); txt=json.dumps(j); out("[exit=0]" in txt,"shadow observe allows t_cat",txt)
c,j=call("tx_exec",ADM); c,j=call_raw("GET","/l2/enforce"); ej=res(j); out(ej["counters"]["observe"]>=1 and ej["counters"]["applied"]==0,"shadow observe counter on default rule",ej["counters"])
# deny
c,j=l2("set_rule",ADM,id="r_cat_deny",tool="t_cat",rule_action="deny"); c,j=l2("set_enforce",ADM,enabled=1)
c,j=call("t_cat",DEV); txt=json.dumps(j); out("l2 policy r_cat_deny" in txt and "deny" in txt,"shadow deny blocks",txt)
# throttle
c,j=l2("set_rule",ADM,id="r_cat_thr",tool="t_cat",rule_action="throttle"); c,j=l2("del_rule",ADM,id="r_cat_deny")
c,j=call("t_cat",DEV); t1=json.dumps(j); out("throttle" in t1,"shadow throttle hit1",t1)
c,j=call("t_cat",DEV); t2=json.dumps(j); out("throttled" in t2,"shadow throttle window hit2",t2)
c,j=l2("unthrottle",ADM,session="sess-dev"); c,j=l2("del_rule",ADM,id="r_cat_thr")
# quarantine
c,j=l2("set_rule",ADM,id="r_cat_q",tool="t_cat",rule_action="quarantine_session")
c,j=call("t_cat",DEV); out("quarantine_session" in json.dumps(j),"shadow quarantine first",j)
c,j=l2("del_rule",ADM,id="r_cat_q"); c,j=call("t_cat",DEV); out("quarantine_session active" in json.dumps(j),"shadow quarantined blocks",j)
c,j=call_raw("GET","/l2/enforce"); ctr_pre=res(j)["counters"]; out(ctr_pre.get("throttled",0)>=1 and ctr_pre.get("throttle_denied",0)>=1 and ctr_pre.get("quarantined",0)>=1 and ctr_pre.get("denied",0)>=4,"counters pre-restart",ctr_pre)
# supervisor crash auto restart while quarantined & enforce rules persist
pid=int(open("/data/小柠檬资源/_tmp_lc/v125/shadow/shadow.pid").read().strip())
os.kill(pid,9); time.sleep(6)
npid=int(open("/data/小柠檬资源/_tmp_lc/v125/shadow/shadow.pid").read().strip())
out(npid!=pid and npid>0,"supervisor auto-restart %d->%d"%(pid,npid),(pid,npid))
for _ in range(30):
    c,j=call_raw("GET","/healthz")
    if c==200: break
    time.sleep(0.3)
c,j=call_raw("GET","/l2/enforce"); ej=res(j)
out(ej.get("enabled") is True and "sess-dev" in ej.get("quarantined",[]),"persistence enforce+quarantine after restart",ej)
c,j=call("t_cat",DEV); out("quarantine_session active" in json.dumps(j),"quarantined still blocks after restart",j)
c,j=l2("unquarantine",ADM,session="sess-dev")
c,j=l2("set_rule",ADM,id="r_cat_rev",tool="t_cat",rule_action="revoke")
c,j=call("t_cat",DEV); out("revoke" in json.dumps(j),"shadow revoke action",j)
c,j=call("t_cat",DEV); out("unauthorized" in json.dumps(j),"shadow revoked token rejected after action",j)
c,j=call_raw("GET","/audit/verify"); v=res(j); out(v.get("ok") is True or v.get("valid")==v.get("total"),"audit chain verify after actions",v)
c,j=call_raw("GET","/l2/enforce"); ej=res(j); ctr=ej["counters"]; out(ctr.get("denied",0)>=2 and ctr.get("revoked",0)>=1,"counters final (post-restart)",ctr)
out(ctr.get("kills",0)==0,"kills=0",ctr)
print("== SHADOW L2 RESULT: PASS=%d FAIL=%d =="%(P,F))
