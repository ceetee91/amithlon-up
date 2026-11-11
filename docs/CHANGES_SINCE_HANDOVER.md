# What was done after the handover

The investigation of how Amithlon works, and the first boot of the
unmodified emulator on a modern kernel, were done by OpenAI Codex
(CODEX_DOCUMENTS). On 2026-10-11 the work was taken
over by Claude, working as a number of agents on separate branches that
were merged one after another. This document summarises what was done from
that point on, so that the history is not only in commit messages. It is
taken from `git log`, from the commit "Snapshot Codex's modern-kernel and
open-runtime work at handover" (`4da5cf5`) to the merge of the network
configuration (`0d71025`), and on from there by the rows that are marked
"this pass". All of it carries the date 2026-10-11, except the last rows
of the table, which are of 2026-10-12 and 2026-10-13; the times are
those of the commits, in local time (UTC+2).

What the result amounts to when set against the product of 2001 is in
[IMPROVEMENTS_OVER_ORIGINAL](IMPROVEMENTS_OVER_ORIGINAL.md).

What the system can do now, and how that is known, is in section 4 of
[ARCHITECTURE](ARCHITECTURE.md#4-what-works-and-what-does-not). This
document is about how it got there.

## Where things stood at the handover

Codex had the original emulator booting to an interactive Workbench on
Linux 7.2.7 under QEMU's software CPU, with keyboard, mouse and CD-ROM.
That image had never been run under KVM. The image that booted had been put together
from binaries produced by twelve separate experiment builds, several of
which patched their sources at build time; the guest ran whatever kernel
the host was running; there was no persistent disk, no choice of screen
mode (640x480 in 256 colours only), no sound, no network and no PCI access.
Nothing was under version control.

## The work, in order

| Time | Commits | What |
| --- | --- | --- |
| 05:48 | `4da5cf5` | **Snapshot.** Codex's documents, modules, programs and scripts are put under version control as they were. |
| 06:08–06:13 | `ea5a3bc`, `266015b`, `d5d1a3b` | **`runtime/`: one build.** The sources that actually run are collected into one directory with a Makefile, an initramfs builder and a launcher. `docs/ARCHITECTURE.md` is written as the entry point; the 82 KB running log that was the README moves to `docs/CODEX_README_LOG.md`. First boot under KVM: Workbench in seconds where the software CPU took two minutes. |
| 06:40–06:58 | `133945a`, `50e8dec`, `96835f7`, `687cc9c` | **Disks and tools.** `extract_payload.py` takes the original files straight from the media. A first boot stage gives the emulator a persistent boot disk, then a second disk and an IDE-style drive; `mkdisk.py` makes empty Amiga disks. `drive.py` acts as the Amiga's user (mouse, keyboard, screenshots) through QEMU. Checks that tied the modules to one QEMU machine are removed. |
| 07:04–07:11 | `6080452` … `29db696` | **Screen modes.** The supervisor's framebuffer behaves like a driver that can change mode, which makes the emulator offer its whole mode list; the presenter drives the card through KMS in the Amiga's resolution, in 8, 16 and 32 bits. |
| 07:16–07:21 | `4dc48a4`, `f802c24`, `2b59a80`, merges | **Sound and network**, each through Amithlon's own generic driver: AHI through ALSA's OSS emulation, and the Sana-II device on a Linux network driver, with the TCP/IP stack of AmigaOS 3.9. The network exposed a fault of the emulator's JIT on modern processors, cured by Amithlon's own `patch1_p4.o`. |
| 08:42–08:48 | `48c16fa`, `31c49e3` | The Amiga gets the host's local time. **`regress.py`**, the test that boots the machine and uses it, starts with six checks. |
| 09:04–09:41 | `07726cc`, `a8c38e3`, `513b357`, `5c6ec5f`, merge `9a1e17b` | **Clean-up for reading.** The supervisor is rewritten from one file with 34 compile-time switches into `userspace/supervisor/`; the diagnostic-only modules, stages and code are removed; the boot chain and the CD-ROM bridge are rewritten with names that say what they do; the serial log shrinks from about a thousand lines to about 570. No program is byte-identical to Codex's build any more, and the test replaces the checksums that used to pin them. |
| 09:14–09:18 | `ccbacce`, merge `00e2ea6` | **The guest's own kernel**: Linux 7.2.7 from kernel.org, checked against a pinned SHA-256, built with a configuration that starts from nothing and gives a reason for every option. |
| 09:21–10:12 | `6240a10`, `692d7d7`, merge `903074e` | **AmigaOS 3.9 on a hard disk.** `mkos39.py` runs the CD's own installer by acting as the user, and BoingBag 2 on request. Because key and mouse events got lost, `drive.py` learns to check each of its actions on the screen. `docs/OS39_INSTALL.md`. |
| 09:31–09:34 | `286e7c2`, `94f05e6`, merge `a3998b1` | **One setup CD** replaces the separate sound and network CDs, and loads nine of Amithlon's twelve emulator patches at every start through Amithlon's own loader. The finding that explains earlier confusion: the `AmithlonSetup` on the CD's Workbench has no patch loader at all. |
| 10:30–10:48 | `f4f7faf`, `5564951`, `1fcd889`, `2815128`, merge `14f2422` | **PCI cards for Amiga drivers**, Amithlon's original way of driving hardware: the module `amithlon_pci`, an NE2000 card driven by the Amiga's own `powerne2k.device`, memory-mapped registers, DMA, release code. |
| 11:05–11:21 | `b7507da`, `d5df1be`, merge `d2c14a7`, `f033a5d` | **More than one CPU.** The timer works on a multiprocessor kernel, the emulator is confined to one CPU, and it is told the counter's true rate. The 4.29 GHz limit is found and documented (`docs/CPU_FREQUENCY_LIMIT.md`). |
| 11:33–11:50 | `4bc250c`, `1f32649`, merge `5fb2f5c` | **Keyboard and mouse.** The cause of the lost keystrokes is found in the emulator (room for one key) and worked around by keeping keyboard bytes apart. A second input path, `amithlon_ps2`, gives the emulator a software PS/2 controller fed from Linux's input layer, so that USB keyboards and mice work. |
| 12:23–12:47 | `ab914d4`, `a5053e3`, `f55a172`, `9f5bc6b`, `1838c10`, merge `f192fc5` | **Sound quality**, after the owner called the sound "not very clean": a test signal and a sample-by-sample comparison (`soundtest.py`); a buffer of 8 fragments; sounds play to their end; a newer `ahi.device`; each remaining fault attributed. |
| 15:43–15:58 | `c6c3a88`, `21874be`, `ac7117a`, merge `7e9b060` | **Amiga resets.** Every reset had been a crash of the emulator followed by a cold start, which nobody had noticed because it looked like a reset. Three fixes; the ROM Update of BoingBag 2 loads for the first time. The setup CD is made to work on an installed AmigaOS 3.9, and `mkos39.py` produces a ready system with one command. |
| 15:57–17:28 | `ee0a472`, `4d37947`, merge `c285729` | **Preparation for a real PC**: a USB stick image started by UEFI firmware, Amiga memory allocated instead of reserved, a display that cannot change resolution, disks and CD as files on the stick, a log on the stick, and a second QEMU machine that resembles a current PC. `docs/REAL_HARDWARE.md`. No real machine was started. |
| 17:48–18:13 | `7d4ce89`, `3281738`, `74e2af0`, `52da9f1`, `f37ce8e`, merge `a0e474b`, `caf5c84` | **Documentation.** ARCHITECTURE rewritten as one document, with one scheme for marking how a statement is known; its long sections moved into INPUT, PCI, MULTI_CPU, RESETS and SETUP_AND_PATCHES; `runtime/README.md` reorganised as a guide; this file and CODEX_DOCUMENTS added; every topic document given a "State" line. A fresh run on the `hw` machine replaced the results in REAL_HARDWARE. The only code changed was the `pci` test, which now runs in full on the `hw` machine. |
| 21:13–21:14 | `c8627a7`, `75aba70`, merge `9c63f91` | **Sound for real PCs.** Until here the image had only the driver of the AC97 card, which no PC has had for fifteen years. The kernel gets HD Audio with the codec drivers of real machines, USB sound and the Xonar cards. `soundinit` no longer assumes one card: it waits for the cards, lists every output in the log, chooses one, and switches its mixer on, which nothing else would do. `amithlon.sound=` and `amithlon.volume=`. The supervisor answers one question for cards that cannot record and keeps the driver from setting full volume. Tests `hda` and `usbsound`. Run on QEMU's emulated cards only. |
| 21:23–23:24 | `06d3f29`, `4e8791a`, merge `e980602` | **The 4.29 GHz limit is got round.** On a time-stamp counter too fast for the emulator's 32 bits, the emulator is shown the counter shifted right by one bit: `RDTSC` is made to fault in the emulator and `amithlon_compat` answers it inside the kernel (the supervisor, more slowly, if the hook does not attach), and the rate and the timer deadlines are scaled to match. `boot.py` asks KVM for a slower guest counter where the processor can scale. Test `counter`. Tested by forcing the scaling on a 3 GHz counter; no counter above the limit could be had. `docs/CPU_FREQUENCY_LIMIT.md` rewritten. |
| 12 Oct, 01:13–01:14 | `75923b6`, `e9ed7dc`, merge `0d71025` | **The network address from the network.** The Amiga's address had been the 10.0.2.15 of QEMU's user network, written into a script on the Amiga's disk. `netinit` now asks the network's DHCP server at every start, in the Amiga's name and through a packet socket, so that Linux still has no address; the answer reaches the Amiga's stack through a file that Amithlon's `xcat` fetches. `amithlon.ip=`, `amithlon.gateway=` and `amithlon.dns=` set it by hand. The boot does not wait for it. Tests `static` and `nodhcp`; `net` and `os39` moved to networks that are not QEMU's default. Run against QEMU's DHCP server only. |
| 12 Oct | this pass | **The comparison with the original.** `docs/IMPROVEMENTS_OVER_ORIGINAL.md`: what the port has over the Amithlon of 2001, what is the same and what it lacks, with the original's side taken from the kernel configuration, the readme files and the product pages on the original media. This file brought up to date. No code was changed. |
| 12 Oct | this pass | **The CD-ROM drive takes every command.** Until here the kernel half of the CD-ROM bridge passed on only the exact commands the emulator had been seen to send while it mounted one data CD, all of them reads, with at most 16 kB of data. It now passes everything the Amiga's software sends, as the original did, except seven kinds of command that could harm a drive (firmware download, ATA pass-through, the manufacturers' own, and four more), with data in either direction and up to 1 MiB a command. What is not passed on is in the kernel log with the reason. `amithlon.cd_commands=strict` restores the old list. On the way: a drive on SATA or IDE that refused a command was reported to AmigaOS as having obeyed, because the kernel hands back such a refusal with a "good" status (corrected in the bridge); the tray is unlocked when the emulator lets go of the drive. An Amiga test program (`amiga/scsicmd.s`), `boot.py --cd usb`, and the tests `cdcmd`, `cdusb` and `cdstrict`. Run on QEMU's drives only, which can neither play audio nor write: neither has been done. |
| 13 Oct | `6c8ea5b`; this pass | **The first start on a real PC, and what it showed missing.** The owner started the stick on a Lenovo laptop (Ryzen 5 7530U). It came up, with sound, a USB keyboard and mouse, all screen modes and an exact clock; the log is in `evidence/real-hardware/`. Four things did not work, and each was taken up the same day, in QEMU. *The power button:* the kernel's small power button driver signals process 1, and `/session` gives AmigaOS two seconds, stops everything, syncs, unmounts the stick and powers off; the Amiga's `reboot` and `reboot powerdown` of the Amithlon update, now on the setup CD, end the same way because the supervisor catches the emulator's `reboot()` call. *The laptop's keyboard,* which gave no keys although Linux had found it: the path was run in QEMU for the first time and works there, so the cause is open; the kernel gets the embedded controller's driver, which it had lacked without anybody deciding so; `amithlon_ps2` counts what every device sends and the emulator takes, `/session` writes those counts, the PS/2 interrupt counts and the controller's status into the log; two menu entries on the stick try other ways. Ctrl-Alt-Del, which restarted the PC at once whenever Linux drove the keyboard, no longer does. *The touchpad:* the kernel gets what an I2C touchpad needs on AMD and Intel laptops, and `amithlon_ps2` turns the places of fingers into the emulator's mouse (movement, taps, the wheel with two fingers, the pad's own button). *The network:* drivers for USB network adapters; `netinit` takes a card whenever it appears and names it `eth0`; the Amiga's scripts start the stack without a card and pick one up when it comes. Tests `laptop`, `touchpad`, `power` and `usbnet`; `boot.py --input bridge-ps2`. `docs/REAL_HARDWARE.md` gets the result of the real start and a guide for each of the four. None of the changes has been back on the laptop. |
| 13 Oct | `c91cd55` | **The picture fills a real screen.** On the first real PC, a laptop with a panel of 1920x1200, every screen mode worked and none filled the screen: the emulator's table of modes ends at 1280x1024, and a smaller picture was only enlarged by whole factors. The supervisor now writes the screen's own resolution, and its whole fractions, over entries of that table which the emulator never tries, in its memory before it reads them, so AmigaOS offers `builtin: 1920x1200` like any other mode; video memory went from 16 to 64 MB for screens up to 3840x2400. A smaller Amiga screen is enlarged to the screen's height or width with a filter that keeps pixels sharp (`amithlon.scale=fit`, the default; `integer` and `stretch`). `amithlon.mode=`, `amithlon.display_cost`, `mkusb.py --scale --mode`. `drive.py` places the pointer on an enlarged picture. Tests `native` and `scale`. Run in QEMU only, up to 2560x1600 from the firmware and 3840x2160 on QEMU's card; not yet on the laptop. Tried and left: the Amiga's own byte order for 16 and 32-bit pixels, which a second table of the emulator would allow but which exchanges red and blue in pictures. |
| 13 Oct | this pass | **Local time, and an emulator that sleeps.** Two things the first real starts raised. *The clock:* the Amiga showed UTC, because a real PC's clock chip keeps UTC and the virtual machines' had been run on local time. How the Amiga gets its time was read out of the emulator and its ROM module (`battclock.resource` reads one long word, which the emulator answers with `time()`); the supervisor now answers that call with local time, from the time zone's rule passed as `amithlon.timezone=` (`mkusb.py` and `boot.py` take it from the build machine's zone database, `userspace/timezone.h` evaluates it), keeps a time the Amiga sets for itself without touching the PC's clock, and `amithlon.rtc=local` allows for a clock chip on local time. The virtual machines got a clock chip on UTC. Test `clock`. *The processor:* an idle Workbench took a whole processor, because every command line of this port had the emulator's `nosleep` option, inherited from the experiments before the handover. With `crusoe` in its place, which cures the hang `nosleep` had been added for and nothing else, the emulator sleeps when the Amiga stops, as the original did: in QEMU the emulator's share went from all of a processor to half a percent. The rule that paces keyboard bytes had to learn about a sleeping emulator. `/session` writes processor time, idle states and, where the machine can tell, package power and the battery's rate into the log, for which the kernel got the RAPL and ACPI battery drivers; `mkusb.py --deep-idle` and the `powersave` governor are there to be tried on the laptop. [MULTI_CPU](MULTI_CPU.md#an-idle-amiga), [ARCHITECTURE 3.9](ARCHITECTURE.md#39-cpus-and-time). |
| 13 Oct | this pass | **Wireless networks.** The laptop of the first real start has a wireless card and no Ethernet socket. The kernel gets its two wireless layers and the drivers of eight families of cards as modules (MediaTek MT7921 first, the laptop's), which `netinit` loads for the card that is on the PCI bus, from a table that `mkinitramfs.py` makes out of the modules themselves; the cards' firmware, the makers' files, is copied by `mkusb.py` from the build host onto the stick, never into git or the initramfs, and the kernel's loader is pointed there. `wpa_supplicant` 2.12 joins the network: built from pinned source by `runtime/wifi-build/build.sh`, static, with libnl and OpenSSL's libcrypto, because writing the WPA2 and WPA3 key exchanges anew would have been security code with no reviewer. The network's name and passphrase are a text file on the stick, `amithlon/wifi.txt`; the passphrase is in no log. A process of `netinit` keeps `wpa_supplicant` running and puts what it reports into the log in plain words. A cable with a link is used first; the wireless card otherwise takes the name `eth0`, and the Amiga side is unchanged, scripts included. Nothing waits: a network that is not joined leaves the Amiga asking, as for a USB adapter that is not plugged in yet. Tested on radios made of software (`mac80211_hwsim`) with `hostapd` as the access point and QEMU's network behind it, in a test image that `make rig` builds: three tests, `wifi`, `wifibad`, `wificable`. **No real wireless card has been used.** |
| 14 Oct | this pass | **Disks of the machine, and files in and out.** `amithlon.disk=` hands the Amiga a disk or a partition named by serial number or partition identifier, and nothing else; what carries another system's data takes a second option, `:ro` gives it for reading only. Established on the way: the emulator numbers disks by the SCSI address a modern kernel reports for everything (two partitions of a disk would collide; the supervisor now answers for it), the ROM's FastFileSystem writes 4 GiB too low beyond 4 GiB without any error while 45.9 is correct, and the emulator mounts a FAT volume by itself if the volume carries an Amiga partition table and FAT95 in its reserved sectors, which is how the stick's new second partition becomes `PC0:`. `PCGet`/`PCPut`/`PCDir` move files through Linux. Four tests. Nothing of it on real hardware yet. |
| 14 Oct | `bf6bb49`; this pass | **A laptop's keys for the PC.** The volume, brightness and keyboard light keys had done nothing: the emulator's keyboard has no such keys and `amithlon_ps2` dropped them. It now hands them to a new process, `/hotkeys`, which steps the sound card's main volume (3 dB a press; mute), the screen's backlight and the keyboard light, and logs what it finds and does. The kernel gets what makes a laptop's backlight and keyboard light exist (ACPI video, WMI, the backlight class, `ideapad-laptop`, `hid-apple`, `applesmc`, `apple-gmux`, `apple_bl`), and two drivers the owner's other machines lacked: the MacBook Air's trackpad (`bcm5974`) and the iMac's Ethernet (`tg3`). The stick's command line gets `acpi_backlight=video`, without which no backlight device appears on a machine with no graphics driver, and `hid_apple.fnmode=2`. New test `keys`; the brightness and keyboard light have not run anywhere. |

## Things that were believed and turned out wrong

These are recorded because the older commit messages and some of the older
documents still say the opposite.

- **"The kernel build uses `bc` for one generated header."** For two
  things. The second is the table of object identifiers that the
  kernel's certificate parser needs, and the stand-in that this
  project's build puts in `bc`'s place on a host without one refused
  that input, which the kernel's generator does not notice: every kernel
  built here until 2026-10-13 had a table of zeros and could not read a
  certificate. Nothing needed one until the signed regulatory database
  of wireless cards did. `kernel-build/bc-timeconst.py` now does both.
- **"Keyboard resets work."** They looked as if they did. Until `c6c3a88`
  every Amiga reset crashed the emulator, and its parent process started a
  new one from cold. [RESETS](RESETS.md).
- **"`S:amithlon_patches` has no effect."** It had none because the
  `AmithlonSetup` of the CD's Workbench (1.16) does not look there; the
  newer one does. [SETUP_AND_PATCHES](SETUP_AND_PATCHES.md).
- **"Key and mouse events simply get lost on the way into AmigaOS."**
  Written while the AmigaOS 3.9 installation was scripted (`692d7d7`); the
  cause was found two hours later (`4bc250c`). [INPUT](INPUT.md).
- **"The ROM Update of BoingBag 2 hangs the machine."** It was the reset,
  not the update.
- **"With input through `amithlon_ps2` and the setup's patches loaded, the
  Amiga has no keyboard or mouse after a reset; the cause is not known."**
  Written on the real-hardware branch (`4d37947`) before the reset fixes
  were merged into it; it works on the merged tree. The `pci` test, which
  had skipped its after-reset half on the `hw` machine because of it, runs
  there in full since `caf5c84`.
- **The first sound measurements** (`4dc48a4`: "arrives at 440.1 and
  880.1 Hz") were correct and said nothing about quality; a tone's
  frequency survives lost samples and misplaced fragments.
  [SOUND](SOUND.md).
- **"The network works."** It did, on QEMU's user network and nowhere
  else: the address 10.0.2.15 was written into a script on the Amiga's
  disk. REAL_HARDWARE listed that as a gap; the top README gave the
  network as working without the restriction, until `75923b6` took the
  address from the network. [ARCHITECTURE](ARCHITECTURE.md#37-network).
- **"Sound passes on the machine that stands in for a real PC."** It
  passed with QEMU's AC97 card, which no real machine has, and
  `soundinit` took the first card for an AC97 card. A real PC would have
  been silent until `c8627a7`. [SOUND](SOUND.md).
- **"For a counter above 4.29 GHz the simple route is to have the
  hypervisor slow it down; answering every `RDTSC` by a fault is slow if
  the emulator reads the counter often, and it is not established that
  every read can be intercepted."** That was the first version of
  CPU_FREQUENCY_LIMIT (`f033a5d`), written before anything was tried. The
  hypervisor's route needs a processor with TSC scaling, which the
  development machine does not have, and has never run. The fault route
  was built and measured: the emulator reads the counter about a
  thousand times a second, from 51 instructions that are all in its own
  code, and a read costs about 3 microseconds more.
  [CPU_FREQUENCY_LIMIT](CPU_FREQUENCY_LIMIT.md).
- **"The Amiga's clock was never compared with the host's under KVM"**
  (section 4 of ARCHITECTURE before its rewrite). It had been, in
  `48c16fa`.
- **"The original played through OSS drivers, and ALSA's OSS emulation is
  this port's substitute for them."** Nobody wrote it in so many words,
  but the port's documents can be read that way. The Linux sound modules
  of Amithlon's own contribution pack are ALSA drivers, loaded together
  with the same two OSS emulation modules (`snd-pcm-oss`,
  `snd-mixer-oss`) that are used here. Found while writing
  [IMPROVEMENTS_OVER_ORIGINAL](IMPROVEMENTS_OVER_ORIGINAL.md).
- **"A command the drive refuses reaches the Amiga as refused."** Nobody
  had looked, because the CD file system's own commands are never
  refused. With the drive on IDE or AHCI, a command the drive did not
  know came back to an Amiga program as done, with sense data beside a
  "good" status, until the bridge was made to correct it. Found with the
  first Amiga program that sent the drive a command of its own.
  [ARCHITECTURE](ARCHITECTURE.md#36-disks-and-the-cd-rom).

- **"A laptop's own keyboard works if it is a PS/2 device inside (most
  are; assumed)."** REAL_HARDWARE, before the first laptop. That one's
  keyboard is a PS/2 device inside, Linux found it, and no key arrived.
  The sentence rested on a path that had never run: wherever Linux drove
  the input devices, the test machines had no PS/2 controller.
- **"The kernel configuration lists everything the system needs."** It
  lists everything QEMU's machines need. It is built up from nothing, and
  the embedded controller of a laptop, which every kernel had as a matter
  of course until it became an option in Linux 6.14, was not in it. No
  virtual machine has one.
- **"Without a network card nothing happens."** The Amiga's start script
  then did not put the TCP/IP stack's programs on the Shell's path
  either, and `ping` on the first real machine was "not available".
- **Nobody had asked what Ctrl-Alt-Del does** when Linux drives the
  keyboard. It restarted the PC, at once and with nothing written out.
- **"`nosleep` is an option of the emulator itself", and nothing more was
  asked.** `boot.py` and `mkusb.py` said so in a comment and passed it at
  every start. It was a workaround of the first experiments for a start
  that hung, it made the emulator take a whole processor whatever the
  Amiga did, and it went unnoticed for as long as the machine was a
  window on a desktop PC. A laptop's fan would have said it; the owner's
  question did.
- **"`boot.py` runs the clock chip on local time, because AmigaOS shows
  what it is given."** True, and it made the virtual machine unlike every
  PC that does not run Windows. The first real start showed the Amiga
  UTC.

## Counts over time

(The pass of 2026-10-13 on the clock and the idle emulator adds one test,
`clock`, which runs on both machines, and five kernel configuration
options; the table is counted without them.)

For anyone comparing an older commit message with the current tree:

| | At `ea5a3bc` | Now |
| --- | --- | --- |
| Kernel modules of this project | 5, two of which only observed | 5: `amithlon_compat`, `amithlon_input_irq`, `amithlon_ps2`, `amithlon_pci`, `amithlon_sg_front` (three after the clean-up; `amithlon_pci` and `amithlon_ps2` came later) |
| Programs in the initramfs | 9 | 10 of this project: seven boot stages, `cdbridge`, `supervisor`, `hotkeys` (since 2026-10-14); and `wpa_supplicant`, which is not (a tenth, `wifirig`, and `hostapd` are in the test image of `make rig` only) |
| Kernel configuration options | the host's | 326 (about 125 at `ccbacce`; 173 from the real-hardware preparation until the sound drivers of `c8627a7`; 209 until the first real start; 253 until wireless cards; 310 until a laptop's keys, the MacBook trackpad and `tg3`) |
| Tests in `regress.py` | none | 45 by 2026-10-22; 35 (26 until 2026-10-13, when `wifi`, `wifibad` and `wificable` made it 29; `realdisk`, `bigdisk`, `exchange` and `pcfiles` of 2026-10-14 made 33, `clock` 34, `keys` 35; 7 at `31c49e3`: six checks and the log test; then 8, 10 and 11; 12 at `c285729`; 14 at `9c63f91`, with `hda` and `usbsound`; 15 at `e980602`, with `counter`; 17 at `0d71025`, with `static` and `nodhcp`; 20 with `cdcmd`, `cdusb` and `cdstrict`; 24 with `laptop`, `touchpad`, `power` and `usbnet`; 26 with `native` and `scale`) |
| Of those, on the `hw` machine | no such machine | 33 pass (`keys` run on its own, not yet in a full run); `usb` and `os39` are skipped by design (in the one full run at `38fd7b6`, 31: `wifi` failed on a log line cut by a kernel message and passed when repeated; 24 of 26 before 2026-10-14; 10 of 12 at `f37ce8e`, with `pci` shortened, and at `caf5c84`, with `pci` in full; 12 of 14 at `9c63f91`; 15 of 17 at `0d71025`; 18 of 20 until the first real start) |
| Starts on real hardware | none | ten machines by 2026-10-22, the owner's and testers' ([REAL_HARDWARE](REAL_HARDWARE.md), sections 11 to 23); the first, one laptop, on 2026-10-13 |
