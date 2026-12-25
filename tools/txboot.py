#!/usr/bin/env python3
"""Restarts the transmitter into its USB bootloader over plain USB (no adapter, no resistor). NOT TESTED yet. Run with sudo, then flash-tx.sh.
usage: txboot.py /dev/bus/usb/BBB/DDD   (the extender's device in lsusb; something must be plugged into the receiver)"""
import fcntl,os,struct,sys
f=os.open(sys.argv[1],os.O_RDWR)
try: fcntl.ioctl(f,0xC0185500,struct.pack('BBHHHIP',0x40,0xB0,0x4B48,0x3145,0,300,0))   # USBDEVFS_CONTROL
except OSError as e: print('sent (',e,')')
