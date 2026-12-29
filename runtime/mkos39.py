#!/usr/bin/env python3
"""Install AmigaOS 3.9 from the AmigaOS XL CD onto a new hard disk image.

    python3 mkos39.py                    # writes disk/os39.hdf, 5 to 6 minutes
    python3 mkos39.py --boingbag2        # the same with BoingBag 2, 8 minutes
    python3 mkos39.py --no-setup         # AmigaOS 3.9 as its installer leaves it
    python3 boot.py --net --sound sdl    # boots disk/os39.hdf when there is one

This does what an Amithlon owner did in 2001, with the machine driven by
this script instead of by hand:

 1. A new disk is made with one partition, DH0, not yet bootable, and with
    the FastFileSystem of AmigaOS 3.9 in its partition table (mkdisk.py).
 2. The machine is started from the small Workbench that the CD carries,
    with the new disk attached. In a Shell the partition is formatted as
    "System", then the CD's own installation (OS-Version3.9/Installation)
    is started and its questions are answered with the mouse: full
    installation, licence accepted, install to System:, and the defaults
    everywhere else (English, American keyboard, no printer drivers, with
    the backdrop pictures).
 3. The partition is made bootable with priority 0, the step the original
    instructions do last in HDToolBox.
 4. The new system is started with the setup CD (mksetupcd.py) in the
    drive and runs its "install": the emulator patches of the Amithlon
    update, the sound driver, the network driver and the TCP/IP stack.
    --no-setup leaves this step out.
 5. A copy of the disk is started on its own, with no other disk present,
    and asked for its version. The result is read back out of the copy's
    image; only then is the disk handed over. After the setup the copy is
    started with a network card and a sound card, and the check also wants
    the nine patches in the emulator's log, an answer to a ping of the
    gateway and the test tone in the recording.

With --base DISK steps 1 to 3 are left out and a copy of DISK, an
installed system made earlier, is used in their place: for running the
setup on a disk made with --no-setup, and for the test in regress.py.

With --boingbag2 the second official update is installed between steps 3
and 4, from the new system itself, because its installer updates the
system it runs on. The archive travels on a small CD made for the purpose
(needs xorriso): one start with that CD copies the archive to the disk, a
second start with the AmigaOS XL CD back in the drive, which the update
insists on, unpacks it and runs its installer as "Novice User". That
leaves the update's "AmigaOS ROM Update" switched off, which is its own
default. docs/OS39_INSTALL.md says how to switch it on.

The installer is the original one and the script only types and clicks.
A key or click that does not arrive, or arrives on a screen that is not
the expected one, could do anything, so every step checks its
effect on the screen (see drive.py) and the script stops with a message
when one cannot be made to work; the screenshots in the output directory,
one before every button press, then show where. Start it again: no run
that went wrong has left a disk behind.

By running this you accept the licence of AmigaOS 3.9 that the installer
displays (OUT/04-licence.png); the script presses "Accept" for you.
"""
import os
import re
import shutil
import subprocess
import sys

import boot
import drive
import wavcheck

HERE = os.path.dirname(os.path.abspath(__file__))

# Every page of the installer is 640x480 and its buttons do not move.
PROCEED, PROCEED_LOW, PROCEED_LAST = 'at:300,453', 'at:300,467', 'at:410,467'

INSTALL = [
    # The CD's Workbench, with the new disk showing as "DH0:Uninitialized".
    'wait:8', 'settle:4,180', 'shot:01-live-workbench',
    'shell',
    'line:format drive DH0: name System quick ffs intl noicons', 'wait:2',
    'return', 'wait:4', 'settle:3,60',
    'line:cd "CD0:OS-Version3.9"', 'wait:2',
    'line:execute Installation', 'wait:3', 'settle:3,60', 'shot:02-prepare',
    # "Proceed": unpack the installation archive to a disk with 40 MB free,
    # which can only be System:. Takes about ten seconds; then the Installer
    # opens and asks what to install. The first choice is the full system.
    'at:48,115', 'press', 'wait:5', 'settle:4,600', 'shot:03-choice',
    PROCEED, 'press', 'settle:3,60',                # choice: OS 3.9 with OS XL software
    PROCEED_LOW, 'press', 'settle:3,60', 'shot:04-licence',
    PROCEED, 'press', 'settle:3,60',                # "Accept"
    PROCEED, 'press', 'settle:3,60', 'shot:05-where',   # install for real, no log
    # The list shows CD0:, DH0:, HDH0:, RAM: and then the assigns.
    'at:275,355', 'press', 'wait:2', 'shot:06-system-selected',
    'at:267,439', 'press', 'settle:3,60',           # "Proceed" with System:
    PROCEED, 'press', 'settle:3,60',                # languages: English
    PROCEED, 'press', 'settle:3,60',                # printers, first page: none
    PROCEED, 'press', 'settle:3,60',                # printers, second page
    PROCEED, 'press', 'settle:3,60', 'shot:07-backdrops',   # keymaps: American
    PROCEED, 'press', 'wait:3',                     # backdrops: "Yes"; the copy starts
    'settle:6,900', 'shot:08-copied',
    PROCEED_LOW, 'press', 'settle:3,60', 'shot:09-complete',
    PROCEED_LAST, 'press', 'wait:3', 'settle:4,120',
    # The preparation script removes what it unpacked but leaves the empty
    # directory behind.
    'line:delete System:OS3.9-Install', 'wait:2',
    'line:dir System:', 'wait:2', 'shot:10-installed',
    'wait:3',                                       # let the last writes reach the host
]

# The Shell icon in the dock that AmigaOS 3.9 puts at the bottom left.
OWN_SHELL = ['wait:8', 'settle:5,180', 'at:285,440', 'open']



def check_steps(mark):
    """The answer is looked for in the disk image afterwards, so it gets a
    mark that no disk has yet. It is written to the RAM disk first and then
    copied, to be in one piece on the disk."""
    return ['wait:8', 'settle:5,180', 'shot:11-own-workbench'] + OWN_SHELL[2:] + [
        'line:echo >RAM:v %s' % mark, 'line:version >>RAM:v full', 'wait:1',
        'line:copy RAM:v SYS:T/os39-check', 'wait:1',
        'line:version full', 'wait:1', 'line:info', 'wait:2', 'shot:12-version',
        'wait:3',
    ]


# The setup CD is in the drive. Its script ends with "Done."; whether it got
# there is seen in the check that follows, not here.
SETUP = OWN_SHELL + [
    'line:execute CD0:install', 'wait:10', 'settle:4,180', 'shot:30-setup',
    'wait:3',
]

# After the setup, with a network card and a sound card in the machine.
# The ping goes to the RAM disk first so that the answer is one piece on
# the disk; 1400 bytes because long packets are what fails without the
# Pentium 4 patch.
CHECK_SETUP = [
    'line:ping >RAM:p -c 3 -s 1400 10.0.2.2', 'wait:5',
    'line:copy RAM:p SYS:T/os39-ping', 'wait:1',
    'line:copy SYS:tone.aiff AUDIO:', 'wait:6', 'shot:13-setup',
    'wait:3',
]
# What eight of the nine patches write to the emulator's log when
# AmithlonSetup loads them; patch1_right_ctrl.o writes nothing.
PATCH_LINES = ['JIT Shift Patch 1', 'FPU Emulation Patch 1', 'Pentium4 Patch 1',
               'Setconfig Patch 1', 'Timer Patch 1', 'SEGV handler patch 2',
               'Wheel Mouse Patch 3', 'compemu_fpp Patch 4']

BOINGBAG_COPY = OWN_SHELL + [
    'line:copy CD0:BB2.lha SYS:T/', 'wait:4', 'line:list SYS:T', 'wait:2',
    'shot:20-boingbag-copied', 'wait:3',
]

BOINGBAG_INSTALL = OWN_SHELL + [
    'line:xadUnFile SYS:T/BB2.lha RAM:', 'wait:3', 'settle:3,120',
    'line:cd RAM:BoingBag3.9-2', 'wait:1',
    'line:stack 100000', 'wait:1',
    'line:C/Installer SCRIPT Install APPNAME BoingBag', 'wait:3', 'settle:3,60',
    'shot:21-boingbag-installer',
    # "Novice User" is selected; "Proceed With Install" then needs no more
    # answers and ends on "Installation complete!".
    'at:198,330', 'press', 'wait:3', 'settle:4,300', 'shot:22-boingbag-complete',
    'at:320,350', 'press', 'wait:2', 'settle:3,60',
    'line:delete SYS:T/BB2.lha', 'wait:2',
    'line:type SYS:install_log_file', 'wait:2', 'shot:23-boingbag-log',
    'wait:3',
]


def run(a, stage, steps, iso=None, net=False, sound=None, **disks):
    """Starts the machine with the given disks and performs the steps."""
    a.iso = iso or a.original_iso
    a.disk, a.image, a.ide = disks.get('disk'), disks.get('image'), None
    a.no_disk, a.no_image = False, a.image is None
    a.net, a.sound = net, sound
    with boot.Headless(a) as machine:
        user = drive.User(machine)
        for number, step in enumerate(steps):
            if step == 'press':
                # What was on the screen when the button was pressed: the
                # first thing to look at when a run goes wrong.
                machine.screenshot('%s-step-%02d' % (stage, number), quiet=True)
            drive.perform(machine, user, step)


def find(path, pattern):
    """The first match of a regular expression in a disk image, or None."""
    tail = b''
    with open(path, 'rb') as f:
        for chunk in iter(lambda: f.read(1 << 22), b''):
            found = re.search(pattern, tail + chunk)
            if found:
                return found.group().decode('ascii')
            tail = chunk[-256:]
    return None


def setup_problems(a, check, wav):
    """What the check after the setup found wrong: a list of sentences."""
    problems = []
    with open(os.path.join(a.out, 'serial.log'), 'rb') as f:
        log = f.read()
    announced = [line.decode('latin-1') for line in re.findall(rb'^Installing (.*[Pp]atch \d+)', log, re.M)]
    if sorted(announced) != sorted(PATCH_LINES):
        problems.append('the emulator patches that announced themselves in the log are not '
                        'the eight expected ones but: %s' % (', '.join(announced) or 'none'))
    if b'Applying P4 fix' not in log:
        problems.append('the Pentium 4 patch did not apply its fix')
    if not find(check, rb'3 packets received, 0% packet loss'):
        problems.append('no answer to the ping of the gateway')
    try:
        channels = wavcheck.describe(wav)[2]
    except (OSError, ValueError) as problem:
        channels = []
        problems.append('no sound recording: %s' % problem)
    tones = [round(c.get('frequency', 0)) for c in channels]
    if channels and (abs(tones[0] - 440) > 5 or abs(tones[-1] - 880) > 10):
        problems.append('the test tone was not recorded (440 Hz left, 880 Hz right; got %s)' % tones)
    return problems


def main():
    p = boot.parser(__doc__.split('\n\n')[0])
    p.add_argument('-o', '--output', default=os.path.join(HERE, 'disk', 'os39.hdf'),
                   help='the disk image to create (default disk/os39.hdf)')
    p.add_argument('--size', type=int, default=512, help='size in MiB (default 512)')
    p.add_argument('--boingbag2', nargs='?', metavar='ARCHIVE', const='',
                   help='also install BoingBag 2 from this archive '
                        '(default: Update/BB3.9-2.lha next to the CD image)')
    p.add_argument('--no-setup', action='store_true',
                   help='do not run the setup CD on the new system: no emulator patches '
                        'beyond those of 2001, no sound, no network')
    p.add_argument('--update', help='the Amithlon update archive for the setup CD (default: '
                   'Update/AmithlonUpdate131.lha next to the CD image)')
    p.add_argument('--ahi', help='passed to mksetupcd.py: the archive with ahi.device 6.7, or "none"')
    p.add_argument('--base', metavar='DISK',
                   help='do not install AmigaOS 3.9: work on a copy of this disk, on which it '
                        'is installed already')
    p.set_defaults(out=os.path.join(HERE, 'build', 'os39'))
    a = p.parse_args()
    a.original_iso = a.iso
    updates = os.path.join(os.path.dirname(os.path.abspath(a.iso)), 'Update')
    if a.boingbag2 == '':
        a.boingbag2 = os.path.join(updates, 'BB3.9-2.lha')
    if a.boingbag2 and not os.path.exists(a.boingbag2):
        sys.exit('%s: no such file' % a.boingbag2)
    if a.base and not os.path.exists(a.base):
        sys.exit('%s: no such file' % a.base)

    if os.path.exists(a.output):
        sys.exit('%s exists; refusing to overwrite a disk image' % a.output)
    if a.accel != 'kvm':
        print('warning: without KVM the waits in this script are far too short', file=sys.stderr)
    os.makedirs(a.out, exist_ok=True)
    os.makedirs(os.path.dirname(os.path.abspath(a.output)), exist_ok=True)
    live, new, check = (os.path.join(a.out, name) for name in ('live.hdf', 'new.hdf', 'check.hdf'))
    for path in (live, new, check):
        if os.path.exists(path):
            os.unlink(path)

    stages = (1 if a.base else 3) + (0 if a.no_setup else 1) + 1
    done = []

    def stage(text):
        done.append(text)
        print('%d/%d  %s' % (len(done), stages, text), flush=True)

    setup_cd = os.path.join(a.out, 'setup.iso')
    if not a.no_setup:
        # First, because it is quick and can fail: it needs the update archive.
        command = [sys.executable, os.path.join(HERE, 'mksetupcd.py'), '--iso', a.original_iso,
                   '--work', os.path.join(a.out, 'setupcd'), '-o', setup_cd]
        command += ['--update', a.update or os.path.join(updates, 'AmithlonUpdate131.lha')]
        command += ['--ahi', a.ahi] if a.ahi else []
        built = subprocess.run(command, capture_output=True, text=True)
        if built.returncode:
            sys.exit('the setup CD could not be built (--no-setup installs AmigaOS 3.9 '
                     'without it):\n%s%s' % (built.stdout, built.stderr))

    if a.base:
        stage('a copy of %s' % a.base)
        subprocess.check_call(['cp', '--reflink=auto', '--sparse=always', '--', a.base, new])
    else:
        stage('new disk')
        subprocess.check_call([sys.executable, os.path.join(HERE, 'mkdisk.py'), new,
                               '--size', str(a.size), '--name', 'DH0', '--filesystem'])
        # A fresh copy of the CD's Workbench: its screen is as the steps expect.
        shutil.copyfile(os.path.join(HERE, 'payload', 'uaefiles', 'diskfile_haage'), live)

        stage('format and install, from the Workbench on the CD')
        run(a, 'install', INSTALL, disk=live, image=new)
        os.unlink(live)
        used = os.stat(new).st_blocks * 512 >> 20
        if used < 40:
            sys.exit('only %d MiB were written to %s: the installation did not run. '
                     'See the screenshots in %s' % (used, new, a.out))

        stage('make it bootable')
        subprocess.check_call([sys.executable, os.path.join(HERE, 'mkdisk.py'), new,
                               '--update', '--boot-priority', '0'])

    if a.boingbag2:
        print('     BoingBag 2: copy the archive to the new system')
        tree, update_cd = os.path.join(a.out, 'boingbag2'), os.path.join(a.out, 'boingbag2.iso')
        shutil.rmtree(tree, ignore_errors=True)
        os.makedirs(tree)
        shutil.copyfile(a.boingbag2, os.path.join(tree, 'BB2.lha'))
        subprocess.check_call([os.environ.get('XORRISO', 'xorriso'), '-as', 'mkisofs', '-quiet', '-R', '-V', 'Update',
                               '-o', update_cd, tree])
        run(a, 'boingbag', BOINGBAG_COPY, iso=update_cd, disk=new)
        shutil.rmtree(tree)
        os.unlink(update_cd)
        print('     BoingBag 2: install it')
        run(a, 'boingbag', BOINGBAG_INSTALL, disk=new)

    if not a.no_setup:
        stage('patches, sound and network: the setup CD')
        run(a, 'setup', SETUP, iso=setup_cd, disk=new)
        os.unlink(setup_cd)

    stage('start a copy of it on its own')
    subprocess.check_call(['cp', '--reflink=auto', '--sparse=always', '--', new, check])
    mark = 'os39-check-%s' % os.urandom(6).hex()
    steps = check_steps(mark)
    wav = os.path.join(a.out, 'check.wav')
    if a.no_setup:
        run(a, 'check', steps, disk=check)
    else:
        if os.path.exists(wav):
            os.unlink(wav)
        run(a, 'check', steps + CHECK_SETUP, disk=check, net=True, sound='wav,path=' + wav)
    answer = find(check, mark.encode() + rb'\nKickstart \d+\.\d+, Workbench \d+\.\d+')
    problems = [] if a.no_setup else setup_problems(a, check, wav)
    os.unlink(check)
    if not answer:
        sys.exit('the installed system did not answer from its own disk; %s is kept. '
                 'See the screenshots in %s' % (new, a.out))
    answer = answer.split('\n')[1]
    if a.boingbag2 and not answer.endswith('Workbench 45.3'):
        sys.exit('%s, but BoingBag 2 makes it Workbench 45.3: the update did not install; '
                 '%s is kept. See the screenshots in %s' % (answer, new, a.out))
    if problems:
        sys.exit('the setup did not work: %s. %s is kept. See the screenshots and serial.log '
                 'in %s' % ('; '.join(problems), new, a.out))

    shutil.move(new, a.output)
    used = os.stat(a.output).st_blocks * 512 >> 20
    print('%s: %s, %d MiB used of %d%s' % (
        a.output, answer, used, os.path.getsize(a.output) >> 20,
        '' if a.no_setup else '; emulator patches, sound and network are set up'))
    print('start it with: python3 boot.py --disk %s%s' % (
        os.path.relpath(a.output), '' if a.no_setup else ' --net --sound sdl'))
    return 0


if __name__ == '__main__':
    sys.exit(main())
