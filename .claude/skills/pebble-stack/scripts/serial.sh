#!/bin/bash
# Record the emulator firmware's debug console (faults, "Resetting!", reboot reason).
# Usage: serial.sh <platform> <seconds> <outfile>
set -u
P=$1; SECS=$2; OUT=$3
PORT=$(python3 -c "import json,sys; d=json.load(open('/tmp/pb-emulator.json'))['$P']; print(next(iter(d.values()))['qemu']['serial'])")
timeout "$SECS" nc 127.0.0.1 "$PORT" > "$OUT" 2>&1
strings -n 6 "$OUT" | grep -v '^hardfault_handle' |
  grep -aE 'goofed|Stack overflow|MMFAR|Task:|Resetting|rebooted due to' || echo "No fault or reset seen."
