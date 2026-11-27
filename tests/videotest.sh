#!/usr/bin/env bash
# VA-API hardware decode test: hardware output must match ffmpeg's software decoder.
#   tests/videotest.sh [render node; default: Intel iGPU (open i965 driver)]
# H.264 decoding is bit-exact by spec -> raw output must match byte for byte.
# MPEG-2 IDCT is not bit-exact -> require PSNR >= 45 dB vs software decode.
# hwdownload only accepts hardware frames, so a silent fallback to software fails the test.
set -uo pipefail
NODE=${1:-/dev/dri/by-path/pci-0000:00:02.0-render}   # Intel iGPU: the open decode path
T=$(mktemp -d); trap 'rm -r "$T"' EXIT
FF="ffmpeg -hide_banner -loglevel error -y"
HW="-hwaccel vaapi -hwaccel_device $NODE -hwaccel_output_format vaapi"
fails=0

gen() { $FF -f lavfi -i testsrc2=size=640x360:rate=30 -t 3 "$@"; }
gen -c:v libx264 -profile:v high -bf 2 "$T/h264.mkv"
gen -c:v mpeg2video -q:v 3 -bf 2 "$T/mpeg2.mkv"

for c in h264 mpeg2; do
	$FF -i "$T/$c.mkv" -vf format=nv12 -f rawvideo "$T/$c.sw.yuv"
	if ! $FF $HW -i "$T/$c.mkv" -vf hwdownload,format=nv12 -f rawvideo "$T/$c.hw.yuv"; then
		echo "FAIL: $c: hardware decode failed"; fails=$((fails + 1)); continue
	fi
	n=$(( $(stat -c %s "$T/$c.sw.yuv") / (640 * 360 * 3 / 2) ))
	if [ "$c" = h264 ]; then
		if cmp -s "$T/$c.sw.yuv" "$T/$c.hw.yuv"; then
			echo "PASS: h264: $n frames bit-exact vs software"
		else
			echo "FAIL: h264: output differs from software decode"; fails=$((fails + 1))
		fi
	else
		psnr=$($FF -loglevel info -f rawvideo -pix_fmt nv12 -s 640x360 -i "$T/$c.sw.yuv" \
			-f rawvideo -pix_fmt nv12 -s 640x360 -i "$T/$c.hw.yuv" -lavfi psnr -f null - 2>&1 |
			sed -n 's/.*average:\([0-9.inf]*\).*/\1/p')
		if [ "$psnr" = inf ] || awk "BEGIN{exit !($psnr >= 45)}" 2>/dev/null; then
			echo "PASS: mpeg2: $n frames, PSNR ${psnr} dB vs software"
		else
			echo "FAIL: mpeg2: PSNR '${psnr}' dB (< 45)"; fails=$((fails + 1))
		fi
	fi
done
[ $fails = 0 ] && echo OK || echo "FAILED ($fails)"
exit $fails
