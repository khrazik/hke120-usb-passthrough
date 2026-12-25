#!/usr/bin/env python3
"""Rumble test for the 8BitDo gamepad: heavy motor, light motor, both; 1 s each."""
import fcntl,glob,os,struct,time
d=next('/dev/input/'+os.path.basename(p) for p in glob.glob('/sys/class/input/event*') if 'Wired Controller' in open(p+'/device/name').read())
f=os.open(d,os.O_RDWR); print(d)
for name,strong,weak in(('heavy',0xffff,0),('light',0,0xffff),('both',0xffff,0xffff)):
    b=bytearray(struct.pack('HhHHHHHxxHH28x',0x50,-1,0,0,0,1000,0,strong,weak)); fcntl.ioctl(f,0x40304580,b)   # EVIOCSFF
    i=struct.unpack_from('h',b,2)[0]; os.write(f,struct.pack('llHHi',0,0,0x15,i,1)); print(time.strftime('%T'),name,flush=True)
    time.sleep(1.8); fcntl.ioctl(f,0x40044581,i)                                                                 # EVIOCRMFF
os.close(f)
