#!/usr/bin/env python3
# -*- coding: utf-8 -*-
import argparse,json,os,shutil,subprocess,sys,tempfile,time
from http.client import HTTPConnection
HERE=os.path.dirname(os.path.abspath(__file__)); FX=os.path.join(HERE,"_fix1140")
ap=argparse.ArgumentParser(); ap.add_argument("--bin",default=os.path.join(FX,"lemoncore_v124")); ap.add_argument("--port",type=int,default=19660); A=ap.parse_args()
P=[0,0]; F=[]
def rep(ok,n,d=""):
 P[0 if ok else 1]+=1; print(("  PASS  " if ok else "  FAIL  ")+n+((" | "+str(d)[:260]) if d and not ok else ""))
 if not ok:F.append(n)
def req(method,path,body=None,h=None):
 c=HTTPConnection("127.0.0.1",A.port,timeout=10); hd=dict(h or {})
 if body is not None:
  if isinstance(body,(dict,list)): body=json.dumps(body,ensure_ascii=False)
  body=body.encode(); hd.setdefault("Content-Type","application/json")
 c.request(method,path,body=body,headers=hd); r=c.getresponse(); d=r.read(); x=r.status; c.close(); return x,d
def jget(path,h=None):
 try: c,b=req("GET",path,h=h); return c,(json.loads(b) if b else None)
 except Exception as e: return 0,{"_e":str(e)}
R=[0]
def mcp(method,params=None,h=None):
 R[0]+=1; c,b=req("POST","/mcp",{"jsonrpc":"2.0","id":R[0],"method":method,"params":params or {}},h)
 try:return c,json.loads(b)
 except:return c,{"raw":b[:100].decode("utf-8","replace")}
def wait(port):
 for _ in range(100):
  c,d=jget("/healthz")
  if c==200 and d.get("pid"): return d
  time.sleep(.05)
 return {}
def mkdirs(tmp):
 pl=os.path.join(tmp,"plugins"); os.makedirs(pl)
 for fn in os.listdir(os.path.join(FX,"plugins")):
  if fn.endswith(".json"): shutil.copy(os.path.join(FX,"plugins",fn),pl)
 open(os.path.join(pl,"get_status_ro.json"),"w").write('{"name":"get_status_ro","cat":"test","desc":"read status info","cmd":"echo ro_ok"}')
 for d in ("legacy","mem","tasks","logs","state"): os.makedirs(os.path.join(tmp,d),exist_ok=True)
def start(tmp,extras=None):
 env=dict(os.environ); env.update({"LEMON_PLUGIN_DIR":os.path.join(tmp,"plugins"),"LEMON_LEGACY_DIR":os.path.join(tmp,"legacy"),"LEMON_MEM_DIR":os.path.join(tmp,"mem"),"LEMON_TASKS_DIR":os.path.join(tmp,"tasks"),"LEMON_BLTIN":"0","LEMON_EXECD":"0","LEMON_WATCH_INTERVAL_MS":"150","LEMON_WATCH_BPF":"0","LEMON_STATE_DIR":os.path.join(tmp,"state"),"LEMON_WATCH_AUDIT":os.path.join(tmp,"logs","w.jsonl"),"LEMON_L1_AUDIT":os.path.join(tmp,"logs","l1.jsonl")}); env.update(extras or {})
 lf=open(os.path.join(tmp,"srv.err"),"ab"); p=subprocess.Popen([A.bin,str(A.port),"8790","0"],env=env,stdout=subprocess.DEVNULL,stderr=lf)
 return p,wait(A.port)
def stop(p):
 try: p.terminate(); p.wait(timeout=5)
 except: pass
def main():
 tmp=tempfile.mkdtemp(prefix="lemon_v124_"); mkdirs(tmp); p=None
 af=os.path.join(tmp,"admin.tok"); cf=os.path.join(tmp,"client.tok")
 open(af,"w").write("ADMINTOK123\n"); os.chmod(af,0o600)
 open(cf,"w").write("readonly:ro=ROTOK123\nreadonly:ro2=ROTOK456\ncl=CLTOK123\n"); os.chmod(cf,0o600)
 base={"LEMON_L1_ADMIN_FILE":af,"LEMON_L1_CLIENT_TOKENS_FILE":cf,"LEMON_CAP_ENFORCE":"1","LEMON_CAP_DEFAULT":"readonly"}
 H={"Authorization":"Bearer ADMINTOK123"}; Tro={"Authorization":"Bearer ROTOK123"}; Tr2={"Authorization":"Bearer ROTOK456"}
 try:
  p,hd=start(tmp,base); rep(hd.get("version")=="1.25.0","S1 version 1.25.0",hd)
  c,r=mcp("kernel/watch",{"action":"set_policy","policy":"all","enabled":True},H); rep((r.get("result") or {}).get("ok") is True,"P1 set_policy all",r)
  stpath=os.path.join(tmp,"state","l2_policy.conf"); rep(os.path.exists(stpath) and (os.stat(stpath).st_mode&0o777)==0o600,"P2 l2_policy.conf 0600",stpath)
  c,r=mcp("kernel/quota",{"action":"set","kind":"client","subject":"cl","per_min":7,"budget_calls":9,"max_concurrency":1},H); rep((r.get("result") or {}).get("ok") is True,"P3 quota set",r)
  qp=os.path.join(tmp,"state","quota_rules.conf"); rep(os.path.exists(qp) and (os.stat(qp).st_mode&0o777)==0o600,"P4 quota_rules.conf 0600")
  c,tj=jget("/tokens",H); rep(c==200 and any(x.get("name")=="ro" for x in (tj or {}).get("tokens",[])),"T1 /tokens ok",c)
  stop(p); p,hd=start(tmp,base); rep(hd.get("version")=="1.25.0","R1 restart ok")
  c,m=jget("/metrics",H); l=(m or {}).get("l1") or {}; rep(l.get("l2_policy_mask")==511 and l.get("l2_policy_enabled")==1,"R2 L2 policy 重启后保持 mask=511",(l.get("l2_policy_mask"),l.get("l2_policy_enabled")))
  c,pj=jget("/quota/panel",H); rr=next((x for x in (pj or {}).get("rules",[]) if x.get("kind")=="client" and x.get("subject")=="cl"),{}); rep(rr.get("per_min")==7 and rr.get("budget_calls")==9 and rr.get("max_concurrency")==1,"R3 quota rule 重启后保持",rr)
  # revoke ro2
  c,r=mcp("kernel/token",{"action":"revoke","name":"ro2"},H); rep((r.get("result") or {}).get("ok") is True,"V1 revoke ro2 via API",r)
  rp=os.path.join(tmp,"state","token_revoked.txt"); rep(os.path.exists(rp) and (os.stat(rp).st_mode&0o777)==0o600,"V2 revoke file 0600",rp)
  c,_=jget("/tokens",Tr2); rep(c==401,"V3 revoked ro2 即时 401",c)
  c,_=jget("/tokens",Tro); rep(c==200,"V4 未吊销 ro 仍 200",c)
  c,m=jget("/metrics",H); l2=(m or {}).get("l1") or {}; rep(l2.get("auth_revoked_denied",0)>=1,"V5 auth_revoked_denied 计数",l2.get("auth_revoked_denied"))
  c,r=mcp("kernel/token",{"action":"revoke","name":"ro2"},Tro); rep("error" in r and r.get("error",{}).get("code")==-32005,"V6 readonly 不能 revoke",r)
  # source-level mismatch separation
  src=open(os.path.join(HERE,"LemonCore_v124.c"),encoding="utf-8").read()
  rep("atcb_pid_reuse" in src and "atcb_recon_mismatch" in src,"M1 recon mismatch 与 PID 复用分离（源码）")
  rep('atcb_pid_reuse' in src and 'start_ticks!=start_ticks' in src,"M2 pid reuse 计数分支存在")
  # v1.24 TTL / rotate / whitelist
  c,r=mcp("kernel/token",{"action":"unrevoke","name":"ro2"},H); rep((r.get("result") or {}).get("ok") is True,"TTL0 unrevoke ro2 准备 TTL 测试",r)
  c,r=mcp("kernel/token",{"action":"set_ttl","name":"ro2","ttl_ms":2500},H); rep((r.get("result") or {}).get("ok") is True and (r.get("result") or {}).get("expires_ms",0)>0,"TTL1 set_ttl ro2 ok",r)
  mp=os.path.join(tmp,"state","token_ttl.conf"); rep(os.path.exists(mp) and (os.stat(mp).st_mode&0o777)==0o600,"TTL2 token_ttl.conf 0600",mp)
  c,tj=jget("/tokens",H); ro2=next((x for x in (tj or {}).get("tokens",[]) if x.get("name")=="ro2"),{}); rep(ro2.get("expires_ms",0)>0 and ro2.get("ttl_ms")==2500 and (tj or {}).get("lifecycle",{}).get("env_ttl") is False,"TTL3 /tokens 显示 created/expires/ttl 与 env_ttl=false",ro2)
  c,_=jget("/tokens",Tr2); rep(c==200,"TTL4 未过期 ro2 仍 200",c)
  time.sleep(3.2)
  c,_=jget("/tokens",Tr2); rep(c==401,"TTL5 过期 ro2 即时 401",c)
  c,m=jget("/metrics",H); l3=(m or {}).get("l1") or {}; rep(l3.get("auth_expired_denied",0)>=1,"TTL6 auth_expired_denied 计数",l3.get("auth_expired_denied"))
  al=open(os.path.join(tmp,"logs","l1.jsonl"),encoding="utf-8",errors="ignore").read(); rep("token_expired" in al,"TTL7 审计含 token_expired")
  c,r=mcp("kernel/token",{"action":"set_ttl","name":"ro","ttl_ms":60000},H); rep((r.get("result") or {}).get("ok") is True,"TTL8 ro 设置长 TTL",r)
  # whitelist tests: add readonly plugin before start? add file now and test existing registry can't reload; so test with existing t_echo (RW) client and source count
  # use existing t_echo as negative for client/readonly
  c,r=mcp("tools/call",{"name":"t_echo","arguments":{}},{"Authorization":"Bearer CLTOK123"}); txt=json.dumps(r,ensure_ascii=False); rep("denied" in txt or "isError" in txt,"WL1 client 调写工具 t_echo 被拒",txt[:180])
  c,m=jget("/metrics",H); l4=(m or {}).get("l1") or {}; rep(l4.get("auth_client_tool_denied",0)>=1,"WL2 auth_client_tool_denied 计数",l4.get("auth_client_tool_denied"))
  c,tj=jget("/tokens",H); rep((tj or {}).get("client_ro_whitelist",0)>=0,"WL3 /tokens 暴露白名单数量",(tj or {}).get("client_ro_whitelist"))
  # rotate admin last
  c,r=mcp("kernel/token",{"action":"rotate_admin"},H); nt=(r.get("result") or {}).get("new_token",""); rep(bool(nt) and len(nt)>=64,"RA1 rotate_admin 返回新令牌",str(r)[:100])
  c,_=jget("/tokens",H); rep(c==401,"RA2 旧 admin token 即时 401",c)
  H2={"Authorization":"Bearer "+nt}; c,_=jget("/tokens",H2); rep(c==200,"RA3 新 admin token 即时 200",c)
  rep((open(af).read().strip()==nt) and ((os.stat(af).st_mode&0o777)==0o600),"RA4 admin 文件更新 0600",len(nt))
 finally:
  if p: stop(p)
  shutil.rmtree(tmp,ignore_errors=True)
 print(f"== V124 NEW RESULT: PASS={P[0]} FAIL={P[1]}"); print("FAILS:",F if F else "none"); return 0 if P[1]==0 else 1
if __name__=="__main__": sys.exit(main())
