# Installation from Windows

> **Nobody has done this on real Windows yet.** Everything in [INSTALL](INSTALL.md) was done on Linux. These steps come from the documentation and
> source of the tools. `console.py` and `rxupdate.py` were run with Windows Python against a simulated receiver, not a real one.
> If you try it, please open an issue and tell us how it went.
>
> The safe choice is a **Linux live USB stick**: follow [INSTALL](INSTALL.md) as it is. You need Linux for the flashing only, not afterwards.

Read [INSTALL](INSTALL.md) first anyway. The wiring, the photos and the warnings are there and are the same: **3.3 V adapter, never a bare wire
across H4, and no way back to the original firmware.** The `.sh` scripts do not run on Windows; below is what to type instead.

## Prepare

1. Download this repository (green **Code** button, **Download ZIP**) and unpack it.
2. Download `wchisp-v0.3.0-win-x64.zip` from the [wchisp releases](https://github.com/ch32-rs/wchisp/releases/tag/v0.3.0) and put `wchisp.exe` in the unpacked folder.
   It needs the [Visual C++ runtime](https://learn.microsoft.com/en-US/cpp/windows/latest-supported-vc-redist?view=msvc-170).
   Windows Defender has [flagged a wchisp build before](https://github.com/ch32-rs/wchisp/issues/44); its authors believe that was a false alarm.
3. Install [Python](https://www.python.org/downloads/windows/), then `py -m pip install pyserial`.
4. Plug in the serial adapter and look up its number in Device Manager under **Ports (COM & LPT)**. The examples use `COM5`.
5. Open PowerShell in the unpacked folder and set the port for this window:

```powershell
$env:HKE_PORT = "COM5"
```

## 1. Receiver

Wire it up as in [INSTALL](INSTALL.md#1-receiver). This needs no special driver. Start this, then switch the receiver on with BOOT connected to GND:

```powershell
do { .\wchisp.exe -s -p $env:HKE_PORT info } until ($?)
```

It repeats an error until the chip answers. **Check that it says `CH582`.** If not, stop. Then:

```powershell
.\wchisp.exe -s -p $env:HKE_PORT flash firmware\bin\rx.bin
```

When it has verified the file, remove the BOOT wire, switch the receiver off and on, and check:

```powershell
py tools\console.py
```

It should print `HKE120 passthrough rx 11`. Ctrl+C ends it.

## 2. Transmitter

The bootloader needs the WinUSB driver, once per PC:

1. Hold the 5.1 kΩ resistor across H4 and plug the transmitter into the PC, as in [INSTALL](INSTALL.md#2-transmitter).
2. Start [Zadig](https://zadig.akeo.ie/), choose **Options, List All Devices** and select the device with USB ID **`1A86 55E0`** (or `4348 55E0`).
   **Check the ID twice:** a wrong choice here takes away the driver of your keyboard or mouse.
3. Choose **WinUSB** as the new driver and install it. If the device disappears meanwhile, repeat step 1.

Then flash:

```powershell
do { .\wchisp.exe info } until ($?)
```

**Check that it says `CH32X035G8U6`.** If not, stop. The first time, remove the read protection. This is the step that erases the original firmware:

```powershell
.\wchisp.exe config unprotect
```

Unplug, plug in again with the resistor, and run:

```powershell
do { .\wchisp.exe info } until ($?)
.\wchisp.exe flash firmware\bin\tx.bin
```

Unplug, take the resistor away, plug in again. Continue with [Try it](INSTALL.md#3-try-it); Device Manager takes the place of `lsusb`.

If wchisp does not find the chip, or Device Manager shows "This device cannot start (Code 10)": replug and try another USB port.
Others have [reported this](https://github.com/ch32-rs/wchisp/issues/20) with WCH bootloaders on Windows. If it stays that way, use the Linux stick.

## Updates and console keys

To send a key to the receiver, use a second PowerShell window while `console.py` runs. Do not use `echo s >> ...` there: older PowerShell versions
write a text format the tool does not understand.

```powershell
Add-Content tools\cmd.txt s
```

- **Receiver:** close `console.py`, then `py tools\rxupdate.py firmware\bin\rx.bin`.
- **Transmitter:** with `console.py` running, `Add-Content tools\cmd.txt B`, then the last two commands of step 2. No resistor needed.

The other tools (`echotest.py`, `clocktest.py`, `phy.py`, `padwatch.py`, `rumble.py`, `txboot.py`) are for Linux only.

## Using the extender with a Windows PC

Also untested. One device at a time keeps its own ID and descriptors, so Windows should load its normal driver. With several devices, Windows sees one
combined device. If the first one needs its own driver, such as an Xbox-type gamepad, Windows may give that driver the whole device and ignore the rest.
