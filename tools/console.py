#!/usr/bin/env python3
"""Receiver console (HJ1, 115200): prints its log and sends it whatever is appended to tools/cmd.txt, e.g.  echo s >> tools/cmd.txt
Keys: s statistics, v data to the devices / everything / off, d devices, R reconnect USB to the PC, L measure the cable, E damage 1 frame in 50 (test),
B transmitter to its bootloader. Serial port: $HKE_PORT, else the first one in /dev/serial/by-id. Stops after 2 hours."""
import glob,serial,time,os,sys
P=os.environ.get('HKE_PORT') or next(iter(sorted(glob.glob('/dev/serial/by-id/*'))),'/dev/ttyUSB0'); C=os.path.join(os.path.dirname(os.path.abspath(__file__)),'cmd.txt')
open(C,'w').close(); pos=0; end=time.monotonic()+7200; down=False; buf=b''; last=0
while time.monotonic()<end:
    try:
        with serial.Serial(P,115200,timeout=0.05) as s:
            print(time.strftime('%H:%M:%S'),'console open',flush=True); down=False
            while time.monotonic()<end:
                d=s.read(1024); buf+=d
                if d: last=time.monotonic()
                elif buf and time.monotonic()-last>0.3: buf+=b' <partial>\n'
                while b'\n' in buf:
                    l,buf=buf.split(b'\n',1); print(time.strftime('%H:%M:%S'),l.rstrip(b'\r').decode('ascii','backslashreplace'),flush=True)
                with open(C) as f: f.seek(pos); new=f.read(); pos=f.tell()
                for l in new.splitlines():
                    print(time.strftime('%H:%M:%S'),'>>',l,flush=True); s.write(l.encode()+(b'\n' if len(l)>1 else b'')); time.sleep(.05)
    except (serial.SerialException,OSError):
        if not down: print(time.strftime('%H:%M:%S'),'ADAPTER DROPPED',flush=True); down=True
        time.sleep(1)
