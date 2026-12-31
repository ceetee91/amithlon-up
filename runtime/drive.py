#!/usr/bin/env python3
"""Boot Amithlon headless and act as its user: mouse, keyboard, screenshots.

Steps are given on the command line and run in order, for example

    python3 drive.py wait:14 shell 'type:dir cd0:' key:ret wait:4 shot:listing

    wait:N        pause N seconds
    settle:N,MAX  wait until the picture shows something and has not changed
                  for N seconds (default 3), for at most MAX seconds (default
                  600); for waiting on the Workbench to come up, or on
                  something of unknown length, like a copy with a progress bar
    log:TEXT      wait until the serial log has this text, for at most 120
                  seconds; it is an error if it does not come
    shot:NAME     save OUT/NAME.png
    stamp:NAME    append NAME and the host's time, in seconds, to
                  OUT/stamps.txt: for comparing the Amiga's clock with it
    move:DX,DY    move the pointer by that many pixels (it starts top left)
    at:X,Y        put the pointer at that position of the Amiga's screen
                  (also where the machine shows it enlarged), whatever it was
                  before: it is first run into the top left corner. Checked
                  on the picture, and repeated if the pointer is elsewhere
    click         press and release the left button
    dclick        double click
    press         click on something that must react: if the picture does not
                  change within 4 seconds, click again, up to three times
    open          double click on an icon until a window opens
    rclick:on/off hold or release the right button (Amiga menus)
    type:TEXT     type TEXT on a US keyboard, about twelve characters a second
    burst:TEXT    the same, but each key goes down and up at the same instant,
                  so that its two scan codes reach the machine together. That
                  is what a keyboard does after the machine has stalled for a
                  moment, and what the typing test of regress.py is about
    line:TEXT     enter a command line in a Shell. Typed twice and compared
                  on screen before RETURN, because key events get lost
    key:NAME      press one key by QEMU name: ret, esc, up, f1, ...
    return        press RETURN until the picture changes
    hold:NAME     press a key and keep it down; release:NAME lets it go
    chord:A+B+C   hold several keys at once; chord:ctrl+meta_l+meta_r is
                  Ctrl-Amiga-Amiga, which resets the Amiga
    monitor:CMD   run a command of QEMU's monitor, e.g. "monitor:info pci",
                  and append its output to OUT/monitor.log
    plug:DEVICE   plug a device into the running machine: QEMU's device_add
                  with these properties, e.g. "plug:usb-net,netdev=late"
    powerbutton   press the PC's power button (not the Amiga's anything)
    off:N         wait for the machine to switch itself off, at most N
                  seconds (default 20); it is an error if it stays on. No
                  step can follow
    glide:DX,DY   a finger on the touch surface (--qemu=-device
                  --qemu=virtio-multitouch-pci) moves so far that a pointer
                  moves by that many pixels, and is lifted; glide:DX,DY,2
                  does it with two fingers, which is scrolling
    touchat:X,Y   like at:, but the pointer is brought from the top left
                  corner to X,Y with a finger on the touch surface, in one
                  stroke. Checked on the picture, and not repeated.
                  touchat:X,Y,rest does it with a second finger lying
                  still on the surface, as a thumb does on a touchpad
    tap           touch the surface briefly with one finger; tap:2 with two
    dtap          tap twice, on an icon, until a window opens
    shell         open an Amiga Shell: double-click the Shell icon of the
                  dock that the CD's Workbench shows at the bottom left.
                  Assumes a 640x480 Workbench and the pointer at top left;
                  at another height H use move:40,H-40 and dclick

Workbench is ready about 12 seconds after power-on under KVM. All options
of boot.py apply; put them before the steps.
"""
import os
import re
import subprocess
import sys
import time

import boot

# Seconds each key stays down and up. More for a machine under software
# emulation (boot.py --accel tcg), which loses keys typed at the usual pace:
# DRIVE_KEY_SECONDS=0.25.
KEY_SECONDS = float(os.environ.get('DRIVE_KEY_SECONDS', '0.04'))

SHIFTED = {'!': '1', '@': '2', '#': '3', '$': '4', '%': '5', '^': '6', '&': '7', '*': '8',
           '(': '9', ')': '0', '_': 'minus', '+': 'equal', '{': 'bracket_left',
           '}': 'bracket_right', '|': 'backslash', ':': 'semicolon', '"': 'apostrophe',
           '<': 'comma', '>': 'dot', '?': 'slash', '~': 'grave_accent'}
PLAIN = {' ': 'spc', '-': 'minus', '=': 'equal', '[': 'bracket_left', ']': 'bracket_right',
         '\\': 'backslash', ';': 'semicolon', "'": 'apostrophe', ',': 'comma', '.': 'dot',
         '/': 'slash', '`': 'grave_accent', '\n': 'ret'}


class User:
    def __init__(self, machine):
        self.machine = machine

    def events(self, *events):
        self.machine.command('input-send-event', events=list(events))

    @staticmethod
    def key_event(name, down):
        return {'type': 'key', 'data': {'down': down, 'key': {'type': 'qcode', 'data': name}}}

    def key_state(self, name, down):
        self.events(self.key_event(name, down))
        time.sleep(KEY_SECONDS)

    def key(self, name, shift=False, burst=False):
        if shift:
            self.key_state('shift', True)
        if burst:
            self.events(self.key_event(name, True), self.key_event(name, False))
            time.sleep(KEY_SECONDS)
        else:
            self.key_state(name, True)
            self.key_state(name, False)
        if shift:
            self.key_state('shift', False)

    def type(self, text, burst=False):
        for c in text:
            if c in SHIFTED:
                self.key(SHIFTED[c], shift=True, burst=burst)
            elif c in PLAIN:
                self.key(PLAIN[c], burst=burst)
            elif c.isupper():
                self.key(c.lower(), shift=True, burst=burst)
            else:
                self.key(c, burst=burst)

    def move(self, dx, dy):
        # Small steps: the PS/2 mouse reports at most 127 units per packet.
        # Amiberry (--uae) speeds the pointer up with larger steps, so one
        # unit at a time there.
        uae = getattr(self.machine.options, 'uae', None)
        steps = max(abs(dx), abs(dy), 1) // (1 if uae else 20) + (0 if uae else 1)
        for i in range(steps):
            x = dx * (i + 1) // steps - dx * i // steps
            y = dy * (i + 1) // steps - dy * i // steps
            self.events({'type': 'rel', 'data': {'axis': 'x', 'value': x}},
                        {'type': 'rel', 'data': {'axis': 'y', 'value': y}})
            time.sleep(0.004 if uae else 0.03)

    def button(self, name, down):
        self.events({'type': 'btn', 'data': {'button': name, 'down': down}})
        time.sleep(0.12)

    def click(self):
        self.button('left', True)
        self.button('left', False)

    # The touch surface. QEMU's reports positions from 0 to 32767 on both
    # axes and no size; amithlon_ps2 then takes it to be 100 mm wide and
    # moves the pointer 10 counts for a millimetre (kernel/amithlon_ps2/
    # touch.c), so one count is this many units.
    TOUCH_UNITS = 32767 / 100 / 10
    touch_id = 0

    @staticmethod
    def touch_event(kind, slot, identity, axis='x', value=0):
        # QEMU wants every field in every event; axis and value only count
        # in one of the kind "data".
        return {'type': 'mtt', 'data': {'type': kind, 'slot': slot, 'tracking-id': identity,
                                        'axis': axis, 'value': int(value)}}

    def fingers(self, positions, new=False):
        """One report: where each finger is now. `new` puts them down."""
        events = []
        for slot, (x, y) in enumerate(positions):
            identity = self.touch_id + slot
            events += [self.touch_event('begin' if new else 'update', slot, identity),
                       self.touch_event('data', slot, identity, 'x', x),
                       self.touch_event('data', slot, identity, 'y', y)]
        self.events(*events)

    def lift(self, count):
        self.events(*[self.touch_event('end', slot, -1) for slot in range(count)])
        User.touch_id += count

    def glide(self, dx, dy, count=1, resting=0):
        """`count` fingers side by side go down in the middle of the
        surface, move and go up again. Slowly enough not to be a tap, and in
        steps a real finger could make. `resting` more fingers lie still
        near the lower edge all the while."""
        start = [(12000 + slot * 3000, 12000) for slot in range(count)]
        still = [(6000 + slot * 3000, 30000) for slot in range(resting)]
        steps = int(max(abs(dx), abs(dy), 1) // 8 + 12)
        self.fingers(start + still, new=True)
        time.sleep(0.02)
        for i in range(1, steps + 1):
            self.fingers([(x + dx * self.TOUCH_UNITS * i / steps, y + dy * self.TOUCH_UNITS * i / steps)
                          for x, y in start] + still)
            time.sleep(0.02)
        self.lift(count + resting)
        time.sleep(0.05)

    def tap(self, count=1):
        self.fingers([(15000 + slot * 3000, 15000) for slot in range(count)], new=True)
        time.sleep(0.06)
        self.lift(count)
        time.sleep(0.12)


def below_title(picture):
    """The picture (a PPM) without the screen's title bar, which can show a
    changing amount of free memory."""
    header = picture.split(b'\n', 3)
    width = int(header[1].split()[0])
    return header[3][14 * width * 3:]


def amiga_mode(machine):
    """The resolution of the Amiga's screen: the last one the supervisor has
    reported on the serial line, or the one --uae gives."""
    if getattr(machine.options, 'uae', None):
        return tuple(int(n) for n in machine.options.uae.split('x'))
    with open(os.path.join(machine.out, 'serial.log'), 'rb') as log:
        modes = re.findall(rb'supervisor: screen mode (\d+)x(\d+)', log.read())
    return (int(modes[-1][0]), int(modes[-1][1])) if modes else (640, 480)


def amiga_view(machine, width, height):
    """Where the Amiga's screen is in a picture of the machine's screen:
    left, top, and how many times it is enlarged across and down.

    On the pc machine the screen has the Amiga's resolution. On the hw
    machine it has the one the firmware set, and the Amiga's screen is
    enlarged as the option amithlon.scale says (supervisor/presenter.h; the
    arithmetic here is the same).
    """
    columns, rows = amiga_mode(machine)
    if columns >= width or rows >= height:
        return 0, 0, 1.0, 1.0
    scale = 'fit'
    for options in machine.options.append:
        for option in options.split():
            if option.startswith('amithlon.scale='):
                scale = option.partition('=')[2]
    shown_width, shown_height = width, height
    if scale == 'integer':
        factor = min(width // columns, height // rows)
        shown_width, shown_height = columns * factor, rows * factor
    elif scale != 'stretch':
        if width * rows <= height * columns:
            shown_height = (rows * width + columns // 2) // columns
        else:
            shown_width = (columns * height + rows // 2) // rows
    return ((width - shown_width) // 2, (height - shown_height) // 2,
            shown_width / columns, shown_height / rows)


def at_rest(machine, seconds=6):
    """The picture once it no longer changes: on a busy host the pointer
    takes longer to get somewhere. A blinking cursor ends the wait too."""
    deadline = time.time() + seconds
    time.sleep(0.3)
    last = machine.picture()
    while time.time() < deadline:
        time.sleep(0.5)
        now = machine.picture()
        if now == last:
            break
        last = now
    return last


def point_at(machine, user, x, y, touch=False, resting=0):
    """Puts the pointer at a position on the Amiga's screen and checks that
    it got there.

    The mouse only reports movement, so the pointer is first run into the
    top left corner. Movement gets lost or garbled now and then like key
    presses do, and a click in the wrong place can do anything. So the
    pictures before and after the move are compared: the only thing that
    may have changed below the title bar is a pointer-sized spot at (x, y).

    With `touch` the way from the corner is made by a finger on the touch
    surface, once: that it arrives is then what is being tested.
    """
    for _ in range(1 if touch else 3):
        columns, rows = amiga_mode(machine)
        user.move(-columns - 200, -rows - 200)
        before = at_rest(machine)
        if touch:
            user.glide(x, y, resting=resting)
        else:
            user.move(x, y)
        after = at_rest(machine)
        width, height = (int(n) for n in before.split(b'\n', 3)[1].split())
        if y < 16 or len(before) != len(after):
            return                      # in the title bar, or the screen mode changed: no check
        left, top, across, down = amiga_view(machine, width, height)
        before, after = before.split(b'\n', 3)[3], after.split(b'\n', 3)[3]
        row = width * 3
        rows = [r for r in range(top + int(14 * down), height)
                if before[r * row:(r + 1) * row] != after[r * row:(r + 1) * row]]
        columns = [c for r in rows for c in range(width)
                   if before[r * row + c * 3:r * row + c * 3 + 3] != after[r * row + c * 3:r * row + c * 3 + 3]]
        # In pixels of the Amiga: the pointer's picture is 16 of them wide
        # and high and has its tip at the top left; where the picture is
        # enlarged by a factor that is not whole, its edge is smoothed into
        # the next pixel.
        if (rows and y - 2 <= (rows[0] - top) / down and (rows[-1] - top) / down <= y + 19 and
                x - 2 <= (min(columns) - left) / across and (max(columns) - left) / across <= x + 19):
            return
        print('the pointer is not at %d,%d, again' % (x, y), flush=True)
    sys.exit('could not put the pointer at %d,%d' % (x, y))


def changes(machine, before, seconds):
    """Waits up to `seconds` for the picture to differ from `before`."""
    deadline = time.time() + seconds
    while time.time() < deadline:
        if below_title(machine.picture()) != before:
            return True
        time.sleep(0.25)
    return False


def enter_line(machine, user, text):
    """Types a command line into a Shell and makes sure it arrived.

    Key events get lost on the way to AmigaOS, a few in a thousand and in
    bursts, and a command with a letter missing can do anything. So the
    line is typed twice, each time into the emptied input line (Ctrl-X),
    and RETURN is only pressed when both attempts look the same on screen.
    """
    def attempt():
        user.key_state('ctrl', True)
        user.key('x')
        user.key_state('ctrl', False)
        time.sleep(0.3)
        empty = below_title(machine.picture())
        user.type(text)
        time.sleep(0.4)
        typed = below_title(machine.picture())
        return None if typed == empty else typed

    last = attempt()
    for _ in range(8):
        again = attempt()
        if again is not None and again == last:
            break
        print('typing went wrong, again: %s' % text, flush=True)
        last = again
    else:
        sys.exit('could not type this line the same way twice: %s' % text)
    for _ in range(3):
        user.key('ret')
        if changes(machine, last, 3):
            return
    sys.exit('RETURN had no effect after: %s' % text)


def open_icon(machine, user, click=None):
    """Double-clicks until a window opens: one lost click only selects."""
    click = click or user.click
    for _ in range(3):
        before = below_title(machine.picture())
        click()
        time.sleep(0.15)
        click()
        deadline = time.time() + 8
        while time.time() < deadline:
            now = below_title(machine.picture())
            if sum(a != b for a, b in zip(now[::97], before[::97])) > 300:
                time.sleep(2)
                return
            time.sleep(0.5)
        print('double click opened nothing, again', flush=True)
    sys.exit('double click opened nothing, three times')


def perform(machine, user, step):
    """Runs one step. Waits are relative to when the previous step finished."""
    name, _, value = step.partition(':')
    if name == 'wait':
        time.sleep(float(value))
    elif name == 'settle':
        quiet, _, limit = value.partition(',')
        if not machine.settle(float(quiet or 3), float(limit or 600)):
            sys.exit('the screen was still changing after %s seconds' % (limit or 600))
    elif name == 'log':
        deadline = time.time() + 120
        while True:
            with open(os.path.join(machine.out, 'serial.log'), 'rb') as log:
                if value.encode() in log.read():
                    break
            if time.time() > deadline or machine.proc.poll() is not None:
                sys.exit('the serial log does not have "%s"' % value)
            time.sleep(0.5)
    elif name == 'shot':
        machine.screenshot(value)
    elif name == 'stamp':
        with open(os.path.join(machine.out, 'stamps.txt'), 'a') as stamps:
            stamps.write('%s %.3f\n' % (value, time.time()))
    elif name == 'move':
        dx, dy = value.split(',')
        user.move(int(dx), int(dy))
    elif name in ('at', 'touchat'):
        x, y, rest = (value.split(',') + [''])[:3]
        point_at(machine, user, int(x), int(y), touch=name == 'touchat', resting=1 if rest else 0)
    elif name == 'glide':
        amounts = [int(v) for v in value.split(',')]
        user.glide(*amounts)
    elif name == 'tap':
        user.tap(int(value or 1))
    elif name == 'dtap':
        open_icon(machine, user, user.tap)
    elif name == 'plug':
        driver, _, properties = value.partition(',')
        arguments = dict(p.split('=', 1) for p in properties.split(',') if p)
        reply = machine.command('device_add', driver=driver, **arguments)
        if 'error' in reply:
            sys.exit('could not plug in %s: %s' % (value, reply['error'].get('desc')))
    elif name == 'powerbutton':
        machine.command('system_powerdown')
    elif name == 'off':
        try:
            machine.proc.wait(timeout=float(value or 20))
        except subprocess.TimeoutExpired:
            sys.exit('the machine is still on %s seconds after it should have switched itself off'
                     % (value or 20))
        return
    elif name == 'click':
        user.click()
    elif name == 'dclick':
        user.click()
        time.sleep(0.15)
        user.click()
    elif name == 'open':
        open_icon(machine, user)
    elif name == 'press':
        # A click now and then does not arrive. A button that was pressed
        # changes the picture, so that is how to tell.
        for attempt in range(3):
            before = below_title(machine.picture())
            user.click()
            if changes(machine, before, 4):
                break
            print('click had no effect, trying again', flush=True)
        else:
            sys.exit('pressing the button changed nothing, three times')
    elif name == 'rclick':
        user.button('right', value == 'on')
    elif name == 'type':
        user.type(value)
    elif name == 'line':
        enter_line(machine, user, value)
    elif name == 'key':
        user.key(value)
    elif name == 'return':
        before = below_title(machine.picture())
        for _ in range(3):
            user.key('ret')
            if changes(machine, before, 3):
                break
        else:
            sys.exit('RETURN had no effect')
    elif name == 'chord':
        keys = value.split('+')
        for key in keys:
            user.key_state(key, True)
        time.sleep(0.3)
        for key in reversed(keys):
            user.key_state(key, False)
    elif name in ('monitor', 'hmp'):
        reply = machine.command('human-monitor-command', **{'command-line': value})
        with open(os.path.join(machine.out, 'monitor.log'), 'a') as log:
            log.write('> %s\n%s\n' % (value, reply.get('return', reply)))
    elif name == 'burst':
        user.type(value, burst=True)
    elif name == 'hold':
        user.key_state(value, True)
    elif name == 'release':
        user.key_state(value, False)
    elif name == 'shell':
        user.move(40, 440)
        time.sleep(0.5)
        open_icon(machine, user)
    else:
        sys.exit('unknown step: %s' % step)
    if machine.proc.poll() is not None:
        sys.exit('QEMU exited early with status %s' % machine.proc.returncode)


def main():
    p = boot.parser(__doc__.split('\n\n')[0])
    p.add_argument('--stdin', action='store_true',
                   help='after the steps on the command line, read more from standard input, '
                        'one per line, until it ends; lets a session be driven step by step')
    p.add_argument('--uae', metavar='WxH',
                   help='the machine runs Amiberry (runtime/amiberry), whose Amiga screen is WxH')
    p.add_argument('steps', nargs='*')
    a = p.parse_args()
    with boot.Headless(a) as machine:
        user = User(machine)
        for step in a.steps:
            perform(machine, user, step)
        if a.stdin:
            for line in sys.stdin:
                if line.strip():
                    perform(machine, user, line.rstrip('\n'))
                    print('done: ' + line.rstrip('\n'), flush=True)
    return 0


if __name__ == '__main__':
    sys.exit(main())
