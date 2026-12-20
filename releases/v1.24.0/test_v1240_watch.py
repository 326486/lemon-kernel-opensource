#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""LemonCore v1.24.0 L2-mini 观测面受控验收（本地 / 真机同一脚本）

覆盖：
  W1 /watch 默认 observe-only 状态（version/mode/kill_enabled=false/7 maps 状态）
  W2 MCP kernel/watch：status / processes / events / set_mode / 非法参数 -32602
  W3 /watch?action=processes 的 L1.0 ATCB 字段（pid/ppid/cmd/start/etime/cpu%/verdict/evidence）
  W4 m1121 同型：python3 m1121.py 死循环（可 --rounds N，真机建议 10）
     逐轮记录检测延迟，要求召回 N/N（10/10）、中位 ≤5s
  W5 孤儿 sh 形态：双 fork + setsid 后 sh -c 'sleep 30 > out 2>&1'（ppid=1）
  W6 进程组持续高 CPU：同 pgid 两个 50% 占空比 python 进程，组聚合触发 idle_cpu_group
  W7 enforce 仅为建议：事件 action=would_freeze，kill=false，进程仍存活；再切回 observe
  W8 等效 soak：watchd 样本持续增长、RSS/fd 无增长、audit errors=0、kills 恒 0
  W9 LEMON_WATCH=0 可整体关闭，/watch 显示 enabled=false 且不改变 /healthz

用法：
  python3 test_v1180_watch.py --bin _fix1140/lemoncore_v118 --port 19118 --rounds 1 --soak-seconds 4
"""
import argparse, http.client, json, os, signal, statistics, subprocess, sys, tempfile, time

HERE = os.path.dirname(os.path.abspath(__file__))
ap = argparse.ArgumentParser()
ap.add_argument("--bin", default=os.path.join(HERE, "_fix1140", "lemoncore_v118"))
ap.add_argument("--port", type=int, default=19118)
ap.add_argument("--rounds", type=int, default=1)
ap.add_argument("--soak-seconds", type=float, default=4.0)
ap.add_argument("--python", default=sys.executable or "python3")
ap.add_argument("--out", default=os.path.join(HERE, "watch_accept_results.json"))
ap.add_argument("--skip-group", action="store_true")
A = ap.parse_args()

PASS = [0, 0]
FAILS = []
def report(ok, name, detail=""):
    PASS[0 if ok else 1] += 1
    print(("  PASS  " if ok else "  FAIL  ") + name + (("  | " + str(detail)[:500]) if (detail and not ok) else ("  | " + str(detail)[:180] if detail else "")))
    if not ok: FAILS.append(name)

def http_req(port, method, path, body=None, timeout=8.0):
    c = http.client.HTTPConnection("127.0.0.1", port, timeout=timeout)
    try:
        hdr = {}
        data = None
        if body is not None:
            data = json.dumps(body, ensure_ascii=False).encode("utf-8")
            hdr["Content-Type"] = "application/json"
        c.request(method, path, body=data, headers=hdr)
        r = c.getresponse()
        b = r.read().decode("utf-8", "replace")
        return r.status, b
    finally:
        c.close()

def jget(port, path):
    c, b = http_req(port, "GET", path)
    try: return c, json.loads(b)
    except Exception: return c, None

def mcp(port, method, params=None, mid=1):
    c, b = http_req(port, "POST", "/", {"jsonrpc":"2.0","id":mid,"method":method,"params":params or {}})
    try: return c, json.loads(b)
    except Exception: return c, None

def wait_health(port, timeout=10.0):
    t0 = time.monotonic()
    while time.monotonic()-t0 < timeout:
        try:
            c, d = jget(port, "/healthz")
            if c == 200 and d: return d
        except Exception:
            pass
        time.sleep(0.1)
    raise RuntimeError("server did not become healthy on %d" % port)

def pid_alive(pid):
    try:
        os.kill(pid, 0); return True
    except Exception:
        return False

def kill_pid(pid, sig=signal.SIGKILL):
    try: os.kill(pid, sig)
    except Exception: pass

def kill_pg(pgid):
    try: os.killpg(pgid, signal.SIGKILL)
    except Exception: pass

def proc_rss(pid):
    try:
        for ln in open("/proc/%d/status" % pid, encoding="ascii", errors="ignore"):
            if ln.startswith("VmRSS:"): return int(ln.split()[1])
    except Exception: pass
    return -1

def proc_fd_count(pid):
    try: return len(os.listdir("/proc/%d/fd" % pid))
    except Exception: return -1

def wait_proc_gone(port, pid, timeout=3.0):
    t0=time.monotonic()
    while time.monotonic()-t0 < timeout:
        try:
            c,d=jget(port,"/watch?action=processes&limit=500")
            if c==200 and d and not any(x.get("pid")==pid for x in d.get("snapshot",{}).get("items",[])):
                return True
        except Exception: pass
        time.sleep(0.1)
    return False

def find_event(port, pred, timeout=8.0):
    """轮询 /watch?action=events，返回第一条匹配事件与相对延迟(秒)"""
    t0=time.monotonic()
    while time.monotonic()-t0 < timeout:
        try:
            c,d=jget(port,"/watch?action=events&limit=100")
            if c==200 and d:
                for e in d.get("recent_events",{}).get("items",[]):
                    if pred(e): return e, time.monotonic()-t0
        except Exception:
            pass
        time.sleep(0.05)
    return None, time.monotonic()-t0

def start_server(binpath, port, extra_env, logdir):
    env=dict(os.environ)
    env.update({"LEMON_PLUGIN_DIR":os.path.join(logdir,"plugins"),"LEMON_LEGACY_DIR":os.path.join(logdir,"legacy"),
                "LEMON_MEM_DIR":os.path.join(logdir,"mem"),"LEMON_TASKS_DIR":os.path.join(logdir,"tasks"),
                "LEMON_BLTIN":"0","LEMON_EXECD":"0"})
    env.update(extra_env)
    os.makedirs(env["LEMON_PLUGIN_DIR"],exist_ok=True); os.makedirs(env["LEMON_LEGACY_DIR"],exist_ok=True)
    os.makedirs(env["LEMON_MEM_DIR"],exist_ok=True); os.makedirs(env["LEMON_TASKS_DIR"],exist_ok=True)
    logf=open(os.path.join(logdir,"server_%d.err"%port),"wb")
    p=subprocess.Popen([binpath,str(port),"8790","0"],env=env,stdout=subprocess.DEVNULL,stderr=logf)
    return p

def main():
    tmp=tempfile.mkdtemp(prefix="lemon_watch_")
    audit=os.path.join(tmp,"watch_audit.jsonl")
    env={"LEMON_WATCH_INTERVAL_MS":"200","LEMON_WATCH_BPF":"0","LEMON_WATCH_AUDIT":audit}
    server=start_server(A.bin,A.port,env,tmp)
    children=[]; orphan_pgids=[]; pgroup_pgids=[]; wd_pid=0
    results={"version":"1.24.0","rounds":A.rounds,"latencies_s":[]}
    try:
        hd=wait_health(A.port)
        report(hd.get("version")=="1.24.0", "W0 /healthz version=1.24.0", hd)

        # W1 status
        c,d=jget(A.port,"/watch")
        ok=(c==200 and d and d.get("ok") and d.get("version")=="1.24.0" and d.get("mode")=="observe"
            and d.get("enforce") is False and d.get("kill_enabled") is False and d.get("auto_kill")==0
            and d.get("enabled") is True and d.get("observer",{}).get("pid",0)>0
            and len(d.get("bpf",{}).get("maps",[]))==7 and d.get("observer",{}).get("kills")==0)
        report(ok,"W1 /watch 默认 observe-only 且 7 map 状态可读", d.get("bpf") if d else None)
        wd_pid=(d or {}).get("observer",{}).get("pid",0)
        report(pid_alive(wd_pid),"W1b watchd 独立子进程存活", wd_pid)

        # W2 MCP kernel/watch
        c,r=mcp(A.port,"kernel/watch",{"action":"status"})
        res=(r or {}).get("result") or {}
        report(c==200 and r and r.get("jsonrpc")=="2.0" and res.get("ok") and res.get("kill_enabled") is False and res.get("mode")=="observe",
               "W2 MCP kernel/watch status", r)
        c,r=mcp(A.port,"kernel/watch",{"action":"processes","limit":5})
        res=(r or {}).get("result") or {}
        items=res.get("snapshot",{}).get("items",[])
        req_keys={"pid","ppid","pgid","comm","cmd","start","etime_s","cpu_pct","verdict","evidence"}
        report(c==200 and len(items)>0 and all(req_keys.issubset(set(x.keys())) for x in items),
               "W2b MCP kernel/watch processes 返回 ATCB 字段", list(items[0].keys()) if items else None)
        # ATCB 最小字段
        it=items[0] if items else {}
        report(bool(it.get("pid")) and bool(it.get("cmd")) and it.get("start",0)>0 and it.get("etime_s",-1)>=0 and "verdict" in it and "evidence" in it,
               "W3 L1.0 ATCB 最小进程表字段", it)
        c,r=mcp(A.port,"kernel/watch",{"action":"no_such_action"})
        err=(r or {}).get("error") or {}
        report(c==200 and err.get("code")==-32602, "W2c 非法 action → -32602", r)
        c,r=mcp(A.port,"kernel/watch",{"action":"set_mode","mode":"bogus"})
        err=(r or {}).get("error") or {}
        report(c==200 and err.get("code")==-32602, "W2d 非法 mode → -32602", r)
        c,r=mcp(A.port,"kernel/watch",{"action":"events","limit":3})
        res=(r or {}).get("result") or {}
        report(c==200 and "recent_events" in res, "W2e MCP kernel/watch events", list(res.keys())[:20])

        # W4 m1121 同型多轮
        script=os.path.join(tmp,"m1121.py")
        with open(script,"w") as f:
            f.write("while True:\n    x = 0\n    for i in range(100000):\n        x += i\n")
        lat=[]
        for i in range(A.rounds):
            p=subprocess.Popen([A.python,"-u",script],stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
            children.append(p)
            t0=time.monotonic()
            e,dt=find_event(A.port, lambda ev,p=p: ev.get("pid")==p.pid and ev.get("kind")=="idle_cpu_process", timeout=10.0)
            elapsed=time.monotonic()-t0
            alive=pid_alive(p.pid)
            ok=(e is not None and alive and e.get("action")=="none" and e.get("mode")=="observe"
                and e.get("kill") is False and e.get("cpu_pct_x10",0)>=700 and "m1121.py" in e.get("cmd",""))
            report(ok, "W4.%d m1121 同型召回 pid=%d 延迟=%.3fs 存活=%s" % (i+1,p.pid,elapsed,alive),
                   {"event":e,"lat":elapsed,"alive":alive})
            if e is not None: lat.append(elapsed)
            # 快照中应有判定/证据
            c,dproc=jget(A.port,"/watch?action=processes&limit=500")
            match=next((x for x in (dproc or {}).get("snapshot",{}).get("items",[]) if x.get("pid")==p.pid), None)
            report(match is not None and match.get("verdict")=="idle_suspect" and "high_cpu" in match.get("evidence",""),
                   "W4.%d 快照 verdict=idle_suspect 且 evidence 含 high_cpu" % (i+1), match)
            kill_pid(p.pid)
            try: p.wait(timeout=2)
            except Exception: pass
            if p in children: children.remove(p)
            wait_proc_gone(A.port,p.pid,timeout=2.0)
        results["latencies_s"]=lat
        report(len(lat)==A.rounds, "W4 召回 %d/%d" % (len(lat),A.rounds), lat)
        if lat:
            med=statistics.median(lat)
            results["median_latency_s"]=med
            report(med<=5.0, "W4b 中位检测延迟 ≤5s (实测 %.3fs)" % med, lat)

        # W5 孤儿 sh 重定向形态
        out=os.path.join(tmp,"m1121.out")
        r,w=os.pipe()
        c1=os.fork()
        if c1==0:
            os.close(r)
            c2=os.fork()
            if c2==0:
                os.close(w); os.setsid()
                os.execvp("sh",["sh","-c","sleep 30 > %s 2>&1" % out])
            os.write(w,str(c2).encode()); os._exit(0)
        os.close(w)
        opid=int(os.read(r,64).decode()); os.close(r); os.waitpid(c1,0)
        orphan_pgids.append(opid)
        e,dt=find_event(A.port, lambda ev: ev.get("pid")==opid and ev.get("kind")=="orphan_redirect_sh", timeout=6.0)
        report(e is not None and "orphan_redirect_sh" in e.get("verdict","") and e.get("kill") is False and pid_alive(opid),
               "W5 孤儿 sh -c ... > out 形态检测（ppid=1, 延迟 %.3fs）" % dt, e)
        # 快照中 orphan 标记
        c,dp=jget(A.port,"/watch?action=processes&limit=500")
        om=next((x for x in (dp or {}).get("snapshot",{}).get("items",[]) if x.get("pid")==opid), None)
        report(om is not None and om.get("ppid")==1 and om.get("orphan") is True, "W5b 快照 orphan/ppid 标记", om)
        kill_pg(opid); orphan_pgids.remove(opid)

        # W6 进程组聚合
        if not A.skip_group:
            b50=os.path.join(tmp,"busy50.py")
            with open(b50,"w") as f:
                f.write("import time\nwhile True:\n    t=time.perf_counter()\n    while time.perf_counter()-t<0.05: pass\n    time.sleep(0.05)\n")
            pf=os.path.join(tmp,"group_pids.txt")
            if os.path.exists(pf): os.unlink(pf)
            gp=subprocess.Popen(["sh","-c","%s -u %s & echo $! >> %s; %s -u %s & echo $! >> %s; wait" % (A.python,b50,pf,A.python,b50,pf)],
                                start_new_session=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            pgroup_pgids.append(gp.pid)
            time.sleep(0.25)
            gpids=[]
            try:
                gpids=[int(x) for x in open(pf).read().split()]
            except Exception: pass
            e,dt=find_event(A.port, lambda ev: ev.get("kind")=="idle_cpu_group" and ev.get("pid") in gpids, timeout=8.0)
            report(e is not None and e.get("kill") is False and e.get("action")=="none" and e.get("verdict")=="idle_suspect",
                   "W6 进程组持续高 CPU 触发 idle_cpu_group (延迟 %.3fs)" % dt, {"event":e,"pids":gpids})
            kill_pg(gp.pid); pgroup_pgids.remove(gp.pid)
            for g in gpids: kill_pid(g)

        # W7 enforce 仅建议，不杀进程
        c,r=mcp(A.port,"kernel/watch",{"action":"set_mode","mode":"enforce"})
        res=(r or {}).get("result") or {}
        report(c==200 and res.get("mode")=="enforce" and res.get("enforce") is True and res.get("kill_enabled") is False,
               "W7 set_mode enforce 生效但 kill_enabled=false", res)
        p=subprocess.Popen([A.python,"-u",script],stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
        children.append(p)
        e,dt=find_event(A.port, lambda ev: ev.get("pid")==p.pid and ev.get("kind")=="idle_cpu_process", timeout=10.0)
        alive=pid_alive(p.pid)
        report(e is not None and e.get("mode")=="enforce" and e.get("action")=="would_freeze" and e.get("kill") is False and alive,
               "W7b enforce 事件只给 would_freeze 建议且不杀进程", {"event":e,"alive":alive})
        kill_pid(p.pid)
        try: p.wait(timeout=2)
        except Exception: pass
        if p in children: children.remove(p)
        c,r=mcp(A.port,"kernel/watch",{"action":"set_mode","mode":"observe"})
        res=(r or {}).get("result") or {}
        report(c==200 and res.get("mode")=="observe" and res.get("enforce") is False, "W7c 切回 observe", res.get("mode"))

        # W8 等效 soak（watchd RSS/fd 稳定 + 样本持续增长 + kills=0 + audit errors=0）
        time.sleep(0.5)
        c,s1=jget(A.port,"/watch"); wd=(s1 or {}).get("observer",{}).get("pid",wd_pid)
        rss1=proc_rss(wd); fd1=proc_fd_count(wd); s1n=(s1 or {}).get("observer",{}).get("samples",0)
        time.sleep(max(0.5,A.soak_seconds))
        c,s2=jget(A.port,"/watch"); rss2=proc_rss(wd); fd2=proc_fd_count(wd); s2n=(s2 or {}).get("observer",{}).get("samples",0)
        exp_inc=max(1,int(A.soak_seconds*1000/200*0.5))
        report(s2n>=s1n+exp_inc and rss2-rss1<=512 and fd2==fd1 and (s2 or {}).get("audit",{}).get("errors",1)==0
               and (s2 or {}).get("observer",{}).get("kills",1)==0,
               "W8 等效 soak %.1fs：samples %d→%d，RSS %d→%dKB，fds %d→%d，kills=0，audit_errors=0" % (A.soak_seconds,s1n,s2n,rss1,rss2,fd1,fd2),
               {"s1":s1,"s2":s2,"rss1":rss1,"rss2":rss2,"fd1":fd1,"fd2":fd2})
        results["soak"]={"seconds":A.soak_seconds,"samples_before":s1n,"samples_after":s2n,"rss_kb_before":rss1,"rss_kb_after":rss2,"fds_before":fd1,"fds_after":fd2,"kills":(s2 or {}).get("observer",{}).get("kills")}
        # 审计 JSONL 存在且合法
        lines=[]
        try:
            lines=[json.loads(x) for x in open(audit,encoding="utf-8") if x.strip()]
        except Exception as ex:
            lines=None
        report(isinstance(lines,list) and len(lines)>=2 and all(isinstance(x,dict) and x.get("kill") is False for x in lines),
               "W8b watch_audit.jsonl 记录 %d 条且全部 kill=false" % (len(lines) if isinstance(lines,list) else -1), lines[:1])
        results["audit_lines"]=len(lines) if isinstance(lines,list) else -1

        # W9 默认 disabled 开关（独立端口）
        port_off=A.port+1
        env_off={"LEMON_WATCH":"0","LEMON_WATCH_AUDIT":os.path.join(tmp,"off_audit.jsonl")}
        srv_off=start_server(A.bin,port_off,env_off,tmp)
        try:
            hd2=wait_health(port_off)
            c,doff=jget(port_off,"/watch")
            report(hd2.get("version")=="1.24.0" and c==200 and doff and doff.get("enabled") is False and doff.get("observer",{}).get("pid",0)==0,
                   "W9 LEMON_WATCH=0 可关闭 watchd 且 /healthz 正常", doff)
        finally:
            srv_off.terminate()
            try: srv_off.wait(timeout=2)
            except Exception: srv_off.kill()
        results["passed"]=PASS[0]; results["failed"]=PASS[1]; results["fails"]=FAILS
        with open(A.out,"w") as f: json.dump(results,f,ensure_ascii=False,indent=2)
        print("\n== WATCH RESULT: PASS=%d FAIL=%d ==" % (PASS[0],PASS[1]))
        if FAILS: print("FAILED:", "; ".join(FAILS))
        return 0 if PASS[1]==0 else 1
    finally:
        for p in children:
            try: p.kill()
            except Exception: pass
        for pg in orphan_pgids+pgroup_pgids:
            kill_pg(pg)
        # 清理仍存活的测试子进程
        try:
            c,d=jget(A.port,"/watch?action=processes&limit=500")
            for x in (d or {}).get("snapshot",{}).get("items",[]):
                cmd=x.get("cmd","")
                if ("m1121.py" in cmd or "busy50.py" in cmd or "sleep 30 > " in cmd) and x.get("pid") not in (os.getpid(),wd_pid):
                    kill_pid(x["pid"])
        except Exception: pass
        server.terminate()
        try: server.wait(timeout=2)
        except Exception:
            try: server.kill()
            except Exception: pass
        time.sleep(0.2)
        if wd_pid: kill_pid(wd_pid)
        try:
            import shutil; shutil.rmtree(tmp,ignore_errors=True)
        except Exception: pass

if __name__=="__main__":
    sys.exit(main())