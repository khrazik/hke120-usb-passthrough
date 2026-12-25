# History

One evening, 25 to 26 December 2026. A hobby project "for the sheer love of the game": the hardware belongs to its owner, the code and these notes
were written together with Claude Code. The owner did all the soldering, measuring, plugging and key mashing.

| Time | What happened |
|---|---|
| 19:48 | The new extender passes video, but its USB ports only accept a keyboard and a mouse. *"Let's say I'm adventurous. Can we reprogram the little bugger?"* |
| 19:54 to 20:46 | Boards opened, chip markings are gone. A long hunt for a serial port, part of it with the ground wire on VCC |
| 20:49 | HJ1 TX talks: `TXR Technology`, firmware `HKE120-RX-1.4-V1.44.02` |
| 21:02 | The log shows why the gamepad is refused: `Root device is unknown!` |
| 21:44 | A re-soldered BOOT joint later, the bootloader answers: U5 is a WCH CH582. Read protection is on, so no backup |
| 21:59 | *"If that thing only does mouse and keyboard, USB ports are useless to me. Can we just yolo this?"* The receiver's original firmware is erased |
| 22:18 | The original serial protocol is decoded: `ab 08 ...` for keys, `ba 01 ...` for LEDs |
| 22:50 | The same bytes are found on the transmitter board, at transistor Q4. First plan: tap them there with a Raspberry Pi Pico |
| 23:06 to 23:09 | With 5.1 kΩ across H4, U17 identifies itself as a CH32X035G8U6. It can be flashed over its own USB port, so no Pico |
| 23:17 | The transmitter's original firmware is erased too |
| 23:27 to 23:36 | **The gamepad works through the cable**, rumble included |
| 23:49 | Second generation: both ports at once, merged into one device, cable at 250 000 baud |
| 23:59 | Hub, USB stick and Wi-Fi adapter all fail |
| 00:07 | The receiver updates itself over the console, no more BOOT wire. Hub timing fixed |
| 00:18 | *"The transmitter does not have a 5v supply plugged in."* That remark solves the random USB errors: the driver was set for 5 V |
| 00:23 | Keyboard, mouse and Wi-Fi adapter work together on one hub |
| 00:37 | **The PC is on Wi-Fi through a KVM extender**, at 17 KB/s |
| 00:39 | The last big bug: timers that went wrong after 36 idle seconds. It had made the Wi-Fi login a matter of luck |
| 00:42 | A USB stick reads at the full speed of the cable. The boxes are screwed back together |

## Wrong turns

- The plan to add a Pico, dropped once U17 turned out to be flashable.
- The idea that the transmitter could pretend to be a USB hub. The chip answers to one address only.
- Restarting the receiver into its bootloader by erasing its first page. It was not reliable. The console updater replaced it.
- Four wrong explanations for the random USB errors: overwritten request headers, lost ones, a stuck interrupt, and an inaccurate clock.
  A self-test, an event trace and a clock measurement ruled them out one by one.
- Blaming a mistyped Wi-Fi password for what was a timer bug in this firmware.

## Firmware generations

| Generation | Receiver | Transmitter | What it did |
|---|---|---|---|
| 1 | rx 2 | v3 | One device at a time, 115 200 baud |
| 2 | rx 11 | v10 | Both ports, hubs, several devices merged |

Generation 1 is the first commit of this repository. Both generations rebuild byte for byte from their source to the files that ran on the boards.
