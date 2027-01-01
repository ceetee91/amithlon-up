# Testing Amithlon on your PC

This page is for testers: how to make a stick with your own Amithlon CD,
what to expect when it starts, and what to send back. How it all works is
in [ARCHITECTURE](ARCHITECTURE.md); the long version of everything here,
machine by machine, is [REAL_HARDWARE](REAL_HARDWARE.md).

**State, 2026-10-22:** the first round of public testing. It has run on
ten PCs so far (the [README](../README.md) lists them). Every report,
also "it just worked", helps: each machine shows something the others
did not.

## What you need

- **Your Amithlon CD** ("AmigaOS XL", Haage & Partner, 2001), as an
  image file (`.iso`). Any program that reads a whole CD into a file
  makes one. The stick kit has nothing of Amithlon in it: the emulator,
  its ROM and the CD's small Workbench are taken from your image and
  checked file by file against [payload.sha256](../runtime/payload.sha256).
  Only the release this port was made for is accepted. Some images of
  the CD have one wrong bit in `isolinux/bigird.gz`, which spoils 52
  bytes of the Workbench disk; that damage is known and is set right on
  the way.
- **A Linux computer** to make the stick image on, with Python 3 and a
  few common programs: `bsdtar` (libarchive), `debugfs` (e2fsprogs),
  `sfdisk` (util-linux), `mkfs.vfat` (dosfstools), `mcopy` and `mmd`
  (mtools), `objcopy` and `objdump` (binutils). `mkstick.py` says which
  are missing. Nothing needs root but writing the stick. On Windows, the
  Linux of WSL should do; nobody has tried it yet.
- **A USB stick of 4 GB or more.** Everything on it is lost. A 2 GB stick
  takes the image with `--exchange-size 256` (below), which makes the
  exchange drive 256 MB instead of 1 GB.
- **The PC to test:** x86-64 with UEFI (practically every PC since about
  2012), **Secure Boot switched off** in its firmware setup. PCs that
  only have a BIOS do not start the stick.

Nothing is installed on the PC, and nothing is written to its own disks:
the Amiga does not see them unless you name one (REAL_HARDWARE, section 5).

## Make the stick

1. Unpack the kit, `amithlon-kit-DATE.tar.gz`, and go into its
   directory.
2. Make the image:

   ```sh
   python3 mkstick.py --cd "/path/to/AmigaOS XL.iso"
   ```

   This writes `amithlon-usb.img`, about 2 GB, in a minute or so. It
   never writes to a device. Some useful additions:

   | Option | What it does |
   | --- | --- |
   | `--wifi-ssid NAME --wifi-password TEXT --wifi-country XX` | Join this wireless network (WPA2/WPA3 or open). Can also be typed into `amithlon/wifi.txt` on the stick later |
   | `--timezone Europe/Madrid` | The Amiga's time zone (default: that of the computer making the stick) |
   | `--rtc local` | The PC's clock keeps local time (a PC that also runs Windows) |
   | `--work-size 2048` | A larger second Amiga disk, `DH1:`, in MiB (default 512) |
   | `--exchange-size 256` | A smaller exchange drive, `PC0:` on the Amiga, in MiB (default 1024): for a 2 GB stick |
   | `--no-cd` | Leave the CD image off the stick (if the PC has a drive with the CD in it) |

   `python3 mkusb.py --help` lists every option; `mkstick.py` passes them
   on.
3. Write it to the stick, **and only to the stick**. A wrong device name
   overwrites a disk of the computer you are sitting at.
   1. With the stick unplugged, run `lsblk -o NAME,SIZE,TRAN,RM,MODEL`.
   2. Plug it in and run it again. The stick is the new line: `TRAN` is
      `usb`, `RM` is `1`, and size and model are the stick's.
   3. Use its name under `/dev/disk/by-id/` that starts with `usb-` and
      does not end in `-partN` (`ls -l /dev/disk/by-id/usb-*`).
   4. Unmount whatever the desktop mounted from the stick, then:

      ```sh
      sudo dd if=amithlon-usb.img of=/dev/disk/by-id/usb-YOUR_STICK bs=4M conv=fsync status=progress
      sync
      ```

   On Windows or macOS, a program that writes raw disk images does the
   same (balenaEtcher; Rufus in "DD image" mode).

## Start it

1. Choose the stick in the PC's boot menu (F12, F11, F8 or Esc at
   power-on, depending on the maker), in its "UEFI" form if it is listed
   twice.
2. A menu appears for three seconds. The first entry is the normal
   start; the others are for when something does not work (below).
3. A few lines of text, one for each step of the start; the screen may
   go dark for a moment when Linux's own graphics driver takes it over.
   After five to fifteen seconds the Workbench of the Amithlon CD
   appears, with the CD as `CD0:`.

What to try: the keyboard (the Windows keys are the Amiga keys, the Menu
key is Help), the mouse or touchpad, `Prefs/ScreenMode` (the monitor's
own resolution is in the list: scroll up), the CD, the second disk
(`DH1:`, to be formatted first), files on `PC0:`, the stick's second
partition, which any other computer can read too.

**Keys:**

| Keys | What they do |
| --- | --- |
| Ctrl + both Windows keys, or F12 + R | Reset the Amiga |
| F12 + K | Start the emulator again |
| Print Screen | A picture of the screen, into `amithlon/pictures` on the stick |
| Volume, brightness and keyboard light keys of a laptop | What they say |
| Power button, a short press | Switch off: the Amiga's disks and the log are written to the stick, then the PC switches off |

**What the CD's Workbench does not have.** It is the small system the CD
started in 2001, made to install AmigaOS 3.9 from. Sound and the network
in AmigaOS need drivers that the full setup installs
([SETUP_AND_PATCHES](SETUP_AND_PATCHES.md), [OS39_INSTALL](OS39_INSTALL.md));
making that from the kit is not done yet. The Linux side brings the
sound card and the network up all the same, and the log says how that
went, which is what is most worth knowing about a new machine.

## When it does not work

- **The screen stays black, or freezes, a few seconds into the start:**
  start the menu entry "without the graphics card's own driver".
- **The picture is the wrong size or blurred:** the entry "the screen as
  the firmware left it".
- **The laptop's own keyboard gives no keys:** the two "keyboard"
  entries, in that order. A USB keyboard works meanwhile.
- **Anything else:** the entry "careful" (one processor, no graphics
  driver, no CD, 64 MiB). If that works, the log of the normal start is
  what tells why the other did not.
- **No menu at all**, the PC starts its own system: Secure Boot is still
  on, or the stick was not chosen in its UEFI form.

Options for every start go into `amithlon/options.txt` on the stick, one
per line; the file explains the common ones.

## What to send back

After every start, whether it worked or not, the stick has
**`amithlon/log.txt`**: everything Linux, the start-up programs and the
emulator said, from the first line to switching off. Read it on any
computer (it is on the stick's first partition, `AMITHLON`). Please send
it, with a line or two:

- the PC (maker and model), and what was plugged in;
- what you saw, what worked, what did not;
- pictures of the screen if something looked wrong (Print Screen, or a
  photo).

The log names the PC's parts, and the serial numbers of its disks and
the address of its network cards. Blank them out if you prefer; nothing
of it is needed.

**If there is no `log.txt`,** the start did not get that far. Start the
entry "with all kernel messages", photograph the screen when it stops
moving, and send the photo.

**Where to send it:** an issue in this project's repository,
<https://github.com/m6502/amithlon/issues>, one per
machine.

## Known not to work yet

- PCs without UEFI, and PCs with Secure Boot on.
- Touch screens and pens (a touch screen works as a touchpad at best).
- Newer Intel graphics chips (Alder Lake P on) need firmware (GuC) to
  draw. The stick has it since 0.1.3, but no such PC has tried it yet.
- NVIDIA graphics with Linux's `nouveau` driver, and sound through an
  NVIDIA card's HDMI, have not met a real NVIDIA card yet. Reports are
  very welcome.
- Laptops whose speakers have a separate amplifier chip (many since
  2021): no sound from the speakers; the headphone socket should work.
- Macs with Apple's T2 chip (2018-2020): no keyboard, trackpad,
  speakers or Wi-Fi of their own.
- An LTE modem in a laptop can show up as a second wired network card.
- Wireless networks with a user name or a certificate (eduroam,
  companies), or a login page (hotels); Broadcom and older Realtek
  wireless cards; wireless adapters on USB.

The full list: [REAL_HARDWARE](REAL_HARDWARE.md), section 9, and
[TODO](TODO.md).
