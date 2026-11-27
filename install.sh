#!/usr/bin/env bash
# Build and install the patched nouveau for a kernel (default: running one).
#   ./install.sh [7.3.6-arch1-1]        install / re-run after every kernel upgrade
#   ./install.sh --uninstall [kver]     back to stock nouveau + blacklist
set -euo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
if [ "${1:-}" = --uninstall ]; then
	KVER=${2:-$(uname -r)}
	sudo rm -f "/usr/lib/modules/$KVER/updates/nouveau.ko"
	sudo depmod "$KVER"
	[ -f /etc/modprobe.d/blacklist-nouveau.conf.bak ] &&
		sudo mv /etc/modprobe.d/blacklist-nouveau.conf.bak /etc/modprobe.d/blacklist-nouveau.conf
	sudo mkinitcpio -P
	exit 0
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
