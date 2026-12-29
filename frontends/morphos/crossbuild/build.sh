#!/bin/bash
# Build NetSurf for MorphOS. Extra arguments go to make (e.g. "clean", "package").
# Needs what build-libs.sh made, in the same $WORK.
HERE="$(cd "$(dirname "$0")" && pwd)"
SRC="$(cd "$HERE/../../.." && pwd)"
TOP="$(cd "${WORK:-$SRC/..}" && pwd)"
export PATH=/gg/bin:$TOP/host-prefix/bin:$PATH
build() {
	make -C "$SRC" -j"${JOBS:-4}" TARGET=morphos \
		GCCSDK_INSTALL_ENV="$TOP/prefix" CCACHE= "$@"
}

# make does not notice changed options, and would keep files that were compiled
# without a feature that has been switched on since
stamp="$SRC/build/morphos-options"
now="$(cat "$HERE/versions" "$HERE"/../Makefile* "$SRC/Makefile.config" 2>/dev/null | cksum)"
if [ "$now" != "$(cat "$stamp" 2>/dev/null)" ]; then
	build clean || exit 1
	mkdir -p "$SRC/build" && echo "$now" > "$stamp"
fi
# about:testament would tell everyone who built this and where. Its checksum
# stays the same, so make keeps the changed file.
build testament >/dev/null || exit 1
sed -i -e 's/^\(#define USERNAME\) .*/\1 "MorphOS port"/' \
	-e 's/^\(#define GECOS\) .*/\1 ""/' \
	-e 's/^\(#define WT_ROOT\) .*/\1 "netsurf"/' \
	-e 's/^\(#define WT_HOSTNAME\) .*/\1 "a cross compiler"/' \
	"$SRC"/build/*-morphos/testament.h
build "$@"
