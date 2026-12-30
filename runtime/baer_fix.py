#!/usr/bin/env python3
"""Give "baer" (AMIthlon/Extras/puhderbaer on the Amithlon CD) its left side.

baer takes Paula's place: it plays what programs write to the Amiga's own
sound chip, which Amithlon does not have, through AHI. It sets the volume
of all four channels with the same position, 0x10000, which is AHI's far
right, so the left side stays silent. On an Amiga the channels 0 and 3 are
on the left, 1 and 2 on the right.

The fix computes the position from the channel, ((channel + 1) & 2) << 15,
in the bytes of a test at the start of haendler() that has no effect: it
makes the flag "when" 0 or 1, and it is never anything else.

    python3 baer_fix.py IN [OUT]        patches IN into OUT (or IN itself)

The other half, puh.elf, has a source of its own here: amiga/puh_x86.c.
"""
import hashlib
import sys

MD5_ORIGINAL = 'e214eb287d9120557a34d29ac008d03d'
# (file offset, old, new)
PATCHES = (
    # tst.l 16(a0); beq.s +6; moveq #1,d5; move.l d5,16(a0)
    # -> move.w 6(a0),d2; addq.w #1,d2; andi.l #2,d2
    (0x5bc, '4aa8001067067a0121450010', '342800065242028200000002'),
    # moveq #1,d2; swap d2 -> lsr.l #1,d2; swap d2
    (0x640, '74014842', 'e28a4842'),
)


def patch(data):
    """(patched data, None), or (None, the reason why not)."""
    if hashlib.md5(data).hexdigest() != MD5_ORIGINAL:
        return None, 'not the baer of the Amithlon CD, or patched already'
    data = bytearray(data)
    for at, old, new in PATCHES:
        old, new = bytes.fromhex(old), bytes.fromhex(new)
        if data[at:at + len(old)] != old or len(old) != len(new):
            return None, 'other bytes at 0x%x' % at
        data[at:at + len(old)] = new
    return bytes(data), None


if __name__ == '__main__':
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    with open(sys.argv[1], 'rb') as f:
        out, reason = patch(f.read())
    if out is None:
        sys.exit('%s: %s' % (sys.argv[1], reason))
    with open(sys.argv[-1], 'wb') as f:
        f.write(out)
