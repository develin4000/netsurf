#!/bin/bash
# Build and run the host side tests with the undefined behaviour sanitizer.
# Needs the libraries fetched by build-libs.sh, in the same $WORK.
set -e
T="$(cd "$(dirname "$0")" && pwd)"
N="$(cd "$T/../../../.." && pwd)"
L="$(cd "${WORK:-$N/..}" && pwd)/libs"
OUT="$(mktemp -d)"; trap 'rm -rf "$OUT"' EXIT
F=$N/frontends/morphos
cd "$T"
C="cc -std=gnu99 -g -fsanitize=undefined -fno-sanitize-recover -Dnsmorphos -D_GNU_SOURCE"
$C -I$N/frontends raster_test.c $F/raster.c -lm -o "$OUT/raster" & a=$!
$C -w -Istubs -I$L/libwapcaplet/include -I$L/libparserutils/include -I$N -I$N/include -I$N/frontends \
	logic_test.c $F/file.c $F/schedule.c $F/font.c $N/utils/url.c \
	utf8_stub.c $L/libwapcaplet/src/libwapcaplet.c -o "$OUT/logic" & b=$!
P=$L/libparserutils
# the SDK renames these functions for libparserutils, so do the same here
R="-Diconv_open=libiconv_open -Diconv=libiconv -Diconv_close=libiconv_close"
(mkdir "$OUT/p" && cd "$OUT/p" && $C -w $R -c -I$P/include -I$P/src \
	$P/src/input/*.c $P/src/utils/*.c $P/src/charset/*.c \
	$P/src/charset/encodings/*.c $P/src/charset/codecs/*.c && cd "$T" &&
$C -w -Istubs -I$P/include iconv_test.c iconv_library.c $F/iconv.c \
	"$OUT"/p/*.o -ldl -o "$OUT/iconv") & c=$!
rc=0; wait $a || rc=1; wait $b || rc=1; wait $c || rc=1; [ $rc = 0 ] || exit 1
"$OUT/raster"; "$OUT/logic"; "$OUT/iconv"
