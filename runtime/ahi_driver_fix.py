#!/usr/bin/env python3
"""Fix three bugs of Amithlon's sound driver: two in its x86 half,
Devs/AHI/amithlon.elf (update 1.31), one in its 68k half, amithlon.audio.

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

3. A start while the card plays, in the 68k half. Its Start allocates the
   play software interrupt anew (AllocVec, MEMF_CLEAR), puts it in the
   driver's data at once, and fills it in after: is_Code some instructions
   later, is_Data last. The driver's process, which follows the card, runs
   Cause() on that interrupt for every free buffer the card reports, and it
   has a higher priority than the program that calls AHI: when the card
   reports one inside those instructions, Exec runs an interrupt with code 0.
   The 68k jumps to 0, runs the vector table and the emulator dies (a CHK
   exception at pc 0xc, then a jump into the middle of an x86 instruction of
   the JIT's code). Cruel karma forms starts so, and died in about half of
   the runs. Its Stop frees the same interrupt before it takes it away from
   the driver's data, a smaller window of the same kind.

   The fix: the Cause() of the process calls a routine put after the code,
   which, in Forbid(), causes the interrupt only when it is all there (its
   is_Data set) and otherwise ends the round; the Start's Signal() starts
   the next. The Stop takes the interrupt out of the driver's data first,
   and frees it last.

    python3 ahi_driver_fix.py IN [OUT]     patches IN into OUT (or IN itself);
                                           IN is amithlon.elf or amithlon.audio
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


# ---- 3: amithlon.audio, the 68k half ----

AUDIO_MD5_ORIGINAL = 'bd116dd66f01c26e5b54c5cec559a841'
AUDIO_CODE_HUNK = 0x1c          # HUNK_CODE, its size in longs after it
AUDIO_CODE = 0x24               # file offset of the code
AUDIO_CODE_SIZE = 0x20bc
AUDIO_TABLE = 0x14              # the hunk header's size of the code hunk

# The process: moveal a2@(36),a0; moveal a0@(12),a1; moveal 4,a6; jsr Cause
AUDIO_CAUSE = 0x1958
AUDIO_CAUSE_OLD = bytes.fromhex('206a0024 2268000c 2c780004 4eaeff4c')
# bsrw the routine; beqs 0x1974, the end of the loop; five nops
AUDIO_CAUSE_NEW = (b'\x61\x00' + struct.pack('>h', AUDIO_CODE_SIZE - (AUDIO_CAUSE + 2)) +
                   bytes.fromhex('6716') + bytes.fromhex('4e71') * 5)

# The routine, at the end of the code: Z set when it caused nothing.
AUDIO_ROUTINE = bytes.fromhex(
    '2c780004'      # moveal 4,a6
    '4eaeff7c'      # jsr Forbid(a6)
    '206a0024'      # moveal a2@(36),a0          the driver's data
    '2028000c'      # movel a0@(12),d0           its play interrupt
    '6710'          # beqs out
    '2240'          # moveal d0,a1
    '4aa9000e'      # tstl a1@(14)               is_Data: the last of it filled in
    '6708'          # beqs out
    '4eaeff4c'      # jsr Cause(a6)
    '7001'          # moveq #1,d0
    '6002'          # bras done
    '7000'          # out: moveq #0,d0
    '2f00'          # done: movel d0,sp@-
    '4eaeff76'      # jsr Permit(a6)
    '201f'          # movel sp@+,d0               sets Z
    '4e75')         # rts

# The Stop, 0x1480-0x14c0: FreeVec the mix buffer (24), the interrupt of
# the player (16) and the play interrupt (12), each cleared after.
AUDIO_STOP = 0x1480
AUDIO_STOP_OLD = bytes.fromhex(
    '206a0024 22680018 2c780004 4eaefd4e 206a0024 42a80018'
    '206a0024 22680010 4eaefd4e 206a0024 42a80010'
    '206a0024 2268000c 4eaefd4e 206a0024 42a8000c')
AUDIO_STOP_NEW = bytes.fromhex(
    '206a0024'      # moveal a2@(36),a0
    '2f28000c'      # movel a0@(12),sp@-          the play interrupt, out first
    '42a8000c'      # clrl a0@(12)
    '22680018'      # moveal a0@(24),a1
    '2c780004'      # moveal 4,a6
    '4eaefd4e'      # jsr FreeVec(a6)
    '206a0024 42a80018'
    '206a0024 22680010 4eaefd4e 206a0024 42a80010'
    '225f'          # moveal sp@+,a1
    '4eaefd4e'      # jsr FreeVec(a6)             last
    + '4e71' * 3)


def patch_audio(data):
    """Return (data, None) patched, or (data, reason) unchanged."""
    routine = len(AUDIO_ROUTINE) + (-len(AUDIO_ROUTINE)) % 4
    longs = (AUDIO_CODE_SIZE + routine) // 4
    cause, stop = AUDIO_CODE + AUDIO_CAUSE, AUDIO_CODE + AUDIO_STOP
    if (len(data) > AUDIO_CODE + AUDIO_CODE_SIZE and
            struct.unpack_from('>I', data, AUDIO_CODE_HUNK + 4)[0] == longs and
            data[cause:cause + len(AUDIO_CAUSE_NEW)] == AUDIO_CAUSE_NEW and
            data[stop:stop + len(AUDIO_STOP_NEW)] == AUDIO_STOP_NEW):
        return data, 'already fixed'
    if (hashlib.md5(data).hexdigest() != AUDIO_MD5_ORIGINAL or
            data[cause:cause + len(AUDIO_CAUSE_OLD)] != AUDIO_CAUSE_OLD or
            data[stop:stop + len(AUDIO_STOP_OLD)] != AUDIO_STOP_OLD or
            struct.unpack_from('>II', data, AUDIO_CODE_HUNK) != (0x3e9, AUDIO_CODE_SIZE // 4) or
            struct.unpack_from('>I', data, AUDIO_TABLE)[0] != AUDIO_CODE_SIZE // 4):
        return data, 'not the amithlon.audio of Amithlon (md5 %s); left as it is' % AUDIO_MD5_ORIGINAL
    assert len(AUDIO_STOP_NEW) == len(AUDIO_STOP_OLD) and len(AUDIO_CAUSE_NEW) == len(AUDIO_CAUSE_OLD)
    fixed = bytearray(data)
    fixed[cause:cause + len(AUDIO_CAUSE_NEW)] = AUDIO_CAUSE_NEW
    fixed[stop:stop + len(AUDIO_STOP_NEW)] = AUDIO_STOP_NEW
    struct.pack_into('>I', fixed, AUDIO_TABLE, longs)
    struct.pack_into('>I', fixed, AUDIO_CODE_HUNK + 4, longs)
    end = AUDIO_CODE + AUDIO_CODE_SIZE
    fixed[end:end] = AUDIO_ROUTINE + b'\x4e\x71' * ((routine - len(AUDIO_ROUTINE)) // 2)
    return bytes(fixed), None


def patch_any(data):
    """patch() for an ELF, patch_audio() for a hunk file."""
    return patch(data) if data[:4] == b'\x7fELF' else patch_audio(data)


def main():
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__.strip().splitlines()[-1].strip())
    with open(sys.argv[1], 'rb') as f:
        data = f.read()
    fixed, reason = patch_any(data)
    if reason:
        print('%s: %s' % (sys.argv[1], reason))
    if fixed is not data or len(sys.argv) == 3:
        with open(sys.argv[-1], 'wb') as f:
            f.write(fixed)
    if not reason:
        print('%s: fixed' % sys.argv[-1])


if __name__ == '__main__':
    main()
