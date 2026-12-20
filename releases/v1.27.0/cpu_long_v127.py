#!/usr/bin/env python3
import time,os,json,urllib.request,sys,datetime
PORT=8788; OUT='/data/小柠檬资源/_tmp_lc/v127/cpu_long.jsonl'; DUR=660; IV=60
def get(p):
    with urllib.request.urlopen(f'http://127.0.0.1:{PORT}{p}',timeout=4) as r: return json.loads(r.read().decode())
def sample(tid):
    try:
        st=open(f'/proc/{tid}/stat').read().rsplit(')',1)[1].split(); ut=int(st[11]); kt=int(st[12])
        rss=0
        for ln in open(f'/proc/{tid}/status'):
            if ln.startswith('VmRSS:'): rss=int(ln.split()[1]); break
        fds=len(os.listdir(f'/proc/{tid}/fd'))
        w=get('/watch'); o=w.get('observer',{})
        return {'ts':time.time(),'iso':datetime.datetime.now().strftime('%Y-%m-%d %H:%M:%S'),'ticks':ut+kt,'utime':ut,'stime':kt,'rss_kb':rss,'fds':fds,'interval_ms':o.get('interval_ms'),'samples':o.get('samples'),'scan_ms_avg_x100':o.get('scan_ms_avg_x100'),'last_scan_ms':o.get('last_scan_ms')}
    except Exception as e: return {'ts':time.time(),'err':str(e)}
w=get('/watch'); tid=w['observer']['pid']
t0=time.time(); end=t0+DUR; prev=None; rows=[]
with open(OUT,'w') as f:
    while time.time()<end:
        r=sample(tid)
        if prev and 'ticks' in r and 'ticks' in prev:
            dt=r['ts']-prev['ts']; d=r['ticks']-prev['ticks']; r['cpu_pct']=round(d*100.0/100.0/dt,3); r['rss_delta_kb']=r['rss_kb']-prev['rss_kb']; r['samples_delta']=r['samples']-prev['samples']
        f.write(json.dumps(r)+'\n'); f.flush(); rows.append(r); prev=r
        time.sleep(min(IV,max(0,end-time.time())))
# summary
valid=[x for x in rows if 'cpu_pct' in x]
if valid:
    tot_ticks=valid[-1]['ticks']-rows[0]['ticks']; dt=valid[-1]['ts']-rows[0]['ts']
    summary={'tid':tid,'duration_s':round(dt,1),'samples':len(valid),'total_ticks':tot_ticks,'cpu_pct_overall':round(tot_ticks*100.0/100.0/dt,3),'max_interval_cpu':max(x['cpu_pct'] for x in valid),'avg_interval_cpu':round(sum(x['cpu_pct'] for x in valid)/len(valid),3),'rss_min_kb':min(x['rss_kb'] for x in rows if 'rss_kb' in x),'rss_max_kb':max(x['rss_kb'] for x in rows if 'rss_kb' in x),'fds_max':max(x['fds'] for x in rows if 'fds' in x),'watch_samples_delta':rows[-1].get('samples',0)-rows[0].get('samples',0)}
    open('/data/小柠檬资源/_tmp_lc/v127/cpu_long_summary.json','w').write(json.dumps(summary,indent=2))
    print('CPU_LONG_DONE',json.dumps(summary))

