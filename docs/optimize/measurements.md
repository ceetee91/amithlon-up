# PPC JIT: measurements

Taken 2026-12-31 on branch `optimize` at 9d611e6, on an Apple Silicon Mac. No repo
source was changed; everything ran on copies. **[M]** is measured, **[D]** is derived.

## Main results

1. **Floating point is the largest gap.** The JIT translates no FP instruction, not
   even `lfd` or `stfs`.
   - Integer programs: 0.1–5 % of executed instructions fall back to `ppc_step`. [M]
   - musicin (MPEG encoder): 41 %. AFlops: 72 %. [M]
   - Under Rosetta the JIT runs integer programs 2.6–4.7 times as fast as the
     interpreter, but the two FP programs only 1.15–1.2 times. [M, distorted, see 4]
2. **3D programs and games are FP-heavy in their code**: typically 15–30 % of
   instructions are FP. [M, static] No game was run, so their dynamic mix is unknown.
3. **Blocks are short**: 5–7 instructions on average in most integer programs. The JIT
   goes back to its C dispatcher 64–199 times per 1000 instructions. [M]
4. **84–100 % of block exits have a fixed target** and could be linked directly, except
   in AFinch (67 %). Almost all the rest are `blr`. `bctr` is negligible here. [M]
5. **About half to 85 % of GPR loads in integer code repeat** a register already loaded
   or written in the same block. [M]
6. **Integer fallbacks come from few instructions**: `srawi`/`sraw`, `addic.` and the
   carry group, `crxor`/`cror`, `lmw`/`stmw`, `divw`/`divwu`. [M]
7. **68k crossings are rare in these tools**: 0.01–2.5 per million PPC instructions in
   the long runs. [M] Games call Warp3D, graphics and input, so this does not carry over.

## 1. What the JIT translates

From `translate()` and `ends_block()` in `ppc_jit.c`.

| | Instructions |
|---|---|
| Native | mulli, cmpi, cmpli, addi, addis, bc, b, bclr, bcctr, rlwimi, rlwinm, rlwnm, ori, oris, xori, xoris, andi., andis.; cmp, cmpl, add, subf, neg, mullw, mulhw, mulhwu, and, or, xor, andc, orc, nor, nand, eqv, slw, srw, extsb, extsh (with Rc); mfcr; mfspr/mtspr of LR and CTR; lwz, lbz, lhz, lha, stw, stb, sth and their update forms; lwzx, lwzux, lbzx, lbzux, lhzx, lhax, stwx, stwux, stbx, sthx |
| Fallback | all FP (loads, stores, arithmetic, moves, compares); subfic, addic, addic., addc, adde, addze, addme, subfc, subfe, subfze, subfme; all OE forms; divw, divwu; sraw, srawi; cntlzw; CR logic, mcrf, mtcrf, mcrxr; lmw, stmw, string and byte-reversed loads/stores; lhzux, lhaux, stbux, sthux; lwarx, stwcx.; XER, time base and other SPRs; cache and sync instructions; traps; compares with a reserved bit set; invalid update forms (rA = 0, or rA = rD on a load) |
| Ends a block | b, bc, bclr, bcctr (native); native call, sc, rfi, isync, icbi, mtmsr (through `ppc_step`); also 64 instructions, a 4 KiB page end, or about 3840 bytes of code |

`ppcdec.py` classifies instructions the same way. Compared with the real C functions on
1,062,003 distinct words (all words of the binaries plus 600,000 random ones), it had
**0 mismatches**. [M]

x86-64 bytes emitted per instruction [M]:

| Instruction | Bytes |
|---|---|
| lwz, lbz, stw | 108–109 |
| stwu | 115 |
| rlwinm. | 88 |
| cmpwi, cmpw | 74–75 |
| bc | 41–42 |
| blr | 34 |
| rlwinm | 20 |
| addi, add, or | 17–18 |
| mflr | 12 |

A memory access is about six times the code of an `add`: bounds check, swap-window check
and an inline slow path. Overall 49–67 bytes are emitted per PPC instruction. About 35
loads or stores fill `BLOCK_ROOM`, so `MAX_BLOCK` 64 is not reached in memory-heavy code.

## 2. Static mix of real programs

186 files with distinct PPC code, 5.25 million instructions: Aminet programs, WarpOS and
PowerUp demos, Wipeout 2097, BlitzQuake, FreeSpace, Warp3D and StormMesa libraries. [M]

| | Share of instructions |
|---|---|
| Native | 83.2 % |
| Fallback | 16.8 % |
| Block-ending | 13.5 % |
| FP (all kinds) | 13.2 % |
| Loads / stores (FP included) | 23.3 % / 14.6 % |

Fallback by group, % of all instructions: FP load/store 7.3, FP arithmetic, compare and
convert 5.0, CR logic and mtcrf 1.8, FP moves and FPSCR 0.9, carry add/sub 0.6, sraw/srawi 0.5,
lmw/stmw 0.2, divw/divwu 0.1, other 0.4.

Top 15 mnemonics, % of all instructions: lfs 2.94, lfd 1.71, cror 1.43, stfs 1.40,
fmuls 0.99, stfd 0.79, fmr 0.77, fmadds 0.56, fsub 0.55, fcmpu 0.46, fsubs 0.46, frsp 0.44,
srawi 0.42, fctiwz 0.31, fmul 0.28.

Block ends: bc 45 %, bl 24 %, b 17 %, blr 8 %, blrl 5 %, bctr/bctrl 0.5 %.

Block length, mean 7.4 instructions. This counts only between block-ending instructions;
a branch into the middle makes real blocks shorter.

| Length | 1 | 2 | 3–4 | 5–8 | 9–16 | 17–32 | 33–64 | > 64 |
|---|---|---|---|---|---|---|---|---|
| % of blocks | 6.9 | 18.5 | 27.0 | 23.6 | 15.2 | 6.6 | 1.7 | 0.5 |
| % of instructions | 0.9 | 5.0 | 12.7 | 19.9 | 24.0 | 19.8 | 10.0 | 7.7 |

Selected programs [M]. The last column is a **rough proxy** [D]: each instruction is
weighted by 10 per enclosing loop, at most 1000.

| Program | Native % | FP % | Largest fallbacks (static %) | Loop-weighted fallback % |
|---|---|---|---|---|
| FreeSpace (WarpOS) | 88.1 | 5.3 | cror 5.5, lfs 1.5 | 18 |
| BlitzQuake (WarpOS) | 76.3 | 20.6 | lfs 6.3, stfs 3.3, lfd 1.9, fmadds 1.9 | 29 |
| Wipeout 2097 | 93.8 | 4.5 | lfd 1.2, srawi 0.9 | 13 |
| gearsppc (3.9 CD) | 69.7 | 27.4 | lfs 11.4, fmadds 3.5 | 21 |
| sKulpt | 79.8 | 18.0 | lfs 4.6, fmr 2.5 | 12 |
| mwi_ht (demo) | 76.0 | 18.0 | lfs 4.3, cror 4.1 | 31 |
| Sulaco (demo) | 66.5 | 29.7 | lfs 8.0, stfs 4.7, fmadds 3.3 | 38 |
| OPTION (demo) | 58.0 | 40.2 | lfs 10.1, fmuls 4.4 | 51 |
| MiniSlug (2D) | 97.2 | 0.4 | srawi 1.0 | 3 |

Checked against the dynamic runs, the loop weighting is poor in both directions: musicin
26 % against 41 % real, AFlops 25 % against 72 %, bzip2 5.7 % against 2.0 %. Use it only to
see that FP matters in 3D programs, not for a gain figure.

**`cror` is mostly a no-op.** In FreeSpace 33,856 of 34,419 are `cror 31,31,31`, nearly
all directly after a `b` or `bl` (not told apart), as the compiler's placeholder after a call. mwi_ht (4185 of 4606)
and mwi-tify (3335 of 3712) are the same. [M] The JIT calls `ppc_step` for each one, so one runs after every
such call returns. Translating `cror x,x,x` to nothing is trivial and safe, and removes about
5.4 % of FreeSpace's static instructions from the fallback list (of its 11.9 %). All `crxor` in
arc and AFinch clear one bit (`crclr`), also trivial.

## 3. Dynamic counts

Method: the copied interpreter ran with the copied JIT's own block rules. Each block was
compiled by the real `compile()` (the x86 bytes were made but not run), looked up in the
real table, and executed by `ppc_step`. Counts are therefore the JIT's own, with no timing
in them. `ppc_run` gave the same output as qemu-powerpc for integers, floats and control.

Inputs: a generated 938 KB text file (bzip2, crc2, arc, lha), a generated 4 s stereo WAV
(musicin), 2,000,000 Dhrystone runs. AFinch and AFlops have their own fixed loads.

| Program | M instr | Fallback % | FP % | Load+store % | Block length | Dispatches / 1000 instr | Fallbacks per block |
|---|---|---|---|---|---|---|---|
| bzip2 | 455 | 2.0 | 0 | 34 | 6.4 | 156 | 0.13 |
| crc2 | 354 | 3.2 | 0 | 14 | 5.0 | 199 | 0.16 |
| arc | 273 | 4.9 | 0 | 30 | 7.0 | 143 | 0.34 |
| lha | 625 | 1.3 | 0 | 32 | 12.2 | 82 | 0.16 |
| Dhrystone | 1340 | 0.15 | 0 | 48 | 6.1 | 164 | 0.01 |
| AFinch | 4298 | 4.8 | 0 | 43 | 7.0 | 143 | 0.33 |
| musicin | 1083 | 41.1 | 40.4 | 30 | 10.0 | 100 | 4.1 |
| AFlops | 10944 | 71.9 | 71.9 | 11 | 15.6 | 64 | 11.2 |

FP % includes FP loads and stores; those are also in the load+store column.

### Which fallbacks

| Program | Make-up of its fallbacks |
|---|---|
| bzip2 | carry add/sub 70 %, sraw/srawi 29 % |
| crc2 | srawi 99.9 % |
| arc | CR logic 41 %, carry (addic.) 31 %, lmw/stmw 19 %, srawi 10 % |
| lha | lmw/stmw 91 %, sraw/srawi 7 % |
| Dhrystone | divw 99.9 % |
| AFinch | crxor 100 % |
| musicin | FP load/store 58 %, FP arithmetic, compare and convert 38 %, FP moves/FPSCR 2.5 % |
| AFlops | FP arithmetic, compare and convert 91 %, FP load/store 7 %, FP moves/FPSCR 1.6 % |

Top 15 fallbacks, as a mean over ten jobs (those eight plus the short siod and PPCUnArj),
in % of executed instructions: fmadd 3.83, lfd 2.07, fmul 1.59, fadd 1.19, fsub 0.74,
stfd 0.72, crxor 0.68, fdiv 0.43, srawi 0.42, addic. 0.26, fmsub 0.19, stmw 0.16, lmw 0.16,
fneg 0.12, fcmpu 0.11. The FP entries come almost only from musicin and AFlops.

What native translation would remove [D from the counts]:
- **srawi/sraw, carry add/sub, CR logic, lmw/stmw, divw/divwu:** practically all fallbacks
  in the six integer programs. They are only 0.15–5 % of instructions, so the gain is small
  to moderate.
- **FP loads and stores alone:** 58 % of musicin's fallbacks, 7 % of AFlops'.
- **FP loads and stores plus arithmetic, compare and convert:** 96 % of musicin's and 98 %
  of AFlops'.

### Block exits

| Program | b, bl % | bc % | blr % | Length or page cut % | Fixed target % | Exits to the same block % | blr to the same place as last time % |
|---|---|---|---|---|---|---|---|
| bzip2 | 14.5 | 78.8 | 0.1 | 6.7 | 99.9 | 2 | 99 |
| crc2 | 25.3 | 66.7 | 8.0 | 0 | 92.0 | 0 | 100 |
| arc | 26.6 | 57.0 | 16.4 | 0 | 83.6 | 0 | 100 |
| lha | 27.0 | 64.6 | 7.0 | 1.4 | 93.0 | 11 | 38 |
| Dhrystone | 19.1 | 68.2 | 12.7 | 0 | 87.3 | 5 | 79 |
| AFinch | 33.3 | 33.3 | 33.3 | 0 | 66.7 | 6 | 38 |
| musicin | 9.4 | 86.3 | 3.9 | 0.5 | 96.1 | 36 | 59 |
| AFlops | 0 | 100 | 0 | 0 | 100 | 100 | – |

- `bctr` and native calls are below 0.05 % of exits in all eight.
- A one-entry "same target as last time" cache for `blr` would vary from 38 to 100 %, so a
  small return stack is worth comparing. That was not measured.
- bzip2's cuts are nearly all 4 KiB page ends (6.1 % of its exits).
- Conditional branches are taken 48–69 % of the time (AFlops 100 %).

### Inside a block

Per 100 executed instructions [M]. "Repeated" means the register was already loaded or
written in that block, with nothing kept across a `ppc_step` call.

| Program | GPR loads | of these repeated | GPR stores | CR writes (compare, Rc) | bc tests a CR field set in its block % |
|---|---|---|---|---|---|
| bzip2 | 130 | 79 | 64 | 12 | 92 |
| crc2 | 91 | 50 | 63 | 13 | 100 |
| arc | 87 | 62 | 62 | 12 | 100 |
| lha | 99 | 85 | 77 | 11 | 100 |
| Dhrystone | 109 | 80 | 67 | 10 | 88 |
| AFinch | 105 | 64 | 52 | 5 | 100 |
| musicin | 60 | 21 | 40 | 9 | 87 |
| AFlops | 34 | 12 | 9 | 6 | 100 |

- **Register caching** has something to win even in short blocks, and more once fallbacks
  are gone: musicin's 21 becomes 34 if registers survive the calls.
- GPR stores overwritten later in the same block are close to zero, so removing dead
  stores gains nothing.
- **Compare and branch fusion:** the compare is directly before the `bc` in 77–100 % of
  cases for bzip2, crc2, arc, lha and Dhrystone, but 47 % for musicin, 9 % for AFlops
  and 0 % for AFinch. The CR must still be written unless it is shown to be dead, which was not
  measured.

### Compiling and flushing

- Distinct blocks per program: 308–2681. Code made: 115–1256 KB of the 16 MiB.
- No block of these eight was compiled twice, and no cache filled up.
- 4–143 blocks cover 90 % of the executed instructions.
- Full flushes: 1–2 per program, since each makes few `RunPPC` calls. The tests with several
  calls had more: 15 in warpos_test, 11 in powerup_test. Each flush clears a 1 MiB table and
  forces recompiling, so programs that call `RunPPC` every frame deserve their own count.

### PPC to 68k crossings

Run68K, AllocVec and FreeVec calls per million PPC instructions: bzip2 0.98, crc2 0.16,
arc 1.5, lha 0.97, Dhrystone 0.06, AFinch 0.01, musicin 2.5, AFlops 0.01. The very short
runs are dominated by start-up (siod 326, PPCUnArj 137). **These are command-line tools.
Games will be far higher per instruction and need a count from a real run.**

## 4. Speed

Million PPC instructions per second of thread CPU time in `ppc_run`; two runs, except
AFlops (one run, stopped after 40 s). [M]

| Program | Interpreter, native arm64 | Interpreter, x86-64 under Rosetta | JIT, x86-64 under Rosetta | JIT / interpreter, both Rosetta |
|---|---|---|---|---|
| bzip2 | 297–333 | 176–204 | 450–523 | 2.6 |
| crc2 | 317–354 | 189–205 | 588–661 | 3.2 |
| arc | 336–384 | 165–201 | 554–663 | 3.3 |
| lha | 297–329 | 180–206 | 718–873 | 4.1 |
| Dhrystone | 312–351 | 191–213 | 839–1044 | 4.7 |
| AFinch | 342–360 | 192–244 | 892–1026 | 4.4 |
| musicin | 138–141 | 76–90 | 90–107 | 1.2 |
| AFlops | 34 | 19 | 22 | 1.15 |

**The Rosetta columns are distorted** and are not a prediction for a PC. Rosetta translates
the JIT's output again, and rounding-mode and exception-flag operations, which every FP
instruction here uses, may cost quite different amounts there.

- An FP fallback costs roughly 20 ns in musicin and 60 ns in AFlops under Rosetta, against
  1–2 ns for an average instruction of an integer program. FP fallbacks are then over 90 % of the
  time in both. [D, assuming 1.2 ns for the others]
- The native arm64 interpreter shows the same pattern: 29 ns per instruction in AFlops
  against about 3 ns in integer programs. [M]
- The likely cause is `arith()` in `ppc_cpu.c`, which clears and reads the host's exception
  flags for every operation and changes the rounding mode for singles. This was not profiled.
- Rosetta's `CLOCK_THREAD_CPUTIME_ID` runs 41.7 times too slow (24 MHz ticks given as ns;
  checked with `clk.c`). The Rosetta figures are corrected for that and agree with wall time.

## 5. What this suggests for the JIT, in order

1. **FP loads, stores and moves natively.** They carry little semantic risk: `lfd`, `stfd`,
   `fmr`, `fneg`, `fabs` copy or flip bits. `lfs` and `stfs` need the NaN and denormal
   handling of `load_single` and `store_single`.
2. **FP arithmetic.** The largest gain for 3D code and the largest risk: FPSCR, NaN choice,
   single rounding. A cheaper `arith()` helps without touching the JIT, and helps the
   interpreter too.
3. **Block linking for direct branches and page cuts**, 84–100 % of exits in most programs.
   A flush and the instruction limit must still be able to stop linked code.
4. **`cror x,x,x` as nothing and `crxor x,x,x` as a bit clear** come first here: a few lines,
   no risk seen, and `cror` matters in the games and demos that use it. Then **srawi/sraw, the carry group, the other CR logic, divw/divwu, lmw/stmw.** Simple and low risk; they
   nearly empty the integer fallback list.
5. **Register caching in a block and compare/branch fusion.** Real but more invasive; worth
   more after 1, 2 and 4, because fallbacks force registers back to memory.

The time share of dispatching, memory checks and register traffic was not separated, so
there is no speed-up figure for 3 and 5.

## 6. Limits

- No game or 3D program was run. ppc_host has no graphics, so for those only static data exists.
- No native x86-64 machine was available. Every JIT timing is under Rosetta.
- Two FP programs only, both mainly double precision. 3D code is mostly single precision,
  which takes the slower path in `arith()`.
- Static code was found by heuristics (256-byte windows in which 95 % of words decode), so some
  data is counted as code and small pieces of code are missed. Closely related versions of
  one program each count.
- `mpencode` was left out (a broken build according to the job file).

## 7. Possible bugs seen (not fixed)

1. **`tests/ppc_host/build.sh` no longer builds on macOS.** `runtime/include/amithlon_fb_abi.h:21`
   includes `<linux/types.h>`, reached from `ppc_daemon.c:38` since commit 995abd6.
   Reproducer: `sh tests/ppc_host/build.sh /some/empty/dir` on a Mac. PPC.md says macOS works.
   The copies used two small stand-in headers.
2. **A finished PPC task's JIT memory is never freed** (from reading, not reproduced).
   `ppc_jit_enable` (`ppc_jit.c:55`) allocates a 1 MiB table and a 16 MiB mapping.
   `task_finish` (`ppc_daemon.c:1374`) frees the task but not `cpu.jit`, and there is no
   function for it. A program that keeps creating PPC tasks would leak at least the touched part
   each time. Suggested reproducer: CreateTaskPPC in a loop, watching the daemon's memory.
3. **On an arm64 host, 2 of 3000 random FP cases differ from qemu** (seed 1: case 1678 `frsp.`
   flags, case 2576 sign of a zero from `fnmsub`). The x86-64 build, interpreter and JIT, had 0 differences, so
   this affects the test harness on a Mac, not the product.
   Reproducer: `ppc_run random1.elf` built for arm64, then `random_test.py compare`.
4. **The instruction count is not exact with the JIT** (from reading). `ppc_jit.c:795` adds
   the whole block even if it stopped early, and `ppc_cpu.c:1325` uses the non-volatile `done`
   after `longjmp`, whose value C leaves undefined. This affects statistics only.

## 8. Repeating it

Everything is in `/Volumes/Data/amithlon/build/optimize-scratch/measure/`:

| File | Purpose |
|---|---|
| `ppcdec.py`, `static.py` | classifier and hunk/ELF reader; static tables: `python3 -I static.py OUT.json DIR...` |
| `xcheck.c`, `xcheck.py`, `sizes.py` | classifier against the real `translate()` (on the `.words` files `static.py` writes); emitted sizes |
| `loops.py`, `cror.py`, `cror2.py` | loop-weighted proxy; what the `cror`s are |
| `patch.py`, `stats.h` | the changes made to the copies in `src/` (already applied; needs fresh copies to run again) |
| `jobs.sh`, `jobs.txt` | dynamic run: `PPC_STATS=../stats sh jobs.sh bin-sim out/sim 4` |
| `elf.sh` | the `tests/ppc_cpu` programs |
| `analyze.py`, `agg.py` | dynamic tables: `python3 -I analyze.py out/sim.json out/sim/*`, then `python3 agg.py` |
| `timing.sh`, `timing.py`, `clk.c` | speed table, clock check |

The builds use the copied `build.sh` with
`EXTRA="-DMEASURE_SIM -I.../src/runtime/shim -w"` (`bin-sim`), or `-DMEASURE_TIME` (`bin-time`,
and `bin-x86` with `CC="cc -arch x86_64"`).
