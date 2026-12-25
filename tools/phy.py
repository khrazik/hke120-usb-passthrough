#!/usr/bin/env python3
"""Shows the transmitter's supply and USB driver setting. usage: phy.py [5|3]  sets the driver for a 5 V / 3.3 V supply until the next restart"""
import ctypes,fcntl,os,struct,sys
d='/sys/bus/usb/devices/%s/'%(os.environ.get('HKE_USB') or sys.exit('set HKE_USB to the extender\'s USB port, e.g. HKE_USB=1-2 (see lsusb -t)')); rd=lambda f:open(d+f).read().strip()
fd=os.open('/dev/bus/usb/%03d/%03d'%(int(rd('busnum')),int(rd('devnum'))),os.O_RDWR); b=ctypes.create_string_buffer(16)
i={'5':0x100,'3':0x200}.get((sys.argv+[''])[1],0)
fcntl.ioctl(fd,0xC0185500,struct.pack('@BBHHHIP',0xC0,0xB3,0x4B48,i,16,500,ctypes.addressof(b)))
w=struct.unpack('<4I',b.raw); print('above detector steps:',[k for k in range(4) if w[2]>>k&1],'| driver set for',('5 V','3.3 V')[w[3]>>6&1])
