#!/bin/bash
# Downloads WCH's CH32X035 headers, startup code and linker script (their repository has no licence, so they are not included here)
set -e; cd "$(dirname "$0")"; mkdir -p x035; C=af1c85f9dada11d71ceaa8866b8874399567e97e; U=https://raw.githubusercontent.com/openwch/ch32x035/$C/EVT/EXAM
get(){ [ -s "x035/$(basename "$1")" ] || curl -sSfL -o "x035/$(basename "$1")" "$U/$1"; }
get SRC/Peripheral/inc/ch32x035_flash.h
get SRC/Peripheral/inc/ch32x035_gpio.h
get SRC/Peripheral/inc/ch32x035.h
get SRC/Peripheral/inc/ch32x035_misc.h
get SRC/Peripheral/inc/ch32x035_rcc.h
get SRC/Peripheral/inc/ch32x035_usart.h
get SRC/Peripheral/inc/ch32x035_usb.h
get SRC/Core/core_riscv.h
get SRC/Ld/Link.ld
get SRC/Peripheral/inc/PIOC_SFR.h
get SRC/Startup/startup_ch32x035.S
get USB/USBFS/DEVICE/CompositeKM/User/system_ch32x035.h
echo "WCH files in $(pwd)/x035"
