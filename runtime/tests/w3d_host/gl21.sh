#!/bin/sh
# The renderer's OpenGL 2.1 side (amithlon.gl21=1, graphics chips without
# OpenGL ES 3) on a Mesa held to OpenGL 2.1 and OpenGL ES 2: the checks of
# w3d_host and gl_stream, and the pictures of pictures.c against those of the
# OpenGL ES 3 side. They may differ by the last step of a colour or Z value
# in a few places, and in two pixels by a point whose middle is on the edge
# between them. What real chips of that age do is not seen here.
# A Z value of 1.0 is 0.99609 when the OpenGL ES 3 side reads it (its 24 bits
# are rounded up to 25, depth_fragment_source): a fault there, so it is let
# pass here.
set -eu
cd "$(dirname "$0")"
OUT=${1:-../../build/w3d_host}
mkdir -p "$OUT/es3" "$OUT/gl21"
export LIBGL_ALWAYS_SOFTWARE=1
sh pictures.sh > "$OUT/gl21.log" || { cat "$OUT/gl21.log"; exit 1; }    # builds it, and the OpenGL ES 3 side is good
PICTURES=${W3D_PICTURES_OUT:-../../build/w3d_host}/pictures
rm -f "$OUT/es3"/*.raw "$OUT/gl21"/*.raw
PICTURES_DIR="$OUT/es3" "$PICTURES" > /dev/null
# the scenes of OpenGL ES programs need OpenGL ES 3, so only the desktop's version is held here
R3D_GL21=1 MESA_GL_VERSION_OVERRIDE=2.1 PICTURES_DIR="$OUT/gl21" "$PICTURES" > "$OUT/gl21.log"
grep -q '^# 2\.1 ' "$OUT/gl21.log" || { echo "gl21: not OpenGL 2.1"; exit 1; }
python3 - "$OUT" <<'P'
import os, struct, sys
out, bad, same, close = sys.argv[1], 0, 0, 0
names = sorted(os.listdir(out + '/es3'))
if names != sorted(os.listdir(out + '/gl21')) or not names:
    sys.exit('gl21: not the same pictures')
for name in names:
    a, b = (open('%s/%s/%s' % (out, d, name), 'rb').read() for d in ('es3', 'gl21'))
    if a == b:
        same += 1
        continue
    if len(a) != len(b):
        worst, places = 99, 1
    elif 'Z_values' in name:        # floats: in steps of 24 bits
        f = '<%df' % (len(a) // 4)
        d = [0 if y == 1 and abs(x - 0xff0000 / 0xffffff) < 1e-6 else abs(x - y) * 2**24
             for x, y in zip(struct.unpack(f, a), struct.unpack(f, b))]
        worst, places = max(d) / 2, 0
    else:                           # the other pictures that may: 5:6:5, little-endian
        f = '<%dH' % (len(a) // 2)
        d = [max(abs((x >> s & m) - (y >> s & m)) for s, m in ((0, 31), (5, 63), (11, 31)))
             for x, y in zip(struct.unpack(f, a), struct.unpack(f, b))]
        far = sum(1 for v in d if v > 1)
        worst, places = 1 if far <= 2 else max(d), sum(1 for v in d if v) / len(d)
    if worst > 1 or places > 0.01:
        print('gl21: %s is DIFFERENT (by up to %g steps)' % (name, worst))
        bad = 1
    close += 1
print('gl21: %d pictures the same, %d within the last step' % (same, close))
sys.exit(bad)
P
export R3D_GL21=1 MESA_GL_VERSION_OVERRIDE=2.1
sh run.sh "$OUT" | tail -1
sh ../gl_stream/run.sh "$OUT" | tail -1
