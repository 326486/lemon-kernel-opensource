#!/usr/bin/env python3
import json,time
from http.client import HTTPConnection
PORT=8899; P=[0,0]; F=[]; OUT=[]
PROBE="/data/local/tmp/sbx_probe_v127"
def rep(ok,name,detail=""):
    P[0 if ok else 1]+=1; OUT.append(("PASS" if ok else "FAIL")+" "+name+" | "+str(detail)[:500]); print(OUT[-1],flush=True)
    if not ok: F.append(name)
def req(method,path,body=None):
    c=HTTPConnection("127.0.0.1",PORT,timeout=25); h={}
    if body is not None:
        if not isinstance(body,(str,bytes)): body=json.dumps(body)
        if isinstance(body,str): body=body.encode()
        h["Content-Type"]="application/json"
    try:
        c.request(method,path,body=body,headers=h); r=c.getresponse(); d=r.read(); c.close(); return r.status,(json.loads(d) if d else None)
    except Exception as e: return 0,{"_err":str(e)}
def call(cmd):
    t0=time.time(); c,j=req("POST","/mcp",{"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"t_sandbox","arguments":{"cmd":cmd}}}); dt=time.time()-t0
    txt=""; err=False
    try:
        txt=j.get("result",{}).get("content",[{}])[0].get("text",""); err=j.get("result",{}).get("isError",False)
    except Exception: txt=json.dumps(j,ensure_ascii=False)
    return c,txt,dt,err,j
c,v=req("GET","/version"); rep(v.get("version")=="1.27.0","S1 version 1.27.0",v)
c,sb=req("GET","/sandbox"); rep(sb.get("mode")=="strict" and sb.get("enabled") is True,"S2 strict mode",sb)
rep(sb.get("config",{}).get("mmap_mb")==128 and "RLIMIT_DATA" in sb.get("memory_policy",""),"S3 mmap_mb=128 + memory_policy note",sb.get("config"))
c,t,dt,e,j=call("echo hello"); rep("hello" in t,"B1 basic shell works",t)
c,t,dt,e,j=call("id -u"); uid=t.strip().split()[-1] if t.strip() else ""; rep(uid=="65534","B2 uid dropped 65534",t)
c,t,dt,e,j=call(PROBE+" rlim"); rep("cpu=2 as_mb=16384 data_mb=64 nproc=16 nofile=64 fsize_mb=16" in t,"B3 child rlimits applied",t)
c,t,dt,e,j=call("ls /proc | wc -l; grep -c processor /proc/cpuinfo; ps -A | wc -l; cat /proc/self/status | grep Seccomp"); rep(("Seccomp:" in t) and "8" in t,"B4 normal tools work under seccomp+mmap cap",t)
c,t,dt,e,j=call(PROBE+" mem 32"); rep("malloc_ok" in t and "touched=1" in t,"B5 32MB touched allocation allowed",t)
c,t,dt,e,j=call("dd if=/dev/zero of=/dev/null bs=1G count=1"); rep(("malloc" in t.lower() or "xmalloc" in t or e or "out of memory" in t.lower() or dt>0) and ("1073741824 bytes" not in t),"N1 1GB dd malloc does not succeed under DATA+mmap cap",t)
c,t,dt,e,j=call(PROBE+" mem 1024"); rep(("malloc_ok" not in t) and ("Aborted" in t or "malloc_fail" in t or e),"N1b 1GB touched malloc blocked (mmap/mprotect cap)",(e,t[:160]))
c,t,dt,e,j=call("while :; do :; done"); rep(dt<8 and (e or "152" in t or "124" not in t),"N2 CPU limit kills busy loop %.1fs"%dt,t)
c,t,dt,e,j=call(PROBE+" fork"); rep(("fork_ok=" in t) and ("errno=11" in t or "Resource temporarily unavailable" in t) and ("fork_ok=40" not in t),"N3 RLIMIT_NPROC blocks fork storm",t)
c,t,dt,e,j=call(PROBE+" socket"); rep(("socket_fail" in t and "errno=1" in t),"N4 seccomp net blocks socket (EPERM)",t)
c,t,dt,e,j=call("cat /proc/self/status | grep -E 'Seccomp|CapEff'"); rep("Seccomp" in t or "CapEff" in t,"O1 proc status readable",t)
c,sb2=req("GET","/sandbox"); ct=sb2.get("counters",{}); rep(ct.get("spawns",0)>=8 and ct.get("prepared",0)>=8 and ct.get("seccomp_ok",0)>=1,"O2 counters",sb2); rep(ct.get("uid_dropped",0)>=1,"O3 uid drop count",ct); rep(ct.get("ns_ok",0)+ct.get("ns_fail",0)>=1,"O4 mount ns attempt/fallback recorded",ct)
c,d=req("POST","/mcp",{"jsonrpc":"2.0","id":2,"method":"kernel/sandbox","params":{"action":"set","mode":"off"}}); rep(d.get("result",{}).get("enabled") is False,"C1 API set off",d)
c,t,dt,e,j=call("echo offok"); rep("offok" in t,"C2 off path works",t)
c,t,dt,e,j=call(PROBE+" socket"); rep("socket_ok" in t,"C3 off mode socket works contrast",t)
c,t,dt,e,j=call(PROBE+" mem 1024"); rep("malloc_ok" in t and "touched=1" in t,"C4 off mode 1GB touched malloc works contrast",t)
print("RESULT PASS=%d FAIL=%d"%(P[0],P[1]),flush=True)
if F: print("FAILED: "+", ".join(F),flush=True)
