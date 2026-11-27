#!/usr/bin/env bash
# Build and install the patched nouveau for a kernel (default: running one).
#   ./install.sh [--with-nonfree] [7.3.6-arch1-1]   install / re-run after every kernel upgrade
#   ./install.sh --uninstall [kver]                  back to stock nouveau + blacklist
#
# --with-nonfree: also install the proprietary NVIDIA video-decode firmware
# (MSVLD/MSPDEC/MSPPP, needed only for VA-API hardware video decoding). It is
# extracted from NVIDIA's 325.15 driver, downloaded from NVIDIA at install time,
# and never stored in this repository. Without it, everything else still works.
set -euo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
FWDIR=/usr/lib/firmware/nouveau
FW="nvd7_fuc084 nvd7_fuc085 nvd7_fuc086"
NV=NVIDIA-Linux-x86_64-325.15
NV_SHA256=01446fbd94f6eb3b2e1b3d3f2b06970bf470c3ee2cb1838b3d0c2416e6c74500  # = AUR nouveau-fw

if [ "${1:-}" = --uninstall ]; then
	KVER=${2:-$(uname -r)}
	sudo rm -f "/usr/lib/modules/$KVER/updates/nouveau.ko"
	for f in $FW; do sudo rm -f "$FWDIR/$f"; done
	sudo depmod "$KVER"
	[ -f /etc/modprobe.d/blacklist-nouveau.conf.bak ] &&
		sudo mv /etc/modprobe.d/blacklist-nouveau.conf.bak /etc/modprobe.d/blacklist-nouveau.conf
	sudo mkinitcpio -P
	exit 0
fi

NONFREE=0
if [ "${1:-}" = --with-nonfree ]; then
	NONFREE=1; shift
elif [ -t 0 ]; then
	read -r -p "Also install proprietary NVIDIA video-decode firmware (hardware video decoding)? [y/N] " a
	[[ $a = [yY]* ]] && NONFREE=1
fi

if [ $NONFREE = 1 ]; then
	DL=$HERE/src/dl-nvidia
	mkdir -p "$DL"
	[ -f "$DL/$NV.run" ] ||
		curl -fL -o "$DL/$NV.run" "https://us.download.nvidia.com/XFree86/Linux-x86_64/325.15/$NV.run"
	echo "$NV_SHA256  $DL/$NV.run" | sha256sum -c -
	# unpack the makeself xz payload directly instead of executing NVIDIA's installer
	mkdir -p "$DL/x"
	tail -n +"$(sed -n 's/^skip=\([0-9]*\)$/\1/p' "$DL/$NV.run" | head -1)" "$DL/$NV.run" |
		xz -d | tar -x -C "$DL/x" ./kernel/nv-kernel.o
	python3 -I "$HERE/tools/extract_vp5_fw.py" "$DL/x/kernel/nv-kernel.o" "$HERE/firmware/nouveau"
	for f in $FW; do sudo install -D -m644 "$HERE/firmware/nouveau/$f" "$FWDIR/$f"; done
fi

KVER=${1:-$(uname -r)}
UPVER=${KVER%%-*}                 # 7.3.6-arch1-1 -> 7.3.6
MAJ=${UPVER%%.*}
BUILD=/usr/lib/modules/$KVER/build
TREE=$HERE/src/linux-$UPVER/drivers/gpu/drm/nouveau
[ -d "$BUILD" ] || { echo "missing $BUILD: install linux-headers for $KVER" >&2; exit 1; }

if [ ! -f "$TREE/.patched" ]; then
	mkdir -p "$HERE/src" && cd "$HERE/src"
	[ -f "linux-$UPVER.tar.xz" ] ||
		curl -fLO "https://cdn.kernel.org/pub/linux/kernel/v$MAJ.x/linux-$UPVER.tar.xz"
	curl -fsSL "https://cdn.kernel.org/pub/linux/kernel/v$MAJ.x/sha256sums.asc" |
		grep " linux-$UPVER.tar.xz\$" | sha256sum -c -
	tar -xJf "linux-$UPVER.tar.xz" "linux-$UPVER/drivers/gpu/drm/nouveau"
	# fails loudly if upstream changed these lines (e.g. the fix landed): check before forcing
	patch -d "linux-$UPVER" -p1 < "$HERE/patches/combined.diff"
	touch "$TREE/.patched"
fi

make -C "$BUILD" M="$TREE" -j"$(nproc)" modules
strip --strip-debug -o "$TREE/nouveau.stripped.ko" "$TREE/nouveau.ko"
sudo install -D -m644 "$TREE/nouveau.stripped.ko" "/usr/lib/modules/$KVER/updates/nouveau.ko"
sudo depmod "$KVER"
[ -f /etc/modprobe.d/blacklist-nouveau.conf ] &&
	sudo mv /etc/modprobe.d/blacklist-nouveau.conf /etc/modprobe.d/blacklist-nouveau.conf.bak
sudo mkinitcpio -P
echo "installed: $(modinfo -k "$KVER" -F filename nouveau)"
