# Keyboard and mouse

How the Amithlon emulator drives the keyboard and the mouse, the two ways
in which this port connects them, why typed keys could get lost and what
was done about it. It is the detail behind the section "Keyboard and
mouse" of [ARCHITECTURE](ARCHITECTURE.md#35-keyboard-and-mouse).

**State, 2026-10-13:** both ways work in QEMU and are tested at every run
of `runtime/regress.py` (the tests `cd`, `typing`, `usb`, `laptop` and
`touchpad`). The project's owner uses the default way (`ps2`) at the
keyboard in QEMU. The second way (`bridge`) has now met real hardware
once, on a laptop: a real USB keyboard and a real wireless mouse worked
"perfectly", plugged in while the Amiga ran; the laptop's own PS/2
keyboard gave no keys, for a reason that is not known, and its touchpad
was a kind of device this port then had nothing for
([below](#the-first-real-machine)). What was added for those two the
same day has run in QEMU only.

Statements are marked as in ARCHITECTURE: *ran*, *read* (here: the
disassembly of the emulator and of `patch3_mouse.o`, and the kernel's
drivers), *assumed*, and *real* for what was seen on the laptop. The code
is in `runtime/kernel/amithlon_input_irq/`, `runtime/kernel/amithlon_ps2/`
(`main.c`, and `touch.c` for touchpads), `runtime/include/amithlon_key_pace.h`
and `runtime/userspace/supervisor/ps2.h`.

Terms. *PS/2* is the keyboard and mouse connection of PCs before USB; the
chip behind it is the *i8042 controller*, which a program reaches through
two I/O ports. A keyboard sends a *scan code* when a key goes down and
another when it comes up; "set 1" and "set 2" are two encodings of them.
*USB HID* is the class of USB keyboards and mice.

## How the emulator drives the hardware

The emulator knows one kind of
input hardware: the PC's PS/2 controller (i8042) with an AT keyboard and a
PS/2 mouse. It uses nothing of Linux for it except the two interrupts.

- *Ports.* It reads and writes I/O ports `0x60` (data) and `0x64` (status
  and command) with `in` and `out` instructions, which it may do because it
  calls `iopl(3)` at start. The same privilege serves everything else it
  does with ports: PCI I/O for Amiga drivers, the clock chip, the parallel
  port patch. There are 63 such instructions in the program and no `cli`
  or `sti`.
- *Initialisation* (`init_ps2`, called once from `direct_access_install`).
  Command `0xa8` (enable the mouse port). Then, to the mouse, each byte as
  `0xd4` on the command port, the byte on the data port, and a busy wait
  for the answer `0xfa`: resolution 3 (`e8 03`); sample rates 200, 200, 80
  and "identify" (`f2`), which a mouse with five buttons answers with 4;
  if the answer is not 4, rates 200, 100, 80 and identify again, which a
  wheel mouse answers with 3; anything else counts as a plain mouse. Then
  rate 100 and "start reporting" (`f4`). Last, command `0x60` with the
  byte `0x47`: keyboard and mouse interrupts on, scan codes translated to
  set 1. The keyboard itself is sent nothing. Every wait begins by reading
  the data port for as long as the status says a byte is there. On a
  machine without a controller the ports read `0xff` and that loop never
  ends: the emulator hangs before the Amiga starts (ran it: QEMU with
  `-machine pc,i8042=off`; the log ends at "Keyboard timeout in kb_wait").
- *Interrupts.* It opens `/dev/irq1` and `/dev/irq12` and asks for signals
  33 and 44. The handler of both (`x86_interrupt_fn`, installed with
  every signal blocked while it runs) first re-enables the interrupt and
  then calls `handle_ps2`, which reads the status port and, while a byte
  is waiting, the data port. Status bit `0x20` says the byte is from the
  mouse: three or four bytes make a packet, the first of which must have
  bit 3 set, and move the Amiga pointer. A keyboard byte goes to
  `inject_key`, which translates the set-1 scan code through the key
  table into Amiga key codes.
- *The patch.* `patch3_mouse.o` replaces `handle_ps2` with a copy that
  reads the ports in the same way and adds: the fourth packet byte (wheel
  as cursor keys; buttons four and five and the middle button as keys with
  scan codes `0x70`-`0x77`), a Caps Lock that toggles, and, if the setting
  `setleds` is on, the keyboard command `0xed` to set the LEDs.
- *From the Amiga.* The bytes at `0xdff1e0`-`0xdff1e5` give Amiga programs
  the same two ports and a queue of what arrived (`ps2test.c` on the CD);
  the queue is filled when the emulator's own keyboard or mouse handling
  is switched off. Not tried here.

## Two ways of connecting it

`boot.py --input` chooses; on the kernel command line the choice is
`amithlon.input=bridge` or nothing (or `amithlon.input=ps2`; if the option
is there more than once the last one counts, so that an entry of the
stick's menu can change it by adding to the line).

*`ps2`, the default, is the original arrangement.* The emulator talks to
the real controller. Linux is told to keep away from the two devices
(`i8042.nokbd=1 i8042.noaux=1`) and `amithlon_input_irq` passes on the two
interrupts.

*`bridge` is for machines whose keyboard and mouse are USB devices*, which
today is nearly all of them; many have no i8042 at all. Linux drives every
input device with its normal drivers (USB HID, its own PS/2 drivers if
there is a controller, which is a laptop's internal keyboard, and the
drivers of a laptop's touchpad), and the emulator is given a controller
that exists only in software:

```
 USB keyboard, USB mouse, PS/2 devices, touchpads
        |  Linux drivers
 Linux input layer
        |  input handler: every key, button and movement
 amithlon_ps2 (kernel module): i8042 + AT keyboard + PS/2 mouse
        |  signals 33 and 44                 ^  port reads and writes
        v  through /dev/irq1, /dev/irq12     |  (ioctl on /ps2-bridge)
 emulator: in/out on ports 0x60, 0x64  --->  supervisor
           each one faults (SIGSEGV)         does the access, steps over
                                             the instruction
```

- The module models what the list above uses: the controller's command
  byte and commands, the keyboard's commands (it answers them, and passes
  the LEDs on to the real keyboards), and a mouse that answers the rate
  sequences with 3 and 4 and sends four-byte packets with wheel and five
  buttons. Keys are sent as set-1 scan codes, which is what the
  controller's translation produces; the untranslated set 2 is not
  provided. Linux's own key repeat is dropped, because AmigaOS repeats
  keys itself. Mouse movement is added up and sent as one packet when the
  previous one has been read, so the pointer never lags behind a queue.
- The supervisor starts the emulator with every port allowed except those
  two (`ioperm`, which survives `execve`), and answers the emulator's
  `iopl(3)` with success without making the call, because it would open
  all ports again. An access to either port then stops the emulator with
  `SIGSEGV`. The supervisor sees the stop first, recognises the `in` or
  `out` instruction, performs it through the module and resumes the
  emulator behind the instruction, without the signal. `cli` and `sti`
  are stepped over the same way, as the kernel did under `iopl(3)`.
- One kernel rule had to be worked around. When a fault hits a task that
  has `SIGSEGV` blocked, the kernel removes the task's `SIGSEGV` handler
  for good, and the emulator's interrupt handlers run with every signal
  blocked. The supervisor therefore clears `SIGSEGV` from the mask of
  every handler the emulator installs (one bit in the argument of
  `sigaction`). A fault with `SIGSEGV` blocked was fatal before, so
  nothing that worked can behave differently. As a check, the supervisor
  looks at the emulator's signal state now and then and prints a warning
  if the `SIGSEGV` handler has gone. (Ran it: after 512 port accesses the
  handler was still installed and `SIGSEGV` was not blocked inside the
  interrupt handlers.)

### Why this design and not another

- *A hook inside the emulator*, for example a replacement for
  `handle_ps2` loaded like Amithlon's own patches, cannot start early
  enough: `init_ps2` runs, and hangs without a controller, before any
  patch can be loaded, and patches are only loaded once the setup CD has
  been installed ([SETUP_AND_PATCHES](SETUP_AND_PATCHES.md)). It would also have to replace `patch3_mouse`.
- *The Amiga-side registers at `0xdff1e0`* lead to the same two ports.
- *Catching the fault in the kernel* instead of in the supervisor would
  be faster: every access now costs a stop and a resume through `ptrace`,
  nine of them for one mouse packet. But the kernel offers a module no
  supported way to take over a general protection fault; it would need a
  second hook on a kernel-internal function, like the one the fast page
  fault uses. That can be done later without changing the rest.
- *When there is a real controller as well*, nothing special happens:
  Linux's own drivers have it, their devices are input devices like the
  USB ones, and the emulator never touches the real ports. (Ran it: with
  QEMU's PS/2 devices and USB devices both present, the module reported
  all four and input worked; and with the PS/2 devices alone, typed on
  and clicked with, in the `laptop` test, on both virtual machines. With
  both kinds present QEMU gives what `drive.py` types to the USB
  keyboard, so only the second run says anything about the PS/2 one.)

## Touchpads

*(Read: the kernel's drivers. Ran: the conversion, on QEMU's touch
surface. No real touchpad has been tried.)*

A PS/2 mouse says how far it was moved. A laptop's touchpad since about
2015 says where each finger is, and is not a PS/2 device at all:

```
 touchpad  --I2C-->  DesignWare I2C controller in the chipset
    |                (AMD: ACPI device AMDI0010; Intel: "LPSS", a PCI device)
    `-- interrupt --> a GPIO pin (pinctrl-amd; pinctrl of the Intel generation)
 i2c-hid-acpi   finds the touchpad in ACPI (PNP0C50) and speaks HID with it
 hid-multitouch asks it to report fingers; without it, it stays a mouse
 input layer    one "slot" per finger: an identity and a position
 amithlon_ps2   touch.c
```

All but the last are the kernel's own and were built in for this
(`kernel-build/amithlon.config` has what and why); `hid-multitouch` is a
module that `coreinit` loads unless `amithlon.touchpad=mouse` is on the
command line. A touchpad always starts as a plain HID mouse that reports
movements, with taps done by its own firmware, and only changes when a
driver asks: that is what the option keeps.

`touch.c` is called once for every report of such a device and reads the
slots as the input core holds them. Its rules:

| On the pad | To the emulator |
| --- | --- |
| One finger moving | Pointer movement: 10 counts for a millimetre, times `amithlon.touchpad_speed` percent. AmigaOS adds its own acceleration |
| Two fingers moving up or down | The wheel: one step for 5 mm. No sideways scrolling: the emulator's mouse has one wheel |
| Two fingers, one of them lying still (a thumb on the lower edge) | Pointer movement by the other. Which of the two cases it is, is decided when the fingers have gone a millimetre each on average (the slower one a third as far as the faster: scrolling), and holds until a finger comes or goes |
| A touch of at most 0.2 s that moved at most 1.5 mm | A click: left with one finger, right with two, middle with three. The button goes down when the fingers leave and up 40 ms later (longer if the emulator has not taken the "down" by then). `amithlon.touchpad_taps=off` switches this off |
| The pad's button, on a pad that is its own button | The left button; the right one if two fingers are on the pad when it goes down |
| Any fingers moving while that button is held | Pointer movement, so that one finger can hold the pad down and another drag: that is how the Amiga's menus, which want the right button held, are used |
| A touch that begins within 0.3 s of a key press (other than Shift, Ctrl, Alt, Amiga) | Nothing, to its end: a palm. Also a contact the touchpad itself calls a palm |
| Separate buttons below the pad | As a mouse's |

Not done: dragging by tapping twice, scrolling at the edge, three fingers
and more, anything a touchpad's "pressure" could say. A touch screen
reports fingers the same way and is treated as a touchpad; the emulator's
mouse cannot say where on the screen a finger is. A device without the
size of its units is taken to be 100 mm wide, with square units, so that
the pointer moves as far up as across for the same stroke (the MacBooks'
trackpad driver `bcm5974` gives no size; until 2026-10-14 each axis was
taken from its own range, which on that pad's 10:7 ranges would have made
the pointer faster up and down than across).

What ran: the `touchpad` test brings the pointer from the corner to a
given place with one stroke of a finger and finds it there on the picture
(at 300,200: within the two pixels the check allows; and again with a
second finger lying still), opens the Shell with
two taps on its icon, and fetches the last command back with two fingers
moved 6 mm upwards, which is one step of the wheel and, with the setup's
mouse patch, a "cursor up". The pad's button, the right click and the
palm rule have no test: QEMU's touch surface has no button, and nothing
was built to try them.

A PS/2 touchpad (older laptops) is kept a mouse by `psmouse.proto=imps` on
the stick's command line, so that Linux's driver does not switch a pad it
recognises to its own protocol.

The same rules serve a program that reads Linux's input devices itself, a
modern UAE through SDL, which takes a touchpad for a touch screen and moves
no pointer with it (seen 2026-10-23 on the Lenovo's Synaptics pad: 730
touches, no movement). Writing `1` to
`/sys/module/amithlon_ps2/parameters/pointer` creates a mouse of Linux,
"Amithlon touchpad pointer" (relative movement, wheel, three buttons);
from then on what `touch.c` makes of a touch surface goes there instead of
to the PS/2 mouse, a tap's button again up 40 ms after it went down. Other
mice and keyboards are left as they were. Amithlon itself never sets it,
and once on it stays on until the module is unloaded.

## The keys for the PC itself

Volume up, down and mute, brightness up and down, keyboard light on/off,
up and down are not passed to the emulator: its keyboard has no such
keys, and `keyboard_key()` never had a code for them. Since 2026-10-14
`amithlon_ps2` queues them (16 at most, presses and, for the stepping
ones, Linux's repeats of a held key) on a second device, `/ps2-keys`,
for `/hotkeys`, which acts on the sound card, the backlight and the
keyboard light ([REAL_HARDWARE, 15](REAL_HARDWARE.md#15-the-keys-for-volume-brightness-and-keyboard-light)).
While nobody reads the device, presses are dropped. They still count as
key events of their device in `/proc/amithlon_ps2`, but not as typing for
the palm rule; a line of their own counts what was passed on and lost.
A device that only reports positions and is no touch surface (the Mac's
motion sensor) is no longer taken at all.

## What the log says

`amithlon_ps2` counts, and the counts are what tell on a real machine
where keys are lost. The module writes one line to the kernel's log for
every device it takes, with the bus it is on, and one for the first key,
button, movement and touch of each (`amithlon_ps2: first key from AT
Translated Set 2 keyboard`). `/proc/amithlon_ps2` has the totals: what
the emulator did with the controller and took from it, and what each
device sent. `/session` copies that file into the log when it starts the
emulator, half a minute and five minutes later and at the end, with the
count of the PS/2 interrupts 1 and 12 from `/proc/interrupts` and with the
real controller's status register, which says whether a byte is lying
there that no interrupt has had fetched:

```
session: after 30 seconds: interrupt 1 (IO-APIC 1-edge i8042) has come 297 times
session: after 30 seconds: interrupt 12 (IO-APIC 12-edge i8042) has come 144 times
session: after 30 seconds: the PS/2 controller's status is 0x1c: no byte is waiting
session: after 30 seconds: the emulator has used the controller's ports 1201 times and taken 288 bytes from the keyboard and 121 from the mouse
session: after 30 seconds: keyboard: sending, interrupt requested by the emulator and raised 288 times, 0 keys not passed on
session: after 30 seconds: mouse: reporting, kind 4, interrupt requested by the emulator and raised 29 times
session: after 30 seconds: AT Translated Set 2 keyboard (PS/2): 288 key events, 0 button events, 0 movements, 0 touches
session: after 30 seconds: ImPS/2 Generic Wheel Mouse (PS/2): 0 key events, 4 button events, 46 movements, 0 touches
```

(From a run of the `laptop` test on the default machine; the status line
was added after that run and is given as it reads in later ones.) Read from the bottom: a
device that counts nothing sent nothing to Linux, and if the controller's
status says each time that a byte is waiting, the keyboard did send and
its interrupt did not come; a device that counts
while the emulator takes no bytes points at the module or the
supervisor; bytes taken and no key on the Amiga points at the emulator.
[REAL_HARDWARE, section 10](REAL_HARDWARE.md#a-laptops-own-keyboard-gives-no-keys)
goes through the cases.

## The first real machine

*(Real: a Lenovo laptop, 2026-10-13;
[REAL_HARDWARE, section 11](REAL_HARDWARE.md#11-the-first-real-start-a-lenovo-laptop-2026-10-13).)*

A USB keyboard and a wireless mouse's receiver, plugged in behind a hub
three and a half minutes after the start, worked at once and "perfectly":
the first real devices on the bridge, and the first hot-plugging.

The laptop's own keyboard gave the Amiga nothing, although Linux had
found it (`input: AT Translated Set 2 keyboard`) and the bridge had taken
it (`amithlon_ps2: using AT Translated Set 2 keyboard`). What was looked
at afterwards:

- *Is the path itself broken?* No machine had run it: wherever Linux's
  drivers were in charge there had been no PS/2 controller for typing.
  With QEMU's PS/2 keyboard and mouse it works on both virtual machines
  (ran; now the `laptop` test).
- *Does anything of ours touch the real controller?* The emulator cannot
  reach ports `0x60` and `0x64` in this mode (ran: every access faults,
  in QEMU). `amithlon_ps2` requests no hardware interrupt, and
  `amithlon_pci` only ever passes on lines 3 to 11 and 13 to 30, and only
  ones with a PCI card of the Amiga's on them (read). The module makes no
  difference between a PS/2 and a USB keyboard: both are input devices,
  and the only thing it sends back to one is the state of its lights,
  through the input layer, as Linux's own console does.
- *Is the keyboard's interrupt line described wrongly by the firmware?*
  That is a known fault of AMD laptops, and the kernel has a list of
  boards for it (`drivers/acpi/resource.c`); this board is not on it.
  On a Zen processor the kernel takes the firmware's description of
  interrupt 1 as it is, and the log has no line saying it did otherwise
  (it has such lines for interrupts 6 and 10). The keyboard driver also
  logged no failure when it switched the keyboard off and on again at
  the start, and each of those commands is answered through that
  interrupt (read: `atkbd_probe`, `atkbd_activate`), which speaks for the
  interrupt having worked 0.2 s after the kernel started. Not proof: the
  log of that start has no interrupt counts.
- *What did that kernel lack that a distribution's has?* The driver of
  the embedded controller, the chip that is a laptop's keyboard
  controller among other things. It was left out without anybody
  deciding so: it became an option of its own in Linux 6.14, and this
  kernel's configuration starts from nothing. It is in now. Whether a
  laptop's keyboard needs it is not something that could be found out
  here; on this laptop the firmware's keyboard worked without any ACPI
  (in the boot menu).

So the cause is open, and the next start's log will have the counts
above. The stick also has two menu entries for the case: Linux's drivers
with the controller reset and the keyboard never sent a command; and no
Linux drivers at all, the emulator at the real controller as in 2001
(`amithlon.input=ps2 i8042.nokbd=1 i8042.noaux=1`; ran on the `hw`
machine, started from the stick, in the `laptop` test). The second needs
the keyboard's interrupt as much as the first.

**Ctrl-Alt-Del.** With Linux driving the keyboard, Linux's console sees
every key as well, and its reaction to Ctrl-Alt-Del is to restart the
machine at once, with nothing written out (ran, with the image of
2026-10-12: `reboot: Restarting system`). `/init` now switches that off
(`reboot(LINUX_REBOOT_CMD_CAD_OFF)`): the kernel then sends process 1 a
signal that nothing acts on. The `laptop` test presses the three keys.

## Lost keystrokes

Typed keys were sometimes lost. The cause is in the
emulator and was there on the original too; a virtual machine on a busy
host makes it show.

- *The cause (read it).* `inject_key` puts the Amiga key code into the
  emulator's key queue and then, without looking, takes the head of the
  queue and writes it into the register from which AmigaOS fetches keys
  (the CIA's serial register), raising the Amiga keyboard interrupt. The
  queue only ever holds something when one scan code makes several Amiga
  codes. So a scan code that arrives before AmigaOS has fetched the
  previous one replaces it: there is room for one key.
- *Evidence (ran it).* QEMU can log every byte the emulator reads from
  the keyboard port, with the time. Typing 1620 characters through
  `drive.py` at 40 ms between key events lost nothing in five runs; nor
  did 20, 5 and 2 ms. One run at 10 ms lost one character, an "o", and
  its log has exactly one place where two keyboard bytes were read
  0.06 ms apart: the press and the release of that "o". Sending press and
  release of every tenth character in one QMP command, so that both scan
  codes are in the controller at once, lost exactly those characters, 36
  of 36. The interrupt path is not at fault: every byte QEMU queued was
  read, typically 0.1 ms and at most about 2 ms after the key event. What
  it takes is two scan codes with no Amiga execution between them, and
  that happens when the machine stalls for longer than the gap between
  two key events: the host is busy (the losses first seen were in test
  runs beside kernel builds), or the emulator's thread does not get the
  processor.
- *Why the original could live with it.* A PS/2 keyboard needs about a
  millisecond to send a byte, and on a machine that runs nothing else the
  Amiga side fetches a key in far less.
- *The fix*, in three places, none of them in the emulator:
  1. `boot.py` switches on QEMU's `kbd-throttle`, which makes the virtual
     keyboard keep a millisecond between bytes as a real one does. Without
     it both bytes of a stalled key are read in one pass of `handle_ps2`.
  2. `amithlon_input_irq` holds a keyboard interrupt back until the
     emulator's thread has had the chance to deal with the previous one:
     it has *run* for 2 ms since it took that one, or 30 ms have passed,
     or (since the emulator sleeps when the Amiga is idle, 2026-10-13) it
     is found asleep in `sigsuspend()`. Of the emulator's own code only
     the Amiga's `STOP` instruction sleeps there (read), and the Amiga
     only stops when it has dealt with every interrupt, the key's among
     them. Without this third case an idle Amiga would get a keyboard
     byte every 30 ms: it runs for a few percent of the time, and 2 ms of
     running would take most of a tenth of a second.
     Running time, not elapsed time, is what tells whether the Amiga could
     fetch the key; the kernel option `PARAVIRT_TIME_ACCOUNTING` keeps time
     that the host gave to other programs out of that figure. The limit of
     30 ms is there because a keyboard's own buffer is small: holding
     bytes back for longer on a starved machine lost many more keys than
     it saved (a first version with 100 ms did). The rule is in
     `runtime/include/amithlon_key_pace.h`.
  3. `amithlon_ps2` paces the keyboard bytes of the bridge by the same
     rule.
- *What is left.* The rule is about opportunity, not about the key having
  been fetched, which nothing outside the emulator can see. Something that
  keeps the Amiga standing for 2 ms of the emulator's running time, or the
  emulator from running for 30 ms, can still cost a key. With the `ps2`
  connection a mouse interrupt also makes the emulator read a waiting
  keyboard byte, unpaced, and so does a stall of more than a millisecond
  inside one pass of `handle_ps2`. And a machine that is starved of
  processor time loses keys before they reach the emulator: QEMU's
  keyboard buffers 16 bytes.

### Measurements

*(Ran, all of it, with `drive.py`, which types through QEMU.)*

- *The test.* The `typing` test of `regress.py` types ten Shell commands
  that each append a line to a file, eight of them with every key's press
  and release at the same instant, which is what a stalled machine sees.
  Before the fix every character typed that way was lost (36 of 36 in
  the measurement); with it, 648 of 648 arrived in a measurement run, and
  the test has passed in every run made since. Ordinary typing at 40 ms a
  key event on an idle host lost nothing before or after (810 to 1620
  characters a run).
- *A machine without a PS/2 controller*, only a USB keyboard and a USB
  mouse (`boot.py --input bridge` with QEMU's `-machine pc,i8042=off`; the
  `usb` test): the Shell is opened with the mouse and all 600 characters
  arrive. Without the bridge the emulator hangs on that machine before the
  Amiga starts. With the setup installed, so that `patch3_mouse` handles
  the controller, the same machine works too: `abc`, Caps Lock, `def`,
  Caps Lock, `ghi` arrived as `abcDEFghi`.
- *A starved machine* still loses keys. With QEMU pinned to one host
  processor that it shares with one busy program, 810 characters typed at
  40 ms a key event lost 7 before the fix and 2 after; sharing with two
  busy programs, 13 before and 21 after. These are single runs and the
  differences are within what one run can show. On the USB path the one
  such run lost none of 810.
- *The scripted installation of AmigaOS 3.9*, which types and clicks for
  several minutes, failed in three of seven runs before the fix and in
  none of eleven after it ([OS39_INSTALL](OS39_INSTALL.md)).

## Not tried

The wheel of a real mouse, and buttons four and five, on either path
(the wheel has run from a touch surface, in the `touchpad` test).
Keyboard LEDs. Any real touchpad, and the kernel drivers one needs. A
touchpad's own button, a right click from a touchpad, the palm rule. How
much processor time the port accesses through the supervisor cost. The
Amiga-side registers at `0xdff1e0`. Tablets, which report one position
and not movements or fingers, are not supported: in QEMU use `usb-mouse`,
not `usb-tablet`.
