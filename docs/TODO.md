# What is missing

Things this port does not do, or that nobody has checked, kept in one
place so that they are not lost. It is a list, not a plan: the order
inside each group is a suggestion. What the port does is in
[ARCHITECTURE](ARCHITECTURE.md), section 4; what the original had that
this port lacks is in
[IMPROVEMENTS_OVER_ORIGINAL](IMPROVEMENTS_OVER_ORIGINAL.md).

**State, 2026-10-13:** written after the second start on the owner's
laptop ([REAL_HARDWARE](REAL_HARDWARE.md), section 12), and brought up to
date the same day for the clock and for the idle emulator. Wi-Fi is being
worked on and is not listed. A laptop's keys, the MacBook trackpad and
`tg3` added 2026-10-14, and the AMD graphics driver the same day.

## Decided for later by the owner

- **The touch screen, and tablets.** The laptop's touch screen (a Wacom
  digitizer, with a pen) does nothing: the input bridge is a PS/2 mouse and
  cannot say "the finger is here". The way to do it is AmigaOS's own
  tablet events: a small Amiga-side program that posts absolute positions
  (and pen pressure) into the input system, fed from the Linux side, with
  the position mapped through the display scaling. The same would let the
  mouse enter and leave a QEMU window without being grabbed. Not a
  priority (owner, 2026-10-13). The owner asked (2026-10-15) whether the
  same would make Amiga programs written for the graphics tablets of the
  time believe one is connected: for programs that take the tablet
  through AmigaOS (Intuition's tablet events, OS 3.0 on: position in the
  tablet's range, pressure, buttons, which a window receives with
  `WA_TabletMessages`), yes, the touch screen and its pen would be such a
  tablet. Programs that talk to one make of tablet themselves on the
  serial port (a Summagraphics or Wacom protocol) would need that serial
  port and that protocol imitated: a larger, separate job.
- **The open-source replacement of the emulator**, on a current UAE core.
  Parked since the handover; what took its place is the Amiberry stick
  (below).
- **A genlock with a webcam.** The original chipset's genlock is not
  there: Amithlon emulates the 68k only, and its screens are Picasso96
  graphics-card screens. The same effect can be had in the presenter:
  a USB camera (Linux's `uvcvideo`) is read on the Linux side, and its
  picture shows wherever the Amiga draws the see-through colour, colour 0
  in a screen of 256 colours or one chosen value (a chroma key) in 16 and
  32 bits, switched on by a boot option or a key. Every Amiga program
  would get it unaware. What it would not have: the chipset's own
  controls (`VideoControl`'s genlock tags are not heard on these screens,
  so the key colour is chosen by us), a video signal out to record (the
  mix is on the screen only), and frame lock (the camera's newest frame is
  mixed in at its own pace). It costs the camera driver, decoding its
  frames (MJPEG or YUYV), scaling and mixing about 30 times a second. A
  larger alternative is a Linux-side helper handing frames to Amiga
  programs, as a video digitiser of the time did; there was no standard
  Amiga interface for those. A possible thing to do later (owner,
  2026-10-15).
- **3D for Amiga programs: MiniGL and Warp3D.** An idea (owner,
  2026-10-15). MiniGL, the Amiga's cut-down OpenGL of the Hyperion game
  ports, sits on Warp3D, the Amiga's 3D driver layer. A driver of
  Amithlon's own would have an Amiga half that programs open as usual and
  an x86 half inside the emulator, as `amithlon.audio` has: the x86 half
  reads the triangles and textures where they lie in the Amiga's memory
  (the emulator's own) and writes the finished picture into the Amiga's
  screen memory, so the presenter shows it like any other drawing. Old
  MiniGL and Warp3D map naturally onto OpenGL's old fixed-function style.
  In stages: first the x86 half renders in software, natively and on
  several processors, which works on every machine and needs nothing
  new from Linux; later, behind the same Amiga half, the GPU through
  Mesa (radeonsi for AMD, iris or crocus for Intel), which is the large
  part: Mesa with its C library and, for AMD, LLVM would be by far the
  biggest thing on the stick, plus reading each frame back. Before
  deciding: which programs are wanted, whether they use MiniGL, Warp3D
  or another interface (CyberGL), whether they run under the emulator
  today, and what 3D, if any, the original Amithlon shipped.

## Using it every day

- **The clock on a real PC: done in QEMU, not yet seen on the laptop.**
  The Amiga is given local time, from the time zone of the computer that
  made the stick (`amithlon.timezone=`, with summer time), and a clock
  chip on local time has its option (`amithlon.rtc=local`). What is left:
  to see it right on the real machine; and a time set from the Amiga side
  lasts only until the PC is switched off (writing the PC's clock chip
  was left out on purpose: another system may own it).
- **Files in and out, and real disks, on a real machine.** Both exist
  since 2026-10-14 and have only run in QEMU
  ([REAL_HARDWARE](REAL_HARDWARE.md), sections 13 and 14): the stick's
  exchange partition as `PC0:`, `PCGet`/`PCPut`, and `amithlon.disk=` for
  a disk or partition of the PC. To try: the stick's second partition
  after another system has written to it; an Amiga hard disk on a USB
  adapter, first with `:ro`; a partition of the laptop's own disk.
- **A stick plugged in while the Amiga runs** is not seen: disks are
  looked for at the start.
- **Partitioning with HDToolBox** works with its default setup (test
  `hdtoolbox`, 2026-12-29); storing a file system with it has not been tried.
- **Installing to the machine's own disk** exists since 2026-12-29
  ([HARDDISK_INSTALL](HARDDISK_INSTALL.md)) and has only run in QEMU. To
  try: any real PC with a BIOS, and one with UEFI. Not built: installing
  beside Windows or Linux, updating an installed disk without erasing it,
  Secure Boot, disks with 4096-byte blocks.
- **A switch-off in the Workbench.** `PowerOff` and `RestartPC` are Shell
  commands; there is no icon or menu entry.
- **Colour video in a window.** The ACTION player shows videos in grey in
  a Workbench window on our screens; on a screen of its own it has
  colour. The pixel formats in Amiga byte order that might cure it could
  not be offered ([ARCHITECTURE 2.7](ARCHITECTURE.md#27-screen-modes)).
- **What the laptop draws.** The emulator now sleeps when the Amiga is
  idle (it had been told not to), and the log of a start says how busy
  each processor was, how much power the processor package took and how
  fast the battery emptied. Nobody has read those lines from a real
  machine yet. Two things to try there once the first figures are known:
  deep sleep for the processors the emulator does not use
  (`mkusb.py --deep-idle`) and the `powersave` governor
  ([REAL_HARDWARE](REAL_HARDWARE.md#how-much-power-it-draws-the-session-lines-on-processors-and-power)).
  After the emulator, what wakes an idle machine most often is our own
  housekeeping: the picture is compared 30 times a second and the
  CD-ROM bridge looks for work 50 times a second (1000 until
  2026-10-13); neither waits for an event.
- **The screen's brightness on a real machine.** The volume keys work on
  all three of the owner's machines (2026-10-14,
  [REAL_HARDWARE](REAL_HARDWARE.md), section 15); brightness works on
  none. The Lenovo's firmware takes the values by both its ways
  (`acpi_backlight=video` and `=vendor`) and the screen does not change;
  the MacBook Air has no backlight device at all. Both panels are lit
  under the graphics chip's control (AMD, Intel), so it needs either
  Linux's graphics driver or a small driver that sets that one register
  of the chip. **For AMD the driver is there since 2026-10-14** (`amdgpu`,
  [REAL_HARDWARE](REAL_HARDWARE.md), section 16), with its backlight
  `amdgpu_bl0`/`amdgpu_bl1`, which `/hotkeys` takes first, and the stick
  no longer has `acpi_backlight=video`. **On the Lenovo it works**
  (2026-10-15): one step a press, the panel following. **For Intel the
  driver is there since 2026-10-15** (`i915`,
  [REAL_HARDWARE](REAL_HARDWARE.md), section 17), not yet run on
  a real chip: on the MacBook Air it should give `intel_backlight`. On a
  machine with Intel graphics ACPI's backlight only appears with `i915`
  (which is why `acpi_backlight=video` gave the Macs nothing). The
  keyboard lights did nothing
  either: the Lenovo may have none, and the Mac's took values without a
  visible light.
- **Laptop matters nobody has looked at:** closing the lid, the battery's
  state shown *to the Amiga*. The volume in the Amiga's own preferences
  is not passed on with `amithlon.volume=` set (only the keys change it).
- **Ethernet on the Macs** works since 2026-10-15 (the MacBook Air's
  USB adapter, ASIX AX88179, and the iMac's own `tg3`). On 2026-10-14
  neither had a link; why is not known, and it did not happen again. If
  it does, the PHY line in the log says what the card heard.
- **PlayCD's icon.** PlayCD looks for drives of `scsi.device` and does
  not find Amithlon's by itself. Its icon has the tool type
  `DOSDEV=CD0`, switched off in parentheses. Since 2026-10-16 the setup
  CD carries the same icon with it switched on, and `install` puts it in
  `SYS:Utilities` when the icon there still has it switched off (the old
  one is kept as `PlayCD.info.orig`). Test `os39`: PlayCD started as from
  its icon (`WBRun`) asks the drive what it plays. Done. On a disk set up
  before, run `install` again, or remove the parentheses by hand (Icons >
  Information > Tool Types).
- **The MacBook Air's trackpad** works (`bcm5974`, 2026-10-14); its
  driver gives no size, so its speed comes from a guess of 100 mm width.
  Whether that speed feels right is not known.
- **Keyboard layouts** other than the one tried.

## Hardware

- **Graphics**: no acceleration, one monitor. An AMD chip has Linux's
  own driver since 2026-10-14 (`amdgpu`, with the panel's own mode and
  backlight; [REAL_HARDWARE](REAL_HARDWARE.md), section 16), which works
  on the Lenovo (2026-10-15: the panel's 1920x1200, the brightness keys,
  the picture keeping up); no other AMD machine tried. An Intel chip has
  `i915` since 2026-10-15 (section 17; not yet run on a real chip: the
  MacBook Air, the iMac, the OptiPlex and the M4600 are to show it).
  Either is loaded only for the chip the firmware's picture is on.
  Everything else keeps the resolution the firmware chose: Nvidia
  (`nouveau`) is not in the kernel, nor AMD chips before 2014 (SI, CIK),
  nor Intel's newest (Lunar Lake on, which need `xe`). More monitors,
  HDMI sound (the kernel is told not to tie Intel's HD Audio to `i915`:
  `snd_hda_core.gpu_bind=0`, section 17), and acceleration for the Amiga
  are larger matters.
- **Sound** over HDMI or DisplayPort; recording; laptops with separate
  amplifier chips.
- **More than one network card.**
- **CD-ROM**: writing has never run on a real drive. An audio disc in
  the Dell M4600's DVD writer (2026-10-15) gave its icon on the Workbench
  and a PLAY AUDIO command reached the drive; whether sound came out is
  not known (a laptop's drive usually has its analog output wired to
  nothing; on the M4600 the sound chip lists no CD input). At the next
  start PlayCD found the drive, played, paused and ejected, silently; a
  data disc (the AmigaOS 3.9 CD) worked. Left: a player that reads the
  tracks as data and plays them through AHI, for sound on machines like
  these.
- **A CD-ROM drive that goes away** and comes back (a USB drive that
  resets itself for want of power, or one pulled out and plugged in) is
  taken up again since 2026-10-15: the same drive, known by its USB
  serial number, or a newly plugged one after 5 s, never a second drive
  that was there all along. Run in QEMU (test `cdplug`); on the iMac
  that showed the fault it has not run yet, nor for a drive that is not
  on USB. The answer to a command that was cut off in the middle (host
  status 7) has not run, only been read.
- **Several CD-ROM drives at once** (since 2026-10-15): each drive is a
  unit of its own (`CD0:`, `CD1:` ...), and one unit more waits for a
  drive plugged in later, which also covers a drive plugged in when there
  was none at the start. Run in QEMU (test `cdmulti`); not yet on a real
  machine (the Dell M4600 with its built-in writer and a USB drive is the
  case to try). A third drive needs `CD2:` mounted by hand. A drive
  plugged in when every unit has one is left alone until the PC is
  started again: the units are made when the PC starts, and an Amiga
  reset does not add one (`amithlon.cd_units=` gives more from the start).
- **Serial and parallel ports**; **USB devices inside AmigaOS**.
- **Machines that start the BIOS way**; Secure Boot (nothing is signed).
- **Other machines.** Tried: the Lenovo laptop (AMD), a MacBook Air 2015
  and an iMac 2013 (Intel), a Dell Precision M4600 (Intel and
  Nvidia), and a Dell OptiPlex 3060 desktop (Intel, all fine at the
  first start), logs in `evidence/real-hardware/`. The Dell started only from
  the one-file start, `EFI/Linux/amithlon.efi` (its systemd-boot found no
  menu entries). No processor above 4.29 GHz.
- **The Dell's menu, to see.** Since 2026-10-15 every menu entry is a
  profile of the one file, `EFI/Linux/AMITHLON.EFI`, and the `.conf`
  entries are gone (REAL_HARDWARE, section 2). On the Dell all seven
  entries should now appear. If the menu does not appear at all there
  (its firmware may not find `loader/loader.conf` either), the space bar
  during the start brings it up. To check: the menu, the careful entry,
  and an option in `amithlon/options.txt`.
- **Lines on the Dell's screen.** Thin horizontal lines of stray pixels
  while videos play, left on the background
  ([REAL_HARDWARE](REAL_HARDWARE.md), section 15); whether the Amiga draws
  them or the copy to the screen does is not known. The key for it
  exists since 2026-10-14: Print Screen saves the Amiga's own picture and
  the screen's to `amithlon/pictures` on the stick (REAL_HARDWARE, section
  15, "A picture of the screen"). At the second start (2026-10-15) the
  lines did not come; the key waits for the next time they do.
- **Print Screen on a Mac's own keyboard.** A MacBook's keyboard has
  neither Print Screen nor F13. The simplest other way would be an Amiga
  Shell command beside `PowerOff`; but those work through the `reboot`
  command of the Amithlon update, whose call the supervisor catches, and
  no command of the update makes a call that could stand for "picture".
  It would take a new 68k program with an x86 half, like `PCGet`, whose
  x86 half sends the presenter the signal `/hotkeys` sends (or makes a
  call the supervisor recognises), installed by the setup CD. Not built.
  Another key or combination on the Mac's keyboard would be cheaper, but
  every key a MacBook has is one the Amiga uses.
- **The Dell's volume buttons**: the owner found none on the M4600
  (2026-10-15), and `dell-wmi` reported no event; it stays in the kernel
  for Dell laptops that report their keys that way.
- **Wi-Fi on the Dell M4600**: the card's firmware loads. In the third
  start, without the cable, `wpa_supplicant` died at once of an AVX2
  instruction this 2011 processor lacks: it had been linked with the
  build host's glibc, which is built for newer processors. It is now
  built on musl for any x86-64 processor, and the Wi-Fi tests run on a
  processor without AVX ([REAL_HARDWARE, section 15](REAL_HARDWARE.md#15-the-keys-for-volume-brightness-and-keyboard-light)).
  Tried on the machine with the new stick the same day: the network was
  joined. Done.

## Confidence

- **Long use.** Test `soak` (2026-10-17; only when named,
  `python3 regress.py soak --soak-minutes N`, 60 by default) runs a loop
  in the Amiga until the power button: `Speed Work:`, `Avail`, 4 MB
  copied from the CD to RAM: and to Work:, two pings, each round logged to
  `Work:soak.txt`. It checks that the last rounds are not much slower
  than the first, that the Amiga's free memory and Linux's (the new
  `session: ... memory:` line, every minute) do not fall, the pings, and
  a clean power-off with no kernel errors in the log. First hour on the pc
  machine: 320 rounds, integer 1313 then 1376 M loops/s, fill 3118 then
  3208, disk write 988 then 752 MB/s (medians of the first and last ten),
  the Amiga's free memory 63147 kB and Linux's 321 MB from start to end,
  no failed ping. Not yet: hours on a real machine, large applications.
- **Speed.** `C:Speed` measures the CPU, the FPU, memory, drawing on the
  screen (fill, scroll, text) and the disk the same way everywhere since
  2026-10-16, and test `speed` keeps a history ([SPEED](SPEED.md)). Not
  yet: numbers from the real machines, and a comparison with the original or with UAE; the cost of
  the picture on a real framebuffer is unknown (`amithlon.display_cost`
  writes it to the log).
- **The `os39` test on the `hw` machine** is skipped. On the pc machine
  it now also checks that `install` mounts `CD1:` on AmigaOS 3.9
  (2026-10-16).
- **The kernel**: three hooks depend on internals of Linux 7.2 (the fast
  page fault, the counter trap, the power button's small driver). A newer
  kernel needs each checked.
- **Amithlon's own drivers for PCI cards**: one has run, in QEMU.
- **What Haage & Partner changed in the Kickstart.** `shape.rom` is
  Kickstart 3.1, 40.63, the ROM of the A500, A600 and A2000: its 43
  modules have the names, versions and dates of that ROM, and its own
  checksum is valid. But its CRC32 is `b506177b`, and that ROM's is
  `fc24ae0d` (2026-10-23), so something inside the modules was changed
  and the checksum set right after. Which bytes, and what they do (the
  chipset left out, Amithlon's hardware, a fix), takes a byte-by-byte
  comparison with an unchanged 40.63 that the owner has, and then the
  disassembly of each difference. It also says whether the ROM can run
  on a UAE with the full chipset.

## The Amiberry stick

Amithlon's stick with Amiberry in place of its emulator
([runtime/amiberry](../runtime/amiberry/README.md)). In QEMU since
2026-10-24: the Workbench of AmigaOS 3.9 on uaegfx, DH0: and DH1:, the
exchange partition as PC0: (long names both ways), the stick's cd.iso as
CD0:, the network through UAE's bsdsocket.library (a name looked up and a
TCP connection to the Internet made from the Amiga), AHI through Paula,
local time, the touchpad. Not yet:

- **A real machine** with all of this. The trial of 2026-10-23 had none of
  it but the touchpad.
- **The screen mode.** The Workbench's preferences name uaegfx's mode
  0x50071100, but uaegfx numbers its modes after the monitor's
  resolutions (in QEMU that ID was 1280x1024); on another monitor it is
  another size, or none. The launcher should choose the mode at the start.
- **Real CD-ROM drives.** Only amithlon/cd.iso; Amiberry's own drive code
  on Linux is Windows' still.
- **The Amiga's own TCP/IP stack.** Programs get Linux's through
  bsdsocket.library; Genesis is not started. What needs AmiTCP itself does
  not work (its `resolve`; `ping`, with raw sockets, untried).
- **Sound of 16 bits.** AHI plays through Paula (14 bits). The CD's
  toccata.audio needs MacroSystem's toccata.library.
- **Speed.** JIT and frame pacing are as Amiberry sets them; in QEMU it
  reports frames over their time.
- **Switching off** with the power button, and the exchange partition
  then marked clean, not tried.
- **Size and QEMU.** The Amiberry root is 125 MB compressed, so the stick's
  EFI program is about 150 MB, and QEMU's UEFI firmware often fails to load
  it with 4 GiB of memory; tests run with `--memory 2048` and a stick made
  by mkusb.py (`--stick`).
- **Upstream.** `amiberry-bsdsocket-hostent.patch` fixes a bug of
  Amiberry's (no host name was ever found on Linux), and
  `sdl3-kmsdrm-without-udev.patch` one of SDL's: both are for their
  projects to have. BUGS_TO_REPORT has these
  and the other bugs found in other projects.

## The project itself

- **Nothing is pushed.** All history is in one local repository, on the
  branch `handover-snapshot`.
- **Making a stick needs this build.** There is no way for someone else to
  make one without the Linux build environment and the original media;
  the proprietary files cannot be given away, so a release would have to
  be a builder that takes the user's own CD.
- **A guide for a user**, as opposed to the documents for whoever works on
  it.
