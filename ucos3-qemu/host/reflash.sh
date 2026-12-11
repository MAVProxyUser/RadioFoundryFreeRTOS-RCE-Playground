#!/bin/bash
# reflash.sh -- reflash the uC/OS port onto the real DM-32 WITHOUT the PTT+SK1 update-mode dance.
#
# Uses the CK803 boot-ROM serial loader via Open25's stubtool.py: it loads a RAM monitor over the cable at
# power-on and writes ONLY the changed sectors (fast), leaving the Baofeng bootloader intact (recovery).
# The only manual step is a power toggle (no keys held). (Full no-touch reflash needs a dbglink soft-reset
# command in the port to re-enter the boot ROM over serial -- a .ramfunc watchdog reset, see FLASHING.md.)
#
# Usage:  host/reflash.sh [image.bin] [port]
#   then switch the radio OFF and ON (no keys) within the wait window.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
IMG="${1:-$HERE/../ucos_port_rfoundry.bin}"
PORT="${2:-/dev/cu.usbserial-83120}"
STUBTOOL="${OPEN25_UPSTREAM:-$HERE/../../open25/build/upstream}/stub/stubtool.py"  # set OPEN25_UPSTREAM to your checkout
WAIT="${WAIT:-40}"

echo ">> reflash: $IMG -> $PORT (boot-ROM loader, changed sectors only)"
echo ">> Switch the radio OFF, then ON (NO keys held) within ${WAIT}s ..."
exec python3 "$STUBTOOL" "$PORT" --board dm32 --write-app "$IMG" --wait "$WAIT" --boot reset
