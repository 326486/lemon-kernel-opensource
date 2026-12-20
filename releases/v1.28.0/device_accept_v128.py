#!/usr/bin/env python3
"""v1.28.0 真机受控验收：生产 8788（只读 + m1121 10 轮，不杀 watchd 目标进程）。"""
import argparse, http.client, json, os, statistics, subprocess, sys, tempfile, time
ap=argparse.ArgumentParser()
ap.add_argument("--port",type=int,default=8788)
ap.add_argument("--python",default="/data/data/com.termux/files/usr/bin/python3")
ap.add_argument("--rounds",type=int,default=10)
ap.add_argument("--out",default="/data/小柠檬资源/_tmp_lc/v128/device_accept.json")
A=ap.parse_args()
ADMIN_TOKEN=""
for _cand in (os.environ.get("LEMON_ACCEPT_ADMIN_TOKEN",""),"/data/adb/lemon_core/.l1_admin_token"):
    if _cand:
        try:
            _t=open(_cand).read().strip()
            if _t: ADMIN_TOKEN=_t; break
        except Exception: pass
PASS=[];FAIL=[];RESULT={}
def rep(ok,name,detail=""):
    (PASS if ok else FAIL).append(name); print(("  PASS  " if ok else "  FAIL  ")+name+(("  | "+str(detail)[:220]) if detail else ""),flush=True)
def jget(path,auth=True,timeout=6.0):
    c=http.client.HTTPConnection("127.0.0.1",A.port,timeout=timeout)
    try:
        h={}
        if auth and ADMIN_TOKEN: h["Authorization"]="Bearer "+ADMIN_TOKEN
        c.request("GET",path,headers=h); r=c.getresponse(); b=r.read()
        try: return r.status,json.loads(b)
        except Exception: return r.status,None
    except Exception: return 0,None
    finally: c.close()
def alive(pid):
    try: os.kill(pid,0); return True
    except Exception: return False
def find_event(pred,timeout=9.0):
    t0=time.monotonic()
    while time.monotonic()-t0<timeout:
        c,d=jget("/watch?action=events&limit=200")
        if c==200 and d:
            for e in d.get("recent_events",{}).get("items",[]):
                if pred(e): return e,time.monotonic()-t0
        time.sleep(0.06)
    return None,time.monotonic()-t0
def main():
    c,v=jget("/version"); rep(c==200 and v and v.get("version")=="1.28.0","S1 version 1.28.0",v and {"version":v.get("version"),"build":v.get("build")})
    c,r=jget("/readyz"); rep(c==200 and r and r.get("ready") is True and r.get("local_tools")==1322 and r.get("upstream_tools")==417,"S2 readyz 1322/417",r)
    c,w=jget("/watch"); o=(w or {}).get("observer",{}); pid=o.get("pid")
    rep(c==200 and w.get("mode")=="observe" and w.get("kill_enabled") is False and o.get("interval_ms")==1600 and o.get("kills")==0,"S3 watch observe / interval 1600 / kills=0",{"mode":w.get("mode"),"interval_ms":o.get("interval_ms"),"kills":o.get("kills"),"pid":pid})
    RESULT["observer"]=o
    c,p=jget("/watch?action=processes&limit=5"); snap=(p or {}).get("snapshot",{})
    rep(c==200 and snap.get("total",0)>500,"S4 processes snapshot total>500",{"total":snap.get("total"),"returned":snap.get("returned")})
    bpf=(w or {}).get("bpf",{}); maps=bpf.get("maps",[])
    rep(bpf.get("present")==7 and len(maps)==7 and all(m.get("available") for m in maps),"S5 7 pinned eBPF maps readonly",{"present":bpf.get("present"),"events":bpf.get("events"),"overwrite_gaps":bpf.get("overwrite_gaps")})
    RESULT["bpf_before"]={"events":bpf.get("events"),"overwrite_gaps":bpf.get("overwrite_gaps")}
    c,e0=jget("/watch?action=events&limit=1"); items0=((e0 or {}).get("recent_events") or {}).get("items") or []
    seq0=items0[0].get("seq") if items0 else 0
    tmp=tempfile.mkdtemp(prefix="v128_accept_"); busy=os.path.join(tmp,"m1121.py"); open(busy,"w").write("import time\nx=0\nwhile True:\n    x+=1\n")
    lat=[]; ok=0; details=[]
    for i in range(A.rounds):
        p=subprocess.Popen([A.python,"-u",busy],stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
        e,dt=find_event(lambda ev: ev.get("kind")=="idle_cpu_process" and ev.get("pid")==p.pid,timeout=9.0)
        good=(e is not None and e.get("kill") is False and e.get("action")=="none" and e.get("verdict")=="idle_suspect" and alive(p.pid))
        if good: ok+=1
        lat.append(round(dt,3)); details.append({"i":i+1,"pid":p.pid,"delay_s":round(dt,3),"good":good,"event":e and {k:e.get(k) for k in ("seq","kind","action","kill","verdict")}})
        try: p.kill()
        except Exception: pass
        try: p.wait(timeout=3)
        except Exception: pass
        time.sleep(0.25)
    med=statistics.median(lat)
    RESULT["m1121"]={"rounds":A.rounds,"recalled":ok,"latencies_s":lat,"median_s":round(med,3),"max_s":max(lat),"details":details}
    rep(ok==A.rounds,"S6 m1121 recall %d/%d"%(ok,A.rounds),RESULT["m1121"])
    rep(med<=4.4,"S6 median %.3fs <=4.4s"%med,{"latencies_s":lat,"median_s":round(med,3),"max_s":max(lat)})
    c,w2=jget("/watch"); bpf2=(w2 or {}).get("bpf",{}); ev2=bpf2.get("events")
    c,e1=jget("/watch?action=events&limit=1"); items1=((e1 or {}).get("recent_events") or {}).get("items") or []
    seq1=items1[0].get("seq") if items1 else 0
    RESULT["events_delta"]={"seq0":seq0,"seq1":seq1,"seq_delta":(seq1-seq0) if isinstance(seq0,int) and isinstance(seq1,int) else None,"bpf_events_before":bpf.get("events"),"bpf_events_after":ev2,"overwrite_gaps_after":bpf2.get("overwrite_gaps")}
    rep((seq1-seq0 if isinstance(seq0,int) and isinstance(seq1,int) else 0)>=A.rounds,"S7 watch event seq processed delta >= rounds",RESULT["events_delta"])
    c,l2=jget("/l2/enforce"); RESULT["l2"]=l2
    rep(c==200 and l2 and l2.get("enabled") is True and l2.get("mode")=="enforce" and len(l2.get("rules",[]))==2,"S8 production L2 enforce 2 conservative rules",{"enabled":l2.get("enabled"),"mode":l2.get("mode"),"rules":[r.get("id") for r in (l2 or {}).get("rules",[])],"counters":l2.get("counters")})
    c,sb=jget("/sandbox"); cfgsb=(sb or {}).get("config",{}); mp=(sb or {}).get("memory_policy","")
    rep(c==200 and sb.get("enabled") is False and cfgsb.get("mmap_mb")==128 and "mmap/mprotect length cap" in mp,"S9 sandbox off + mmap_mb 128 + memory_policy",{"enabled":sb.get("enabled"),"mmap_mb":cfgsb.get("mmap_mb"),"memory_policy":mp})
    RESULT["sandbox"]={"enabled":sb.get("enabled"),"config":cfgsb,"memory_policy":mp}
    out={"pass":len(PASS),"fail":len(FAIL),"pass_names":PASS,"fail_names":FAIL,"result":RESULT}
    try: open(A.out,"w").write(json.dumps(out,ensure_ascii=False,indent=2))
    except Exception as ex: print("out write err",ex)
    print("ACCEPT RESULT PASS=%d FAIL=%d"%(len(PASS),len(FAIL)))
if __name__=="__main__": main()
