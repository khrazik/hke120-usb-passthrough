#!/bin/bash
# Runs the PC self-test, then builds build/rx.bin (CH582M receiver) and build/tx.bin (CH32X035 transmitter). Needs clang, lld, llvm, cc, curl.
set -e; cd "$(dirname "$0")"; mkdir -p build; ./fetch-x035.sh
cc -O1 -w -o build/test test_link.c && ./build/test
C="clang --target=riscv32-unknown-elf -march=rv32imac_zicsr_zifencei -mabi=ilp32 -mno-relax -Os -ffreestanding -fno-builtin -ffunction-sections -fdata-sections -fno-pic -w -Wno-incompatible-pointer-types"
S=sdk; B=build; O=
for s in rx.c $S/CH58x_{clk,gpio,sys,uart1,uart3,usbhostBase,usb2hostBase}.c $S/startup_CH583.S; do o=$B/r_$(basename "${s%.*}").o; $C -Iinc -I$S -DINT_SOFT -c $s -o $o; O="$O $o"; done
ld.lld -T $S/Link.ld --defsym __stack_size=2048 --gc-sections $O $S/libISP583.a -o $B/rx.elf; llvm-objcopy -R .stack -O binary $B/rx.elf $B/rx.bin
$C -O2 -Iinc -Ix035 -c tx.c -o $B/tx.o; $C -Ix035 -c x035/startup_ch32x035.S -o $B/txs.o
ld.lld -T x035/Link.ld --gc-sections $B/txs.o $B/tx.o -o $B/tx.elf; llvm-objcopy -R .stack -O binary $B/tx.elf $B/tx.bin
ls -l $B/rx.bin $B/tx.bin; sha256sum $B/rx.bin $B/tx.bin
