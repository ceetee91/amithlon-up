#!/usr/bin/env python3
"""Fix two bugs of Amithlon's sound driver, Devs/AHI/amithlon.elf (update 1.31).

1. A start while the card plays. AHI calls the driver's Start for every
   AHI_ControlAudio(AHIC_Play, TRUE), playing or not, and an AHI driver
   stops what plays before it starts again. This one does not: its 68k half
   calls setupDSP() at every start, which closes the card and opens it
   again, while the process that follows the card (clonefun) is still
   running. That process waits in poll() on the card most of the time, and
   a poll holds the open file: the close does not release the card. A
   sound driver of 2001 made the new open wait for it; ALSA's OSS emulation
   refuses at once (EBUSY, its nonblock_open), the start fails, and so does
   every later one: the sound stops. Cruel karma forms (MadWizards) starts
   its music so, and played 0.06 s of it.

   The fix: the driver's symbol setupDSP, by which the 68k half finds it,
   names a few instructions in the place of nextFreq2() (never called;
   the 68k half calls nextFreq): trigger(0x103), which stops playing and
   recording, ends those processes and closes the card, and then the
   original setupDSP(). At a first start trigger() has nothing to stop.

2. AHI_FreeAudio while the card plays. uninstallHook_forcable() calls
   trigger(0x103) to stop the card, but passes 0x103 on the stack, and
   trigger() takes its argument in %eax: it gets what write_log() returned
   just before, the length of "Stop trigger\\n", 13. Bit 0 of that is
   "play", and the stop is a start, of a card that has nothing mapped any
   more after (1): ALSA refuses it (EPIPE). The fix passes 0x103 in %eax.

    python3 ahi_driver_fix.py IN [OUT]     patches IN into OUT (or IN itself)
"""
import hashlib
import struct
import sys

MD5_ORIGINAL = 'ca070020ebbc0ce0556f07d9b2bbb96b'
TEXT = 0x40                 # file offset of .text
SETUPDSP = 0x920            # setupDSP() in .text
TRIGGER = 0x1ba0            # trigger() in .text
STUB = 0x7f0                # nextFreq2() in .text; no relocation before 0x810


def rel32(at, target):
    return struct.pack('<i', target - (at + 5))


# push %eax; mov $0x103,%eax; call trigger; pop %eax; jmp setupDSP
STUB_CODE = (b'\x50' + b'\xb8' + struct.pack('<I', 0x103) +
             b'\xe8' + rel32(STUB + 6, TRIGGER) + b'\x58' + b'\xe9' + rel32(STUB + 12, SETUPDSP))
STUB_OLD = bytes.fromhex('5589e583ec0c57565389c783c4f86a016a01e8f9f7ffff')[:len(STUB_CODE)]

# uninstallHook_forcable(): add $-12,%esp; push $0x103 -> add $-16,%esp; mov $0x103,%eax
UNHOOK = 0x15fc
UNHOOK_OLD = bytes.fromhex('83c4f4 6803010000')
UNHOOK_NEW = bytes.fromhex('83c4f0 b803010000')


def setupdsp_symbol(data):
    """File offset of the st_value of the symbol setupDSP."""
    shoff, = struct.unpack_from('<I', data, 0x20)
    shentsize, shnum = struct.unpack_from('<HH', data, 0x2e)
    sections = [struct.unpack_from('<IIIIIIIIII', data, shoff + i * shentsize) for i in range(shnum)]
    for section in sections:
        if section[1] != 2:     # SHT_SYMTAB
            continue
        strings = sections[section[6]][4]
        for at in range(section[4], section[4] + section[5], 16):
            name, = struct.unpack_from('<I', data, at)
            end = data.index(b'\0', strings + name)
            if data[strings + name:end] == b'setupDSP':
                return at + 4
    raise ValueError('no symbol setupDSP')


def patch(data):
    """Return (data, None) patched, or (data, reason) unchanged."""
    symbol = setupdsp_symbol(data)
    stub = TEXT + STUB
    unhook = TEXT + UNHOOK
    if (data[stub:stub + len(STUB_CODE)] == STUB_CODE and
            data[unhook:unhook + len(UNHOOK_NEW)] == UNHOOK_NEW and
            struct.unpack_from('<I', data, symbol)[0] == STUB):
        return data, 'already fixed'
    if (hashlib.md5(data).hexdigest() != MD5_ORIGINAL or data[stub:stub + len(STUB_OLD)] != STUB_OLD or
            data[unhook:unhook + len(UNHOOK_OLD)] != UNHOOK_OLD or
            struct.unpack_from('<I', data, symbol)[0] != SETUPDSP):
        return data, 'not the amithlon.elf of update 1.31 (md5 %s); left as it is' % MD5_ORIGINAL
    fixed = bytearray(data)
    fixed[stub:stub + len(STUB_CODE)] = STUB_CODE
    fixed[unhook:unhook + len(UNHOOK_NEW)] = UNHOOK_NEW
    struct.pack_into('<I', fixed, symbol, STUB)
    return bytes(fixed), None


def main():
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__.strip().splitlines()[-1].strip())
    with open(sys.argv[1], 'rb') as f:
        data = f.read()
    fixed, reason = patch(data)
    if reason:
        print('%s: %s' % (sys.argv[1], reason))
    if fixed is not data or len(sys.argv) == 3:
        with open(sys.argv[-1], 'wb') as f:
            f.write(fixed)
    if not reason:
        print('%s: fixed' % sys.argv[-1])


if __name__ == '__main__':
    main()
