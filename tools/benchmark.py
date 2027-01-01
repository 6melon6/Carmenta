"""Process measurements for Carmenta. Python 3.10+ and psutil, Windows x64."""
import argparse,subprocess,os,threading,json,statistics,time,math
from pathlib import Path
import psutil

def run(args):
    if args.out.exists(): raise SystemExit('Report exists, please choose another output name')
    env=os.environ.copy()
    env.update(CARMENTA_PROBE=args.mode,CARMENTA_FIXTURE=args.fixture.resolve().as_posix(),CARMENTA_SECONDS=str(args.seconds))
    start=time.perf_counter()
    p=subprocess.Popen([str(args.exe.resolve())],env=env,stdout=subprocess.PIPE,stderr=subprocess.STDOUT)
    events=[];samples=[];durations=[];last=-1
    def read_pipe():
        for line in p.stdout:
            txt=line.decode('utf-8','replace').strip()
            fields=txt.split()
            if len(fields)<2:continue
            try: at=float(fields[0])-start*1000
            except ValueError:continue
            events.append([round(at,3),fields[1],*fields[2:]])
            if args.verbose or fields[1] in ['window','scanned','done','error','qml','frames','cycle']:
                print(round(at),txt.split(' ',1)[1],flush=True)
    t=threading.Thread(target=read_pipe); t.start()
    proc=psutil.Process(p.pid)
    print('player pid',p.pid,flush=True)
    while p.poll() is None:
        try:
            rss=proc.memory_info().rss/1048576
            ct=proc.cpu_times()
        except psutil.Error:break
        seconds=time.perf_counter()-start
        samples.append([round(seconds,3),round(rss,2),round(ct.user+ct.system,4)])
        if seconds>args.seconds+55:
            p.terminate()
            print('Timeout, stopped test child')
            break
        time.sleep(.25 if seconds<20 else 1)
    p.wait(); t.join()
    for a in events:
        if a[1]=='activate':last=a[0]
        elif a[1]=='swap' and last>=0:durations.append(round(a[0]-last,3));last=-1
    def select(key):return [e for e in events if e[1]==key]
    def first(key):
        x=select(key)
        return x[0][0] if x else None
    def delta(key):
        return round(first(key)-first('scan'),3) if first(key) and first('scan') else None
    def stats(data):
        if not data:return None
        s=sorted(data)
        return dict(n=len(data),median=round(statistics.median(data),3),p95=s[math.ceil(len(s)*.95)-1],max=s[-1])
    cpu=None
    quiet=[v for v in samples if v[0]>3]
    if len(quiet)>1:
        cpu=round(100*(quiet[-1][2]-quiet[0][2])/(quiet[-1][0]-quiet[0][0])/os.cpu_count(),4)
    def memory(a,b):return stats([v[1] for v in samples if v[0]>=a and v[0]<b])
    summary=dict(mode=args.mode,exit=p.returncode,wall_s=round(time.perf_counter()-start,3),first_swap_ms=first('window'),
        batch_ms=delta('batch'),enumeration_ms=delta('scanned'),commands=len(select('activate')),
        textures=len(select('texture')),decode_errors=len(select('error')),qml_warnings=len(select('qml')),
        hardware=sum(int(float(v[2])) for v in select('hwcopy')),first_video_swap_ms=durations[0] if durations else None,
        later_swaps_ms=stats(durations[1:]),frames=select('frames'),cpu_average_after_3s_pct=cpu,
        working_set_MiB=memory(0,1e9),minutes_MiB=[memory(i,i+60) for i in range(0,int(samples[-1][0])+1,60)] if samples else [],
        ended=bool(select('done')))
    data=dict(summary=summary,events=events,samples_s_MiB_cpuSeconds=samples)
    args.out.write_text(json.dumps(data,ensure_ascii=False,indent=1),encoding='utf-8')
    print(json.dumps(summary,ensure_ascii=False))
    return int(bool(p.returncode or not summary['ended'] or summary['qml_warnings']))

if __name__=='__main__':
    a=argparse.ArgumentParser(description=__doc__)
    a.add_argument('--exe',required=True,type=Path);a.add_argument('--fixture',required=True,type=Path)
    a.add_argument('--mode',default='smoke',choices=['idle','browser','smoke','visible','early','nested','stress','burst','software','matrix','profile','demo','small','eof','noaudio','hdr','keys','privacy','seektest','drives','locked','longpath','background','grid','scrub','large','showcase','gridSmall','marathon','fullscreen','quality','screen'])
    a.add_argument('--seconds',type=int,default=30);a.add_argument('--verbose',action='store_true')
    a.add_argument('--out',required=True,type=Path)
    raise SystemExit(run(a.parse_args()))
