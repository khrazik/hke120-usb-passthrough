#!/bin/bash
# Transmitter: waits for U17's USB bootloader (5.1k across H4 while plugging in, or key B on the receiver console), checks the model,
# removes the read protection if it is on (this erases the original firmware!), flashes, verifies.
# usage: flash-tx.sh [tx.bin]   $WCHISP = path of wchisp. Unplug any other WCH chip that is in its bootloader.
FW=${1:-$(dirname "$0")/../firmware/bin/tx.bin}; W=${WCHISP:-wchisp}; c(){ sed 's/\x1b\[[0-9;]*m//g' | tr '\r' '\n' | grep -E 'INFO|WARN|rror' | grep -v 'config reg'; }
[ -s "$FW" ] || { echo "no firmware file $FW"; exit 2; }
command -v $W >/dev/null || { echo "wchisp not found, set WCHISP"; exit 2; }
echo "$(date +%T) waiting for the transmitter's bootloader"
while [ $SECONDS -lt 1500 ]; do
  i=$(timeout 5 $W info 2>&1) || { sleep 0.3; continue; }
  echo "$i" | grep -q 'CH32X035G8U6' || { echo "not a CH32X035G8U6, nothing written"; echo "$i"; exit 2; }
  if echo "$i" | grep -q -- '- Protected'; then echo "$(date +%T) read protection is on, removing it (replug if nothing happens after this)"; timeout 10 $W config unprotect 2>&1 | c; sleep 1.5; continue; fi
  echo "$(date +%T) flashing"; timeout 60 $W flash "$FW" 2>&1 | c
  [ ${PIPESTATUS[0]} -eq 0 ] && { echo "$(date +%T) FLASHED AND VERIFIED"; exit 0; }
  echo "$(date +%T) attempt failed; waiting for the next bootloader start"; sleep 1
done
echo "$(date +%T) gave up"; exit 1
