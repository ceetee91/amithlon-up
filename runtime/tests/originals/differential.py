# SPDX-License-Identifier: GPL-2.0-only
"""Compares test_inflate -dump with zlib on damaged and random deflate data:
both must accept the same streams and make the same bytes of them, and refuse
the same streams.

    python3 -I differential.py TEST_INFLATE GZ RUNS SCRATCH
"""
import os
import random
import subprocess
import sys
import zlib

program, source, runs, scratch = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4]
original = open(source, 'rb').read()
r = random.Random(2)
header = original[:10]
assert original[3] == 0, 'use a gzip file without optional header fields'
body = original[10:]
path = os.path.join(scratch, 'differential.gz')
stats = {'both accept': 0, 'both refuse': 0}
for run in range(runs):
    kind = r.randrange(3)
    data = bytearray(body)
    if kind == 0:
        for _ in range(r.randrange(1, 4)):
            data[r.randrange(min(len(data), 400))] ^= 1 << r.randrange(8)
    elif kind == 1:
        data = bytearray(r.getrandbits(8) for _ in range(r.randrange(1, 3000)))
    else:
        data = data[:r.randrange(len(data))]
    # zlib: raw inflate; accepted if the stream ends and 8 trailer bytes follow
    d = zlib.decompressobj(-15)
    try:
        expected = d.decompress(bytes(data), 64 << 20)
        zlib_ok = d.eof and len(d.unused_data) >= 8
    except zlib.error:
        zlib_ok = False
    open(path, 'wb').write(header + bytes(data))
    done = subprocess.run([program, '-dump', path], capture_output=True)
    result = int(done.stderr.split()[0])
    if zlib_ok != (result >= 0) or (zlib_ok and done.stdout != expected):
        sys.exit('differs on run %d (kind %d): zlib %s, gunzip %d; kept in %s' % (run, kind, zlib_ok, result, path))
    stats['both accept' if zlib_ok else 'both refuse'] += 1
print('differential: %d runs agree with zlib (%s)' % (runs, ', '.join('%s %d' % kv for kv in stats.items())))
