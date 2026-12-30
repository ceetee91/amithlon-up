#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""peeksym.py NM-OUTPUT PEEK.TXT: taskpeek's stack addresses (hunk 0) as function names."""
import bisect, re, sys
syms = sorted((int(p[0], 16), p[2]) for p in map(str.split, open(sys.argv[1])) if len(p) == 3 and p[1] in 'tT')
at = [s[0] for s in syms]
for line in open(sys.argv[2], errors='replace'):
    m = re.match(r'  sp\+(\d+)\s+0\+([0-9a-f]+)', line)
    if m:
        v = int(m[2], 16)
        i = bisect.bisect_right(at, v) - 1
        print('  sp+%s %s+%x' % (m[1], syms[i][1], v - at[i]))
    else:
        print(line.rstrip()[:200])
