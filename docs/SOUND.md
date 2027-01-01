# Sound

AmigaOS plays sound through AHI (the Amiga's system for sound cards),
Amithlon's own Linux-backed AHI driver and the Linux sound driver of a
modern kernel. This document describes how that path works, what was
measured on it, and what is still wrong. It is the detail behind the
section "Sound" of [ARCHITECTURE](ARCHITECTURE.md#310-sound).

**State, 2026-10-11:** sound plays, in QEMU, through three kinds of
emulated sound card: AC97, HD Audio and a USB sound device. The project's
owner has listened to the AC97 card: the first version was "not very
clean", and after the work described here the verdict is still **"not
clean"**; whether what remains is QEMU's emulated card and audio backend
or this port is to be judged on real hardware. For that the image now has
the drivers of real machines (HD Audio with the common codecs, USB sound)
and a boot stage that chooses an output and switches it on; see
"Sound cards of real machines" below and
[REAL_HARDWARE](REAL_HARDWARE.md). **One real sound card has played**
(2026-10-13, after this document was written): the Realtek ALC257 of a
Lenovo laptop, through its speakers, and the owner's verdict there is
"perfect", with MP3 playback and with several videos at once. That is one
card, one start, by ear, with nothing measured; the log of it is
`evidence/real-hardware/001-lenovo-82xx-ryzen5-7530u/log.txt`, whose
`soundinit:` lines show the choice of output and the mixer settings on a
real codec for the first time. Everything else below is from QEMU, whose
HD Audio is far simpler than a real codec; what it could not
show is listed below. The measurements explain some faults and removed
others; they do not show a clean result, only a recording that matches
the original apart from the listed faults. The `sound`, `hda`, `usbsound`
and `os39` tests of `runtime/regress.py` check only that a tone arrives at
the right frequencies.

As in ARCHITECTURE, every statement is marked *ran it* (booted and
measured while writing this), *read it* (from disassembly or source) or
*assumed*.

## How Amithlon's sound path works

Amithlon has no emulated Paula chip. Sound goes through AHI, the Amiga's
retargetable audio system, and Amithlon offered two kinds of AHI driver
(`README.sound` of the 1.3 update):

- `sb128.audio`, `viaac97.audio`: 68k drivers that program one sound chip
  directly through Amithlon's PCI and interrupt services. These are on the
  CD's Workbench. They need those exact chips, and PCI access from AmigaOS,
  which this port did not have when sound was done. It has it now
  ([PCI](PCI.md)), but neither driver has been tried.
- `amithlon.audio`, from the update: a generic driver that plays through
  whatever sound card the Linux kernel drives. This is the one used here.

`amithlon.audio` is a small 68k AHI driver that loads a native x86 object,
`DEVS:AHI/amithlon.elf`, into the emulator and calls into it (the mechanism
described in
[ARCHITECTURE, The Amiga side, and calling x86 code from 68k code](ARCHITECTURE.md#24-the-amiga-side-and-calling-x86-code-from-68k-code)).
The x86 half uses OSS, the sound interface of Linux before ALSA, from
inside the emulator process. *Read it: disassembly of `amithlon.elf`, and
ran it: the emulator's own log, read back with `dumplog`.*

1. It opens `/dev/dsp0` read-write and `/dev/mixer0`. It first tries to
   create the nodes itself with `mknod`, as character device 14 with minor
   `16 * card + 3`; that fails harmlessly when they exist.
2. It asks for 16-bit little-endian stereo, a fragment layout
   (`SNDCTL_DSP_SETFRAGMENT`: 3 fragments of 512 bytes on any CPU faster
   than 800 MHz) and reads back what it got (`GETOSPACE`, `GETISPACE`).
   Each of these has to succeed, also `GETISPACE`, which asks about the
   recording side: the driver only finds out afterwards whether the card
   can record, and then plays on a card that cannot.
3. It finds the card's range by asking for 1,000,000 Hz and for very low
   rates and looking at what the driver answers, then tries a list of
   standard rates.
4. It sets three volumes through OSS mixer requests, made on the dsp
   device: "volume" to 90%, "pcm" to 100% and "line" (the line input
   played back) to 90%. Whenever AHI then allocates the card it sets
   "volume" and "pcm" again from AHI's output volume, which is 100% unless
   a program changes it, the input gain to 100% and the monitor volume to
   0. *Read it (`initDevice`, `setMixer` and the table `oss_channels`) and
   ran it (the driver's log: "setmixer 2 65536", "setmixer 5 65536").*
5. To play it sets the rate and **maps the card's ring buffer into the
   emulator** with `mmap`. Because Amiga addresses are process addresses,
   the 68k side of AHI then mixes straight into the sound card's buffer.
6. It starts the card with `SNDCTL_DSP_SETTRIGGER`, with nothing written
   yet and all fragments counted as free, and starts a helper thread with
   `clone` (flags `0xf00`: shared memory, files and signal handlers). The
   thread runs at real-time priority, sleeps in `poll`, asks
   `SNDCTL_DSP_GETOPTR` how many fragments the card has finished, and for
   each one releases a System V semaphore and sends signal 63 to the
   emulator. The emulator counts one more fragment as free and turns the
   signal into an Amiga interrupt, in which the 68k driver has AHI fill
   the free fragments: the whole ring and one more at the first report,
   one fragment at each report after that.
7. When AHI has nothing more to play, the thread is killed, the trigger is
   cleared and the device is closed. (It is opened once more at once and a
   start is tried on it, which a modern kernel refuses because nothing is
   mapped: the line "ioctl: SNDCTL_DSP_SETTRIGGER: Broken pipe" after every
   sound. It is harmless.)

The driver never looks at where the card is. It counts: one fragment
written for each fragment played. So it stays exactly one buffer ahead of
the card, the buffer is the delay of every sound, and a fragment that is
not written in time is not skipped but heard as what was in the ring a
buffer earlier.

The driver requires `mmap` and trigger support and refuses a card without
them ("Sound driver does not support mmap and/or trigger"). The original
ran on ALSA's OSS emulation too: the update carries ALSA 0.9 modules, among
them `snd-pcm-oss.o` and `snd-intel8x0.o`.

## What the modern port does

No bridge had to be written. The stock kernel still provides OSS through
ALSA's emulation modules, and with one setting it behaves closely enough
to an OSS driver of 2001.

| Piece | Where | What |
| --- | --- | --- |
| Sound card | `boot.py --sound BACKEND`, `--sound-card MODEL` | Adds `-audiodev BACKEND,id=snd` and a card that plays through it: `ac97` (the default of the pc machine), `hda`, `hda-output`, `hda-micro` (the ICH6 HD Audio controller with one of QEMU's three codecs), `ich9-hda` (the ICH9 controller, the default of `--machine hw`), `usb`. Without `--sound` there is no card and nothing else changes. |
| Kernel | `kernel-build/amithlon.config` | Built in: the ALSA core, and the card drivers `snd-intel8x0` (AC97), `snd-hda-intel` with the codec drivers, `snd-usb-audio`, `snd-virtuoso` and `snd-oxygen`. Power management is on since 2026-10-25, but the HD Audio driver's power saving is off (`SND_HDA_POWER_SAVE_DEFAULT=0`). |
| Modules | `mkinitramfs.py` | The two modules of the OSS emulation, `snd-mixer-oss` and `snd-pcm-oss`, which `soundinit` loads when it has chosen a card. |
| Init stage | `userspace/sound_init.c` (`/soundinit`, between `pciinit` and `netinit`) | Waits for the cards, chooses an output, sets the mixer, loads the two modules, makes the device nodes and writes `linuxrc 8 1024 direct` to `/proc/asound/cardC/pcmDp/oss` and `pcmDc/oss`. Next section. Nothing in it is fatal. |
| Device nodes | `mkinitramfs.py`, `sound_init.c` | `/dev/dsp0` and `/dev/mixer0` are in the initramfs as 14:3 and 14:0, the OSS devices of card 0, and `soundinit` makes them again for the card it chose (14:19 and 14:16 for card 1, and so on). `/dev` is made read-only before the emulator starts, so the driver's own `mknod` cannot create them. |
| Supervisor | `userspace/supervisor/` | Five requests of the driver are changed and the mapping of its recording buffer made writable (`sound.h`), and three things were adapted for its thread; all below. |

**The OSS setting.** *Ran it, both ways.* By default ALSA's OSS emulation
accepts any rate from 1000 to 192000 Hz and converts. The driver's probing
then leaves a converter in place, and the emulation refuses to map a buffer
while one is active: the first attempt ended in the driver's log as
"Couldn't mmap abuf". The per-program option `direct` switches the
converters off for the program named `linuxrc`; rate requests are then
answered with the nearest real rate (the log changes from "maxfreq is
192000" to "maxfreq is 48000", minimum 8000) and the mapping succeeds.

**The buffer: 8 fragments of 1024 bytes.** That is 256 stereo frames or
5.8 ms a fragment and 46 ms in all at 44.1 kHz; the driver maps 8192
bytes. Three things decide it.

- *On AC97 the number of fragments must divide 32.* *Read it:*
  `sound/pci/intel8x0.c`. The card plays from a list of 32 buffer
  descriptors, which the driver points at the fragments in turn. At each
  interrupt it moves on by as many entries as fragments have finished, but
  writes only the newest entry (`snd_intel8x0_update`). After two fragments
  at once, the entry in between keeps what it had, and unless the number of
  fragments divides 32 that is the wrong fragment: 31 fragments later the
  card plays one fragment out of place. *Ran it:* with the 3 fragments the
  driver asks for, every sound had 23 ms out of place exactly 32 fragments
  (0.743 s) after its start, because QEMU takes the first two fragments at
  once, and sometimes again later when the Amiga was busy. With 4, 8 or 16
  fragments it never happened.
- *The buffer must hold more than QEMU takes at once.* QEMU's card does not
  play evenly: it takes sound when its audio timer runs (every 10 ms) and
  the backend has room (SDL: 512 frames, 11.6 ms, at a time). The driver's
  own 3 fragments of 512 bytes are 9 ms; the result was a tone with holes,
  stretched from 3 s to 4.9 s.
- *The buffer is the delay of every sound*, and the time the Amiga waits
  at the end of one (below). See the table of layouts further down: 46 ms
  and 23 ms of buffer both went through the load test; 23 ms is too close
  to QEMU's step to rely on.

The driver's `SETFRAGMENT` request has to be dropped for this: the kernel
honours the setting in `/proc` only up to the 3 fragments the program asks
for itself. That is one of the supervisor's changes.

AHI's documented way to change the buffer, `ENV:AHIFragSize` and
`ENV:AHIFragCount`, does not work with this driver: it computes the size
of its mapping once, at start, from the default layout, and then writes
past the end of the mapping (log: "fault address is b7e62000"; only the
first page reached the card).

**Supervisor changes.**

- `SNDCTL_DSP_SETFRAGMENT` on `/dev/dsp0` is answered with success and not
  passed on (above).
- `SNDCTL_DSP_SETTRIGGER` that stops the card is held back until the card
  has played what the driver wrote. The driver stops the card the moment
  AHI has handed over the last of a sound, a whole buffer before the card
  has played it. With the driver's own 9 ms that was inaudible; with a
  buffer QEMU can live with, the end of every sound was missing. The
  supervisor duplicates the driver's descriptor into itself
  (`pidfd_getfd`), asks the card's position every millisecond and lets the
  request through when one more step of the card could go past the last
  fragment the driver wrote, since behind that the ring holds old sound.
  The emulator's task stands still meanwhile: the whole Amiga pauses for
  up to 46 ms at the end of a sound. (The driver opens the device again
  immediately after the stop, so letting the card run on in the background
  instead would only move the wait into that `open`.)
- `SNDCTL_DSP_GETISPACE` is answered by the supervisor when the card cannot
  record. *Read it and ran it.* The driver opens the card for playing and
  recording and treats a failure of this request as "no card"; ALSA's
  emulation fails it with `EINVAL` when the device has no recording side.
  With QEMU's `hda-output` codec and its USB device the result was "Can't
  open AUDIO: for output" and silence. The supervisor asks the question
  itself first, on a copy of the descriptor, and if it fails gives the
  driver the layout of the playing side with nothing to read. The driver
  then finds out by its own means that it cannot record ("duplex is 0" in
  its log) and plays. On real machines this is every HDMI output and many
  USB DACs and headsets. (For this the supervisor learnt to write into
  Amiga memory, where the driver's variables are: through
  `/proc/PID/mem`, as it already read there.)
- In the full duplex mode (`0x001C0001`) the recording buffer is made
  writable. *Ran it* (2026-12-27, the MKD demo DeathTrial, which uses that
  mode). The driver maps the playing buffer with `PROT_WRITE` and the
  recording buffer with `PROT_READ`, both `MAP_SHARED`. The flags are what
  tells ALSA's emulation (and the OSS of 2001) which buffer a mapping is:
  one that may be written gets the playing buffer. The 68k side then
  stores into the recording buffer all the same, first a byte at its
  start, and the emulator died of the fault in its byte store
  `real_mem_bput`, every time a program allocated that mode; the emulator
  then started again from cold. The supervisor now lets the `mmap` of a
  read-only mapping of `/dev/dsp0` go through as it is, and at its end
  puts the task back on its `int $0x80` with the registers of
  `mprotect(address, length, PROT_READ | PROT_WRITE)`; when that has ended
  the task's own registers come back, with the mapping's address as the
  `mmap`'s result. The kernel allows the change, as the descriptor is
  open for both directions, and the mapping stays the recording buffer.
  What the driver writes there the card overwrites with what it records.
  The driver maps the recording buffer only when its variable `duplex` is
  set (`mapfd`); the tone tests above never reached the store.
- With `amithlon.volume=N` on the kernel command line, the driver's two
  volume requests (`MIXER_WRITE` of "volume" and "pcm") are answered with
  success and not passed on. The volume is then the one `soundinit` set
  from that number; next section. Without the option they pass.
- The helper thread's `clone` flags `0xf00` are accepted next to the
  `0xb00` of the emulator's other helper threads.
- A helper thread that exits no longer ends the session, and the entry of
  an exited task in the 32-entry task table is reused. The sound thread is
  created and killed once per playback. *Ran it:* 30 playbacks in one
  session.
- Signal 63 is forwarded without logging, like the timer signal 32. The
  sound thread sends 172 of them per second while playing at 44.1 kHz.

Nothing had to be done for the points that looked risky beforehand: the
32-bit OSS ioctls are translated by the kernel, the `mmap` of the playing
buffer passes the supervisor untouched, and semaphores and `clone` work as
they do for the emulator's other threads. *Ran it.*

## Sound cards of real machines

Everything in this section was written for hardware that was not there.
*Ran it* means: in QEMU, on its AC97 card, its HD Audio controllers with
their three codecs, and its USB sound device, alone and two or three at a
time. The section after the measurements says what those cannot show.

**What is in the kernel.** *Read it: the configuration that results.*
`snd-hda-intel`, the driver of the HD Audio controller every PC since
about 2005 has (Intel, AMD, and the HDMI sound functions of ATI/AMD and
NVIDIA graphics cards), with these codec drivers: Realtek (all ten
families, ALC260 to ALC882, which covers nearly every mainboard and most
laptops), the generic driver for a codec without one of its own, Analog
Devices, IDT/Sigmatel, VIA, Conexant, Senary, Cirrus CS420x and CS421x,
C-Media, Creative CA0110, and HDMI/DisplayPort (generic, Intel, ATI,
NVIDIA). `snd-usb-audio` for USB DACs, headsets and speakers.
`snd-virtuoso` and `snd-oxygen` for the Asus Xonar cards and their
relatives. All built in, because a codec driver that is a module is asked
for with `request_module()`, which needs a `modprobe` program. Left out:
the DSP drivers of recent Intel and AMD laptops (SOF, AVS, ACP), which
need firmware files; without any of them the kernel's own table gives
every Intel HD Audio controller to `snd-hda-intel`
(`sound/hda/core/intel-dsp-config.c`), which then drives the codec for
speakers and headphones but not the laptop's digital microphones. Also
left out: the amplifier chips some laptops since about 2021 have beside
the codec on I2C or SPI (Cirrus CS35L41, TI TAS2781...); such a laptop's
speakers stay silent and its headphone socket works (assumed).

The HD Audio driver has no power saving for codec or controller, so there
is no click or delay when a sound starts after silence. Until 2026-10-25
that was because the kernel had no power management at all; since then it
has (`CONFIG_PM`, for gma500), and the driver's default is set to 0
(`SND_HDA_POWER_SAVE_DEFAULT`): its `power_save` parameter exists now, and
is 0. *Read it.*

**Which card, which output.** `soundinit` first waits until every sound
device that a driver has taken (PCI functions of class 0x0401 and 0x0403,
USB interfaces of the audio class) has become a card, at most 8 seconds
(`amithlon.sound_wait=N`): an HD Audio card registers a moment after its
driver has started, when the codecs have answered. A machine with a USB
bus is given until 2.5 s after the kernel's start in any case, because
nothing says when the kernel has seen every USB device; on a real machine
that time has usually passed while `/init` waited for the stick. *Ran it:*
HD Audio cards were there at once or within half a second; the USB device on the
pc machine appeared 0.7 s after the kernel's start, after `soundinit`
would have looked.

It then asks each card for its outputs (the playback PCM devices), asks
each output whether it can do what the driver needs, and gives each a
score. The highest wins; among equals the lowest card and device number.

| Score | Output |
| --- | --- |
| 40 | Analog, on a card that reports a socket in use or has a fixed speaker, or that cannot report at all (AC97, old codecs, QEMU's) |
| 30 | A USB device |
| 25 | HDMI or DisplayPort with a monitor that takes sound connected |
| 20 | Analog with nothing plugged into any socket |
| 5 | Digital (S/PDIF) |
| 2 | HDMI or DisplayPort with nothing connected |
| 0 (never chosen) | An output that cannot play 16-bit stereo by itself |

The state of the sockets comes from the controls named "... Jack" that the
HD Audio driver keeps for each one ("Headphone Jack", "Line Out Jack",
"Speaker Phantom Jack" for a laptop's speakers, "HDMI/DP,pcm=3 Jack").
What an output can do is asked with the request ALSA programs use
(`SNDRV_PCM_IOCTL_HW_REFINE`) for 16-bit little-endian stereo with a
mapped buffer, first at 44100 Hz and then at any rate. This matters
because of the "direct" setting above: with it the OSS emulation converts
nothing, so a card that only does 32 bits or 18 channels (a studio
interface) cannot be used at all, and `soundinit` must not choose it only
because it is card 0.

`amithlon.sound=` on the kernel command line overrides the choice:
`amithlon.sound=1` takes card 1 and its best output, `amithlon.sound=1,3`
card 1 and PCM device 3 (taken on trust, also when the question above was
answered with no), `analog`, `usb`, `hdmi` or `digital` prefer that kind,
`off` gives the Amiga no card. The numbers are the ones in the log. The
chosen output becomes `/dev/dsp0`: `soundinit` loads `snd-pcm-oss` with
its parameter `dsp_map` saying which PCM device of the card is the OSS
dsp, and makes the nodes for that card. *Ran it:* with an AC97 card, an HD
Audio card and the USB device in one machine, the default took the AC97
card (card 0), `amithlon.sound=1` the HD Audio card through 14:19,
`amithlon.sound=usb` the USB device through 14:35, each played the tone;
`amithlon.sound=7` and `=hdmi` said that there was no such thing and chose
as usual; `off` left `AUDIO:` unopenable.

**The mixer.** ALSA starts every control of a card muted or at its lowest
and expects a program (`alsactl`) to restore a saved state. Nothing does
that here, and Amithlon's driver only sets "volume" and "pcm" (above), so
on a real codec the Speaker, Headphone, Front or Line Out stage would stay
switched off: silence with everything else right. `soundinit` therefore
goes through the chosen card's controls and switches on every one named
"... Playback Switch" and sets every "... Playback Volume" to 0 dB (found
from the control's own description of its scale; the highest setting if
it does not say), except those that play an input back into the output:
names with Mic, Line (but not Line Out), CD, Aux, Beep, PC Speaker, Phone
(but not Headphone), Video, Loopback, Sidetone, Monitor, Capture, Input,
Synth, Modem; and except switches that are an effect and right when off
(De-emphasis, Swap, Inversion, Loudness, Boost, 3D, Tone, EQ, Enhance,
Effect, Filter). The list is of what to leave alone, so that an output stage
with a name nobody thought of is switched on rather than left silent.
"Auto-Mute Mode" (what a plug in the headphone socket does to the
speakers) is left as the driver has it, which is "speakers off", and
printed.

**The volume.** The driver sets the card's main volume to full whenever
AHI opens it. On a real card that is 0 dB on the Master control: as loud
as the machine plays. `amithlon.volume=N` sets it instead: 100 is 0 dB and
each percent less is half a decibel, so 80 is 10 dB below full. `soundinit`
applies that to the Master control (to each output stage on a card without
a Master, to PCM on a card with nothing else), and the supervisor then
keeps the driver's own two volume requests from the card. A stick built by
`mkusb.py` has `amithlon.volume=80` in its configuration files
(`mkusb.py --volume N`), because nobody knows what is connected to the
machine it will be put in; `boot.py` on the pc machine passes nothing, and
the Amiga sets the volume as it always did. *Ran it:* on QEMU's HD Audio
codec the output amplifier was at 64 of 0..74 (-10 dB) after a sound with
`amithlon.volume=80` and at 74 without; on AC97 Master was at -9 dB (its
steps are 1.5 dB) and PCM at 0 dB with the option, and without it PCM was
at +12 dB, where the driver's "100%" puts it. QEMU does not apply these
settings to what it records, so the effect was read from the codec's
registers (`xcat /proc/asound/card0/codec#0` on the Amiga), not heard.

One thing the driver does is left as it is: it turns up the OSS "line"
volume at start, which on a codec with an analog loop (most Realtek
codecs: "Line Playback Volume") plays the line input into the output. With
nothing connected to the line input that is silent (assumed).

**What the log says.** Every step is printed; on a stick the lines are in
`amithlon/log.txt`. *Ran it:* this is the hw machine with an AC97 card, an
HD Audio card and a USB device, started with `amithlon.sound=1`:

```
soundinit: 3 sound devices with a driver (2 PCI, 1 USB), 3 cards after 260 ms
soundinit: card 0: Intel 82801AA-ICH with STAC9700,83,84 at irq 20 (driver ICH)
soundinit: card 0: chips: SigmaTel STAC9700,83,84 AC97a:83847600
soundinit: card 0 device 0: output "Intel 82801AA-ICH" (analog; 16-bit stereo at 44100 Hz)
soundinit: card 1: HDA Intel at 0x81010000 irq 28 (driver HDA-Intel)
soundinit: card 1: chips: QEMU Generic HDA:1af40022,1af40022,00100101
soundinit: card 1: Line Phantom Jack: connected
soundinit: card 1: Line Out Phantom Jack: connected
soundinit: card 1 device 0: output "Generic Analog" (analog, a socket in use or a fixed speaker; 16-bit stereo at 44100 Hz)
soundinit: card 2: QEMU QEMU USB Audio at usb-0000:00:02.0-4.1, full speed (driver USB-Audio)
soundinit: card 2: chips: USB Mixer USB46f4:0002
soundinit: card 2 device 0: output "USB Audio" (usb; 16-bit stereo, but not at 44100 Hz: at 48000 to 48000 Hz)
soundinit: using card 1 device 0 (amithlon.sound is set)
soundinit: card 1: Master Playback Volume: 64 of 0..74 (-10.00 dB), was 0
soundinit: card 1: Master Playback Switch: on, was off
soundinit: card 1: amithlon.volume=80 sets the Master volume; the Amiga's own volume requests are not passed on
soundinit: /dev/dsp0 (14:19) is card 1 device 0, "Generic Analog": OSS direct mode, 8 fragments of 1024 bytes
```

On a real machine "chips:" names the codec ("Realtek ALC892") and its
vendor and device number, and there is a line for every socket and every
control that was changed.

## HD Audio through the OSS emulation

What Amithlon's driver does, point by point, on HD Audio. *Ran it* is
QEMU's emulation of the controller, which follows the same register
interface as a real one and is driven by the same kernel code; *read it*
is the kernel's `sound/hda/` and `sound/core/oss/`.

- **Format: 16-bit stereo.** Every HD Audio codec has it. *Ran it.*
- **Rate.** AHI is set to 44100 Hz. The analog side of nearly every codec
  plays at 44100 Hz natively, and so does QEMU's, so the question could
  not be put to an HD Audio codec; it was put to QEMU's USB sound device,
  which plays at 48000 Hz and nothing else. *Ran it:* in direct mode the
  driver's probing gets "maxfreq is 48000" and a minimum of 48000, it
  offers AHI that one rate, AHI mixes for 48000 Hz, and a 30 s signal
  plays in 30.0 s. Nothing is refused and nothing has to be configured.
  `soundinit` prints the case ("not at 44100 Hz: at 48000 to 48000 Hz").
  What it does to the sound was not measured: AHI then converts every
  sound from its own rate to the card's, and QEMU converted the recording
  back to 44100 Hz, so the comparison with the original had two rate
  conversions in it. Where this happens on real hardware: some USB
  devices, and HDMI to a monitor that only takes 48000 Hz.
- **Mapping the buffer.** Works as on AC97. *Ran it.* The HD Audio driver
  allocates its buffer when the layout is set; nothing is preallocated
  and nothing had to be configured.
- **The fragment layout.** *Read it.* The controller plays from a list of
  up to 256 buffer descriptors that covers the whole ring, written once
  when the card is prepared and not touched while it plays. There is
  nothing like the AC97 driver's rewriting of one entry per interrupt, and
  so no number of fragments that goes wrong. The driver wants fragment and
  buffer sizes that are multiples of 128 bytes, at least 2 and at most 32
  fragments. 8 fragments of 1024 bytes meet that, so the layout is the
  same on every card, and the driver's log says "size is 8192 (8 frags of
  size 1024)" on all three. *Ran it.*
- **The position the helper thread sees.** The thread sleeps in `poll`,
  which the card's interrupt at each fragment boundary ends, and counts
  whole fragments; the kernel reads the position from the controller's
  register (LPIB) or from the position buffer the controller keeps in
  memory, whichever the driver has chosen for the chip. *Ran it:* in QEMU
  the kernel printed "IRQ timing workaround is activated for card #0.
  Suggest a bigger bdl_pos_adj" at the first sound each time, which means
  an interrupt came before the position had reached the boundary and the
  driver from then on checks the position before it reports a fragment.
  The same message appears on some real controllers; it is harmless.
- **The delayed stop.** Works unchanged. *Ran it,* two sounds on each
  card: when the supervisor let the stop through, the kernel's position
  was 696 and 932 bytes short of the last byte the driver wrote on AC97
  and 880 and 916 bytes on HD Audio, 4 to 5 ms. What QEMU's HD Audio then
  does with the end is in the measurements below.

## The Amiga side

The CD's Workbench already has `ahi.device` 5.17, the AHI prefs program and
a preferences file that selects mode `0x00200001`, which belongs to the
direct-hardware driver `viaac97.audio`. The Amithlon 1.3 update
(`AmigaOS XL/Update/AmithlonUpdate131.lha`, an archive that contains
`InstallData.lha`) installed the Linux-backed driver simply by copying
`Devs/AHI/amithlon*.audio`, `Devs/AHI/amithlon.elf` and
`Devs/AudioModes/amithlon*` into `SYS:`; the mode is then chosen in the AHI
prefs program.

The setup CD does the same for card 1 and selects the mode. It is the one
CD that also installs the emulator patches and the network
([SETUP_AND_PATCHES](SETUP_AND_PATCHES.md)). On the CD's small Workbench it
needs the work disk formatted as `Work`, where the test tone goes; on an
installed AmigaOS 3.9 the tone is `SYS:tone.aiff` and no second disk is
needed:

```sh
cd runtime
python3 mksetupcd.py
python3 boot.py --iso build/setup.iso
#   in an Amiga Shell:   execute CD0:install
python3 boot.py --sound sdl
#   with the normal CD again:   copy Work:tone.aiff AUDIO:
```

For sound the image holds the three driver files, an `ahi.prefs`, AHI's
`AUDIO:` handler and its mount entry from the AmigaOS XL CD, `xcat`
(Amithlon's tool for reading Linux files: `xcat /proc/asound/cards`), and
a 3 s test tone with 440 Hz on the left and 880 Hz on the right. The tone
is half a megabyte and on the CD's Workbench goes to the work disk;
everything else goes to the boot disk. `--sound` takes any QEMU audio backend, for example `sdl`,
`pipewire`, or `wav,path=FILE` to record.

**The preferences** set the music unit and device units 0 to 3 to
"Amithlon-1:16 bit stereo++" (`0x001C0001`) at 44100 Hz, with **2 channels**
a unit where the CD's file has 4. AHI lowers every sound by the number of
channels a unit has, so that all of them together cannot overflow. *Ran
it,* a stereo file through `AUDIO:` with `ahi.device` 5.17:

| Channels of the unit | Level of the recording | Bits of the card used |
| --- | --- | --- |
| 4 (as on the CD) | 1/8 | 13 |
| 2 | 1/4 | 14 |
| 1 | 1/2 | 15 |

The other switches do nothing for this: "master volume with clipping" left
the level at 1/8, and so did the "HiFi" mode `0x001C0007`.

**A newer `ahi.device`.** `mksetupcd.py` also puts `ahi.device` 6.7 (AHI
release 6.0, 2006) on the CD if it finds `BoingBags3&4.lha` next to the
Amithlon update (`--ahi FILE`, or `--ahi none`; it needs `7z`, because
`bsdtar` cannot read that archive). That is a later, unofficial update of
AmigaOS 3.9; it is not on the AmigaOS XL CD. `install` then replaces the
Workbench's 5.17 (5.19 on an installed AmigaOS 3.9 with BoingBag 2, which
was not measured separately), keeping it as `DEVS:ahi.device.orig`. The reason is
cause 1 below: 5.17 drops a sample frame at every buffer a player hands
over, 6.7 does not. With 6.7 the level is 1/2 with 2 channels. Amithlon's
driver, of 2002, works with it unchanged; the archive's own description
of AHI 6.7 lists rewritten "device-level replay code" among its changes.
*Ran it:* everything in the "after" columns below.

![AHI preferences with the Amithlon modes](images/sound-ahi-prefs.png)

## Measuring what a listener hears

`wavcheck.py` reports the level and the dominant frequency of a recording.
A 3 s tone passed that test while a listener called the sound "not very
clean", so there is a second tool, `runtime/soundtest.py` (needs numpy and
scipy):

```sh
python3 soundtest.py make build/soundtest.aiff            # 26 s, structured
python3 soundtest.py make --steady build/steady.aiff      # 30 s, no silence
python3 soundtest.py check build/soundtest.aiff RECORDING.wav
```

The structured signal has clicks, a steady tone, a sweep from 20 Hz to
20 kHz, a tone 40 dB down, a full-scale tone, tone bursts, synthetic music
and silences. The steady one is music and a sweep with no silence, so that
a missing or repeated stretch cannot hide in a pause. `check` goes through
the recording in blocks of 512 frames and finds for each the place in the
original it came from. It reports stretches that repeat or are skipped, to
the frame; blocks that match nothing; silence where the original has
sound; the level; what is left when the aligned original is subtracted;
how much is missing at the start and the end; and whether the faults sit
at a fixed spacing. Its exit status is 0 only for a recording without
fault. *Ran it* on recordings with faults put in by hand: a repeated
fragment, single frames removed every 8192, a dropout and a burst of noise
were all found.

Files reach the Amiga on a CD image (`xorriso -as mkisofs -R -U -o x.iso
DIR`, then `--iso x.iso`), and are best copied to `Work:` or `RAM:` before
they are played.

There are two ways to record, and they do not show the same things.

- `--sound wav,path=FILE`. QEMU's WAV backend clocks itself from the
  machine's clock and takes sound evenly. It shows everything that is
  wrong with the samples (level, lost frames, wrong fragments) and a mixer
  that is too late. It does not show what a backend that asks for sound in
  its own rhythm does.
- A real-time backend that makes no sound, captured inside QEMU:

  ```sh
  SDL_AUDIODRIVER=dummy python3 drive.py --sound sdl ... wait:22 shell \
      'hmp:wavcapture FILE.wav snd 44100 16 2' 'type:copy Work:steady.aiff AUDIO:' key:ret wait:34
  ```

  The SDL backend then runs as it does for a listener, with its own thread
  asking for 512 frames at a time, but SDL throws the sound away instead of
  playing it. Nothing on the host is configured and nothing is audible.
  Two limits: SDL's dummy driver runs about 6% fast (it sleeps whole
  milliseconds), and `wavcapture` records what QEMU hands to the backend,
  not what the host's sound server does with it afterwards. `wavcapture`
  is deprecated in QEMU 10.2 and later.

Neither is the same as listening. What a real SDL, PipeWire or PulseAudio
backend adds (the host's own buffer, a step other than 512 frames) was not
measured.

## What was measured

*Ran it, all of it:* KVM on a host with kernel 7.2.7, QEMU 11.1.1, one
virtual CPU, starting from a fresh copy of the CD's boot disk with the
setup CD's install. "Before" is commit `9a1e17b` (3 fragments of 4096
bytes, `ahi.device` 5.17, 4 channels); "after" is the state merged as
`f192fc5`, which is what the tree has now, with `ahi.device` 6.7. Other virtual machines and at times a kernel build were
running on the same host; the host's load is noted where it mattered.

| What | Before | After |
| --- | --- | --- |
| Sample frames lost, structured signal through `AUDIO:` (WAV backend) | 132 in 24.6 s: the first frame of every buffer of 8192 frames, 5.4 a second | 0 (still 132 with `ahi.device` 5.17) |
| The same file handed to `ahi.device` as one request | 0 | 0 |
| Level | 1/8 | 1/2 (1/4 with 5.17) |
| A fragment out of place 0.743 s after the start (real-time backend) | 23 ms, in each of 17 recordings | none in 34 recordings |
| Further fragments out of place while the Amiga was busy | one in 3 of 10 recordings | none in 23 |
| The whole buffer repeated (the driver more than a buffer late) | none in 10 | once, 46 ms, in 1 of 23 |
| Missing at the start of a sound (real-time backend) | 46 ms; 23 ms when sounds follow each other | 12 ms |
| Missing at the end of a 30 s sound | 69 ms | 11 ms |
| A 3 s tone twelve times in a row | 2.90 s each | 2.97 s each |
| An 80 ms beep, played six times | not heard at all | heard for 58 ms, then 46 ms each |
| Difference between recording and original, apart from the level | none: every sample is the original's, rounded down to 13 bits | none: within 1.5 steps of 65536 |
| DC offset; sound in the silences | none; none | none; none |

"While the Amiga was busy" means, during the 30 s of the steady signal: a
script copying 5 MB files between the CD, `RAM:` and `Work:` and listing
the system disk in a Shell whose text scrolls, with a window being dragged
by the mouse. Seven of the 23 "after" recordings were made on a 1280x1024
screen in 32 bits, where the presenter converts 5 MB for each of its 30
pictures a second; a 68k program in a tight loop for 20 s was tried too.
Apart from the faults in the table none of it changed the sound, before or
after. The one repeat of the whole buffer (at 640x480 with `ahi.device`
6.7; six more recordings of the same kind had none) means that the driver
wrote nothing for more than 46 ms once. Why was not found; other virtual
machines were running on the host.

**Buffer layouts**, steady signal, real-time backend, the Amiga busy as
above, two recordings each; "out of place" counts fragments other than at
the start:

| Fragments x bytes | Buffer | Result |
| --- | --- | --- |
| 3 x 512 (the driver's own) | 9 ms | a tone with holes, 3 s played in 4.9 s (WAV backend, earlier measurement) |
| 3 x 4096 (before) | 70 ms | 23 ms out of place at 0.743 s in both, one more in one |
| 4 x 4096, 8 x 2048 | 93 ms | no fault |
| 4 x 2048, 8 x 1024, 16 x 512 | 46 ms | no fault |
| 4 x 1024, 8 x 512 | 23 ms | no fault in these; 4 x 1024 repeated its whole buffer once in an earlier recording |

**How late the driver gets.** To see how much room 46 ms leave, the buffer
was made smaller than QEMU normally allows by setting QEMU's audio timer to
1 ms (`--sound wav,timer-period=1000,path=FILE`) and playing on the
1280x1024 32-bit screen with the Amiga busy as above:

| Fragments x bytes | Buffer | Result in 30 s |
| --- | --- | --- |
| 8 x 512 | 23 ms | no fault |
| 8 x 256 | 11.6 ms | no fault |
| 4 x 256 | 5.8 ms | one fragment late once (5.8 ms repeated) |

So from the card's interrupt to the fragment being written, through the
helper thread, signal 63, the supervisor's stop for that signal, the
emulator and AHI's mixer, it took less than about 4 ms throughout and
longer once in 30 s, on one virtual CPU shared with the presenter. The
supervisor's stops for signals 63 and 32, the single CPU and the presenter
are therefore not what limits the sound; the 46 ms are needed for QEMU's
steps, not for the port.

**HD Audio and USB sound in QEMU, next to AC97.** *Ran it, all of it,*
2026-10-11, with the image this document describes: KVM, QEMU 11.1.1, two
virtual CPUs unless noted, the Amiga idle, `ahi.device` 6.7, the 30 s
steady signal and the 26 s structured one of `soundtest.py`, copied to
`RAM:` and played with `copy ... AUDIO:`. "HD Audio" is `--sound-card hda`
on the pc machine and the default `ich9-hda` of the hw machine (four
virtual CPUs, UEFI, `amithlon.volume=80`), which gave the same figures.

| What | AC97 | HD Audio |
| --- | --- | --- |
| Structured signal, WAV backend: blocks that match the original | 1869 of 1869 | 1869 of 1869 (pc and hw machine) |
| Steady signal: stretches repeated, skipped or out of place | none (1 WAV, 1 real-time recording) | none (3 WAV, 6 real-time recordings; codecs `hda-duplex`, `hda-micro`, `hda-output`; one with a single virtual CPU) |
| Level; difference from the original apart from the level | 1/2; within 1.5 steps of 65536 | the same |
| Missing at the start, WAV backend | 23.2 ms | 6.0 ms |
| Missing at the start, real-time backend | 11.6 ms | 6.0 to 6.1 ms |
| Missing at the end, WAV backend | 31.4 ms | 58.7 to 63.4 ms |
| Missing at the end, real-time backend | 11.4 ms | 46.2 to 48.8 ms |
| Kernel messages | none | "IRQ timing workaround is activated" once a start (above) |

The start is better on HD Audio because QEMU's HD Audio takes sound from
the guest every millisecond, not in steps of 10 ms: the driver's first
fill (cause 4 below) then costs one fragment, 5.8 ms, which is what a real
card would cost too.

The end is worse, and that is QEMU's. *Ran it:* the kernel's position at
the stop is as close to the end on HD Audio as on AC97 (4 to 5 ms, above),
so the card has taken all but that from the ring. *Read it* (QEMU's
`hw/audio/hda-codec.c`, in its current source, not the 11.1.1 that ran):
the emulated codec copies what it takes into a buffer of its own of 8192
bytes, 46 ms, and hands it to the audio backend from there; when the
stream stops it stops its timer and the backend's voice and leaves what
is in that buffer where it is, and the next start empties it. So 40 to 58
ms that the card has "played" never reach the recording, or a listener.
A real controller has a queue of this kind too, but of about a
millisecond (assumed, from the FIFO sizes the controllers report). A USB
sound device has a longer one, on real hardware as well: the position
counts what has been handed to the USB controller, some milliseconds
before it is heard. The remedy for both would be to let the card run on
over silence for the length of the queue before the stop; it is not done,
because it would lengthen the pause of the whole Amiga at the end of
every sound by as much.

QEMU's USB sound device (`--sound-card usb`), which plays at 48000 Hz
only: the 30 s steady signal played in 30.0 s, at 0.47 of the original's
level, with 5.1 ms missing at the start and 29.7 ms at the end. The
comparison found 2325 of 2581 blocks matching and 56 small jumps (single
frames, and pairs of 10 or 11 frames skipped and repeated). With two rate
conversions between original and recording, AHI's to 48000 Hz and QEMU's
back to 44100 Hz, that says nothing either way about faults of the kind
the tool looks for; it was not followed up.

Not repeated on HD Audio: the load tests (a busy Amiga, a large screen),
the table of buffer layouts and the test with a 1 ms audio timer. They
measured the path from the card's interrupt to AHI's mixer, which is the
same on every card.

## What QEMU's HD Audio cannot show

QEMU's codec is one output with one volume control, no sockets that
report, and a controller that never misbehaves. In order of how likely
each is to leave a real machine silent or sounding wrong (*assumed*, from
how the Linux driver is known to behave; none of it could be run):

1. **The mixer of a real codec.** A Realtek codec has ten to forty
   playback controls (Master, Headphone, Speaker, Front, Surround, Center,
   LFE, Line Out, PCM, Bass Speaker, ...) where QEMU's has two.
   `soundinit` switches on by rule, not by a list of codecs, and the rule
   was checked by eye against the control names of the cards of one real
   machine (the development host, read with `amixer`, not booted: the
   mainboard's HD Audio codec with 45 controls, an ATI HDMI card, a Xonar
   STX). That found one switch the rule would have turned on wrongly, the
   Xonar's "De-emphasis Playback Switch", which is why effects are on the
   list of names to leave alone. A control that must be on and does not
   end in "Playback Switch", or an output stage whose name contains one
   of the listed words, stays off; an effect with a name not on the list
   is switched on. The log shows every control that was set.
2. **Which output gets chosen.** Sockets that report, a laptop's speaker,
   several cards with several outputs each: the scoring ran only on cards
   that report nothing or "connected". A wrong choice is silence from the
   speakers one is listening to; the log lists every card and output, and
   `amithlon.sound=` takes any of them.
3. **Laptops newer than about 2019.** Digital microphones do not work
   (they need the DSP driver). Speakers driven by a separate amplifier
   chip do not work. Whether `snd-hda-intel` alone gives sound on a
   machine built for the DSP driver was only read in the kernel's source.
4. **HDMI and DisplayPort.** The graphics card's own driver has to switch
   sound on in the picture signal. Where the firmware's picture is all
   there is, that does not happen, and the outputs are almost certainly
   silent. They are listed and can be chosen, and are never chosen by
   default unless one reports a monitor. With i915 or amdgpu loaded
   (`coreinit`) they may play; not tried. An Intel HD Audio controller
   whose only codec is the HDMI one becomes no card at all at first,
   because that codec needs i915, which comes after the sound
   (`snd_hda_core.gpu_bind=0`); once i915 has the screen `coreinit`
   gives it to its driver again and `soundinit` chooses once more
   (2026-10-19, for an Intel NUC 11; not yet tried on it). The HDMI
   outputs of an NVIDIA card report a monitor only once `nouveau` has
   the screen; then `coreinit` unloads the OSS emulation and `soundinit`
   chooses once more as well (2026-10-20, docs/REAL_HARDWARE.md
   section 21; not yet tried on a real card).
5. **Auto-mute.** With headphones plugged in, the speakers are off; with
   them pulled out while the system runs, the driver switches back by
   itself. Not run. If a socket wrongly reports a plug, the speakers stay
   silent.
6. **A codec that does not play at 44100 Hz** then plays at 48000 Hz,
   with AHI converting; rare for analog outputs.
7. **Position reporting of real controllers.** Some report their position
   late or in steps (the driver has per-chip corrections). The helper
   thread only counts whole fragments, so this should cost nothing but a
   later start of a fill; a controller whose interrupts come in pairs
   would show as the 46 ms buffer repeating.
8. **Clicks.** Codecs click when their amplifiers are switched; with no
   power saving the amplifiers stay on from boot, but the stream is
   opened and closed for every sound, and what a real codec does at that
   moment is not known.
9. **The level.** `amithlon.volume=80` is 10 dB below the codec's full
   output. Whether that is loud or quiet depends on what is connected.
10. **The line input played back** (above): a hum if something is
    connected to it.
11. **The Xonar cards** and every codec driver other than the generic one:
    built, never run.

## Causes

1. **A sample frame lost at every buffer: `ahi.device` 5.17.** *Ran it.*
   Played through `AUDIO:`, the recording lacks one frame every 8192
   frames, the handler's buffer. A 68k program written for this test
   (`runtime/amiga/ahiplay.s`; it hands the file to `ahi.device` with
   `CMD_WRITE`) gives the same
   recording, bit for bit, when it sends buffers of 8192 frames each
   linked to the one before, which is the double buffering the AHI
   documentation prescribes; and a recording without a single wrong sample
   when it sends the whole file as one request. The frame that is missing
   is the first of each buffer. Linux, QEMU and Amithlon's driver cannot
   tell where one request ends, so the fault is in `ahi.device`. 5.19 from
   the CD's `AOSXL-Update1` does the same; 6.7 does not. In a steady tone
   it is a tick 5 times a second (in a 1 kHz tone a jump of 14% of its
   amplitude). *Assumed:* in dense music it is hard to hear, and it is what
   made the 3 s test tone "not very clean".
2. **A fragment out of place: three fragments and the card's list of 32**
   (above). *Read it and ran it.* Ours: the layout was this port's choice
   within what the driver asked for.
3. **The end cut off: the driver stops the card a buffer early** (above).
   *Read it and ran it.* The original driver's, made audible by the buffer
   QEMU needs.
4. **The start cut off: the driver fills the buffer for the first time
   when the card reports its first fragment as played, and QEMU's first
   step is two fragments.** *Read it:* `trigger` in `amithlon.elf` sets
   the count of free fragments to the size of the ring and starts the card;
   the count goes up by one with every report, and the driver logs "oha!"
   with the count when it is above half the ring, which it does at every
   start ("oha! 4" with 3 fragments). What the 68k half does with the count
   was not read; *assumed* from the recordings: it fills that many
   fragments, so the first report makes it write one more than the ring
   holds, over its own first fragment. The sound therefore begins at least
   one fragment in, on any card. *Ran it:* the recording begins with the
   silence of an unwritten ring and then with the sound 512 frames in,
   which is the 512 frames QEMU's SDL backend takes at once; one fragment
   of 1024 frames with the old layout and the WAV backend; and 0 to 3 ms
   with fragments of 64 frames and QEMU's audio timer at 1 ms. Holding the
   driver's start back for 3 ms, so that it could fill the buffer first,
   changed nothing, as this predicts. The original driver's, and QEMU's
   for the size.
5. **The level: AHI's headroom per channel** (above). *Ran it.*

Not causes, each tested: the supervisor's stops for signals 63 and 32, the
single virtual CPU, the presenter, a busy 68k CPU, disk and CD activity
(all in "How late the driver gets"); the granularity of the position that
OSS reports in direct mode (the helper thread only counts whole
fragments); AHI's HiFi mode and its clipping switch.

## What remains, and whose it is

- **One real sound card has played**, a laptop's Realtek ALC257, and was
  "perfect" by the owner's ear (2026-10-13). Everything else about HD
  Audio, USB sound and the choice of card and mixer settings is from
  QEMU; of the list "What QEMU's HD Audio cannot show" above that one
  start settled, for that one codec, the choice among several outputs and
  the mixer controls of a real codec. Sockets that report a plug, HDMI,
  USB devices, recording and every other codec are as open as before. The
  last two lines of that start's log are `ioctl: SNDCTL_DSP_SETTRIGGER:
  Broken pipe`, from Amithlon's driver; when they came and whether
  anything was heard then is not known.
- **The first 12 ms of every sound are missing** on QEMU's AC97 card
  (QEMU's SDL backend with SDL's dummy driver; 23 ms with the WAV
  backend), 6 ms on its HD Audio. *The original driver's way of starting,
  and QEMU's first step* (cause 4). A way to shorten it on our side was
  not found. On a real card it should be one fragment, 6 ms (assumed).
- **The last 11 ms of a sound are missing in QEMU's capture** on AC97 (30
  ms with the WAV backend) and the last 46 to 63 ms on QEMU's HD Audio,
  although the card's position says it has taken them.
  *QEMU's:* what it has taken from the card but not yet handed to the
  backend when the card is stopped is not captured. *Assumed*, not
  measured: the same is lost for a listener. On a real HD Audio card the
  end should lack the 4 to 6 ms the wait leaves and about a millisecond
  of the controller's queue; on a real USB device more (assumed; above).
  Of a sound shorter than the
  buffer more is lost, because the wait at the end stops a whole step of
  the card early: an 80 ms beep is heard for 46 to 58 ms.
- **Once in 23 recordings with the Amiga busy, 46 ms were repeated**
  (above). *Not attributed.*
- **The Amiga stands still for up to 46 ms when a sound ends** (the wait
  described above). *Ours*, the price of the complete ending.
- **Every sound is 46 ms late**, the length of the buffer. *The driver's
  design; the length is QEMU's need.*
- **A starved virtual CPU repeats the buffer.** *Ran it,* by accident: one
  recording made while a kernel was being compiled on the host (load 34 on
  20 processors) has 51 repeats of 46 ms in 15 s. QEMU goes on taking sound
  while the virtual CPU does not run. *The host's.* A longer buffer in
  `sound_init.c` (16 x 1024) would stand twice the delay.
- **Without `BoingBags3&4.lha`** the Workbench keeps `ahi.device` 5.17 and
  the lost frames of cause 1. `copy FILE AUDIO:BUFFER/N` with N at least
  the size of the file in bytes then plays it as one request, without them.
- **What a real audio backend adds was not measured** (above).
- **Sound over HDMI or DisplayPort** has not been heard (item 4 above).
  The amplifier chips and digital microphones of recent laptops, and the
  DSP drivers (SOF), are not there.
- **The Amiga's own volume setting does nothing when `amithlon.volume` is
  given** (it is on a stick): AHI's output volume for the mode then moves
  no control. A program's own volume in AHI works as before.
- Recording (the driver is full duplex and maps a capture buffer too) was
  not tried; QEMU's WAV backend has no input. `soundinit` does nothing to
  the capture controls of a card.
- A sound card plugged in after the start is not seen, and one that takes
  longer to appear than `soundinit` waits is not either.
- Only card 1 (`amithlon.audio`); `amithlon2.audio` to `amithlon4.audio`
  are not installed and `/dev/dsp1`… do not exist.
- **Not tried:** the AHI prefs "test" function, any real player
  (AmigaAMP and MP3 files are on the CD), and system beeps. Mixing rates
  other than 44100 Hz in the AHI preferences. Sounds longer than 30 s.
- QEMU prints "audio: Can not open `ac97.pi'" lines with the WAV backend
  ("Can not open `adc'" with HD Audio), because that backend cannot
  record. They are harmless.

## Programs that play through Paula

Amithlon has no Paula, so a program that plays through `audio.device` or
the chip's registers is silent; it is told that its sounds were played
(*ran it*: `tests/warp3d/paula_tone.c`). The CD has a replacement by
Bernd Meyer, `AMIthlon/Extras/puhderbaer`: `baer` takes over the
registers and plays through AHI. The setup CD installs it as a command:

    Paula          before the program
    Paula OFF      afterwards

While it is on it has the sound card, and programs that play through AHI
themselves are silent. A program that can use AHI does not need it:
BlitzQuake plays with `-ahi`. By hand, in a drawer with `baer` and
`puh.elf`: `Stack 100000`, `Run >NIL: baer 0x1c0001 44100`; it ends with
Ctrl-C (`Break`).

**Switch it on for speed too.** Without it the emulator still keeps time for
the silent channels: at the end of each sample it sets a timer for the next
(length x period, `sound_start_channel`). Music players park a channel whose
sample has ended on a loop of one word, as on an Amiga, and then that is
thousands of timer interrupts a second for each channel, each a signal to the
emulator. *Ran it, 2027-01-01, in QEMU:* the demo Zillement (P61 player) had
two channels at length 1 and periods 381 and 360, which asks for 9,600 a
second; the emulator managed about 1,800 to 2,800 and had no time left for the
demo. With `baer` the registers never reach the emulator, and there were 21 a
second, as on an idle Workbench. What it costs on a real PC was not measured.

The CD's version had two faults, both mended here:

- **All four channels were on the right.** `runtime/baer_fix.py` puts 0 and
  3 on the left, as on an Amiga.
- **Channels stayed silent, at random.** `audio.device` starts a channel at
  volume 0 and sets the real volume in the channel's first interrupt. Paula
  raises that at once; the CD's `puh.elf` did when AHI began to play the
  sound. Quake III puts its own interrupt in the place of channel 0's
  directly after the start, and when it was first, the volume stayed 0.
  `runtime/amiga/puh_x86.c`, made from the CD's `puh.c` (GPL, version 2 or
  later), raises the interrupt when the DMA is switched on.

*Ran it, 2026-12-30, in QEMU, from the recording:* Quake III's steps in a
small program lost the left side in 6 of 12 starts with the CD's `puh.elf`
and in none of 12 with ours; each channel alone, and two at once, come out
on their own side; `Paula` and `Paula OFF` switch it. Quake III plays on
both sides (one run), and Logik! and UltraPunch, silent before, play their
music. In Quake III both versions of `puh.elf` also gave stretches at a
constant level (-8192), most of them while it loads; not looked into.

## What to listen for

In QEMU, `--sound-card hda` gives the HD Audio card in place of AC97; the
points below were written for AC97 and by measurement hold for both,
except that on QEMU's HD Audio the end of a sound is cut shorter (above).
On a real machine, [REAL_HARDWARE](REAL_HARDWARE.md) says what to check
first.

With `python3 boot.py --live --sound sdl` (the CD's Workbench), after
`execute CD0:install` from a current setup CD and a restart; on an
installed AmigaOS 3.9 the tone is `SYS:tone.aiff`:

1. `copy Work:tone.aiff AUDIO:` twice. Before: a steady ticking, 5 times a
   second, under the tone; a hiccup three quarters of a second in; an end
   that breaks off. Now: a plain tone, louder than before (4 times the
   amplitude), that fades out. If the ticking is still there,
   `version DEVS:ahi.device` says 5.17: the CD was built without
   `BoingBags3&4.lha`.
2. To hear the old faults for comparison: `copy DEVS:ahi.device.orig
   DEVS:ahi.device` and restart brings the ticking back;
   `copy Work:tone.aiff AUDIO:BUFFER/600000` then plays without it.
3. A short sound, such as the Workbench's error beep if it is set to a
   sample: before, sounds under about 0.1 s were not heard at all.
4. Music with the Amiga busy (drag windows, copy files, a high-resolution
   screen): no hiccups or repeats. If there are some, look at the host
   first: a busy host repeats 46 ms pieces.
5. What should still be wrong: the very first instant of a sound, a click
   or a hard attack, is missing.

## What was verified earlier

*Ran it,* with the first version of the sound support and not repeated in
full afterwards:

- `execute CD0:install`, restart, `xcat /proc/asound/cards` in the Amiga
  Shell prints "Intel 82801AA-ICH with STAC9700,83,84 at irq 10".
- The AHI prefs program lists the three Amithlon-1 modes, with mode ID
  `0x001C0001`, "Full duplex", driver `Devs:AHI/amithlon.audio`, version
  "amithlon.audio 4.0 (22.1.2002)" (screenshot above).
- Booting without `--sound` still reaches Workbench; the boot log says
  "soundinit: no sound card" (*ran it* again with the current image: the
  `boot` test). Playing the tone then ends with "Can't open AUDIO: for
  output".
