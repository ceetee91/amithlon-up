# PPC core (without the JIT translator) and the PPC/68k crossing

Review by reading, branch `optimize`. No source was changed and no test or
instance was run. **Every time or cycle figure below is an estimate**, not a
measurement: there was no x86-64 Linux host to measure on, and the existing
logs hold no usable round-trip times. Step XC-0 (a benchmark) comes first for
that reason.

Paths are relative to `runtime/`. Short names: `cpu.c` = `userspace/ppc/ppc_cpu.c`,
`daemon.c` = `userspace/ppc/ppc_daemon.c`, `warpos.c` = `userspace/ppc/ppc_warpos.c`,
`powerup.c` = `userspace/ppc/ppc_powerup.c`, `w3d.c` = `userspace/ppc/ppc_w3dppc.c`,
`jit.c` = `userspace/ppc/ppc_jit.c`, `lib.c` = `amiga/ppc/powerpc_library.c`,
`native.c` = `amiga/ppc/ppc_native.c`.

Risk classes: **SAFE** = same results by construction; **CARE** = safe only if
the named point is handled and the named test exists; **AVOID** = do not do it.

## 1. How it works today

- One process, `amithlon-ppc`. Its main thread reads 16-byte messages from the
  FIFO `/run/amithlon-ppc`. Every PPC task, and the "mirror" of every 68k task
  that calls RunPPC, is one host thread (`daemon.c`).
- PPC code runs in the JIT. What the JIT does not translate, which includes all
  FP arithmetic, goes through `ppc_step()` in `cpu.c`.
- Towards the 68k: the state goes into a call block in shared Amiga memory, an
  entry into a ring, then signal 63 to the emulator (`signal_68k`, `daemon.c:457-480`).
- The supervisor ptraces the emulator for the whole session. Every signal 63
  is therefore first a ptrace stop, handled by the supervisor.

### 1.1 PPC calls the 68k (Run68K, any Warp3DPPC function, DOS, 68k memory)

1. The PPC block calls `cpu->native` (`cpu.c:763-776`) -> `native()` (`daemon.c:1084`)
   -> `warpos_call` or `w3dppc_call`. Warp3D, exec and PowerUp calls go through
   `function_68k` (`warpos.c:315-338`): lock, `pool_alloc`, unlock, 15 registers
   out, `call_68k`, 15 registers in, lock, `pool_free`, unlock.
2. `call_68k` (`daemon.c:949-1080`): checks for the CyberGraphX/AllocBitMap
   fix-ups, takes the lock, fills the block, state = CALL68K, `signal_68k`:
   ring entry and `kill(emulator, 63)` (syscall). Then it sleeps on its
   condition variable (futex wait).
3. Signal delivery: the emulator stops for ptrace, the supervisor wakes from
   `wait4`, passes the signal on with `PTRACE_CONT` (two process switches).
4. The emulator's handler raises INTREQ bit 4 (COPER). The 68k interrupt
   server of `x86callback.resource` does a `Signal()` to its own task
   `amithlon_x86cb` (priority 127); exec switches to it; it calls the native
   x86cb function, which runs our `drain()` (`native.c:117-140`). `drain()`
   calls exec `Signal()` for each ring entry. The task then waits again and
   exec switches to the caller. (Seen in a disassembly of `0xf11000.bin`:
   server at f1118a, task loop at f111ec-f111f6.)
5. `finish()` (`lib.c:204-215`) wakes from `Wait`, `serve()` (`:181-196`) runs
   `run68k_args` (all registers, and with an FPU also fp0-fp7 in and out),
   sets RUNNING and writes a REPLY message to the FIFO (syscall).
6. The daemon's main thread wakes from `read`, takes the global lock `big`,
   finds the task, queues the message and signals the condition variable
   (futex wake), while still holding `big`.
7. The PPC thread wakes, takes `big`, reads the result, goes on.

Sum: 4 cross-process or cross-thread wake-ups (supervisor, emulator, reader
thread, PPC thread), one 68k interrupt, 2 Amiga task switches, about 8-10
syscalls. **Estimate: 15-40 us on bare metal, more in a VM.** The work of the
call itself is usually a small part. 1000 crossings per frame at 25 us are
25 ms, so for Warp3DPPC programs this can matter more than raw CPU speed.

### 1.2 The 68k calls the PPC (RunPPC)

1. `RunPPC` (`lib.c:341-397`): semaphore and scan of the pending list,
   `AllocSignal`, `AllocVec`, `SetSignal`, block filled, RUN message (syscall).
2. The daemon's main thread: finds the mirror, **`ppc_jit_flush()`**
   (`daemon.c:1700`), queues the message, futex wake.
3. The mirror thread, `serve_run` (`daemon.c:1247-1358`): registers in,
   `run_until`, registers out, state = DONE, `signal_68k`.
4. The same path back as 1.1, steps 3-5; then `FreeVec`, `FreeSignal`.

After the flush all PPC code that runs is compiled again: see XC-1.

### 1.3 What needs no crossing already

Lists, tags, signals between PPC tasks, `WaitPPC`, semaphores, PPC ports and
messages, times, `GetInfo`, `CopyMemPPC`, `SetCache`, task functions,
`RawDoFmt`, 64-bit arithmetic, timers, PowerUp ports. `Signal68K` sends a signal
but does not wait.

With a crossing: `AllocVecPPC`, `FreeVecPPC` and the pooled forms (one each),
messages to 68k ports, all DOS calls, `PPCprintf` (two), every Warp3DPPC
function, `Run68K`.

### 1.4 A missed signal

`ring_watch` (`daemon.c:577-666`) sends signal 63 again when the ring has not
moved over two 20 ms ticks. A signal that comes to nothing thus costs
20-40 ms. How often that happens is not known (it is logged with tracing only).

## 2. Opportunities, by gain against risk

| ID | What | Gain (estimate) | Risk |
|---|---|---|---|
| XC-0 | Benchmark of the crossing and of FP | none; needed to judge the rest | SAFE |
| XC-1 | JIT: check old blocks instead of dropping them | large for programs that call RunPPC or SetCache per frame | SAFE, one check to make |
| CPU-1 | FP: MXCSR directly instead of `fe*` functions | an FP operation several times faster | SAFE with barriers |
| XC-3 | PPC thread spins briefly before it sleeps | about 3-10 us per crossing | CARE |
| XC-2 | 68k side polls briefly before `Wait` | about 10-30 us per back-to-back crossing | CARE |
| XC-5 | Repeat a missed signal sooner | removes stalls of 20-40 ms, frequency unknown | SAFE |
| CPU-2 | FP: fast path for normal operands | on top of CPU-1, some 10 cycles per operation | CARE |
| XC-6 | No pool allocation per `function_68k` | 0.1-0.25 us per call | SAFE |
| CPU-3 | Dead `feclearexcept` in fctiw; frsp as CPU-1 | tens of cycles or more each | SAFE |
| CPU-4 | Time base without 128-bit division | tens of ns per `mftb` | SAFE |
| CPU-5 | lmw/stmw/string operations in one check | small | SAFE |
| XC-7, 8, 9 | Small CPU costs in the daemon | small | SAFE |
| XC-10, 11, 13, 14 | See 2.3 | small to medium | CARE |
| XC-12, CPU-6 | Batching Warp3D; `-march`, `-ffast-math` | - | AVOID |

### 2.1 First choices

**XC-0. A ping-pong benchmark.** Add a mode to `tests/ppc/warpos_test.c`:
N times an empty Run68K, N times an empty RunPPC, and loops of fadds, fmadds,
fmul; print microseconds per item. Every later step is judged by it. Only test
code, SAFE.

**XC-1. Check translated blocks instead of dropping them.**
- Now: `ppc_jit_flush()` raises one global generation (`jit.c:50-53`). It is
  called for every RunPPC (`daemon.c:1700`: "the 68k may have loaded the code
  it runs"), for every SetCache whatever its flags (`warpos.c:1025-1027`), for
  PowerUp's cache calls (`powerup.c:1003`) and for every `icbi` (`cpu.c:1119-1123`),
  which programs issue once per 32-byte line. Every PPC thread then clears its
  1 MiB table (`drop_all`, `jit.c:744-749`) and compiles everything again.
- Change: a new generation only makes blocks "unchecked". On the first use of a
  block in the new generation, compare the source words saved at compile time
  with memory; equal -> mark as checked, different -> compile again.
- Gain: per flush, the clearing of 1 MiB (about 20-50 us) and the compilation of
  all code in use (roughly 1 us or more per block). It also removes BUG-XC-21.
- Risk: SAFE, provided the translation depends only on `pc`, the source words
  and `cpu->size`. That is what reading `compile()` (`jit.c:669-733`) shows; the
  JIT reviewer should confirm it for `translate()`. Costs memory for the words
  (at most 256 bytes per block).
- Verify: the self-modifying-code program of `tests/ppc_cpu`, `warpos_test`
  with nested calls, and a new test that changes code and then calls SetCache,
  `icbi` or RunPPC.

**CPU-1. FP status through MXCSR.**
- Now, `arith()` (`cpu.c:402-526`) does for one single-precision operation:
  `fesetround(FE_TOWARDZERO)`, `feclearexcept`, the operation, `fetestexcept`,
  `host_flags()`, `set_rounding()`, `feclearexcept`, `round_single()`,
  `host_flags()`. glibc's x86-64 versions also handle the x87 unit
  (`fnstenv`/`fldenv` in `feclearexcept`, `fldcw` in `fesetround`), which is
  never used here: all arithmetic is SSE.
- Change: on x86-64 one `ldmxcsr` that sets the mode and clears the flags, and
  one `stmxcsr` that reads them. The `fe*` form stays for other hosts.
- Gain: several hundred cycles down to a few tens per operation. The JIT gains
  as well, because it calls `ppc_step` for FP. Best for FP-heavy 3D programs.
- Risk: SAFE in results. The compiler must not move the arithmetic across the
  MXCSR accesses: use inline asm with the operands passed through it. Before
  that, check that glibc's software `fma` (a CPU without FMA) leaves the flags
  in MXCSR.
- Verify: `tests/ppc_cpu/random_test.py` on x86-64, all rounding modes, with
  and without FMA (`qemu -cpu` model).

**XC-3. The PPC thread spins before it sleeps.**
- Now: `serve_until_reply` goes straight to `pthread_cond_wait`.
- Change: release `big`, watch an atomic "message queued" flag of this task for
  at most 20-50 us, then lock and do what is done today.
- Gain: one futex wait/wake pair and the wake-up of a sleeping CPU, about
  3-10 us per crossing.
- Risk: CARE. Only with more than one CPU, and with a limit on spinning
  threads. Watch the queue, not the block's state: an unread REPLY in the FIFO
  would otherwise complete the next call too early.
- Verify: `warpos_test`, `powerup_test`; new: several PPC tasks calling at once
  on a one-CPU and a two-CPU machine.
- A shared futex on the call block is **not possible** as an alternative: the
  Amiga memory is a PFN mapping (`mmap_action_remap_full`,
  `kernel/amithlon_compat/memory.c:230`), and shared futexes need normal pages.

**XC-2. The 68k side polls before `Wait`.**
- Now: after its REPLY, `finish()` looks at the state once and calls `Wait`. The
  next call of the same PPC program then needs the whole path of 1.1, steps 3-5.
- Change, step 1: poll `c->state` for a few microseconds first. That alone saves
  the task switch back, not the signal. Step 2: a "polling" word in the block;
  while it is set, the daemon sends no signal at all.
- Gain: with step 2 most of the round trip for back-to-back calls, about
  10-30 us each. The largest gain of all for Warp3DPPC.
- Risk: CARE, for these reasons:
  - "polling = 0, then look at the state" against "state = CALL68K, then look at
    polling" needs a full barrier on both sides, or a call is lost. On the 68k
    side it must be a locked instruction, so probably in the native half.
  - BUG-XC-1 becomes frequent and has to be fixed first.
  - The 68k task burns CPU time while it polls. Poll in 68k code, which can be
    interrupted, not in a native call; keep it short; not on one CPU.
  - `ring_watch` must also cover a call sent without a signal.
- Verify: XC-0, `warpos_test`, and a run of hours with `amithlon.ppc_sigstorm=500`.

**XC-5. Repeat a missed signal sooner.**
- Now: 20-40 ms (1.4).
- Change: while the ring is not empty, look every 1-2 ms; sleep as today
  otherwise. Let `drain()` look at the ring again after `old_x86cb()`.
- Risk: SAFE. Extra signals 63 are harmless; `ppc_sigstorm` tests exactly that.
- Verify: count the repeats with tracing first. If there are none, skip it.

### 2.2 Small and safe

- **CPU-3.** `cpu.c:569`: the `feclearexcept` in the fctiw conversion is dead,
  no flag is read after it. Remove it. `frsp` (`cpu.c:1221-1232`): as CPU-1. SAFE.
- **CPU-4.** `time_base` (`cpu.c:620-628`) divides 128 bits. The same value in
  64 bits is `s * hz + ns * hz / 1000000000`, exact because the seconds' part is
  a whole number (`hz` below 2^32). SAFE; compare both forms in a host test.
- **CPU-5.** lmw/stmw (`cpu.c:1148-1161`) and the string operations (`:723-747`)
  check every word. One check of the whole range and the swapping window, then a
  plain loop; the present loop when the check fails, so a fault leaves the same
  registers. SAFE; mostly function prologues.
- **XC-6.** `function_68k`: keep argument blocks per task, one per nesting level
  (calls do nest), and drop two lock pairs, allocation and clearing. SAFE.
- **XC-7.** `w3d.c:86-96` finds four functions by `strcmp` of the name on every
  call. Use the index. SAFE; 10-20 ns.
- **XC-8.** The list `blocks` (`warpos.c:356-436`) is searched linearly under
  `big` on every free, and freeing all is quadratic. Use a hash. SAFE; counts
  only for programs with thousands of blocks.
- **XC-9.** `call_ppc` (`daemon.c:1219-1240`) and nested `serve_run` allocate and
  copy the whole `struct ppc_cpu` (about 4.7 KB, mostly `spr[1024]`) twice.
  `RawDoFmt` with a PutChProc does so per character. Keep the copy on the stack
  or save the live fields only. SAFE.

### 2.3 With care, later

- **CPU-2.** In `arith()`, when all operands are normal and finite, skip the NaN,
  infinity and zero tests. CARE: add boundary operands (denormals, largest,
  smallest) to the random test.
- **XC-10.** `AllocPooledPPC` from local puddles, one crossing per puddle. Helps
  loading. CARE: other layout, so programs that write past a block behave
  differently; test with the Aminet job lists.
- **XC-11.** Answer pure Warp3D functions in the daemon (`W3D_Query`,
  `W3D_GetTexFmtInfo`; `ReleaseTexture`, `FlushTextures` and `UploadTexture` do
  nothing in our library). CARE: only when the library is certainly ours and not
  patched; test with Warp3D as an old driver version too.
- **XC-13.** Keep PPC threads off the emulator's CPU. CARE: only with 3 or more
  CPUs, otherwise it takes CPU time from the PPC. Measure.
- **XC-14.** Do not load and store fp0-fp7 for library calls that take no FP
  arguments; keep the signal and the block of RunPPC per task. CARE: needs a new
  call kind and a clean-up when the task ends. Below 1 us.
- **XC-4.** The ptrace stop per signal cannot be avoided while signals are used.
  XC-2 is the way round it.

### 2.4 Avoid

- **XC-12. Batching Warp3D calls.** Programs use the return codes
  (`W3D_NOTEXTURE`, `W3D_ILLEGALINPUT`), reuse the vertex memory right after the
  call, change texture images before the first draw, and read context fields that
  the 68k changes. Each breaks silently. XC-2 and XC-3 get much of the gain.
- **CPU-6. Compiler flags.** `Makefile:161` builds with `-static -O2`.
  - `-march=native`/`x86-64-v3`: the stick must start on any PC. AVOID.
  - `-ffast-math` and the like: wrong FP results. AVOID.
  - LTO, PGO, `-O3`: `cpu.c` is right only because the `fe*` functions are
    opaque calls (BUG-CPU-5). Only after CPU-1 with its barriers, and then CARE.
  - `-fno-plt`: no effect in a static program.
  - `amiga/ppc`: not a hot path; the time goes into the crossing.

### 2.5 Suggested order

XC-0, then XC-1, CPU-1 and CPU-3, then XC-6 to XC-9, CPU-4 and CPU-5. Measure.
Then BUG-XC-1, XC-3, and only then XC-2.

## 3. Register of possible bugs

Nothing here was changed. "Confirmed" means confirmed by reasoning over the
code, not reproduced. "Checked" says what was looked at.

### 3.1 Crossing and daemon

| ID | Where | What | Confidence | Severity |
|---|---|---|---|---|
| BUG-XC-1 | `daemon.c:1355`, `:1038`; `powerup.c:1402`; `lib.c:204-215`, `:389-392`, `:563-565` | Late signal after the call is over | confirmed | medium |
| BUG-XC-2 | `powerup.c:1402-1403` | Request read after it was given back | confirmed | low-medium |
| BUG-XC-3 | `daemon.c:1374-1387` | JIT memory of ended tasks never freed | confirmed | medium |
| BUG-XC-4 | `daemon.c:46-48`, `:1504-1519` | Pool full before old mirrors are trimmed | confirmed | medium |
| BUG-XC-5 | `daemon.c:1022-1030`, `:1059-1061` | `server_busy` stays set, all calls hang | confirmed | medium |
| BUG-XC-6 | `daemon.c`, task removal | Task waiting for a semaphore or the server is not woken | confirmed | low |
| BUG-XC-7 | `powerup.c:298-334`; `warpos.c:1408-1445` | Ports keep a pointer to an ended task | confirmed | medium |
| BUG-XC-8 | `cpu.c:763-776`; `daemon.c:1205-1214` | Fault in a native call: the call is skipped | confirmed | low-medium |
| BUG-XC-9 | `daemon.c:1219-1240`, `:1340`; `cpu.c:1329` | Rounding mode of a nested call stays | confirmed | low |
| BUG-XC-10 | `powerup.c:658-659` | Timer with period 0: endless loop under the lock | confirmed | low |
| BUG-XC-11 | `daemon.c` main thread; `native.c:142-148`, `:387` | Daemon dead -> next RunPPC ends the emulator | probable | medium |
| BUG-XC-12 | `warpos.c:211-309` | RawDoFmt does not deliver the final 0 | probable | medium |
| BUG-XC-13 | `powerup.c:170-226` (`c_format`), `:1225` | Fixed buffers: text cut, `spec[32]` can overflow | confirmed | low |
| BUG-XC-14 | `daemon.c:1571` | Mirror found by task address only | confirmed | low |
| BUG-XC-15 | `warpos.c:414-416` | Double free reaches the 68k's `FreeVec` | confirmed | low |
| BUG-XC-16 | `lib.c:363-367` | Leak when the call block cannot be allocated | confirmed | low |
| BUG-XC-17 | `warpos.c:785-793` | PPC time in UTC, 68k time in local time | probable | low |
| BUG-XC-18 | `daemon.c:325` region | Values of the old emulator kept in `map_emulator` | suspicion | low |
| BUG-XC-19 | `daemon.c` queue; `native.c:146` | Full queue or FIFO: message lost, caller hangs | confirmed | low |
| BUG-XC-20 | `Makefile:160` | Headers missing in the prerequisites | confirmed | low |
| BUG-XC-21 | `jit.c:676`, `:744-749`, `:770-785` | JIT code space is not reclaimed in nested calls | confirmed | medium |

Details:

- **BUG-XC-1.** The state (DONE, CALL68K, `done`) is visible before the Signal
  arrives. If the 68k task looks at the state in between, it goes on without
  consuming the signal. RunPPC then frees the signal bit and the Signal comes
  afterwards: a later user of that bit wakes for nothing, or the task has
  already ended and exec signals freed memory.
- **BUG-XC-2.** `mask` is read from the request after `done = 1`. The request is
  on the 68k caller's stack, which may already be in other use, so a random mask
  is possible. `serve_run` reads task and mask first and is right.
- **BUG-XC-3.** `task_finish` frees the task but not `cpu.jit`: up to 16 MiB of
  code (only touched pages count) and the 1 MiB table per ended task. Failed
  task starts leak the same. A program that makes PPC tasks in a loop grows.
- **BUG-XC-4.** 48 mirrors at 256 KiB or more need 12 MiB; the pool has 8 MiB.
  After about 31 different 68k tasks (about 4 with 2 MiB stacks) RunPPC fails
  with PPERR_MISCERR, although trimming would have made room.
- **BUG-XC-5.** A task that is deleted during a 68k call through the server
  leaves by `longjmp` and never clears `server_busy`. All independent PPC tasks
  then wait for ever. The early return for `!block` also leaves it set.
- **BUG-XC-6.** Removal signals only `t->wake`. A task in a wait on
  `semaphore_change` or `server_free` ends only when that wait ends.
- **BUG-XC-7.** `warpos_task_gone` clears semaphore owners, not PowerUp port
  owners. A message to such a port calls `signal_task` on freed memory. PowerUp
  ports, timers, the `utility` base and `held_locks` also survive a reset.
- **BUG-XC-8.** `pc` is set to the next instruction before the native call. After
  a fault inside it, "retry" continues behind the call, so it is silently left
  out. A pool block or `t->waiting` may stay behind as well. Checked for the JIT;
  the interpreter repeats the call.
- **BUG-XC-9.** The host's rounding mode is set only when `ppc_run` starts. After
  a nested call with another FPSCR[RN], the outer code goes on with the inner
  mode until something sets it again, at the latest at the next `ppc_run` slice. Not visible with default rounding.
- **BUG-XC-10.** `while (!timespec_before(&now, &p->due)) timespec_add(..., 0)`
  never ends, with `big` held. Needs a repeating timer with value 0.
- **BUG-XC-11.** A bad pointer handled on the main thread ends the daemon, and
  nothing starts it again. The emulator writes to a FIFO without a reader:
  SIGPIPE. Checked: its image contains no `signal()`/`sigaction()` call for 13,
  and our native half does not block it. Not checked: a disposition inherited
  from the parent, or a change by the supervisor.
- **BUG-XC-12.** exec's RawDoFmt also passes the final 0 to PutChProc; programs
  rely on it to end the string. Ours stops before it. The project's own exec
  emulation for tests does pass it (`tests/ppc_host/host_exec.c`, before `:1028`).
  Affects RawDoFmtPPC (`warpos.c:1376`) and PPCRawDoFmt (`powerup.c:1201`). To be
  compared with the original libraries' behaviour before a fix.
- **BUG-XC-13.** `%s` is cut at 511 characters, the whole text at 4095; several
  `*` or very large widths can overflow `spec[32]`.
- **BUG-XC-14.** A new 68k task at the address of an ended one inherits its
  signals, FPSCR and name.
- **BUG-XC-17.** The emulator's time is answered in local time, `sys_time` uses
  UTC. Timed waits also use CLOCK_REALTIME, so a clock step changes them.
- **BUG-XC-20.** `ppc_kernel.h`, `amithlon_powerup.h`, `amithlon_w3dppc.h` and
  `amithlon_fb_abi.h` are missing: a change there does not rebuild the daemon.
- **BUG-XC-21.** `drop_all` resets the code pointer only at depth 0. When a PPC
  program calls 68k code that itself calls RunPPC again and again (a 68k main
  loop started from the PPC), each RunPPC drops the table and compiles anew into
  fresh space. When the 16 MiB are used up, `compile` fails and all new code is
  interpreted until the outermost call returns: the program becomes slow after a
  while. XC-1 removes the cause. For the JIT reviewer to confirm.

### 3.2 Interpreter and FPU

| ID | Where | What | Confidence | Severity |
|---|---|---|---|---|
| BUG-CPU-1 | `cpu.c:1225-1229`, `:502` | Underflow flag of frsp and double results follows x86 (tiny after rounding), PowerPC decides before | confirmed | low |
| BUG-CPU-2 | `cpu.c:525` and callers | With FPSCR[VE] = 1 an invalid operation still writes frD | confirmed | low |
| BUG-CPU-3 | `cpu.c:1124-1126` | `sync`/`eieio` give no host fence; a store can be seen after a later load | suspicion | low |
| BUG-CPU-4 | `cpu.c:1078-1097` | lwarx/stwcx. compares values: A-B-A not noticed; mixed byte order in the swapping window | suspicion | low |
| BUG-CPU-5 | `cpu.c`, `Makefile:161` | Built without `-frounding-math`; correct only while the `fe*` functions are opaque calls | suspicion | none today |

BUG-CPU-1 shows only in the flag, for values that round up to the smallest
normal number; the result is right. Singles in `arith()` are handled correctly.

### 3.3 Checked and found right

Decoding of the 9-bit extended opcodes against the 10-bit ones, OV and CA of
add/subtract, `divw`, order of `bclr`/`bcctr`, `fsel`, NaN order, single loads
and stores, limits of `fctiw`, sign of `CmpTimePPC`, locking when all tasks are
stopped, order of the reads before DONE in `serve_run`.
`amiga/ppc/ppc_library.c` was only looked at for its hot paths (port and message
calls); its loader was not reviewed.
