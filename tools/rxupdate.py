#!/usr/bin/env python3
"""Updates the running receiver firmware over the HJ1 console. usage: rxupdate.py firmware/bin/rx.bin   (close console.py first; port as in console.py)"""
import glob,os,serial,sys,time
d=open(sys.argv[1],'rb').read(); assert b'HKE120 passthrough rx' in d,'not a receiver image'; d+=b'\xff'*(-len(d)%256)
c=0xffff
for b in d: x=(c>>8)^b; x^=x>>4; c=(c<<8^x<<12^x<<5^x)&0xffff
s=serial.Serial(os.environ.get('HKE_PORT') or next(iter(sorted(glob.glob('/dev/serial/by-id/*'))),'/dev/ttyUSB0'),115200,timeout=6)
s.reset_input_buffer(); s.write(b'U'); r=s.read_until(b'UPDATE\r\n'); assert r.endswith(b'UPDATE\r\n'),'the receiver does not answer'
def ok(w):
    r=s.read(1)
    if r!=b'K': sys.exit('stopped at %s: %r'%(w,r+s.read_until(b'\n')))
s.write(len(d).to_bytes(4,'little')+c.to_bytes(2,'little')); ok('start')
for i in range(0,len(d),256): s.write(d[i:i+256]); ok(i)
r=s.read_until(b'\n'); print(time.strftime('%H:%M:%S'),len(d),'bytes, receiver says',r.strip().decode())
s.timeout=.5; b=b''; t=time.time()+8
while time.time()<t and b'passthrough rx' not in b: b+=s.read(200)
print(time.strftime('%H:%M:%S'),'restarted' if b'passthrough rx' in b else 'NO RESTART SEEN',b[-60:]); sys.exit(b'passthrough rx' not in b)
