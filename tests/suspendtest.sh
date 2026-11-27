#!/usr/bin/env bash
# S3 suspend/resume test (root via sudo; the laptop sleeps ~20 s twice and wakes by RTC).
#   A: dGPU runtime-suspended (D3cold) when the system sleeps  (normal idle case)
#   B: dGPU forced awake (D0) when the system sleeps           (VRAM save + re-POST)
# After each resume, GL (tests/gltest) and, if built/installed, video decode must pass,
# and the kernel log must show no nouveau error/WARN/Oops.
set -uo pipefail
cd "$(dirname "$0")/.."
D=/sys/bus/pci/devices/0000:08:00.0
trap 'echo auto | sudo tee $D/power/control >/dev/null' EXIT
fails=0

cycle() {
	local name=$1 ctl=$2 S
	echo $ctl | sudo tee $D/power/control >/dev/null
	sleep 10   # let runtime PM settle (D3cold takes ~8 s)
	echo "$name: GPU $(cat $D/power/runtime_status) $(cat $D/power_state) before sleep"
	S=$(date '+%Y-%m-%d %H:%M:%S')
	sudo rtcwake -m mem -s 20 > /dev/null || { echo "FAIL: $name: rtcwake"; fails=$((fails + 1)); return; }
	sleep 3
	if ./tests/gltest > /dev/null; then echo "PASS: $name: GL after resume"
	else echo "FAIL: $name: GL after resume"; fails=$((fails + 1)); fi
	if [ -f /usr/lib/firmware/nouveau/nvd7_fuc084 ] ||
	   grep -q nv-drv /sys/module/firmware_class/parameters/path; then
		if tests/videotest.sh > /dev/null; then echo "PASS: $name: video decode after resume"
		else echo "FAIL: $name: video decode after resume"; fails=$((fails + 1)); fi
	fi
	if sudo journalctl -k --no-pager --since "$S" | grep -E 'nouveau.*(error|fail)|WARNING|Oops'; then
		echo "FAIL: $name: kernel errors above"; fails=$((fails + 1))
	else echo "PASS: $name: clean kernel log"; fi
}

[ -x tests/gltest ] || gcc -O2 -o tests/gltest tests/gltest.c -lEGL -lGLESv2
cycle "A (runtime-suspended)" auto
cycle "B (awake)" on
[ $fails = 0 ] && echo OK || echo "FAILED ($fails)"
exit $fails
