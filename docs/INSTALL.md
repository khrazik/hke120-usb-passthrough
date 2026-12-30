# Installation from Linux

**This erases the original firmware of both boards. There is no way back**, because it cannot be read out first - nor did we especially bother doing it.

On Windows? See [Installation from Windows](WINDOWS.md).

You need:

- a **3.3 V** USB serial adapter (FT232 or similar) and four wires
- a resistor of about **5.1 kΩ**
- a soldering iron: HJ1 has bare holes, a pin header is strongly recommended

## Start

Paste this into a terminal:

```bash
curl -L https://github.com/khrazik/hke120-usb-passthrough/archive/refs/heads/main.tar.gz | tar xz
./hke120-usb-passthrough-main/flash.sh
```

The script downloads the flashing program, finds the serial adapter, tells you what to do, waits for each board, refuses the wrong chip, writes and
verifies. It may ask for your password once per board, because Linux protects these devices. The two steps below show what it asks you to do.

To flash only one board: `flash.sh rx` (receiver) or `flash.sh tx` (transmitter).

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

Set the adapter's jumper to **3.3 V**, not 5 V.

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
4. The first time, the script removes the read protection and asks you to unplug and plug in again **with the resistor**.
5. When it is done, take the resistor away, unplug, plug in again.

## 3. Try it

Connect the network cable, switch both on and plug a device into the receiver. The PC should see it a second or two later.

The transmitter only appears on the PC while something is plugged into the receiver. An empty receiver means no USB device; that is normal.

## Updates

No BOOT wire and no resistor once this firmware runs, only the three serial wires. Consider leading them out of the case.
This needs Python 3 with `pyserial`. With several serial adapters, set `HKE_PORT=/dev/...`.

- **Receiver:** close `console.py`, then `python3 tools/rxupdate.py firmware/bin/rx.bin`. The image is sent, checked, and only then installed.
  If power fails during the last second, use the BOOT wire again.
- **Transmitter:** with `console.py` running, `echo B >> tools/cmd.txt`, then `./flash.sh tx`.
- `tools/txboot.py` is meant to do the same for the transmitter without any serial wires. It has **not been tested**.

Neither board can be bricked by a bad image: both bootloaders are in ROM and always reachable with BOOT or H4.

## Building

`firmware/build.sh` needs clang with RISC-V support, lld, llvm, a C compiler for the PC, and curl. The results are in `firmware/build/`.
Compare them with `firmware/bin/SHA256SUMS`; another compiler version can give different but equally good files.

## If something does not work

- `python3 tools/console.py` shows what the receiver is doing. It should start with `HKE120 passthrough rx 12` and `running at 250000 baud`.
- Console: `echo s >> tools/cmd.txt` shows statistics every 2 s, `d` lists the devices, `L` measures the cable again.
- With the console running, `echo R >> tools/cmd.txt` briefly disconnects all forwarded devices from the PC and presents them again. If none are visible, it retries reading the detected devices. Wait for storage transfers to finish first.
- RX 12 retries a single attached device that stays unconfigured for 8 seconds, at most twice. Five seconds of successful configuration rearms recovery. Idle input alone never triggers it.
- The PC does not notice the extender after a restart: replug it. Some hubs miss a very quick reconnect.
- Wi-Fi adapter is there but off: Linux remembers the Wi-Fi switch per USB port. Try `nmcli radio wifi on`.
- `tools/echotest.py` checks thousands of requests to the transmitter alone. Set `HKE_USB` to its port first.
