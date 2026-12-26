#!/bin/bash
# Installs the firmware on both boards, step by step.   ./flash.sh        both boards
#                                                       ./flash.sh rx     only the receiver
#                                                       ./flash.sh tx     only the transmitter
# Optional: HKE_PORT=/dev/... (serial adapter), WCHISP=/path/to/wchisp
cd "$(dirname "$0")" || exit 1
say(){ printf '\n\033[1m%s\033[0m\n' "$*"; }; die(){ printf '\n\033[31m%s\033[0m\n' "$*"; exit 1; }
clean(){ sed 's/\x1b\[[0-9;]*m//g' | tr '\r' '\n'; }
case "${1:-both}" in both) rx=1 tx=1;; rx) rx=1 tx=;; tx) rx= tx=1;; *) die "usage: ./flash.sh [rx|tx]";; esac
(cd firmware/bin && tr -d '\r' < SHA256SUMS | sha256sum -c --quiet) || die "The firmware files are damaged. Please download everything again."

W=$WCHISP
if [ -z "$W" ]; then   # the flashing program, from its authors, checked against a fixed checksum
  case "$(uname -sm)" in
    "Linux x86_64") A=linux-x64 H=67e3d4eb0ffd3cc610d8927e3c3f452e2110531a3f14405dcaef87df219f200d;;
    "Linux aarch64") A=linux-aarch64 H=3d7477c05c65f69091d041623a06c558c549dc27bfe2a043d9325f310f2ee40f;;
    *) die "No ready-made wchisp for this system. Install it yourself (https://github.com/ch32-rs/wchisp) and set WCHISP=/path/to/wchisp";;
  esac
  W=$PWD/download/wchisp-$A/wchisp
  if [ ! -x "$W" ]; then
    echo "Downloading wchisp ..."; mkdir -p download; T=download/wchisp.tar.gz
    curl -sSfL -o $T "https://github.com/ch32-rs/wchisp/releases/download/v0.3.0/wchisp-v0.3.0-$A.tar.gz" || die "The download failed. Is the internet connection working?"
    echo "$H  $T" | sha256sum -c --quiet || { rm -f $T; die "The downloaded wchisp is not the expected file. Stopped."; }
    tar xzf $T -C download && rm $T
  fi
fi
"$W" --version >/dev/null 2>&1 || die "wchisp does not run: $W"

cat <<'T'

  This installs new firmware on the HKE120 extender.

  * The original firmware is erased. It cannot be saved first and there is NO way back.
  * Keep docs/INSTALL.md open: it has the photos of every step.
T
read -rp "  Type yes to continue: " a; [ "$a" = yes ] || die "Nothing was changed."

ports(){ ls /dev/serial/by-id/* 2>/dev/null; }
find_port(){
  [ -n "$HKE_PORT" ] && { P=$HKE_PORT; return; }
  P=$(ports); [ "$(echo "$P" | grep -c .)" = 1 ] && return
  [ -n "$P" ] && read -rp "  Several serial adapters found. Unplug the one for the receiver, then press Enter. "
  old=$(ports); echo "  Now plug the serial adapter into this computer ..."
  while :; do P=$(comm -13 <(echo "$old") <(ports) | head -1); [ -n "$P" ] && break; sleep 0.5; done; sleep 1
}

# run <arguments>: calls wchisp, asks for the password only if this user may not use the device
S=; run(){ $S timeout "$L" "$W" "$@" 2>&1 | clean; return "${PIPESTATUS[0]}"; }
root(){ [ -n "$S" ] || [ "$(id -u)" = 0 ] && return; echo "  Linux wants your password to use this device:"; sudo -v || die "Not allowed to use the device."; S=sudo; }

# board <name> <expected chip> <file> <wchisp options...>
board(){ local n=$1 c=$2 f=$3 i unlocked= told=; shift 3
  printf '  Waiting for the %s ... (Ctrl+C to stop)\n' "$n"
  while :; do
    i=$(L=8 run "$@" info) || { grep -qiE 'udev|permission denied' <<<"$i" && root
      [ -z "$told" ] && grep -qiE 'busy|no such file' <<<"$i" && { told=1; echo "  The serial adapter cannot be opened. Is it plugged in, and is another program (console.py) using it?"; }
      sleep 0.3; continue; }
    grep -q "Chip: $c" <<<"$i" || die "This is not the expected chip ($c). Nothing was written. Found: $(grep -o 'Chip: .*' <<<"$i")"
    if [ "$n" = transmitter ] && grep -q -- '- Protected' <<<"$i"; then
      [ -n "$unlocked" ] || echo "  Found it. Removing the read protection ..."; unlocked=1
      L=10 run "$@" config unprotect >/dev/null; say "  Unplug the USB cable and plug it in again, with the resistor in place."; sleep 3; continue
    fi
    echo "  Found it. Writing, do not touch anything ..."
    if i=$(L=90 run "$@" flash "$f") && grep -q 'Verify OK' <<<"$i"; then say "  The $n is done: written and verified."; return; fi
    tail -2 <<<"$i"; echo "  That was interrupted. No harm done: just do the same step again."; sleep 1
  done
}

if [ -n "$rx" ]; then
  say "RECEIVER (the box at the monitor)"; find_port; echo "  Serial adapter: $P"
  cat <<'T'
  1. Receiver OFF. Adapter set to 3.3 V.
  2. Connect on header HJ1:  GND - adapter GND,  TX - adapter RXD,  RX - adapter TXD.  Leave 5V open.
  3. Connect HJ1 BOOT to GND.
  4. Switch the receiver ON.
T
  [ -w "$P" ] || root; board receiver CH582 firmware/bin/rx.bin -s -p "$P"
  echo "  Remove the BOOT wire, then switch the receiver off and on."; [ -n "$tx" ] && read -rp "  Press Enter to go on with the transmitter. "
fi
S=
if [ -n "$tx" ]; then
  say "TRANSMITTER (the box at the PC)"
  cat <<'T'
  1. Unplug everything from the transmitter, power too.
  2. Hold a 5.1 kOhm resistor in the two holes of H4. NEVER a bare wire.
  3. Plug its USB cable into this computer. After a second you can let go of the resistor.
T
  board transmitter CH32X035G8U6 firmware/bin/tx.bin
  echo "  Take the resistor away, unplug the USB cable and plug it in again."
fi
say "Finished. Connect both boxes with the network cable and plug a USB device into the receiver."
