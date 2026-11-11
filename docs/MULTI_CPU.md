# More than one CPU, and the emulator's timer

The Amithlon emulator was written for a kernel that used one processor.
This document describes what it takes to run it on a machine with several:
what happens to its timer, why it is confined to one CPU, what it is told
about the processor's speed, and what was tested and measured. It is the
detail behind the section "CPUs and time" of
[ARCHITECTURE](ARCHITECTURE.md#39-cpus-and-time). A separate matter, a
processor whose counter runs faster than the 4.29 GHz the emulator can
hold, and the scaled counter the emulator is shown there, has its own
document: [CPU_FREQUENCY_LIMIT](CPU_FREQUENCY_LIMIT.md).

**State, 2026-10-11:** works under QEMU/KVM with 1, 2 and 4 virtual CPUs;
`runtime/regress.py --cpus N` repeats the tests. A virtual machine cannot
show most of what a real one can get wrong (last section). One real
machine has been tried since, once (2026-10-13): a laptop with 12 logical
processors whose firmware had left their time-stamp counters far apart,
the first of the cases of that section. Linux reported it (`Measured
3508140200 cycles TSC warp between CPUs, turning off TSC clock`) and the
module passed it on (`NOT synchronised between CPUs`); the emulator, on
CPU 0, saw one core's counter only, and the Amiga's clock was exact over
five minutes by the owner's stopwatch.

Statements are marked as in ARCHITECTURE: *ran*, *read* (here: the
emulator's disassembly and the kernel source), *assumed*.

The time-stamp counter (TSC) is a 64-bit register in every x86 processor
that counts up at a fixed rate; a program reads it with the `RDTSC`
instruction. Each CPU of a machine has its own.

## What was wrong

The original kernel used one CPU, and until this work was done so did the
virtual machine. With two or more, the emulator used to print `ioctl
failed!`, `Abort in line 2023 of file direct_access.c`, and start again, for
ever: the timer refused every deadline. Nothing else was wrong. Three
things were needed.

## The timer

The emulator asks the kernel for a signal when the counter reaches a value
it names ([ARCHITECTURE, The private kernel interface](ARCHITECTURE.md#23-the-private-kernel-interface)).
Such a deadline is a value of the counter that the emulator read with `RDTSC` on whichever CPU it was running;
`amithlon_compat` compares it with the counter of the CPU the kernel code
runs on. That is right when both are the same counter or counters that
agree, and the module now accepts a deadline in exactly these cases:

- there is one CPU;
- the kernel considers the counters of all CPUs synchronised. Its verdict
  is `check_tsc_unstable()`: it covers the checks at boot, the comparison
  made as each further CPU is started, and the clocksource watchdog, which
  goes on comparing the CPUs with each other while the system runs;
- the calling task can run on one CPU only. The kernel timer is started
  pinned to the CPU of the call, so its callback reads that same counter.

(On a counter too fast for the emulator, the emulator's `RDTSC` is
answered by the module with a scaled value. That is done on the CPU the
emulator is running on, from that CPU's counter, so the three cases hold
unchanged; a deadline is then a value of the scaled counter. Only if the
supervisor has to answer in the module's place does the value come from
another CPU, and the third case does not count then.
[CPU_FREQUENCY_LIMIT](CPU_FREQUENCY_LIMIT.md).)

Otherwise the call fails as before, and the kernel log says why once
(`amithlon_compat: timer refused: ...`). At load the module logs what it
found: `timer: 4 CPUs, time-stamp counter at 2998260 kHz, synchronised
between CPUs`. The locking needed no change: the modules already used
spinlocks and mutexes throughout, the fast page fault looks its
registration up under RCU, and the checks against `current` concern which
thread owns an interrupt channel, not which CPU it is on.

## One CPU for the emulator

The supervisor confines the emulator to one
CPU before it starts it (`sched_setaffinity`; every thread the emulator
creates inherits that), and says so: `supervisor: 4 CPUs; the emulator and
its threads run on CPU 0, Linux uses the others too`. The presenter, the
CD-ROM bridge, the supervisor itself and all kernel work stay free to use
any CPU. The reasons:

- The emulator's helper threads share its memory, and the program was
  compiled for one CPU. A statement such as `counter++` becomes a single
  instruction without a lock prefix, which no other thread can interrupt
  half-way on one CPU and which loses updates on two. Whether the emulator
  has such places was not established; on one CPU the question does not
  arise, because the threads interleave exactly as they did in 2001.
- It makes the timer independent of whether the counters agree (the third
  case above), which matters on real hardware and cannot be seen in QEMU.
- It costs nothing measurable (see "Measured").

The CPU is number 0; with 4 CPUs, CPU 3 measured the same. The kernel option `amithlon_cpu=N` chooses another,
and `amithlon_cpu=any` switches the confinement off for experiments; with
`boot.py`, `--append amithlon_cpu=any`.

## The frequency the emulator is told

The emulator learns the rate of the
counter from `/proc/cpuinfo`: it reads the whole file and keeps the *last*
`cpu MHz` line (`parse_proc_mhz`), multiplies by a million and keeps the
low 32 bits of the result. With one CPU and a 2.4 kernel that line was the
counter's rate. A modern kernel has a block per CPU, and its `cpu MHz` is
the frequency that core is running at just now, taken from the APERF/MPERF
registers or from cpufreq, with the boot-time measurement only as fallback.
Under KVM the fallback is what one sees, so every line is right; on a real
machine with turbo or frequency scaling the lines differ from the counter's
rate and from each other. Therefore `amithlon_compat` provides
`/proc/amithlon_cpuinfo`, with one processor and the rate the kernel
measured for the counter (`tsc_khz`, the number the module converts
deadlines back with), and `coreinit` mounts it over `/proc/cpuinfo`. To see
that this number is what sets the Amiga's clock, the file was made to
report twice the true rate, 5996.52 MHz: the emulator printed `ok - 1701.55
BogoMIPS` (5,996,520,000 modulo 2^32) and the Amiga's `date` advanced 109 s
while 62 s passed, which is 2998.26/1701.55. So a counter faster than
4294.967 MHz cannot be told to the emulator at all. If the module finds
one, it shows the emulator the counter shifted right by one bit and
reports half the rate here; which machines that concerns, how it is done
and what was tested is in [CPU_FREQUENCY_LIMIT](CPU_FREQUENCY_LIMIT.md).

## Tested

`regress.py` passes with `--cpus 1`, `2` and `4`, and with 4
CPUs and the emulator unconfined: the smoke test, sound and network
included, did not expose a fault in the emulator's threads running on
other CPUs. That is one five-minute run and proves little about races;
the confinement stays because it is free. With QEMU's software CPU
(`--accel tcg`) and 2 CPUs the Workbench comes up as well. To test counters that really disagree, a test
module (not in the tree) added ten seconds to the counter of CPU 1 of a
two-CPU machine started with `-cpu host,-tsc-adjust` (with that feature
present the kernel notices the write and undoes it). The kernel then
reported `Marking clocksource tsc unstable due to inter CPU skew` within
milliseconds; with the emulator confined to CPU 0 or to CPU 1 everything
worked, the Amiga's clock included; unconfined, the timer was refused with
the message above and the emulator went into its abort loop.

## Measured

On a host that was busy with other work, so differences of a
few percent mean nothing. The Amiga-side figures are ARexx's `time('e')`.
The presenter is the process that copies the Amiga's screen to the
graphics card
([ARCHITECTURE, Display and screen modes](ARCHITECTURE.md#34-display-and-screen-modes)).

| | 1 CPU | 2 CPUs | 4 CPUs | 4, unconfined |
| --- | --- | --- | --- | --- |
| Workbench on screen after power-on | 4.2 s | 4.2-4.4 s | 4.2 s | 4.2 s |
| Two million ARexx loop passes, 640x480 8-bit | 6.0, 6.0 s | 6.0, 5.8 s | 5.8, 5.7 s | 5.5, 5.9 s |
| The same at 800x600 16-bit | 6.8, 6.6, 6.6 s | 6.6, 6.9, 7.9 s | 6.3, 6.4, 6.5 s | 6.6, 6.3, 6.5 s |
| Presenter frames per second meanwhile, 800x600 16-bit | 27-28 | 29-30 | 29-30 | 29 |
| `copy` of a 19 MB file from CD to RAM: | 2.8 s | 2.9 s | 2.8 s (once 4.1) | 2.8 s |
| Amiga `date` over 61.8 s | 62 s | 62 s | 62 s | 62 s |

More CPUs make no difference a user would notice in these tests: the
presenter was not short of CPU time on one CPU either (30 frames a second
at 640x480, 27 to 28 at 800x600 16-bit), and the CPU-bound loop gains
perhaps 3 to 5 percent. Nothing got slower. Confining the emulator costs
nothing against leaving it free. Heavier work on the Linux side (a large
32-bit screen, sound and network at once) was not measured.

## An idle Amiga

*Measured 2026-10-13, in QEMU/KVM only. Read: the emulator's disassembly,
the original CD's boot menu, the kernel of 2001.*

**What was asked:** what does a Workbench with nothing running cost, and
does the emulator let the processor rest?

**What was found.** It did not, because this port told it not to. When
AmigaOS has nothing to run it halts its processor until the next
interrupt (the 68k `STOP` instruction), and the emulator then sleeps in
`sigsuspend()` until its next signal: that is in its code (the loop at
`0xb804fcf0`: block all signals, look once more for a pending interrupt,
sleep, unblock), and no entry of the original CD's boot menu switches it
off. The word `nosleep` on the kernel command line does: the emulator
reads the command line itself, and with that word it goes round the loop
without sleeping. Every command line of this port had it, taken over from
the first experiments with the original kernel, where it had been added
to get past a start that hung. The hang is real and has a narrower cure.
At its start the emulator measures its timer ten times: it asks for a
signal 30,000 to 300,000 counter cycles ahead (10 to 100 µs here) and
waits for it with `sigpause()`, without first looking whether the signal
has already come (`da_init_timer`, `0xb8121940`). The kernel of 2001
checked the deadline in its timer interrupt (`do_hiprec_timer` in
`arch/i386/kernel/time.c` of the published source), so the signal came
later; a high-resolution timer can fire before the emulator is in
`sigpause()`, and then nothing ever wakes it. The emulator has a second
word, `crusoe`, that makes it wait in a loop in exactly that place and
nowhere else (read: it is tested once, at `0xb8121949`). That is what the
command line has now. A start with neither word came up as well, once;
the race is there all the same.

**Measured.** Host: 20 hardware threads, busy with other work throughout
(load average 31 to 35), so a virtual CPU that wanted a whole processor
got 66 to 86% of one, and every figure has a few tenths of a percent of
noise. Each row is two periods of 30 s, begun 45 s after power-on; the
CD's Workbench, nothing started, no key or mouse movement. "Host" is the
processor time of QEMU's threads (`/proc/<pid>/task/*/stat`); "guest" is
what `/session` now writes into the log, from the scheduler's own
counters.

| Idle Workbench | Emulator (guest) | Its virtual CPU (host) | The other virtual CPUs (host) | CD bridge, presenter (guest) |
| --- | --- | --- | --- | --- |
| pc machine, 2 CPUs, 640x480 in 8 bits, **`nosleep`** (as it was) | 68 to 87% of a processor, all it was given | 71 to 86% | 4.6% | 1.1%, 0.2% |
| the same, **sleeping**, the CD bridge still looking for work 1000 times a second | 0.5% | 2.4% | 3.4 to 3.6% | 1.2%, 0.2% |
| the same, sleeping, the bridge at its slower pace (**as it is now**) | 0.5% | 1.3 to 1.5% | 0.8 to 1.1% | 0.2%, 0.3% |
| hw machine, 4 CPUs, 640x480 in 8 bits enlarged on a screen of 1920x1200, sleeping (bridge at 1000) | 0.5% | 1.1 to 1.8% | 0.1 to 3.8% each, 5% together | 1.2%, 0.2% |
| pc machine, the setup CD installed: TCP/IP stack up on a network card, sound driver loaded and silent, sleeping (bridge slower, but not yet as slow as now) | 0.5% | 2.2 to 3.2% | 0.8 to 2.2% | 0.7%, 0.2% |
| pc machine, Workbench at 1920x1080 in 16 bits, sleeping (as it is now) | 0.5% | 3.1 to 3.4% | 1.4 to 1.7% | 0.2%, 2.7% |

Not measured: sound playing; a screen in 32 bits (the presenter's cost
goes with the bytes of the picture, so about twice the last row's 2.7%);
anything with the mouse moving.

QEMU's own thread took 2.1 to 2.4% in every row. So an idle Amiga went
from one whole processor to about a twentieth of one for the entire
virtual machine, QEMU's part included. In the guest the emulator's processor is idle 96% of the
time (`/proc/stat`), where it was idle 0 to 2%.

What still runs on an idle machine is this port's own housekeeping, none
of which waits for an event: the presenter compares the picture 30 times
a second (0.2% of a processor at 640x480), `/session` and the disk
flusher wake once a second, and the CD-ROM bridge looked for work a
thousand times a second, which made it the busiest process of an idle
machine once the emulator slept (1.2%). The bridge now looks 50 times a
second when it has had no work for a fifth of a second (0.2%; AmigaOS
asks the drive every few seconds whether its disc is still there). The emulator itself is
woken a few hundred times a second by its timer
([CPU_FREQUENCY_LIMIT](CPU_FREQUENCY_LIMIT.md#how-often-the-counter-is-read):
870 reads of the counter a second on an idle Workbench).

**What depended on the spinning.** One thing, found by reading: the rule
that paces keyboard bytes by the *running* time of the emulator's thread
([INPUT](INPUT.md#lost-keystrokes)) would have let an idle Amiga have a
byte every 30 ms. It now also accepts a thread that is asleep in the idle
wait. Whether keys are lost was then measured, because on this busy host
they are lost either way (a virtual CPU that is kept off the host's
processor for longer than the rule's 30 ms limit loses a key, and the
`typing` and `laptop` tests failed for it in both modes): 1800 characters
typed as bursts, each key down and up in the same instant, into `copy *
SYS:file`, the two modes in turn, host load 29 to 34.

| | Characters lost of 1800, run by run | In all |
| --- | --- | --- |
| sleeping | 1, 0, 2, 0, 4 | 7 of 9000 |
| `nosleep` | 3, 4, 4, 82 | 93 of 7200 |

The sleeping emulator loses fewer: a virtual CPU that asks for a few
percent of a processor is kept waiting less than one that asks for all of
it. On a host with nothing else to do neither loses any (*assumed* for
the sleeping one: this host was never idle while it was measured).
Timing did not change: the timer is the same
kernel timer and the Amiga's clock is the counter (test `counter`), and
sound is played by a thread of its own (tests `sound`, `hda`,
`usbsound`).

**What is not known.** Everything about a real machine: what the laptop
draws with the emulator asleep, whether waking from the processor's own
idle state (C1 as the stick is made) is heard in sound or felt in the
keyboard, and what the deeper states and the other governor would save.
A virtual machine has no sleep states and no power to read. The log of a
real start has the figures
([REAL_HARDWARE](REAL_HARDWARE.md#how-much-power-it-draws-the-session-lines-on-processors-and-power)).
`nosleep` on the command line is the way back.

## What a real machine can still get wrong

None of this can be seen in QEMU:

- *Counters that disagree, or stop in sleep states.* Covered by design, as
  tested above with an artificial skew, but only for a skew the kernel
  detects, and only that one experiment was made.
- *A counter whose rate changes with the CPU's frequency* (processors
  without `constant_tsc`, roughly before 2008). Whether or not the kernel
  calls it unstable, the confined emulator gets its timer, but its own
  arithmetic and the module's both assume a fixed rate, so its clock would
  drift. This is an assumption from reading the code. When this was first
  written the guest kernel had no frequency drivers at all; it now has
  `intel_pstate` and `amd_pstate` with the performance governor, added
  for real hardware so that the emulator's one thread can use turbo
  ([REAL_HARDWARE](REAL_HARDWARE.md)). Every processor those drivers
  support has a counter that does not follow the frequency (*assumed*);
  `intel_pstate=disable` or `amd_pstate=disable` on the kernel command
  line takes them out again.
- *A counter faster than 4294.967 MHz*, which some current desktop
  processors have: the emulator is shown it at half the rate. That works
  when forced on the 3 GHz counter here; it has never run where it is
  needed. See [CPU_FREQUENCY_LIMIT](CPU_FREQUENCY_LIMIT.md).
- *Two kinds of core.* The counter's rate is the same on both, so timing is
  not affected, but if CPU 0 is a slow core the emulator runs slowly;
  `amithlon_cpu=N` is the remedy. (On current processors with two kinds
  of core CPU 0 is as a rule a fast one; *assumed*.) Nothing chooses the fastest core
  automatically.
- *Hyper-threading.* The other thread of the emulator's core is an
  ordinary CPU to Linux, and work placed there slows the emulator down.
  Nothing keeps it free.
- *Interrupts.* Keyboard, mouse and device interrupts may be handled on
  any CPU and reach the emulator as signals across CPUs. That works here;
  the latency on real hardware was not measured.
- The guest kernel is built for at most 64 CPUs; any beyond that stay
  unused.
