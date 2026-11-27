#!/usr/bin/env bash
# PRIME render offload in a Wayland session (needs sway, grim, weston-simple-egl, eglinfo).
# The compositor runs headless on the Intel iGPU, like a real desktop on this laptop.
#  1. a plain client must render on Intel, a DRI_PRIME=1 client on NVD7;
#  2. frames of the DRI_PRIME=1 client must actually reach the compositor's screen
#     (cross-GPU dmabuf): the screenshot must contain the red, green and blue triangle.
#   tests/primetest.sh
set -uo pipefail
IGPU=$(readlink -f /dev/dri/by-path/pci-0000:00:02.0-render)
T=$(mktemp -d)
SWAY=; APP=
trap 'kill $APP $SWAY 2>/dev/null; wait 2>/dev/null; rm -r "$T"' EXIT
fails=0
check() { if eval "$2"; then echo "PASS: $1"; else echo "FAIL: $1"; fails=$((fails + 1)); fi; }

printf 'output HEADLESS-1 resolution 640x480\ndefault_border none\nxwayland disable\n' > "$T/config"
# -V: the socket name is only logged at info level
WLR_BACKENDS=headless WLR_LIBINPUT_NO_DEVICES=1 WLR_RENDER_DRM_DEVICE=$IGPU \
	sway -V -c "$T/config" > "$T/sway.log" 2>&1 &
SWAY=$!
for _ in $(seq 50); do
	WD=$(sed -n "s/.*Running compositor on wayland display '\([^']*\)'.*/\1/p" "$T/sway.log")
	[ -n "$WD" ] && break; sleep 0.1
done
[ -n "${WD:-}" ] || { echo "FAIL: sway did not start"; cat "$T/sway.log"; exit 1; }
export WAYLAND_DISPLAY=$WD

renderer() { eglinfo -B -p wayland 2>/dev/null | sed -n 's/^OpenGL ES profile renderer: //p' | head -1; }
r0=$(renderer); r1=$(DRI_PRIME=1 renderer)
check "default client renders on Intel ($r0)" '[[ $r0 == *Intel* ]]'
check "DRI_PRIME=1 client renders on NVD7 ($r1)" '[[ $r1 == NVD7 ]]'

DRI_PRIME=1 weston-simple-egl -o > "$T/app.log" 2>&1 &
APP=$!
sleep 3
grim -t ppm "$T/shot.ppm"
counts=$(python3 -I - "$T/shot.ppm" <<'EOF'
import sys
d = open(sys.argv[1], "rb").read()
# binary PPM: "P6\n<w> <h>\n<max>\n" then RGB bytes
hdr, i = [], 0
while len(hdr) < 4:
    j = d.index(b"\n", i) if d[i:i+1] != b"#" else None
    if j is None:
        i = d.index(b"\n", i) + 1; continue
    hdr += d[i:j].split(); i = j + 1
px = d[i:]
r = g = b = 0
for k in range(0, len(px) - 2, 3):
    R, G, B = px[k], px[k + 1], px[k + 2]
    r += R > 150 and G < 90 and B < 90
    g += G > 150 and R < 90 and B < 90
    b += B > 150 and R < 90 and G < 90
print(r, g, b)
EOF
)
read -r red green blue <<< "$counts"
check "PRIME frames reach the screen (red=$red green=$green blue=$blue px)" \
	'[ "${red:-0}" -gt 100 ] && [ "${green:-0}" -gt 100 ] && [ "${blue:-0}" -gt 100 ]'
check "client still running (no GPU error)" 'kill -0 $APP 2>/dev/null'

[ $fails = 0 ] && echo OK || echo "FAILED ($fails)"
exit $fails
