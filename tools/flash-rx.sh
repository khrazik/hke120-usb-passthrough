#!/bin/bash
# First installation of the receiver: waits for U5's serial bootloader (HJ1 BOOT to GND while powering on), checks the model, flashes, verifies.
# usage: flash-rx.sh [rx.bin]   serial port: $HKE_PORT, else the first in /dev/serial/by-id; $WCHISP = path of wchisp
FW=${1:-$(dirname "$0")/../firmware/bin/rx.bin}; PORT=${HKE_PORT:-$(ls /dev/serial/by-id/* 2>/dev/null | head -1)}; W="${WCHISP:-wchisp} -s -p ${PORT:-/dev/ttyUSB0}"
[ -s "$FW" ] || { echo "no firmware file $FW"; exit 2; }
command -v ${W%% *} >/dev/null || { echo "wchisp not found, set WCHISP"; exit 2; }
echo "$(date +%T) waiting for the bootloader on ${PORT:-/dev/ttyUSB0}"
while [ $SECONDS -lt 1800 ]; do
  i=$(timeout 8 $W info 2>&1) || { sleep 0.3; continue; }
  echo "$i" | grep -q 'CH582' || { echo "not a CH582, nothing written"; exit 2; }
  echo "$(date +%T) CH582 found, flashing"
  timeout 90 $W flash "$FW" 2>&1 | sed 's/\x1b\[[0-9;]*m//g' | tr '\r' '\n' | grep -E 'Eras|Writ|written|Verif|rror'
  [ ${PIPESTATUS[0]} -eq 0 ] && { echo "$(date +%T) FLASHED AND VERIFIED"; exit 0; }
  echo "$(date +%T) interrupted; waiting for the next bootloader start"; sleep 1
done
echo "$(date +%T) gave up"; exit 1
