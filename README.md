# HKE120 KVM extender: real USB passthrough

I bought this box under the name **KVM EXTENDER 4K 120M**, and was thoroughly disappointed to learn that its USB ports only work with
keyboards and mice. Even those aren't really passed through: the PC sees a made-up keyboard and mouse, and nothing else. I wanted the box to
replace my streaming setup for low-latency gaming, and my gamepad was simply refused.

Turns out the hardware is capable of a little bit more. With a little bit of perseverance, some soldering and a solid Clauding, we got this
thing properly forwarding USB devices. Or rather, *one* USB device: a single device shows up on your computer as itself, while several devices
plugged into the receiver show up as one combined device, but should (mostly) work.

It all travels over a serial line at about 24 KB/s. That is plenty for gamepads, keyboards and mice, and painfully slow for anything else. USB audio
and webcams won't work at all. But if you want to connect a USB stick, you technically can. :>

## What this is

Replacement firmware for the generic **HKE120** HDMI/USB KVM extender (one Cat cable between two boxes).
The original firmware only understands keyboards and mice. This one forwards the USB devices themselves: gamepads
with rumble, hubs, USB sticks, even a Wi-Fi adapter. HDMI keeps working as before.

![Transmitter board](docs/img/tx-board.jpg)

> **Read this first**
> - The original firmware is read-protected in both chips. You **cannot back it up**, and flashing erases it for good.
> - Tested on exactly one pair of boards: `TX-HKE120-1.4-V1.44.03` and `RX-HKE120-1.4-V1.44.03`, dated 2025-09-30.
>   Other extenders sold under similar names can have different chips. Compare yours with [the hardware notes](docs/HARDWARE.md).
> - Both boards must run firmware of the same generation. Flash both.

## Why the original firmware falls short

It looks like a USB extension, but no USB goes through the cable. The original works like this:

1. The receiver talks to your keyboard or mouse itself and keeps only the key presses and movements.
2. It sends those to the transmitter as tiny messages over a slow serial line (57 600 baud). A key press is 8 bytes plus a header and a checksum.
3. The transmitter shows the PC one fixed, made-up keyboard and mouse (`0416:c145`), whatever you plugged in.

So the PC never meets your real device. Anything that is not a keyboard or mouse has no message to travel in, and the receiver turns it away. An
Xbox-type gamepad reports a vendor-specific type (`ff`), and the receiver's own log says:

```
RootDev.bType: ff
Root device is unknown!
```

That is a limit of the software, not of the chips: both can handle general USB devices, and the serial line carries any data. This firmware sends the
device's real descriptors and data over that line instead, about four times faster.

We worked this out from the receiver's log, the messages on the line and what the PC sees, not from the original code, which is read-protected.
Details are in the [hardware notes](docs/HARDWARE.md#original-protocol).

## What works

| Device | Result |
|---|---|
| 8BitDo Ultimate 2.4 GHz gamepad (XInput) | All buttons, sticks, triggers and rumble. Same report timing as plugged straight into the PC (median 6.0 ms) |
| Keyboard + mouse, both ports or through a hub | Works. A SteelSeries Rival 3 Wireless Gen 2 delivered about 700 reports/s |
| Keyboard + mouse + Wi-Fi adapter on one hub | Works at the same time |
| USB stick | Recognised in 2 s, reads at 23 KB/s. Opening files was not tested |
| Realtek RTL8811AU Wi-Fi adapter | Connects to a WPA2 network, 17 KB/s download |

Not tested: a hub behind another hub (the code allows it); gamepad, keyboard and mouse together on a hub; serial adapters; printers; Windows or macOS as the PC.

## Limits

- **Speed: about 24 KB/s for everything together.** The boards join their USB chips by a serial line that tops out at 250 000 baud.
- **All devices appear as one combined device** with the name and ID of the first one (or of one that needs its own driver). The transmitter's chip
  can answer to one USB address only, so it cannot pretend to be a hub. Software that looks for the ID of a second device will not find it.
- **Plugging or unplugging anything restarts all devices** for a second or more.
- **7 input and 7 output endpoints in total.** If they run out, the last HID interfaces of a device are left out (often its settings channel).
- No isochronous transfers: no USB audio, no webcams.
- The receiver's power LED stays dark. The USB chip seems to control it, but I couldn't be bothered to hunt that down. The device has enough
  blinkenlights as it is.

## Install it

You need a 3.3 V USB serial adapter, a 5.1 kΩ resistor and a soldering iron. One script does the rest, for both boards:

| | Get it and start it | Guide with photos |
|---|---|---|
| **Linux** | `curl -L https://github.com/khrazik/hke120-usb-passthrough/archive/refs/heads/main.tar.gz \| tar xz`<br>`./hke120-usb-passthrough-main/flash.sh` | [Linux](docs/INSTALL.md) |
| **Windows** (untested) | [Download the ZIP](https://github.com/khrazik/hke120-usb-passthrough/archive/refs/heads/main.zip), unpack it, double-click `flash.bat` | [Windows](docs/WINDOWS.md) |

## More

- [Hardware: chips, headers, original protocol](docs/HARDWARE.md)
- [How the firmware works](docs/DESIGN.md)

| Folder | Contents |
|---|---|
| `firmware/bin/` | Ready-made `rx.bin` (receiver, rx 11) and `tx.bin` (transmitter, v10) with checksums |
| `firmware/` | Source; `./build.sh` tests, builds and gives exactly the files in `bin/` (built with clang 23) |
| `tools/` | Console, updating the receiver over it, tests |

## Licence

Our code is under the [MIT licence](LICENSE). `firmware/sdk/` comes unmodified from
[openwch/ch583](https://github.com/openwch/ch583) (Apache-2.0, see the licence file there). The CH32X035 headers are downloaded
from [openwch/ch32x035](https://github.com/openwch/ch32x035) during the build, because that repository states no licence.
Nothing of the extender's original firmware is included. This project has no connection to the extender's maker or to WCH.
