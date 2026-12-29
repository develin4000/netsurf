#!/bin/bash
# Make NetSurf-MorphOS-src.tar.gz: the committed source of NetSurf and of the
# libraries that build-libs.sh builds. The licence of NetSurf asks for this to
# be offered together with the program. Unpacked, it is built as the README says.
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
SRC="$(cd "$HERE/../../.." && pwd)"
TOP="$(cd "${WORK:-$SRC/..}" && pwd)"
N=NetSurf-MorphOS-src
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
if ! git -C "$SRC" diff --quiet HEAD; then
	echo "commit the changes first, or they would be missing" >&2
	exit 1
fi
mkdir -p "$TMP/$N/libs"
git -C "$SRC" archive --prefix=netsurf/ HEAD | tar -xC "$TMP/$N"
while read -r n commit; do
	case "$n" in ''|'#'*) continue;; esac
	git -C "$TOP/libs/$n" archive --prefix="$n/" "$commit" | tar -xC "$TMP/$N/libs"
done < "$HERE/versions"
git -C "$SRC" rev-parse HEAD > "$TMP/$N/revision"
tar --owner=0 --group=0 -C "$TMP" -czf "$SRC/$N.tar.gz" "$N"
echo "$SRC/$N.tar.gz"
