#!/usr/bin/env python3
"""Sends control writes that the transmitter answers itself and checks header + data. usage: echotest.py [seconds]
The data starts with a second, marked header, so a header overwritten by its own data is recognised (and stays harmless)."""
import ctypes,errno,fcntl,glob,os,random,struct,sys,time,collections
d='/sys/bus/usb/devices/%s/'%(os.environ.get('HKE_USB') or sys.exit('set HKE_USB to the extender\'s USB port, e.g. HKE_USB=1-2 (see lsusb -t)')); rd=lambda f:open(d+f).read().strip()
fd=os.open('/dev/bus/usb/%03d/%03d'%(int(rd('busnum')),int(rd('devnum'))),os.O_RDWR)
def ctl(t,r,v,i,buf,n): return fcntl.ioctl(fd,0xC0185500,struct.pack('@BBHHHIP',t,r,v,i,n,1000,ctypes.addressof(buf)))
def trace(why):
    b=ctypes.create_string_buffer(256)
    try: ctl(0xC0,0xB2,HK,0,b,204)
    except OSError as e: return print(why,'no trace',e)
    tn,m,l=struct.unpack_from('<III',b.raw); T=['OUT','?','IN','SETUP']; S=['idle','outdata','wait','indata','statin']
    f=lambda x:'%s%d%s'%(T[x>>4&3],x&15,'' if x&64 else '!')
    ev=[b.raw[12+4*(i%48):16+4*(i%48)] for i in range(max(0,tn-48),tn)]
    if why: print(why,'|',' '.join('%s/%s/%d%s'%(f(x[0]),S[x[1]] if x[1]<5 else x[1],x[2],'') for x in ev[-26:]))
    return tn,m,'%.1f us'%(l/48)
HK=0x4B48; c=collections.Counter(); T=float(sys.argv[1]) if len(sys.argv)>1 else 30; t0=time.time(); random.seed(1); ex=[]
while time.time()-t0<T:
    n=random.choice((8,64,65,128,196,196,196,254)); i=random.randrange(0x8000); c['sent']+=1
    p=struct.pack('<BBHHH',0x40,0xB1,HK,0xBAD0,n)+random.randbytes(n-8); b=ctypes.create_string_buffer(p,n); a=ctypes.create_string_buffer(300)
    try: ctl(0x40,0xB1,HK,i,b,n)
    except OSError as e: c['write '+errno.errorcode[e.errno]]+=1; sum(v for k,v in c.items() if ' E' in k)<5 and trace('write failed n=%d'%n); time.sleep(.01); continue
    try: ctl(0xC0,0xB1,HK,0,a,264)
    except OSError as e: c['read '+errno.errorcode[e.errno]]+=1; sum(v for k,v in c.items() if ' E' in k)<5 and trace('read failed'); time.sleep(.01); continue
    g=a.raw[:8+n]; h=struct.pack('<BBHHH',0x40,0xB1,HK,i,n)
    if g==h+p: c['ok']+=1
    elif g[:8]!=h: c['HEADER OVERWRITTEN' if g[4:6]==b'\xd0\xba' else 'header wrong']+=1; ex.append(g[:8].hex(' ')); trace('bad header')
    else: c['DATA WRONG']+=1; ex.append('n %d first bad byte %d'%(n,next(j for j in range(n) if g[8+j]!=p[j])))
print('events, stuck, longest interrupt:',trace('')); print('%.0f s'%(time.time()-t0),dict(c)); print('\n'.join(ex[:6])); sys.exit(c['ok']!=c['sent'])
