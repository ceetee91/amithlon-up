# The PPC JIT translator (ppc_jit.c): speedups and bug register

Branch `optimize`, reviewed 2026-12-31. No source was changed. Line numbers are
those of `runtime/userspace/ppc/ppc_jit.c` ("jit") and `ppc_cpu.c` ("cpu").

**Where the numbers come from.** "Measured" means the repo's own `ppc_cpu.c` and
`ppc_jit.c` (or a modified scratch copy) built with clang for x86-64 and run under
**Rosetta on the Mac**, on synthetic loops of one instruction. Ratios between
integer paths are useful. Absolute times are not those of a PC, repeat runs vary by
10-15 %, and the x87/MXCSR instructions are the least representative. "Estimate"
means reasoning only. "Static mix" is a count over the instructions in 72 Amiga PPC
binaries (4.2 M instructions, from the `measure` scratch data); it says what is in
the files, not what runs most. No game or demo was timed. Anything adopted should be
timed on a real PC first.

## 1. How it works today

- **Dispatch** (jit 751-800). A C loop for each block: read the global generation,
  look up a 64K-entry direct-mapped table by `(pc >> 2) & 0xffff`, set `in_jit` and
  `depth`, call the block, undo both, add `count`. No block jumps to another, not
  even a loop to itself. An indirect branch takes the same way.
- **Block** (jit 669-733). Pushes rbx, r12, r13 and loads base and size every time.
  It ends at a branch, native call, sc, rfi, isync, icbi or mtmsr, after 64
  instructions, at a 4 KiB page end, or after about 3.8 KB of x86 code (about 31
  loads or stores). Static mix: 7.2-7.6 PPC instructions per block.
- **Registers** stay in `struct ppc_cpu`. Every instruction loads and stores them;
  nothing is kept from one instruction to the next.
- **CR and XER** are computed eagerly. `compare()` (jit 188) is about 20 x86
  instructions; every compare and every Rc form uses it.
- **Memory access** (jit 263, 320): store pc, form the address, bounds check
  (lea/cmp/ja), swap-window check (mov/sub/cmp/jae with two loads), access, bswap.
- **Not translated**, so a `ppc_step` call (jit 223): all FPU instructions
  including lfd, stfd, lfs, stfs and fmr; srawi, sraw, cntlzw; divw, divwu; all
  carry forms (addic, subfic, addc, adde, addze, subfc, subfe...); all OE forms;
  CR logic, mcrf, mtcrf; lmw, stmw; the byte-reversed loads and stores; lhzux,
  lhaux, stbux, sthux; the cache hints, sync, eieio; mfspr/mtspr except LR and CTR.
  Static mix: 14.7-17.6 % of all instructions.
- **Flush.** icbi, the cache calls and *every* RunPPC message raise one global
  generation. Each thread then clears its whole 1 MiB table (jit 744) and
  translates everything again.

Measured cost of the parts (unmodified code):

| Part | ns |
|---|---|
| translated add / lwz / stw / cmpwi | 0.25 / 0.44 / 0.44 / 0.69 |
| one block's dispatch | about 2.7 |
| ppc_step for srawi, divw, dcbt, lfd, stfd, fmr | 3.6-5.0 |
| ppc_step for fcmpu | 8 |
| ppc_step for fadd / fadds, fmuls, fmadds | 41 / 125-141 |
| translating a block of 7 (not run) | 400 |
| clearing the table | 23,500 |

FP arithmetic is therefore the dominant cost wherever geometry is computed on the
PPC: 3.6-4.5 % of the static mix, at 100 or more times the cost of an add.

## 2. Opportunities, ranked by gain against risk

| ID | What | Gain | Basis | Class |
|---|---|---|---|---|
| JIT-1 | After a flush, check blocks against their source instead of dropping them | saves about 24 us + 0.4 us per live block, per flush and thread | measured parts | SAFE |
| JIT-2 | lfd, stfd, fmr, fneg, fabs, fnabs (then lfs, stfs) native | 7-27x on those instructions; about half of all ppc_step calls | measured / static mix | SAFE (lfs, stfs CARE) |
| JIT-3 | FP arithmetic: fast path without the fenv calls | 3.4x (fadd), 10-12x (fadds, fmuls, fmadds) | measured | CARE |
| JIT-4 | srawi, cntlzw, CR logic, mtcrf, carry forms, cache hints native | 9x (srawi); hints vanish | measured (2), rest estimate | SAFE |
| JIT-5 | Direct jumps between blocks | 4x on loops of 5-instruction blocks, 2.4x on a bare bdnz | measured | CARE |
| JIT-6 | Drop `in_jit`/`depth` work per block | a few instructions per block; not visible above noise | measured | SAFE |
| JIT-7 | Shorter `compare()` | about 6 of 20 instructions per compare | estimate | SAFE |
| JIT-8 | Skip reloading the register just stored | 1 load per dependent pair | estimate | SAFE |
| JIT-9 | Larger or 2-way block table | removes repeated translation in programs over 256 KB | estimate | SAFE |
| JIT-10 | Inline lookup for blr, bctr, blrl | part of 2.7 ns per return | estimate | CARE |
| JIT-11 | Native divw, lmw/stmw, byte-reversed, remaining update forms | small, program-dependent | estimate | SAFE/CARE |
| JIT-12 | No swap-window check while no window is set | 4 of about 14 instructions per access | estimate | CARE |
| JIT-13 | Registers cached over a block, lazy CR | perhaps 1.3-2x on integer code | estimate | AVOID for now |
| JIT-14 | Drop bounds checks, relax the flush or stop checks | small | estimate | AVOID |

Suggested order: JIT-1, JIT-2, JIT-4, then JIT-3, then JIT-5. The first three are
independent of each other. JIT-5 needs JIT-1's design to be settled first.

### JIT-1: revalidate after a flush (SAFE)

- **Now:** jit 761 `if (now != j->generation) { ... drop_all(j); }`; jit 746
  `memset(j->table, 0, sizeof(j->table))`. ppc_daemon.c 1700 flushes on every
  RunPPC, for all threads. A loop of icbi over a code range does it once per line.
- **Change:** keep the block's source words and the generation it was last checked
  at. When a block is looked up with an old generation, compare its words (at most
  256 bytes) with guest memory. Same: mark it current. Different: translate again.
  No table clear.
- **Why it is safe:** a translation depends only on its address, its instruction
  words and constants of the thread. The comparison reads the same memory at the same
  moment as today's re-translation would. A block does not cross a page, so a fault
  while comparing has the pc a fault while translating has now.
- **Gain:** measured parts: 23.5 us for the clear, 0.40 us per block. Example
  (arithmetic): 1000 RunPPC a second with 200 live blocks is about 10 % of a core.
  The full scratch test went from 16.9 ms to 0.02 ms for 1000 blocks, but most of
  that is Rosetta translating the new x86 code again; do not quote it as a PC gain.
  A program that makes one RunPPC and stays there gains nothing.
- **Watch:** the code buffer is only reclaimed when it is full, so the "full"
  path (jit 768) must still drop everything.
- **Verify:** `selfmod`, random tests with JIT=1. Add: a flush where the code did not
  change, and one where only the last word of a block did.

### JIT-2: FP moves, loads and stores native (SAFE; lfs and stfs CARE)

- **Now:** `translate()` has no case 48-55 or 63, so each is a ppc_step call.
- **Change:** lfd/stfd: `mov rcx,[r12+rax]; bswap rcx; mov [rbx+fpr],rcx`, after the
  checks that lwz has, with n = 8. The swap window goes to call_step
  (`ppc_swapped_access` returns 32 bits only). fmr, fneg, fabs, fnabs with Rc = 0:
  a 64-bit load, `btc`/`btr`/`bts` 63, a store. None touch FPSCR. lfs: exponent 255 to
  call_step, else `cvtss2sd`. stfs: exponent > 896 or zero by shifts as cpu 546,
  else call_step.
- **Gain:** measured: lfd 3.57 to 0.53 ns, stfd 4.86 to 0.61, fmr 3.84 to 0.14-0.19.
  These and lfs/stfs are 7-8 % of the static mix. lfs and stfs were not prototyped.
- **Risk:** lfs of a signalling NaN and stfs of denormals; both go to call_step.
- **Verify:** the prototype matched the interpreter on 40,000 random sequences. The
  repo's tests need new cases: random_test.py generates no loads or stores, and
  swap_test has no 8-byte access.

### JIT-3: FP arithmetic without the fenv (CARE)

- **Now:** `arith` (cpu 402) calls feclearexcept, fetestexcept and, for singles,
  fesetround twice (cpu 472-498). In glibc these touch the x87 environment as well as
  MXCSR (from memory of glibc, not checked).
- **Change:** at the top of `arith`, when the rounding mode is nearest and all
  operands are zero or in a safe exponent range, compute the result and whether it is
  inexact with plain SSE2: the error term of the sum (TwoSum), the exact product of two
  singles, or a residue for fdivs. Then join the existing code at `classify:`, so
  FPSCR is written by the same lines as now. Everything else takes today's path.
  fmadds needs its intermediate rounded to odd, from the sign of the error term.
- **Gain:** measured: fadd 41 to 12 ns; fadds 125 to 12; fmuls 135 to 11; fmadds 141
  to 13. The likely largest gain for 3D. Double fmadd, fdiv and fsqrt stay slow in the
  prototype.
- **Tested:** 60 million random operations (all arithmetic forms plus frsp, all four
  rounding modes, special values included; the fast path only
  runs in the quarter with round to nearest) gave no difference in result or FPSCR
  from the present code. A first version was wrong when a double product underflowed to
  zero; the comparison found it. That is the kind of mistake to expect.
- **Risk:** needs `-ffp-contract=off` (gcc fuses by default where FMA is enabled) and
  no `-ffast-math`. The host must be in round-to-nearest when FPSCR says so: see
  BUG-JIT-3.
- **Verify:** add that old-against-new comparison to tests/ppc_cpu, run on a real PC
  and built with gcc. random_test.py clears FPSCR, so it only tests round to nearest.
- **Alternative, not shown to help:** replacing the fenv calls by direct MXCSR access.
  It gave the same results on 20 million operations, but no speedup under Rosetta (fadds
  116 against 125 ns, within noise). On a PC it may well help, as the x87 accesses go
  away; only a PC can tell. It would be wrong where glibc's `fma` finds no FMA hardware
  and uses x87.

### JIT-4: more integer instructions native (SAFE)

- **Now:** ppc_step calls. Static mix (two sets): cror 0.5-1.7 %, srawi 0.45, mtcrf
  0.2-0.3, subfic 0.14, addic. 0.15, crxor 0.12.
- **Change:** srawi: `sar`, CA from sign and lost bits. cntlzw: `bsr` with a zero case
  (not `lzcnt`, which old CPUs run as `bsr`). addic, subfic, addc, adde, addze, subfc,
  subfe, subfze: add/adc and `setc` into XER[CA]. CR logic, mcrf: bit operations on
  `cr`. mtcrf: a constant mask. dcbt, dcbst, dcbf, dcbtst, dcbi: no code, as the
  interpreter does nothing. Leave sync alone (BUG-JIT-5).
- **Gain:** measured: srawi 5.05 to 0.57 ns; dcbt 4.78 to about 0.07. The others are
  estimates of the same order.
- **Risk:** CA is easy to get wrong; it is fully covered by comparison.
- **Verify:** random_test.py already covers all of these except the cache hints.

### JIT-5: jumps between blocks (CARE)

- **Now:** each block returns to `ppc_jit_run` (jit 791).
- **Change:** the exits of b, bc and of a block cut by length jump to the target's
  second entry, after the prologue. That entry keeps what the C loop checks: the
  global generation against the block's own, and the remaining count (in r14); if
  either fails it stores its pc and returns. Blocks ending in a native call, sc,
  icbi, isync, rfi or mtmsr are never linked.
- **Gain:** measured on the prototype: blocks of 5: 0.775 to 0.184 ns per
  instruction; blocks of 1: 3.06 to 0.57; bdnz to itself: 2.77 to 1.15. Straight-line
  code gains nothing.
- **Risk:** stale links after a flush (hence the check at the target); stops: the
  count check must stay, since `run_until` looks at `t->quit` and the swap window only
  between slices. Blocks are private to a thread, so patching needs no lock. In the
  prototype the generation word sat beside the code and was written after each flush.
  That made flushes cost 40 us again; it must live in a data page.
- **Verify:** the prototype passed 40,000 random sequences with branches. Add tests
  for: a block that rewrites another and does icbi in a linked loop; a flush from a
  second thread while a loop runs; PPC_LIMIT stopping a self-loop.

### JIT-6: `in_jit` and `depth` per block (SAFE)

- jit 787-793. `in_jit` is read only at cpu 1319, `in_jit || cpu->jit ? ...`, where
  `cpu->jit` already decides for every CPU that has a JIT. `depth` can be raised once
  around the loop (its tests become `<= 1`); ppc_run restores it after a fault.
- Not visible above noise in the test. Do it only along with JIT-5.

### JIT-7: `compare()` (SAFE)

- jit 192-212: two setcc, movzx, shifts, or, a branch for EQ. Two `cmov` between
  constants already shifted into the field save about 6 instructions and the branch.
- 59-62 % of conditional bc directly follow their compare (static), so the branch
  could also test the value still in a register instead of `bt [cr]`. CR must
  still be stored. Verify with random_test.py.

### JIT-8: reuse the register in eax (SAFE)

- Remember which GPR eax holds after `store_field`; drop the next instruction's
  first load if it is that one. Forget it at anything that changes eax, including
  `record()`. The stores stay, so faults and ppc_step see the same state.
- Gains most on dependent chains (addi r3,r3,1: 0.39 against 0.25 ns for
  independent adds, measured). Recent CPUs already hide part of this.

### JIT-9: block table (SAFE)

- jit 673: blocks whose addresses differ by a multiple of 256 KB evict each other, and
  the evicted code is lost until the buffer resets. Programs over 256 KB can translate
  the same hot pair again and again (0.4 us each time).
- Two ways, or 256K entries. Without JIT-1 a larger table makes each flush dearer, so
  only after it. Count evictions in a real game first.

### JIT-10: indirect branches (CARE)

- blr, blrl and bctrl are about 1.8 % of the static mix. Emit the table lookup inline
  and jump to the second entry. The same rules as JIT-5. Consider after it.

### JIT-11: the rest

- divw/divwu: division by zero and 0x80000000 / -1 must give the interpreter's
  values and not trap (SAFE, small: a division is slow anyway).
- lwbrx, stwbrx, lhbrx, sthbrx, lhzux, lhaux, stbux, sthux: as the present loads (SAFE).
- lmw/stmw: CARE. A fault half way must leave the registers the interpreter leaves.

### JIT-12: the swap-window check (CARE)

- Translate without it while `swap_size` is 0, and drop blocks when the window
  changes. The window can change within a nested run, and `call_ppc` restores an old one
  (`t->cpu = *saved`, ppc_daemon.c 1237), so it must be compared at every entry. The
  branch predicts well; the gain is small.

### JIT-13, JIT-14: AVOID

- **Register caching, lazy CR:** every fault, ppc_step call and stop would need exact
  write-back. The crash dump, the exception hooks and the retry after a fault all read
  that state. JIT-8 has part of the gain at none of the risk.
- **Dropping the bounds check:** needs a guard page above 4 GiB and a wider signal
  handler. **Checking the flush less often:** another thread's cache call would act
  later than now. **Not flushing on RunPPC:** breaks programs that load code.

## 3. Bug register

Nothing here was fixed. "Confirmed" means shown by running the present code.

| ID | Where | Confidence | Severity |
|---|---|---|---|
| BUG-JIT-1 | cpu 767, 826, 1319 | confirmed | medium |
| BUG-JIT-2 | jit 55; ppc_daemon.c 1374 | confirmed by reading | low-medium |
| BUG-JIT-3 | ppc_daemon.c 1237, 1341; cpu 1329 | probable | low |
| BUG-JIT-4 | cpu 374-383, 1225-1230 | frsp confirmed, double probable | low |
| BUG-JIT-5 | cpu 1125 | suspicion | low |
| BUG-JIT-6 | jit 689 | confirmed, not reachable in the daemon | latent |
| BUG-JIT-7 | cpu 1346, jit 691 | confirmed by reading | negligible |
| BUG-JIT-8 | jit 768, 773 | confirmed by reading | low (speed) |
| BUG-JIT-9 | cpu 473-486 | suspicion | latent |

- **BUG-JIT-1: a native call that faults is skipped under the JIT.** `step` sets
  `cpu->pc = next` before the handler runs. If the handler touches a bad address, the
  SIGSEGV handler ends ppc_run with PPC_FAULT. The interpreter then puts pc back at
  the call (`current`); with a JIT, cpu 1319 keeps `cpu->pc`, which is after it.
  Test: native call at 0x1000; the interpreter stops at 0x1000, the JIT at 0x1004.
  `run_until` remaps memory and continues, so under the JIT the kernel call is
  silently lost and r3 is unchanged, where the interpreter retries it. A bad pointer
  passed to a kernel function is thus not reported, and memory the emulator has just
  mapped loses one call. The same holds for sc. Note for the fix: a retried handler
  may have done half its work.
- **BUG-JIT-2: a task's JIT memory is never freed.** `task_finish` frees the task but
  not `cpu.jit`; there is no munmap in userspace/ppc. Each ended PPC task leaves its
  1 MiB table and the pages of code it used (up to 16 MiB). Shows as memory growth when
  many PPC programs or tasks are started.
- **BUG-JIT-3: host rounding mode after a nested run.** `call_ppc` and `serve_run`
  restore `t->cpu`, FPSCR included, but the host's rounding mode is set only at the
  start of ppc_run. If the inner code changed RN and did not put it back, the outer code
  continues in the wrong mode until its next single-precision operation or slice.
  Handlers also run in the guest's mode. JIT-3 depends on this being right.
- **BUG-JIT-4: UX missing at the edge of the denormals.** PowerPC decides tininess
  before rounding, SSE after it. Singles in `arith` are handled by hand (cpu 499); frsp
  and doubles are not. frsp of 0x380fffffffffffff gave FPSCR 82024000, without UX
  (08000000). For doubles, e.g. 0x001fffffffffffff * 0.5, this follows from the x86
  rules but Rosetta did not reproduce it, so check on a PC. The value is right; only
  a program that reads UX could notice.
- **BUG-JIT-5: sync does nothing.** x86 can still move a load before an earlier store.
  PPC code that uses `sync` for a Dekker-style handshake with another thread or the 68k
  could fail. No such program is known. An `mfence` would cost speed.
- **BUG-JIT-6: memory size not a multiple of 4 KiB.** The `break` at jit 690 leaves the
  block without setting pc or eax, so it returns a register's value as the stop
  reason (seen: stop 7, pc unchanged). The daemon uses 4 GiB and the tests 512 MB and
  4 MB, so it cannot happen there.
- **BUG-JIT-7: code in the swap window.** The interpreter fetches through the window,
  the JIT does not. Only matters for code run from video memory.
- **BUG-JIT-8: full buffer in a nested run.** Blocks are not reclaimed while an outer
  block runs, so many flushes within one nested run can fill the 16 MiB; each
  instruction is then interpreted, after a failed compile, until the outer code gets
  control. JIT-1 makes this far less likely.
- **BUG-JIT-9: FP code and fenv calls without FENV_ACCESS.** The compiler may move an FP
  operation across feclearexcept or fetestexcept. The tests pass today; a compiler
  change could break the flags.

**Checked and found right:** the x86 encodings of every translated instruction (by
reading, and 600,000 random sequences of up to 70 instructions on JIT and interpreter
with no difference in registers, CR, XER, FPSCR, stop reason or sampled memory; 167
were skipped because they overwrote their own code); the masks of rlwinm/rlwimi/rlwnm;
update forms with rA = rD; the order of LR in blrl; stack alignment at calls; the room
a block may need (no overflow: at most about 130 bytes per instruction against 256
reserved); state at a fault in a load or store. This compares the JIT with the
interpreter; the interpreter against qemu-powerpc is what tests/ppc_cpu does, and it
was not run here.

**Gaps in the present tests:** random_test.py runs one instruction per case, so it has
no loads, stores or branches as cases and no rounding mode but nearest; swap_test has
no update, indexed or 8-byte access; nothing tests a fault inside a native call.

Scratch files: `/Volumes/Data/amithlon/build/optimize-scratch/jit/` (`h.c`: sequences
and timing; `proto.py`: JIT-1, 2, 4, 5, 6; `pf.py`, `fpd.c`: JIT-3; `bugs.c`: BUG-JIT-1,
4, 6).
