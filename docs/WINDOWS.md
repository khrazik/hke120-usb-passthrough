# Installation from Windows

> **Nobody has done this on real Windows yet.** The script was tested with a simulated flashing program, and the same steps work on Linux with real
> boards. If you try it, please open an issue and tell us how it went. The proven way is a **Linux live USB stick** and
> [Installation from Linux](INSTALL.md); you need Linux for the flashing only.

**This erases the original firmware of both boards. There is no way back**, because it cannot be read out first.

You need:

- a **3.3 V** USB serial adapter (FT232 or similar) and four wires
- a resistor of about **5.1 kΩ**
- a soldering iron: HJ1 has bare holes, a pin header is strongly recommended
- Windows 10 or 11, 64 bit

## Start

1. [Download the ZIP](https://github.com/khrazik/hke120-usb-passthrough/archive/refs/heads/main.zip), right-click it and choose **Extract All**.
2. Double-click **`flash.bat`** in the unpacked folder. If Windows warns about an unknown program, choose **More info**, **Run anyway**.

The script downloads what it needs, finds the serial adapter, tells you what to do, waits for each board, refuses the wrong chip, writes and
verifies. The steps below show what it asks you to do.

## 1. Receiver (the box at the monitor)

Open the box and find **HJ1** at the edge of the board. HJ2 right beside it has the same labels but is the wrong one.

![HJ1 pins](img/rx-hj1-wiring.jpg)

With the receiver **off**, connect:

| Receiver | Adapter | In the photos |
|---|---|---|
| GND, on HJ1 or J6 | GND | black (on J6) |
| HJ1 TX | RXD | orange |
| HJ1 RX | TXD | blue |
| HJ1 5V | **nothing** | |
| HJ1 BOOT | GND, only while flashing | |

Set the adapter's jumper to **3.3 V**, not 5 V. Swapping GND and VCC cost us an evening of false readings, so check twice.

![Wires on HJ1](img/rx-hj1-connected.jpg)
![Receiver and FT232 adapter](img/rx-ft232-connected.jpg)

Switch the receiver **on**. The script does the rest. If a wire slips, switch off and on; it tries again.
Afterwards remove the BOOT wire and switch the receiver off and on.

If the script keeps waiting: unplug the adapter's TXD wire, switch on, then connect it. A powered adapter can feed the chip through that wire
and keep it from starting cleanly.

## 2. Transmitter (the box at the PC)

This one is flashed over its normal USB cable. The resistor across **H4** makes it start its bootloader.

![H4](img/tx-h4-bootloader.jpg)

1. Unplug everything from the transmitter, power too.
2. Hold the **5.1 kΩ resistor** in the two holes of H4. **Never use a bare wire:** one hole carries about 4.5 V, the other is a USB data line.
3. Plug the USB cable into the PC. After a second you can let go of the resistor.
4. The first time on a computer, a program called **Zadig** opens to install a driver. Allow it, check that it shows USB ID **1A86 55E0** and **WinUSB**, and
   click **Install Driver**. It closes by itself.
5. The script then removes the read protection, the first time, and asks you to unplug and plug in again **with the resistor**.
6. When it is done, take the resistor away, unplug, plug in again.

## 3. Try it

Connect the network cable, switch both on and plug a device into the receiver. The PC should see it a second or two later.

The transmitter only appears on the PC while something is plugged into the receiver. An empty receiver means no USB device; that is normal.

## If something does not work

- **wchisp.exe disappears:** Windows Defender has [flagged a wchisp build before](https://github.com/ch32-rs/wchisp/issues/44); its authors believe that was a
  false alarm. The script checks that it gets exactly the published file.
- **The transmitter is not found although the driver is installed, or Device Manager shows "Code 10":** replug it with the resistor and try another USB port.
  Others have [reported this](https://github.com/ch32-rs/wchisp/issues/20) with chips of this maker. If it stays that way, use the Linux stick.
- **Zadig shows an empty list:** replug the transmitter with the resistor. If you once installed WCH's own tools, choose **Options, List All Devices** and pick
  `1A86 55E0`. Check the ID twice: a wrong choice takes away the driver of your keyboard or mouse.
- **The wrong serial port is used:** open a command prompt in the folder, type `set HKE_PORT=COM5` with your number, then `flash.bat`.
- **Only one board:** `flash.bat rx` (receiver) or `flash.bat tx` (transmitter) in a command prompt.

## Updates

No BOOT wire and no resistor once this firmware runs, only the three serial wires. This needs [Python](https://www.python.org/downloads/windows/) and
`py -m pip install pyserial`. In a command prompt in the folder, with your port number:

- **Receiver:** `set HKE_PORT=COM5`, then `py tools\rxupdate.py firmware\bin\rx.bin`
- **Transmitter:** `set HKE_PORT=COM5`, then `py tools\console.py`. In a second command prompt: `echo B>>tools\cmd.txt`, then `flash.bat tx`.

`console.py` also shows what the receiver is doing. The other tools are for Linux only.

## Using the extender with a Windows PC

Also untested. One device at a time keeps its own ID and descriptors, so Windows should load its normal driver. With several devices, Windows sees one
combined device. If the first one needs its own driver, such as an Xbox-type gamepad, Windows may give that driver the whole device and ignore the rest.
