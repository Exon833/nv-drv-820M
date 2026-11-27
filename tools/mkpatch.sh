#!/usr/bin/env bash
# Regenerate patches/combined.diff from every nouveau source file that differs
# from pristine Linux 7.3.6 (src/linux-7.3.6.tar.xz). Prints the changed files.
set -euo pipefail
R=$(cd "$(dirname "$0")/.." && pwd)
N=linux-7.3.6/drivers/gpu/drm/nouveau
P=$(mktemp -d); trap 'rm -r "$P"' EXIT
tar -xJf "$R/src/linux-7.3.6.tar.xz" -C "$P" "$N"
files=$(cd "$P/$N" && find . -name '*.[ch]' | sed 's|^\./||' | sort |
	while read -r f; do cmp -s "$P/$N/$f" "$R/src/$N/$f" || echo "$f"; done)
for f in $files; do
	diff -u --label "a/drivers/gpu/drm/nouveau/$f" --label "b/drivers/gpu/drm/nouveau/$f" \
		"$P/$N/$f" "$R/src/$N/$f" || true
done > "$R/patches/combined.diff"
echo "$files"
