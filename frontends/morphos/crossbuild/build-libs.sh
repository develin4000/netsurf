#!/bin/bash
# Build the NetSurf support libraries for MorphOS (libnix) and the host side
# nsgenbind tool. Everything goes to $WORK, by default the directory that
# contains the NetSurf source: libs, prefix, host-prefix and logs.
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
mkdir -p "${WORK:=$HERE/../../../..}"
TOP="$(cd "$WORK" && pwd)"
export PATH=/gg/bin:$PATH
PREFIX="$TOP/prefix"
HOSTPREFIX="$TOP/host-prefix"
CROSS_CC="${CROSS_CC:-ppc-morphos-gcc-11}"
LOGS="$TOP/logs"
mkdir -p "$PREFIX" "$HOSTPREFIX" "$LOGS" "$TOP/libs"

cross() { # name jobs [cflags]
	local n=$1 j=$2
	if PKG_CONFIG_LIBDIR="$PREFIX/lib/pkgconfig" \
	   CFLAGS="-noixemul -mcpu=750 -O2 -U__STRICT_ANSI__ -I$PREFIX/include $3" \
	   LDFLAGS="-noixemul -L$PREFIX/lib" \
	   make -C "$TOP/libs/$n" -j"$j" install HOST=ppc-morphos \
		CC="$CROSS_CC" AR=ppc-morphos-ar BUILD_CC=cc CCACHE= \
		COMPONENT_TYPE=lib-static WARNFLAGS="-Wall" \
		PREFIX="$PREFIX" NSSHARED="$PREFIX/share/netsurf-buildsystem" \
		PKGCONFIG="pkg-config" > "$LOGS/$n.log" 2>&1
	then echo "ok   $n"; else echo "FAIL $n (see $LOGS/$n.log)"; return 1; fi
}
group() { # jobs-per-lib libs...
	local j=$1 pids=() rc=0; shift
	for n in "$@"; do cross "$n" "$j" & pids+=($!); done
	for p in "${pids[@]}"; do wait "$p" || rc=1; done
	return $rc
}

# fetch what is missing, in the versions known to work
while read -r n commit; do
	case "$n" in ''|'#'*) continue;; libwebp) from=webmproject;; *) from=netsurf-browser;; esac
	[ -d "$TOP/libs/$n" ] && continue
	rm -rf "$TOP/libs/$n.new"
	git init -q "$TOP/libs/$n.new"
	git -C "$TOP/libs/$n.new" fetch -q --depth 1 "https://github.com/$from/$n" "$commit"
	git -C "$TOP/libs/$n.new" checkout -q FETCH_HEAD
	mv "$TOP/libs/$n.new" "$TOP/libs/$n"
done < "$HERE/versions"

# MorphOS changes to the libraries, skipped where they are applied already
for p in "$HERE"/patches/*.patch; do
	d="$TOP/libs/$(basename "$p" .patch)"
	git -C "$d" apply --reverse --check "$p" 2>/dev/null || git -C "$d" apply "$p"
done

# to be included with the program
mkdir -p "$PREFIX/share/licences"
for d in "$TOP"/libs/lib*; do
	n=$(basename "$d") f="$d/COPYING"
	[ -f "$f" ] || f="$d/LICENSE.md"
	if grep -q "^$n " "$HERE/versions"; then cp "$f" "$PREFIX/share/licences/$n"; fi
done
# linked in too, but from the SDK or the sources of NetSurf
cp "$HERE"/licences/* "$PREFIX/share/licences/"

# expat was once built here too, now expat.library of the system is used
rm -f "$PREFIX"/lib/libexpat.a "$PREFIX"/include/expat{,_external}.h \
	"$PREFIX/share/licences/libexpat"

make -s -C "$TOP/libs/buildsystem" install PREFIX="$PREFIX" >/dev/null
make -s -C "$TOP/libs/buildsystem" install PREFIX="$HOSTPREFIX" >/dev/null
( make -C "$TOP/libs/nsgenbind" install PREFIX="$HOSTPREFIX" \
	NSSHARED="$HOSTPREFIX/share/netsurf-buildsystem" > "$LOGS/nsgenbind.log" 2>&1 \
	&& echo "ok   nsgenbind (host)" ) & gen=$!
# at most four compilers at once
webp() { # only the decoder; the code for other processors compiles to nothing
	local src="$TOP/libs/libwebp" obj="$TOP/libs/libwebp/build-morphos"
	mkdir -p "$obj" "$PREFIX/include/webp"
	printf '%s\n' "$src"/src/dec/*.c "$src"/src/utils/*.c "$src"/src/dsp/*.c |
		grep -vE '_(sse2|sse41|avx2|neon|msa|mips32|mips_dsp_r2)\.c$|/(enc|cost|ssim|lossless_enc|.*_encode_utils|quant_levels_utils|bit_writer_utils|huffman_encode_utils)\.c$' |
		xargs -P 2 -I{} sh -c '"$0" -noixemul -mcpu=750 -O2 -Wall -DWORDS_BIGENDIAN \
			-ffile-prefix-map="$1/"= -I"$1" -c "$2" -o "$3/$(basename "$2" .c).o"' \
			"$CROSS_CC" "$src" {} "$obj" || return 1
	rm -f "$PREFIX/lib/libwebp.a"
	ppc-morphos-ar rcs "$PREFIX/lib/libwebp.a" "$obj"/*.o &&
	cp "$src/src/webp/decode.h" "$src/src/webp/types.h" "$PREFIX/include/webp/"
}
( webp > "$LOGS/libwebp.log" 2>&1 && echo "ok   libwebp" ) & webp=$!
group 1 libwapcaplet libparserutils libnsutils
wait $webp || { echo "FAIL libwebp (see $LOGS/libwebp.log)"; exit 1; }
wait $gen
group 1 libnsgif libnsbmp libutf8proc libnslog
group 2 libhubbub libnspsl
# This define makes the expat.h of the SDK call expat.library, which libauto
# opens. An object from before that would still want a linked in expat.
ppc-morphos-nm "$PREFIX/lib/libdom.a" 2>/dev/null | grep -q ExpatBase ||
	rm -rf "$TOP"/libs/libdom/build-*
cross libdom 2 -D__MORPHOS_SHAREDLIBS & dom=$!
cross libcss 2
wait $dom
sed -i 's/ -lexpat//' "$PREFIX/lib/pkgconfig/libdom.pc"
cross libsvgtiny 4

# The MorphOS SDK ships curl, openssl and png without pkg-config files
pc() { # name version libs
	printf 'Name: %s\nDescription: MorphOS SDK %s\nVersion: %s\nLibs: %s\nCflags:\n' \
		"$1" "$1" "$2" "$3" > "$PREFIX/lib/pkgconfig/$1.pc"
}
pc libcurl 7.87.0 "-lcurl -lnghttp2"
pc openssl 3.0.7 "-lssl_shared -lcrypto_shared"
pc libpng 1.6.0 "-lpng_shared"
# and this one has been built without its own build system
pc libwebp 1.6.0 "-lwebp"
# utf8proc's header is installed one directory below where NetSurf looks
grep -q 'includedir}/libutf8proc' "$PREFIX/lib/pkgconfig/libutf8proc.pc" ||
	sed -i 's,^Cflags:,Cflags: -I${includedir}/libutf8proc,' "$PREFIX/lib/pkgconfig/libutf8proc.pc"
