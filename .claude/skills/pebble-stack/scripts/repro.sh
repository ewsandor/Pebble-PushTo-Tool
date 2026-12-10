#!/bin/bash
# Drive the issue #66 steps on an emulator and record app logs.
# Usage: repro.sh <platform> <pbw> <logfile>
# IPv4-only containers need the shim from tools/setup_env.sh (run it first).
set -u
P=$1; PBW=$2; LOG=$3
export PATH="$HOME/.local/bin:$PATH"
B="pebble emu-button --emulator $P --vnc"
q() { "$@" >/dev/null 2>&1; }
(timeout 150 pebble logs --emulator "$P" --vnc > "$LOG" 2>&1 &)
sleep 3
pebble install --emulator "$P" --vnc "$PBW" 2>&1 | grep -q succeeded ||
  q pebble install --emulator "$P" --vnc "$PBW"
sleep 2
q pebble emu-set-location --emulator "$P" --vnc 40 -105
for round in 1 2; do
  q $B click down --duration 1200            # hold Down: refresh location
  q $B click down --repeat 12 --interval 120  # rapid steps right after
  q $B click up --repeat 12 --interval 120
done
q $B click down --duration 1200
q $B click up --repeat 15 --interval 100
q $B push down; sleep 3; q $B release        # held repeat
q $B click down --duration 1200
q $B click down --repeat 20 --interval 80
sleep 2
q pebble screenshot --emulator "$P" --vnc --scale 1 --no-open "${LOG%.log}.png"
pkill -f "pebble logs --emulator $P" || true
grep -a 'STACK_' "$LOG" || echo "No STACK_ lines; was the probe built in?"
