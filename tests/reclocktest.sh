#!/usr/bin/env bash
# Reclocking test (needs nouveau.config=NvAllowReclock=1,NvClkMode=15, i.e. install.sh --reclock).
# Wakes the GPU and checks: full VBIOS clocks (624 MHz core / 900 MHz memory), voltage raised
# for them (PWM duty >= 11/20 = 1.0375 V), GL correct, and throughput >= 2x boot clocks
# (boot: 32 Mpix/s ALU, 4.8 GB/s blit).
set -uo pipefail
cd "$(dirname "$0")/.."
D=/sys/bus/pci/devices/0000:08:00.0
trap 'echo auto | sudo tee $D/power/control >/dev/null' EXIT
echo on | sudo tee $D/power/control > /dev/null   # keep it awake while reading registers
sleep 1
fails=0
check() { if eval "$2"; then echo "PASS: $1"; else echo "FAIL: $1"; fails=$((fails + 1)); fi; }

[ -x tests/gltest ] || gcc -O2 -o tests/gltest tests/gltest.c -lEGL -lGLESv2
ps=$(sudo cat /sys/kernel/debug/dri/0000:08:00.0/pstate | tail -1)
check "clocks: $ps" '[[ $ps == *"core 624 MHz memory 900 MHz"* ]]'
duty=$(( $(sudo python3 -I tools/nvpeek.py e118 | awk '{print $3}') & 0x7fffffff ))
check "voltage PWM duty $duty/20 (>= 11)" '[ $duty -ge 11 ]'
out=$(./tests/gltest --bench); echo "$out" | grep bench
check "GL correct" 'echo "$out" | grep -q "^OK"'
alu=$(echo "$out" | sed -n 's/bench: alu *\([0-9.]*\).*/\1/p')
blit=$(echo "$out" | sed -n 's/bench: blit *\([0-9.]*\).*/\1/p')
check "ALU >= 64 Mpix/s" "awk 'BEGIN{exit !($alu >= 64)}'"
check "blit >= 9.6 GB/s" "awk 'BEGIN{exit !($blit >= 9.6)}'"
[ $fails = 0 ] && echo OK || echo "FAILED ($fails)"
exit $fails
