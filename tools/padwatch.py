#!/usr/bin/env python3
"""Waits for the 8BitDo gamepad on this PC, records 20 s of input from its first event, prints a summary.
Optional argument: ignore a gamepad whose sysfs path contains this, e.g. /1-2/ (the extender)."""
import glob,os,select,struct,sys,time,collections
def find():
    for p in glob.glob('/sys/class/input/event*'):
        try:
            if 'Wired Controller' in open(p+'/device/name').read() and not(sys.argv[1:] and sys.argv[1] in os.path.realpath(p)): return '/dev/input/'+os.path.basename(p)
        except OSError: pass
end=time.time()+1500; c=collections.Counter(); rng={}; first=None; drops=0; gaps=[]
while time.time()<end and not(first and time.time()-first>20):
    d=find()
    if not d: time.sleep(.2); continue
    try: f=os.open(d,os.O_RDONLY|os.O_NONBLOCK)
    except OSError: time.sleep(.2); continue
    print(time.strftime('%T'),'gamepad on',d,flush=True); last=None
    try:
        while time.time()<end and not(first and time.time()-first>20):
            if not select.select([f],[],[],.5)[0]: continue
            for s,u,t,k,v in struct.iter_unpack('llHHi',os.read(f,24*64)):
                if t==0:
                    now=s+u/1e6
                    if last: gaps.append(now-last)
                    last=now
                if t in(1,3): first=first or time.time()
                if t==1: c[k,v]+=1
                if t==3: a=rng.setdefault(k,[v,v,0]); a[0]=min(a[0],v); a[1]=max(a[1],v); a[2]+=1
    except OSError as e: drops+=1; print(time.strftime('%T'),'gamepad gone:',e,flush=True)
    os.close(f)
print('buttons (code: presses/releases):',{hex(k):(c[k,1],c[k,0]) for k in sorted({k for k,_ in c})})
print('axes (code: min,max,changes):',rng); g=sorted(gaps)
if g: print('reports %d, median gap %.1f ms, 95%% %.1f ms'%(len(g),g[len(g)//2]*1e3,g[len(g)*95//100]*1e3))
print('gap histogram (ms: count):',dict(sorted(collections.Counter(round(x*500)*2 for x in gaps).items())))
print('drops',drops)
