#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Run Amiga programs at boot, without typing, and collect what they say.

    python3 tests/amiga_run.py --out build/bridge-run \\
        --file build/bridge/bridge_test --file build/bridge/bridge.elf \\
        --run bridge_test --seconds 900 -- --accel tcg

puts the files into SYS:Test of a copy of the original boot disk, writes an
S:User-Startup (which the CD's Startup-Sequence runs before LoadWB) that
runs each --run line in SYS:Test with its output appended to
SYS:Test/out.txt, boots the copy with boot.py for --seconds, and then
prints out.txt, read back from the disk, and the lines the x86 side wrote
with the emulator's write_log (serial.log).

For machines too slow for drive.py's typing and clicking: software
emulation (boot.py --accel tcg) loses keys and double clicks.

--after-wb SECONDS runs the lines that long after the startup goes on to
LoadWB (in the background), for programs that open windows on the
Workbench: run before it, they end up behind its drawer window.
--wb-depth 16 gives the Workbench a screen of 640x480 in that
many bits instead of 8: Warp3D draws into no screen of 8 bits.

Needs amitools' xdftool (pip install amitools): XDFTOOL names it.
"""
import argparse
import os
import re
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
RUNTIME = os.path.dirname(HERE)
PRISTINE_DISK = os.path.join(RUNTIME, 'payload', 'uaefiles', 'diskfile_haage')


def xdftool(image, *commands):
    tool = os.environ.get('XDFTOOL', 'xdftool')
    result = subprocess.run([tool, image] + list(commands), capture_output=True, text=True)
    if result.returncode:
        sys.exit('xdftool %s: %s%s' % (' '.join(commands), result.stdout, result.stderr))
    return result.stdout


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--out', required=True, help='directory for the disk, serial.log and screenshots')
    p.add_argument('--file', action='append', default=[], metavar='PATH[:NAME]',
                   help='a file for SYS:Test (as NAME); a NAME with a slash is a path on the disk, '
                        'e.g. LIBS/Warp3D.library, and replaces a file that is there')
    p.add_argument('--run', action='append', default=[], metavar='LINE',
                   help='a command line to run in SYS:Test at boot')
    p.add_argument('--seconds', type=int, default=900,
                   help='how long the machine may run (default 900); with --done it stops when the commands end')
    p.add_argument('--done', metavar='RUNDONE',
                   help='the rundone tool (needs powerpc.library): the machine stops as soon as the commands end')
    p.add_argument('--disk', default=PRISTINE_DISK, help='the boot disk to copy (default: the original)')
    p.add_argument('--after-wb', type=int, default=0, metavar='SECONDS',
                   help='run the lines in the background, this long after LoadWB')
    p.add_argument('--wb-depth', type=int, choices=(8, 16), default=8,
                   help="the Workbench screen's bits per pixel")
    p.add_argument('boot', nargs='*', help='options for boot.py, after --')
    a = p.parse_args()

    if os.path.exists(a.out):
        shutil.rmtree(a.out)
    os.makedirs(a.out)
    disk = os.path.join(a.out, 'boot.hdf')
    shutil.copyfile(a.disk, disk)

    xdftool(disk, 'makedir', 'Test')
    for item in a.file:
        path, _, name = item.partition(':')
        name = name or os.path.basename(path)
        target = name if '/' in name else 'Test/' + name
        tool = os.environ.get('XDFTOOL', 'xdftool')
        parts = target.split('/')[:-1]
        for n in range(2, len(parts) + 1):     # parent directories (Test/PGSDAT/...)
            subprocess.run([tool, disk, 'makedir', '/'.join(parts[:n])], capture_output=True)
        if '/' in name:
            subprocess.run([tool, disk, 'delete', target], capture_output=True)
        xdftool(disk, 'write', path, target)
        xdftool(disk, 'protect', target, 'rwed')
    # FailAt: a program's return code must not end the script (AFinchWOS returns 32, whatever
    # its last printf gave); each one is written down instead
    lines = ['; written by tests/amiga_run.py', 'FailAt 2000000000', 'Stack 65536', 'CD SYS:Test',
             'Echo >SYS:Test/out.txt "amiga_run: begin"']
    for line in a.run:
        lines += ['Echo >>SYS:Test/out.txt "amiga_run: %s"' % line.replace('"', "'"),
                  # AmigaOS's shell takes one output redirection: a second is an argument,
                  # and ">>SYS:..." then asks for a volume named ">>SYS"
                  # and SetEnv or Set take the rest of the line as the value, a redirection too
                  line if re.search(r'(^|\s)>', line) or re.match(r'(?i)(set|setenv)\s', line)
                  else '%s >>SYS:Test/out.txt' % line,
                  'Echo >>SYS:Test/out.txt "amiga_run: return code $RC"']
    lines += ['Echo >>SYS:Test/out.txt "amiga_run: end"', 'CD SYS:']
    if a.done:
        # rundone: the disk synced, then a line in the serial log that ends the run
        lines += ['Wait 2', 'SYS:Test/rundone >>SYS:Test/out.txt']   # Wait: the file system's own delayed writes first
    lines += ['']
    startup = os.path.join(a.out, 'User-Startup')
    if a.after_wb:
        script = os.path.join(a.out, 'run-script')
        with open(script, 'w', newline='\n') as f:
            f.write('\n'.join(lines[:2] + ['Wait %d' % a.after_wb] + lines[2:]))
        xdftool(disk, 'write', script, 'Test/run-script')
        # a copy of Execute of its own, by its path: the resident one would still be in use
        # when the Startup-Sequence does "Resident Execute REMOVE", which then crashes
        execute = os.path.join(a.out, 'Execute')
        xdftool(disk, 'read', 'C/Execute', execute)
        xdftool(disk, 'write', execute, 'Test/Execute')
        xdftool(disk, 'protect', 'Test/Execute', 'rwed')
        lines = ['; written by tests/amiga_run.py', 'Run >NIL: SYS:Test/Execute SYS:Test/run-script', '']
    with open(startup, 'w', newline='\n') as f:
        f.write('\n'.join(lines))
    xdftool(disk, 'write', startup, 'S/User-Startup')
    if a.wb_depth != 8:
        # ScreenModePrefs: 4 reserved longs, the display ID (the emulator's 640x480: 0x50061000 in
        # 8 bits, 0x50061100 in 16 (RGB16PC)), width, height, depth, control
        # (1: autoscroll), in a FORM PREF with its PRHD
        import struct
        scrm = struct.pack('>4LL4H', 0, 0, 0, 0, 0x50061100,
                           0xffff, 0xffff, a.wb_depth, 1)
        body = b'PREF' + b'PRHD' + struct.pack('>L', 6) + bytes(6) + b'SCRM' + struct.pack('>L', len(scrm)) + scrm
        prefs = os.path.join(a.out, 'screenmode.prefs')
        with open(prefs, 'wb') as f:
            f.write(b'FORM' + struct.pack('>L', len(body)) + body)
        subprocess.run([os.environ.get('XDFTOOL', 'xdftool'), disk, 'delete', 'Prefs/Env-Archive/Sys/screenmode.prefs'],
                       capture_output=True)
        xdftool(disk, 'write', prefs, 'Prefs/Env-Archive/Sys/screenmode.prefs')

    if a.done:
        xdftool(disk, 'write', a.done, 'Test/rundone')
        xdftool(disk, 'protect', 'Test/rundone', 'rwed')
    shots = '%d' % a.seconds
    command = [sys.executable, os.path.join(RUNTIME, 'boot.py'), '--disk', disk, '--no-image', '--cd', 'none',
               '--out', a.out, '--shots', shots] + (['--until', 'amithlon_run: synced'] if a.done else []) + a.boot
    print('amiga_run: ' + ' '.join(command), flush=True)
    subprocess.run(command, stdout=open(os.path.join(a.out, 'boot.log'), 'w'), stderr=subprocess.STDOUT)

    out = os.path.join(a.out, 'out.txt')
    result = subprocess.run([os.environ.get('XDFTOOL', 'xdftool'), disk, 'read', 'Test/out.txt', out],
                            capture_output=True, text=True)
    print('--- SYS:Test/out.txt')
    if result.returncode or not os.path.exists(out):
        print('(not there: the startup did not get that far, or the disk was not written back)')
    else:
        with open(out, 'rb') as f:
            sys.stdout.write(f.read().decode('latin-1'))
    serial = os.path.join(a.out, 'serial.log')
    if os.path.exists(serial):
        print('--- serial.log, lines of the programs and of open_elf')
        with open(serial, 'rb') as f:
            for line in f.read().decode('latin-1').splitlines():
                if any(word in line for word in ('bridge', 'Test1', 'Test2', 'elf', 'w3d', 'warp3d', '3D', 'render3d', 'ppc')):
                    print(line)


if __name__ == '__main__':
    main()
