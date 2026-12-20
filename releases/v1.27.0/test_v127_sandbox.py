#!/usr/bin/env python3
import argparse,json,os,shutil,subprocess,tempfile,time
from http.client import HTTPConnection
HERE=os.path.dirname(os.path.abspath(__file__)); FX=os.path.join(HERE,"_fix1140")
ap=argparse.ArgumentParser(); ap.add_argument("--bin",default=os.path.join(FX,"lemoncore_v127")); ap.add_argument("--port",type=int,default=19926); ap.add_argument("--uid",default="-1"); A=ap.parse_args()
P=[0,0]; F=[]
def rep(ok,name,detail=""):
    P[0 if ok else 1]+=1; print(("  PASS  " if ok else "  FAIL  ")+name+((" | "+str(detail)[:350]) if detail and not ok else ""))
    if not ok: F.append(name)
def req(method,path,body=None):
    c=HTTPConnection("127.0.0.1",A.port,timeout=15); h={}
    if body is not None:
        if not isinstance(body,(str,bytes)): body=json.dumps(body)
        if isinstance(body,str): body=body.encode()
        h["Content-Type"]="application/json"
    try:
        c.request(method,path,body=body,headers=h); r=c.getresponse(); d=r.read(); c.close(); return r.status,(json.loads(d) if d else None)
    except Exception as e:
        return 0,{"_err":str(e)}
def mcp(method,params=None):
    return req("POST","/mcp",{"jsonrpc":"2.0","id":1,"method":method,"params":params or {}})
def call(cmd):
    t0=time.time(); code,j=mcp("tools/call",{"name":"t_sandbox","arguments":{"cmd":cmd}}); dt=time.time()-t0
    txt=""
    try: txt=j.get("result",{}).get("content",[{}])[0].get("text","")
    except Exception: txt=json.dumps(j,ensure_ascii=False)
    return code,txt,dt,j
def main():
    tmp=tempfile.mkdtemp(prefix="lemon_sbx_"); plug=os.path.join(tmp,"plugins"); os.makedirs(plug); legacy=os.path.join(tmp,"legacy"); os.makedirs(legacy)
    for fn in os.listdir(os.path.join(FX,"plugins")): shutil.copy(os.path.join(FX,"plugins",fn),plug)
    open(os.path.join(plug,"t_sandbox.json"),"w").write('{"name":"t_sandbox","cat":"test","desc":"sandbox probe shell command","cmd":"sh -c $cmd","required":["cmd"]}\n')
    for d in ("mem","tasks","logs","state"): os.makedirs(os.path.join(tmp,d),exist_ok=True)
    env=dict(os.environ); env.update({"LEMON_PLUGIN_DIR":plug,"LEMON_LEGACY_DIR":legacy,"LEMON_MEM_DIR":os.path.join(tmp,"mem"),"LEMON_TASKS_DIR":os.path.join(tmp,"tasks"),"LEMON_LOG_DIR":os.path.join(tmp,"logs"),"LEMON_BLTIN":"0","LEMON_EXECD":"1","LEMON_WATCH":"0","LEMON_STATE_DIR":os.path.join(tmp,"state"),"LEMON_SBX_MODE":"strict","LEMON_SBX_UID":A.uid,"LEMON_SBX_NPROC":"0","LEMON_L1_AUDIT":os.path.join(tmp,"logs","l1_audit.jsonl")})
    logf=open(os.path.join(tmp,"server.err"),"wb"); srv=subprocess.Popen([A.bin,str(A.port),"8790","0"],env=env,stdout=subprocess.DEVNULL,stderr=logf)
    try:
        for _ in range(100):
            c,d=req("GET","/healthz")
            if c==200 and d and d.get("status")=="ok": break
            time.sleep(0.05)
        c,d=req("GET","/version"); rep(d.get("version")=="1.27.0","S1 version 1.27.0",d)
        c,d=req("GET","/sandbox"); rep(d.get("enabled") is True and d.get("mode")=="strict","S2 sandbox strict active",d)
        c,t,dt,j=call("echo hello"); rep("hello" in t,"B1 basic shell works",t)
        c,t,dt,j=call("id -u"); uid=t.strip().split()[-1] if t.strip() else ""; rep(uid.isdigit(),"B2 uid command works",t)
        c,t,dt,j=call("dd if=/dev/zero of=/dev/null bs=1G count=1"); rep(("memory" in t.lower() or "cannot allocate" in t.lower() or "out of memory" in t.lower() or "error" in t.lower() or j.get("result",{}).get("isError")) ,"N1 RLIMIT_AS blocks 256MB alloc",t[:200])
        c,t,dt,j=call("while :; do :; done"); rep(dt<7.5 and ("152" in t or "124" not in t or "XCPU" in t or j.get("result",{}).get("isError")),f"N2 RLIMIT_CPU kills busy loop ({dt:.1f}s)",t[:200])
        c,t,dt,j=call("nc -l 127.0.0.1 23456"); rep(("not permitted" in t.lower() or "operation not permitted" in t.lower() or "socket" in t.lower() or j.get("result",{}).get("isError")),"N4 seccomp net blocks socket",t[:200])
        c,t,dt,j=call("cat /proc/self/status | grep -E 'Seccomp|CapEff' | head -2"); rep("Seccomp" in t or "CapEff" in t,"O1 proc status readable",t[:200])
        c,d2=req("GET","/sandbox"); ct=d2.get("counters",{}); rep(ct.get("spawns",0)>=4 and ct.get("prepared",0)>=4 and ct.get("seccomp_ok",0)>=1,"O2 counters spawns/prepared/seccomp",d2)
        rep(ct.get("ns_ok",0)+ct.get("ns_fail",0)>=1,"O3 mount ns attempted/recorded",ct)
        rep((ct.get("uid_dropped",0)>=1 or ct.get("uid_fail",0)>=1) or A.uid=="-1","O4 uid drop attempted/recorded",ct)
        c,d3=mcp("kernel/sandbox",{"action":"set","mode":"off"}); rep(d3.get("result",{}).get("enabled") is False,"C1 API set off",d3)
        c,t,dt,j=call("echo offok"); rep("offok" in t,"C2 default path still works after off",t)
    finally:
        srv.terminate()
        try: srv.wait(timeout=3)
        except Exception: srv.kill()
    print(f"RESULT PASS={P[0]} FAIL={P[1]}")
    if F: print("FAILED:",", ".join(F))
    raise SystemExit(0 if P[1]==0 else 1)
if __name__=="__main__": main()
