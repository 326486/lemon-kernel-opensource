#!/usr/bin/env python3
import os,json,time,signal,subprocess
from http.client import HTTPConnection
PORT=8899; D='/data/小柠檬资源/_tmp_lc/v127/guardtest'; S=D+'/shadow'; BIN='/data/小柠檬资源/_tmp_lc/v127/lemoncore_v127'
os.makedirs(S+'/plugins',exist_ok=True); os.makedirs(S+'/legacy',exist_ok=True); os.makedirs(S+'/mem',exist_ok=True); os.makedirs(S+'/tasks',exist_ok=True); os.makedirs(S+'/logs',exist_ok=True)
for fn in os.listdir('/data/小柠檬资源/_tmp_lc/v127/shadow/plugins'):
    src='/data/小柠檬资源/_tmp_lc/v127/shadow/plugins/'+fn; dst=S+'/plugins/'+fn
    try: open(dst,'wb').write(open(src,'rb').read())
    except Exception: pass
env=dict(os.environ)
env.update({'LEMON_PLUGIN_DIR':S+'/plugins','LEMON_LEGACY_DIR':S+'/legacy','LEMON_MEM_DIR':S+'/mem','LEMON_TASKS_DIR':S+'/tasks','LEMON_LOG_DIR':S+'/logs','LEMON_BLTIN':'0','LEMON_EXECD':'0','LEMON_WATCH':'0','LEMON_WATCH_BPF':'0','LEMON_STATE_DIR':'/data/adb/lemon_core','LEMON_L1_AUDIT':S+'/audit.jsonl','LEMON_L1_ADMIN_FILE':D+'/no_admin','LEMON_L1_CLIENT_TOKENS_FILE':D+'/no_clients','LEMON_CAP_ENFORCE':'0','LEMON_SBX_MODE':'off'})
for k in ('LEMON_L1_ADMIN_TOKEN','LEMON_L1_CLIENT_TOKENS','LEMON_L1_SOURCE_AUTH'): env.pop(k,None)
def req(method,path,body=None):
    c=HTTPConnection('127.0.0.1',PORT,timeout=15); h={}
    if body is not None:
        body=json.dumps(body).encode(); h['Content-Type']='application/json'
    try:
        c.request(method,path,body=body,headers=h); r=c.getresponse(); d=r.read(); c.close(); return r.status,(json.loads(d) if d else None)
    except Exception as e: return 0,{'err':str(e)}
def start():
    lf=open(S+'/shadow.out','ab'); ef=open(S+'/shadow.err','ab')
    p=subprocess.Popen([BIN,str(PORT),'8790','0'],env=env,stdout=lf,stderr=ef,start_new_session=True)
    for _ in range(80):
        c,d=req('GET','/version')
        if c==200 and d and d.get('version')=='1.27.0': return p
        time.sleep(0.1)
    raise SystemExit('start failed')
def stop(p):
    try: os.killpg(p.pid,signal.SIGTERM)
    except Exception: pass
    try: p.wait(timeout=3)
    except Exception:
        try: os.killpg(p.pid,signal.SIGKILL)
        except Exception: pass
def l2(): return req('GET','/l2/enforce')[1]
def mcp(action,**kw):
    params={'action':action}; params.update(kw)
    c,j=req('POST','/mcp',{'jsonrpc':'2.0','id':1,'method':'kernel/l2','params':params})
    return j
P=[0,0]
def rep(ok,name,detail=''):
    P[0 if ok else 1]+=1; print(('PASS ' if ok else 'FAIL ')+name+' | '+str(detail)[:300],flush=True)
os.system('rm -f /data/adb/lemon_core/l2_exec.conf.tmp')
p=start()
try:
    x=l2(); rep(x.get('enabled') is True and len(x.get('rules',[]))==2,'G1 baseline shadow loaded prod 2 rules',[(r['id'],r['action']) for r in x.get('rules',[])])
    j=mcp('set_rule',id='v127_guard_probe',tool='file_delete',rule_action='deny')
    x=l2(); rs={r['id']:r for r in x.get('rules',[])}
    rep('v127_guard_probe' in rs and rs['v127_guard_probe']['tool']=='file_delete','G2 API set_rule add persisted in memory',rs.get('v127_guard_probe'))
    raw=open('/data/adb/lemon_core/l2_exec.conf').read()
    rep('rule=v127_guard_probe' in raw and '\tfile_delete\tdeny' in raw,'G3 l2_exec.conf on disk updated under protect_self=Y (fallback write)',raw.replace('\n',' | ')[:260])
    j=mcp('set_rule',id='v127_guard_probe',tool='file_write_text,file_remove',rule_action='deny')
    raw=open('/data/adb/lemon_core/l2_exec.conf').read()
    rep('rule=v127_guard_probe\tfile_write_text,file_remove\tdeny' in raw,'G4 API modify rule reflected on disk',raw.replace('\n',' | ')[:260])
finally:
    stop(p)
time.sleep(0.5)
rep(req('GET','/version')[0]==0,'G5 shadow 8899 stopped before restart','')
p2=start()
try:
    x=l2(); rs={r['id']:r for r in x.get('rules',[])}
    rep(x.get('enabled') is True and len(rs)==3 and rs.get('v127_guard_probe',{}).get('tool')=='file_write_text,file_remove','G6 restart shadow: rules persisted (add+modify/enforce)',[(k,v['tool'],v['action']) for k,v in rs.items()])
finally:
    stop(p2)
print('RESULT PASS=%d FAIL=%d'%(P[0],P[1]),flush=True)
