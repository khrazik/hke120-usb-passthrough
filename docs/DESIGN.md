# How it works

```
devices -- [ U5 CH582M ] ==== serial line in the Cat cable ==== [ U17 CH32X035 ] -- PC
            USB host                 250 000 baud                 USB device
            rx.c, merge.h              link.h                       tx.c
```

The receiver is a small USB host. It finds the devices, joins their descriptors into one composite device and reads their data.
The transmitter shows that composite to the PC and knows almost nothing about it: control requests travel to the receiver and back.

## Link (`link.h`)

Frames are `A5 type length payload crc16`. The header comment in `link.h` lists all types.

- Endpoint data carries a 4-bit sequence number and is repeated until confirmed. At most two packets per input endpoint are under way.
- The transmitter reports every 10 ms what it has received and what the PC has taken.
- The receiver measures the cable at every start (60 frames each way per speed) and picks the fastest clean one. It slows down if frames get damaged.
- Without a valid frame for 0.5 s the transmitter returns to 115 200 baud, so both ends always meet again.

`test_link.c` runs on the PC: 180 000 frames with random damage, and descriptor merging including the overflow case.

## Merging (`merge.h`)

Interfaces, endpoints and strings are renumbered, and requests are translated back on the way to the device. A device with a
vendor-specific driver goes first, so it keeps its own ID and the PC loads the right driver.

## Lessons that cost time

Useful if you change the code or work with these chips:

- **Never store the time of the next try.** The receiver's 32-bit clock wraps every 71.6 s. An endpoint that had been idle for 36 to 72 s
  looked as if its next try was in the future, and was dead for up to 36 s. Compare elapsed time only: `now() - last >= gap`.
- **The transmitter's supply decides the USB driver setting.** Below 4 V, WCH's example sets `USB_PHY_V33` and the 1.5 kΩ pull-up. With the 5 V
  setting, about one control request in a few hundred to a few thousand failed. The firmware measures the supply and never uses the 3.3 V setting above 4 V.
- **A SETUP packet cannot be refused.** A device that is busy at that moment simply does not answer, and after three tries the PC reports an error.
  USB is therefore handled in a short interrupt that runs from RAM.
- **`-32` from a device behind a hub is not always a refusal.** Hubs also report it when a full-speed device did not answer three times.
- **The CH32X035's bus-reset flag fires falsely**, about once per input report. A real reset holds both lines low, so check them.
- **A hub switches a port off** if its device still talks at the end of a 1 ms frame. The receiver starts nothing that cannot finish in time.
- **The 8BitDo dongle restarts after 4 s** if nobody reads its input endpoint, and ignores control requests meanwhile. The receiver always reads it.
- WCH's startup code runs `main` in user mode on the CH582. Writing `mstatus` there is an illegal instruction.
- After a software reset the CH582 runs its program again. Only power-on with BOOT low starts the ROM bootloader, hence the console updater.
