#!/bin/sh
# The renderer's pictures against pictures.txt, byte for byte (pictures.c):
# directly and through render3d_serve.c. No difference is allowed in a change
# that only makes the renderer faster.
#
#   pictures.sh             compare
#   pictures.sh --counts N  also N frames of three fixed scenes with the counters
#   pictures.sh --record    write pictures.txt: only with a renderer that is
#                           known to be good. The checksums are those of
#                           llvmpipe of the Mesa that the file names; another
#                           one may draw some edges differently
# WITHOUT_COUNTS=1: for a renderer older than its counters
set -eu
cd "$(dirname "$0")"
OUT=${W3D_PICTURES_OUT:-../../build/w3d_host}
mkdir -p "$OUT"
G=../../userspace/gl
${CC:-cc} ${WITHOUT_COUNTS:+-DWITHOUT_COUNTS} -O1 -g -Wall -Wextra -Werror -Wno-unused-parameter \
    -Wl,--wrap=open,--wrap=ioctl,--wrap=poll -o "$OUT/pictures" pictures.c $G/render3d.c $G/render3d_serve.c \
    $G/glstream.c $G/gl_decode.auto.c -lEGL -lGLESv2 -lm -lpthread
export LIBGL_ALWAYS_SOFTWARE="${LIBGL_ALWAYS_SOFTWARE:-1}"
if [ "${1:-}" = --record ]; then
    "$OUT/pictures" > "$OUT/pictures.out"
    { grep '^# OpenGL' "$OUT/pictures.out"; grep -v '^#' "$OUT/pictures.out"; } > pictures.txt
    echo "recorded $(grep -vc '^#' pictures.txt) pictures"
    exit
fi
grep -v '^#' pictures.txt > "$OUT/pictures.want"
failed=0
for how in direct serve; do
    if [ $how = serve ]; then set -- --serve "$@"; fi
    "$OUT/pictures" "$@" > "$OUT/pictures.$how"
    grep -v -e '^#' -e '^counted' "$OUT/pictures.$how" > "$OUT/pictures.got"
    if diff "$OUT/pictures.want" "$OUT/pictures.got"; then
        echo "pictures: $how: $(wc -l < "$OUT/pictures.got") pictures, all the same"
    else
        echo "pictures: $how: DIFFERENT (< wanted, > drawn)"
        failed=1
    fi
    grep -e '^counted' -e '^# .* frames' "$OUT/pictures.$how" || :
done
exit $failed
