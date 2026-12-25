# Hardware

Two boxes, one Cat cable, HDMI in one direction, USB in the other. Point to point, no network switch in between.
"Transmitter" (TX) is the box at the PC, "receiver" (RX) the one at the monitor.

| | Transmitter | Receiver |
|---|---|---|
| Board | `TX-HKE120-1.4-V1.44.03`, 2025-09-30 | `RX-HKE120-1.4-V1.44.03`, 2025-09-30 |
| Original USB firmware | unknown version, read-protected | `HKE120-RX-1.4-V1.44.02`, "TXR Technology @ Nov 10 2025", read-protected |
| **USB chip** | **U17 = WCH CH32X035G8U6** (RISC-V, 48 MHz, QFN28) | **U5 = WCH CH582M** (RISC-V, 60 MHz, 448 KB flash, QFN48, 32 MHz crystal) |
| Video chip | under the heat sink, not identified | U7 = GSCoolink GSV5010A |
| Second controller | U4, LQFP48, marking removed | U3, LQFP48, marking removed |
| Transformer | FLT SHG24701 | FLT SHG24701 |

Only U17 and U5 get new firmware. U3 and U4 are left alone; they were never identified.

![Receiver board](img/rx-board.jpg)
![Receiver, U5](img/rx-u5.jpg)
![Receiver, U7 GSV5010A](img/rx-gsv5010a.jpg)
![Receiver, U3 without marking, and the BOOT jumper J5](img/rx-u3.jpg)

## Headers

**Receiver HJ1** is U5's serial port, 115200 baud, 3.3 V. From the square pad: 5V, RX, TX, GND, BOOT.
BOOT is U5's pin PB22; low at power-on starts the serial bootloader.

The other headers do **not** lead to U5. HJ2 and J6 stayed silent. J1, J3 and the separate BOOT jumper J5 sit at U3 and probably belong to it.

**Transmitter H4** is U17's bootloader jumper: one hole carries about 4.5 V, the other leads to USB D+. See [INSTALL](INSTALL.md) before
touching it. J1, J3, J5, J6 and BOOT sit at U4 and probably belong to it.

![Transmitter headers at U4](img/tx-headers.jpg)

## The serial line between the USB chips

The boards carry a plain serial line across the Cat cable, next to the video. It does not care about baud rate or content:

| | Receiver U5 | Transmitter U17 |
|---|---|---|
| Receiver to transmitter | PA5 (UART3 TX) | PB11 (USART1 RX), through Q4 |
| Transmitter to receiver | PA4 (UART3 RX) | PB10 (USART1 TX), through Q2 |

Q2 and Q4 are level shifters and limit the speed: 250 000 baud passed 60 of 60 test frames, 300 000 passed none.
Point 1 in this picture is a good place to listen in:

![Tap points](img/tx-link-tap.jpg)

## Power

The transmitter runs from the PC's USB port alone. Measured with U17's voltage detector, its supply is then between 3 and 4 V, not 5 V.
That matters for the USB driver setting, see [DESIGN](DESIGN.md).

## Original protocol

57600 baud, 8N1. The last byte is the sum of all bytes before it.

| Direction | Frame | Meaning |
|---|---|---|
| RX to TX | `ab 08 <8 bytes> <sum>` | keyboard report (USB boot format) |
| TX to RX | `ba 01 <1 byte> <sum>` | keyboard LEDs |

With the original firmware the PC always sees the same fixed keyboard and mouse, `0416:c145`, low speed. The receiver rejected the gamepad
with `RootDev.bType: ff` / `Root device is unknown!`. The mouse frame was not decoded.
