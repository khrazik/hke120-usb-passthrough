#!/usr/bin/env python3
"""Measures the transmitter's clock against the PC's. usage: clocktest.py [seconds [trim 0-31]]  (a trim stays until the next restart)"""
import ctypes,fcntl,os,struct,sys,time
d='/sys/bus/usb/devices/%s/'%(os.environ.get('HKE_USB') or sys.exit('set HKE_USB to the extender\'s USB port, e.g. HKE_USB=1-2 (see lsusb -t)')); rd=lambda f:open(d+f).read().strip()
fd=os.open('/dev/bus/usb/%03d/%03d'%(int(rd('busnum')),int(rd('devnum'))),os.O_RDWR)
def get(i=0):
    best=None
    for _ in range(25):                                   # the quickest of 25 answers has the least delay in it
        b=ctypes.create_string_buffer(8); t0=time.monotonic()
        try: n=fcntl.ioctl(fd,0xC0185500,struct.pack('@BBHHHIP',0xC0,0xB3,0x4B48,i,8,500,ctypes.addressof(b)))
        except OSError: continue
        t1=time.monotonic(); T,R=struct.unpack('<II',b.raw)
        if best is None or t1-t0<best[0]: best=(t1-t0,(t0+t1)/2,T,R)
    return best
S=float(sys.argv[1]) if len(sys.argv)>1 else 10
if len(sys.argv)>2: get(int(sys.argv[2])+1); time.sleep(.05)
a=get(); time.sleep(S); b=get(); f=((b[2]-a[2])&0xffffffff)/(b[1]-a[1])
print('trim %d cal %d: %.4f MHz, %+.3f %% (uncertainty %.3f %%)'%(b[3]>>3&31,b[3]>>8&255,f/1e6,(f/48e6-1)*100,(a[0]+b[0])/2/S*100))
