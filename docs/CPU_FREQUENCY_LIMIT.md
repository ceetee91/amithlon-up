# The 4.29 GHz limit: CPU speed stored in 32 bits

The Amithlon emulator cannot be told that the processor's cycle counter runs
faster than 4,294,967,295 Hz. On such a processor the Amiga's clock and
every Amiga timer would run several times too fast. This project now gets
round that: when the counter is too fast, the emulator is shown a slower
one, the real counter divided by two, and everything that connects the
emulator's counter with real time is scaled to match. On a slower counter
nothing is changed.

**State, 2026-10-11:** built and tested as far as a 3.0 GHz machine allows.
With the scaling forced on, the Amiga's clock keeps time and the whole
regression passes. That the scaling switches itself on is tested by telling
the kernel a false rate. **No machine with a counter above the limit has
been tried, and none could be imitated here** (section "A real fast counter
could not be had"). It is the detail behind one paragraph of the section
"CPUs and time" of [ARCHITECTURE](ARCHITECTURE.md#39-cpus-and-time).

Status of each statement below, in the words of ARCHITECTURE's scheme:
**measured** means observed in a run here (*ran*), **read** means taken
from the emulator's disassembly or the kernel source, **assumed** means
neither.

## What the emulator does

The emulator keeps time with the processor's time-stamp counter (TSC), a
64-bit register that counts up at a fixed rate and is read with the `RDTSC`
instruction. To turn counter values into seconds it needs the counter's
rate, and it gets that rate once, at start, from Linux:

1. It reads `/proc/cpuinfo` and takes the number on the last `cpu MHz` line
   (function `parse_proc_mhz`). It reads the number as a decimal fraction
   (`strtod`), multiplies it by one million and converts the result to a
   64-bit integer. *Read.*
2. `parse_proc_mhz` returns that integer as a 32-bit value: only the low
   half leaves the function. *Read; confirmed by the measurement below.*

A 32-bit unsigned number holds at most 4,294,967,295. A rate above that
does not produce an error. The upper bits are simply lost, so the emulator
ends up with the true rate minus 4,294,967,296 (or minus a multiple of it):

| True counter rate | Rate the emulator believes | Amiga clock would run |
| --- | --- | --- |
| 3.0 GHz | 3.0 GHz | correctly |
| 4.2 GHz | 4.2 GHz | correctly |
| 4.5 GHz | 0.205 GHz | about 22 times too fast |
| 4.7 GHz | 0.405 GHz | about 12 times too fast |
| 5.0 GHz | 0.705 GHz | about 7 times too fast |

The right-hand column is the true rate divided by the believed one: the
emulator sees the counter advance by a real second's worth of cycles and
divides by a number that is far too small. The same wrong number is used
when it asks the kernel for a timer interrupt at a future counter value, so
Amiga timers (task switching, `Delay`, screen refresh, sound buffer timing)
would fire early by the same factor. That part is *read*, not measured.

In 2001 the fastest PC processors ran at about 2 GHz, so a 32-bit rate was a
reasonable choice then.

### Where the rate and the counter are used

*Read:* disassembly of `linuxrc` with its symbol list, and of the x86
objects the Amiga side loads into it. *Measured:* the reads counted at run
time, next section.

- **Only that one return value is 32 bits wide.** `da_init_timer` stores
  the rate as a 64-bit variable whose upper half it sets to zero, and
  derives the others from it, all 64 bits wide: the rate in MHz as a
  fixed-point number (`cpu_mhz_shifted`), the rate rounded to whole MHz
  (`cpu_mhz`), the cycles in a fiftieth of a second, and three divisors
  for the emulated CIA timers and the video position. Everything computed
  from them later is 64-bit arithmetic (`set_timer_rel_fn`, for example,
  multiplies seconds by the rate and adds microseconds times
  `cpu_mhz_shifted`). So the emulator has no second limit just above the
  first, and no trouble between 2.15 and 4.29 GHz, where a signed 32-bit
  number would have failed; 3.0 GHz is what it runs on here.
- **`RDTSC` is in the emulator's own code only.** The instruction occurs 51
  times, in 28 functions: the emulated CIA chips (23 places), the video
  position and vertical blank, the timer functions, the delay functions
  `mysleep` and `myusleep`, the log writer (every log line is stamped),
  the display code and the registers below. There is no `RDTSCP`. None of
  the x86 objects the setup installs contains the instruction (the nine
  patches, the sound driver's `amithlon.elf`, the network driver's
  `amithlon1_net.elf`, `xcat.elf`), and no read by code that the
  just-in-time compiler generated was seen (next section).
- **The sound driver uses the rate as a measure of the processor's
  speed.** `amithlon.elf` imports `cpu_mhz` and sizes its buffering by
  it when it opens the sound device: 2,097,152 divided by the MHz figure,
  but not less than 1024, and a lower bound that rises in steps below 800
  MHz. Above 2048 MHz the result is always 1024. A fast counter halved is
  still above that, so the remedy does not change the driver's choice on
  the machines it is for. Forced on a 3 GHz machine it does: the driver
  sees 1499 MHz and computes 1399 where it had 1024.
- **AmigaOS programs can read both.** The registers at `0xdff180` to
  `0xdff18c` return the counter (`extended_lget_fn` executes `RDTSC`) and
  the stored rate, each as two 32-bit halves, and `0xdff190`/`0xdff194`
  the time computed from them
  ([AMIGA_RUNTIME_CONTRACT](AMIGA_RUNTIME_CONTRACT.md)). Both come out of
  the emulator, so whatever the emulator is shown and told, a program on
  the Amiga side gets a counter and a rate that belong together.

### How often the counter is read

*Measured* with the module's own count (`amithlon.tsc_sites`, below), two
virtual CPUs, the CD's Workbench with the setup installed:

| What the Amiga is doing | Reads of the counter per second |
| --- | --- |
| Starting (first ten seconds) | 170,000 to 200,000 in all, 120,000 of them in `myusleep`, which waits by reading the counter in a loop |
| Idle Workbench | 870 |
| An ARexx loop running in compiled code | 880 |
| Playing sound through AHI | 1,300 |
| `ping` with 1400-byte packets, one a second | 1,000 |
| A program reading a CIA timer register in a loop | one per read: 340,000 a second untrapped |

Every read came from one of the 51 places in the emulator's own code (24
of them were seen); none from compiled code or a loaded object. A thousand
reads a second is little. The places that read much more are loops that
wait for time to pass, and a wait takes as long as it takes however slow
each read is.

## Evidence for the limit

On the development machine the counter runs at 2998.26 MHz. Before the
remedy existed, the file the emulator reads was changed to report twice
that, 5996.52 MHz:

- The emulator printed `ok - 1701.55 BogoMIPS`. 5,996,520,000 minus
  4,294,967,296 is 1,701,552,704: the reported figure with the upper bits
  gone. *Measured.*
- The Amiga's `date` advanced 109 seconds while 62 seconds passed. The true
  rate divided by the believed rate is 2998.26 / 1701.55 = 1.76, and 62
  × 1.76 = 109. *Measured.*

This shows both the truncation and that this one number drives the Amiga
clock. It was a false figure on a slow counter, not a real fast counter.

## Which machines are affected

What matters is the rate of the time-stamp counter, not the speed the
processor happens to be running at. On current x86 processors the counter
runs at a fixed rate close to the processor's nominal ("base") frequency
and does not follow turbo or power saving. *Assumed, and consistent with
the kernel source.* So:

- A processor whose base frequency is 4.2 GHz or lower is not affected even
  if it turbo-boosts to 5.5 GHz or more.
- A processor whose base frequency is above 4.29 GHz is. Recent high-end
  AMD desktop processors are in this group, with base frequencies of 4.3
  to 4.7 GHz. Most Intel desktop processors have base frequencies under
  4 GHz. *Assumed; check the specific model.*

To check a machine, look for the kernel's own measurement after boot:

```sh
sudo dmesg | grep -i 'tsc.*mhz'
```

A line such as `tsc: Refined TSC clocksource calibration: 2998.269 MHz`
gives the rate. Inside the Amithlon guest the module `amithlon_compat`
says what it found and did, in the kernel log:

```
amithlon_compat: the time-stamp counter runs at 4700000 kHz, more than the
emulator can hold; the emulator is shown it shifted right by 1, 2350000000
Hz, and its RDTSC is answered by the kernel
```

and the supervisor repeats the essence on the console (`supervisor: the
emulator sees the time-stamp counter shifted right by 1; its RDTSC is
answered by the kernel`). On a counter below the limit neither line
appears. In the virtual machine, boot with `--append loglevel=7` to see
kernel messages in `serial.log`. A machine started from the USB stick
keeps all kernel messages in `amithlon/log.txt` on the stick
([REAL_HARDWARE](REAL_HARDWARE.md)).

## The remedy: a slower counter for the emulator

The emulator does not read the real `/proc/cpuinfo` in this port. The
module provides `/proc/amithlon_cpuinfo`, with a single processor and the
counter's rate, and the boot stage `coreinit` mounts it over
`/proc/cpuinfo` ([MULTI_CPU](MULTI_CPU.md)). So the number the emulator is
told is ours. What it reads with `RDTSC` is not, and the rate of the real
counter cannot be changed. The emulator is therefore made to read another
counter: the real one shifted right by *s* bits, which runs at the real
rate divided by 2^s. Four things have to agree, and all four are in
`amithlon_compat` (`runtime/kernel/amithlon_compat/tsc.c`, `cpuinfo.c`,
`main.c`):

| Where the emulator's counter meets real time | What is done |
| --- | --- |
| The values it reads | `RDTSC` is made to fault in the emulator's tasks and is answered with the real counter shifted right by *s* |
| The rate it is told | `/proc/amithlon_cpuinfo` gives the real rate divided by 2^s, to the hertz (the emulator reads the decimal places) |
| The deadlines it sets (`AMITHLON_SET_TIMER` on `/dev/irq31`) | The module takes them as values of the shifted counter: it compares them with the shifted counter and multiplies the distance by 2^s before converting it to nanoseconds |
| The rule by which a deadline is accepted on a machine with several CPUs ([MULTI_CPU](MULTI_CPU.md)) | Unchanged: the answer to `RDTSC` is computed on the CPU the emulator is running on, from that CPU's counter, exactly where the instruction would have read it |

What the emulator passes on to AmigaOS, and what the sound driver reads,
follows from the first two.

*s* is 0, and nothing at all is done, unless the kernel's rate for the
counter (`tsc_khz`) is above 4,294,967 kHz. Then it is the smallest shift
that brings the rate under the limit: 1 for any counter up to 8.59 GHz,
which leaves the emulator a rate between 2.15 and 4.29 GHz.

### Making `RDTSC` fault, and answering it

Linux can switch the instruction off for a task:
`prctl(PR_SET_TSC, PR_TSC_SIGSEGV)` sets a processor flag (CR4.TSD) while
that task runs, and `RDTSC` then raises a general protection fault, which
the kernel turns into `SIGSEGV`. The supervisor makes the call in the
process that becomes the emulator, if `/proc/amithlon_tsc` says the module
wants it (`runtime/userspace/supervisor/tsc.h`). The setting survives
`execve` and is inherited by every process and thread the emulator
creates. *Measured:* the reads in the emulator's start-up code
(`machdep_init`, `da_init_timer`) are among those counted, and sound and
network, whose drivers run threads of their own, work.

The fault depends on nothing but the instruction, so it catches every
read, wherever the code is: the emulator, a patch, a driver's x86 half,
compiled code. That is why this route was taken and not a replacement of
the emulator's arithmetic (below).

**In the kernel.** A module cannot register a handler for that fault. It
attaches, through ftrace, to `fixup_vdso_exception()`, a function the
kernel's handler calls for every fault of user code before it sends a
signal; if the function answers "true", the handler returns without one.
For a general protection fault of a task that has its counter switched
off, the call is redirected to the module's `tsc_fixup()`, which reads the
two bytes at the faulting address, and for `RDTSC` (or `RDTSCP`) puts the
shifted counter into EDX:EAX, steps over the instruction and answers
"true". Anything else gets "false" and the signal it would have got. No
signal is ever generated for a read, so the emulator's signal handlers and
masks do not come into it. This is the same technique as the fast page
fault's ([ARCHITECTURE, The private kernel interface](ARCHITECTURE.md#23-the-private-kernel-interface)),
and has the same weakness: it depends on an internal function of Linux 7.2,
its arguments and its place in `exc_general_protection()`, and must be
checked against any other kernel version.

**In the supervisor, if the module cannot attach.** Then every read stops
the emulator with `SIGSEGV`, and the supervisor, which sees all the
emulator's signals anyway, recognises the instruction, sets the registers
and drops the signal, as it does for the two I/O ports of the PS/2
controller. This path was built so that a kernel the hook does not fit
gives a slow clock source, not a wrong clock. It is the weaker one:

- It is four times as slow for each read (below).
- A fault in a task that has `SIGSEGV` blocked makes the kernel remove the
  task's `SIGSEGV` handler, which the emulator's compiler needs. The
  emulator's handlers run with every signal blocked, and its `SIGSEGV`
  handler writes a log line, which reads the counter. *Measured:* the
  first version of this path lost the emulator half a second into the
  Amiga's start (`supervisor: a task of the emulator was ended by signal
  11`). The supervisor now takes `SIGSEGV` out of the mask of every
  handler the emulator installs (as it already did for the PS/2 ports) and
  installs the `SIGSEGV` handler with `SA_NODEFER`. Code that blocks
  `SIGSEGV` by other means and then reads the counter would still break
  it; none was met.
- The value comes from the counter of the CPU the supervisor runs on, so
  on a machine whose CPUs' counters disagree the module refuses the timer
  in this mode even to a confined emulator.

### Why not the other candidates

- **Replacing the emulator's arithmetic with a patch object**
  ([SETUP_AND_PATCHES](SETUP_AND_PATCHES.md)). Because only the return
  value of `parse_proc_mhz` is narrow and all the variables are 64 bits
  wide, a patch could in principle store the true rate in them. But
  patches are loaded by `AmithlonSetup` from the Amiga's
  startup-sequence: by then the emulator has taken the rate, measured its
  timer and run the Amiga's start on the wrong clock. They are loaded
  only on a boot disk that has the setup installed, so the CD's own
  Workbench and a fresh installation would still run fast. And the sound
  driver would see a figure it was never tried with. Not built.
- **Asking the supervisor first, the kernel never.** Possible, see above;
  slower and weaker than the hook, so it is the fallback only.

## In a virtual machine: a slower counter from the hypervisor

A processor with TSC scaling (`tsc_scaling` among the `vmx flags` of
`/proc/cpuinfo` on Intel, `tsc_scale` among the flags on AMD) can
give a KVM guest a counter of a chosen rate at no cost. `boot.py` uses
that: with KVM, if the host's counter is above the limit and the processor
can scale, the guest gets a counter at half the host's rate (`-cpu
host,tsc-frequency=HZ`), and says so. Half, because it is exact and puts
the rate where the remedy inside the guest would have put it. The host's
rate and its ability to scale are asked of KVM itself (`KVM_GET_TSC_KHZ`
on a throw-away virtual CPU, `KVM_CAP_TSC_CONTROL`), which is the number a
guest would be given and needs no privileges beyond `/dev/kvm`.
`--tsc-hz HZ` forces a rate, `--tsc-hz host` switches this off.

Nothing inside the guest has to know. If `boot.py` does not do it (no
scaling, `--tsc-hz host`, QEMU started some other way), the guest's kernel
sees the fast counter and the module scales it as on a real machine.

**None of this could be run**: the development machine's processor (Core
i7-6950X) has no TSC scaling, and its counter is below the limit. What
was established here:

- *Measured:* without TSC scaling QEMU 11.1 refuses any other rate and
  does not start (`TSC frequency mismatch between VM (4700000 kHz) and
  host (2998261 kHz), and TSC scaling unavailable`). `boot.py` therefore
  never passes a rate to such a processor; `--tsc-hz HZ` ends with an
  explanation there.
- *Read (KVM source), not run:* with scaling, the guest's kernel learns
  the scaled rate from KVM's paravirtual clock, so it calibrates to what
  it is given.

## Options

Kernel command line options, read by `coreinit` and passed to the module;
with `boot.py`, `--append`:

| Option | Meaning |
| --- | --- |
| `amithlon.tsc_shift=N` | Trap `RDTSC` and show the emulator the counter shifted right by N (0 to 8), whatever the counter's rate. 0 traps without scaling. For tests. |
| `amithlon.tsc_trap=supervisor` | Let the supervisor answer the faults even though the kernel could. For tests. |
| `amithlon.tsc_sites` | Count the reads by the address of the instruction. With trapping on, the kernel log gets the number of reads every ten seconds and the table every minute; `/proc/amithlon_tsc` has both. |

`/proc/amithlon_tsc` in the guest gives the counter's rate, the shift, the
rate the emulator is told, who answers (`off`, `kernel` or `supervisor`)
and the number of reads answered in the kernel.

## Tested

All on the development machine, counter at 2998.26 MHz, QEMU 11.1.1 with
KVM, guest kernel 7.2.7. The host was busy with other work throughout.

**With the scaling forced on** (`amithlon.tsc_shift=1`: the emulator is
told 1499.13 MHz and prints `ok - 1499.13 BogoMIPS`):

| | Not trapped | Shift 1, kernel answers | Shift 1, supervisor answers |
| --- | --- | --- | --- |
| Amiga `date` over 333.6 s of the host's clock | 334 s | 334 s | 334 s |
| `wait 20` in the Shell, three times, timed by the host | 20.0, 20.0, 20.0 s | 20.0, 20.1, 20.1 s | 20.4, 20.4, 20.3 s |

`date` is read to the second, the `wait` by watching the screen ten times
a second. The whole of `runtime/regress.py` passes with
`--append amithlon.tsc_shift=1` on both virtual machines (13 tests on the
default machine; 11 and two skipped, as always, on `--machine hw --cpus
4`), and so it does without. That covers sound (the test tone at 440 and
880 Hz), the network through Linux and through the Amiga's own NE2000
driver, Amiga resets, and an installed AmigaOS 3.9 with the nine patches.
With the supervisor answering (`amithlon.tsc_shift=1
amithlon.tsc_trap=supervisor`) the eleven tests that do not ask who
answers pass on the default machine too, in fifteen boots, none of which
lost the emulator or its `SIGSEGV` handler; that includes the machine on
which the supervisor also answers the PS/2 ports.

**Coming on by itself.** No counter above the limit was to be had (next
section), so the kernel was told one: `tsc_early_khz=4700000` makes Linux
take its 2998 MHz counter for a 4700 MHz one. The module found the rate
too high, chose a shift of 1 and told the emulator 2350 MHz, without any
option of ours. The Amiga's clock then has to be slow by the lie,
2998.26 / 4700: it counted 41 s in 64.4 s, predicted 41.1. This shows the
automatic part and, once more, that the number in that file is what the
Amiga's clock runs on. It does not show a fast counter.

The regression test `counter` repeats both: the forced shift with the
Amiga's clock against the host's over a minute, and the false 4.7 GHz with
the predicted slowness.

### What it costs

One read of the counter costs the emulator about 25 processor cycles
untrapped (*assumed*). Trapped, *measured* with an ARexx loop of a million
reads of a CIA timer register, each of which makes the emulator read the
counter once (the smallest of four runs each):

| | A million reads | Added per read |
| --- | --- | --- |
| Not trapped | 2.94 s | |
| Answered in the kernel | 6.06 s | 3.1 µs |
| Answered by the supervisor | 16.68 s | 13.7 µs |

At the 900 to 1,300 reads a second of normal use that is 0.3 to 0.4
percent of the emulator's CPU with the kernel answering and 1.2 to 1.8
percent with the supervisor. An ARexx loop of two million empty passes
took 2.82, 2.88 and 2.82 s in the three cases, on a host where the same
loop varied between 2.2 and 2.9 s from run to run: no effect that can be
told from noise. The recorded test tone is the same length and level with
and without (2.97 s, 440.0 and 880.0 Hz).

A program that reads a CIA timer or the video position in a tight loop,
which Amiga programs do in order to wait, gets through a half or a fifth
as many passes in the same time. It waits as long as before.

The 3.1 µs are a fault and its return in a KVM guest on a processor of
2016 with all the kernel's protections against speculative execution
switched on. On a real machine of the kind this is for it should be less
(*assumed*).

## A real fast counter could not be had

Three ways were tried to give the guest a counter above the limit on this
host. *All measured.*

- **KVM as QEMU uses it:** refused, as above; this processor cannot
  scale.
- **KVM's own way without scaling.** KVM can run a guest's counter faster
  than the host's by moving it forward at every entry into the guest.
  QEMU does not ask for that. A small preloaded library that made QEMU
  believe the processor could scale got the request through to KVM, which
  accepted it; the guest's counter went on at the host's rate all the
  same (the Amiga's clock, told 2350 MHz, counted 41 s in 64.5 s, which
  is a 3.0 GHz counter). Why was not established. The library is not in
  the tree.
- **QEMU's software CPU** (`--accel tcg`): the guest's `RDTSC` returns the
  host's counter. With `-cpu max,tsc-frequency=4700000000` the guest's
  kernel still measured 2998.29 MHz against the HPET.

## What is left

- **A real machine with a counter above 4.29 GHz**, or a virtual one on a
  host that has one. Everything above was run with the scaling forced, or
  provoked with a false rate. In particular the failure itself, a clock
  running 12 times too fast, has only ever been seen as the factor 1.76
  of the false figure.
- **`boot.py`'s slower guest counter** has never run: it needs a processor
  with TSC scaling.
- **The cost on bare metal**, and on a processor of today.
- **Another kernel version.** The hook is tied to Linux 7.2. If it does
  not attach, the module says so in the log and the supervisor takes
  over; if the function is still there but called differently, nothing
  says so. `regress.py counter` is the check.
- **The supervisor's path** is only ever taken when asked for: on this
  kernel the hook attaches. It was not run on the `hw` machine.
- **Rates between 3.0 and 4.29 GHz** are passed to the emulator as they
  are. By the disassembly they are no problem; none was tried.
  `amithlon.tsc_shift=1` would halve them.
- **A program in the emulator's process that used the kernel's fast time
  functions** (the vDSO) would get wrong times with `RDTSC` switched off.
  The emulator is a static program of 2001 and makes real system calls.

## Related limits

[MULTI_CPU](MULTI_CPU.md) lists the other ways a real machine's counter
can upset the Amiga clock: counters that disagree between cores, and
counters whose rate changes with processor speed on old hardware. Those
are separate from the 32-bit limit.
