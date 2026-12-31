# What was done on `optimize`, and the regression tests

2026-12-31. Steps 1 to 4 of [REPORT.md](REPORT.md). Nothing here has run on a real x86-64 PC: the JIT was tested
under qemu-x86_64 and Rosetta, the renderer on llvmpipe, and Amithlon itself under QEMU's emulation in the build VM.

## Changes

| Commit | What |
|---|---|
| PPC | The JIT compiles the CR logic, `mcrf`, `mtcrf`, `srawi`, `cntlzw`, the carry adds and subtracts, the cache hints, `lfd`/`stfd` (all forms) and `fmr`/`fneg`/`fabs`/`fnabs`. After a flush a block is compared with its instructions and compiled again only if they changed. On x86-64 the FP status goes through MXCSR. Single-precision arithmetic and double add, subtract and multiply take a short path when rounding is to nearest and MXCSR really is in that mode |
| 3D renderer | Framebuffer attached and checked only when it changes; no load of the bitmap for a clear of Z alone; whole pictures read and written in one piece when rows have no gap; a Warp3D batch ends with `glFlush`. GL and ES batches keep `glFinish`. Counters per frame: `amithlon.count3d=N` |
| Warp3D | No state message equal to the last one sent; no flush when the ring's last command is this context's flush; `memcpy`/`memset` of `warp3d.elf` move longs. `warpos_test bench` |

Left out on purpose: `lfs`/`stfs`, double `fdiv` and double `fmadd` on the short path, direct jumps between blocks,
`glFinish` for GL programs (not shown to be unobservable).

One intended difference in behaviour: if a program writes into the bitmap between a Z clear and its first drawing,
without a lock or flush, the renderer now sees those pixels. Before, it had already loaded the bitmap.

## Tests outside Amithlon (build VM)

| Test | Before | After |
|---|---|---|
| `ppc_cpu`: arm64 interpreter, x86-64 interpreter, x86-64 JIT; 300,000 random instructions each against qemu-powerpc | pass | pass |
| `swap_test`, interpreter and JIT | pass | pass |
| new `fp_test`: the FPU against the code before, results and FPSCR | – | 100,000,000 operations with FMA, 60,000,000 without: 0 differences |
| new `jit_test`: JIT against interpreter | – | 307,618 single instructions, 334,560 loads and stores at the edges, 200,000 sequences (a quarter over a page end), flushes: 0 differences |
| `ppc_host`: 24 real PPC programs, x86-64 JIT | – | same exit codes; 153 of 162 output files identical, the other 9 differ in times, file dates or thread order |
| `w3d_compare` | 157 cases, 56 known differences, 0 failures | same |
| `w3d_host` | 90 of 90 | 90 of 90 |
| `gl_stream` | 64 of 64 | 64 of 64 |
| new `pictures.sh`: 252 pictures against the renderer before | – | all byte-identical, direct and through the serve thread |
| new `ring_run.sh`: the ring and pictures of a scripted run of Warp3D calls | – | pictures and return values identical; 28 % fewer state messages, half the flushes on the generated sequence |

The 3D rows were run again with the renderer's and the library's changes together.

## Tests in Amithlon, old build against new

Both builds were made from scratch (`build/old` from cfeb097). Two instances at a time.

| Run | Result |
|---|---|
| `warpos_test`, crc2, bzip2, AFinch, AFlops | same output; PASS |
| `powerup_test`, lha, arc, Dhrystone, musicin | same output; PASS |
| `w3d_test` 29/29, `agl_test` 19/19, `es_test` 24/24, `mgl_test` 13/13, `clut_test` 14/14 | same on both |
| gears, Engine, WarpTest, Cow3D, New Age, BlitzQuake (PPC), wipEout 2097 (PPC) | the same pictures; BlitzQuake reaches its demo much sooner on the new build |
| GLSokoban, ImuBox, ReBirth | identical screenshots on both |

Two things looked like regressions and were not:

- **wipEout 2097 sometimes never opens its setup window.** The old build does it too: 2 of 13 starts, against 13 of 35
  for the new build and its variants. Every variant stalled (new JIT with old FPU, without the native FP instructions,
  without the native integer ones, with blocks dropped at a flush). In a stalled run the PPC trace is the same as in a
  good one up to the first task's last `RunPPC returns`; the 68k side then never starts the second task. See
  BUG-REG-1. Whether the new build stalls more often is not settled by these counts.
  **Fixed since** (see the register): the second program to open `powerpc.library` during its first open was turned
  away. 12 of 12 starts with the fix.
- **Engine and WarpTest stayed at the screen-mode requester.** The test's click comes 8 s after the start and
  sometimes before the requester; the old build missed it too.

## Speed

`warpos_test bench` in Amithlon, one instance at a time, old against new. This is emulation inside emulation: only
the ratio means anything, and single figures move by 10-20 % between runs.

| | Old | New |
|---|---|---|
| RunPPC round trip | 520-570 us | 270-380 us |
| Run68K round trip | 260-280 us | 245-260 us |
| `fp_single_mul_add` | 0.77-0.81 M/s | 1.70-1.77 M/s |
| `fp_double_mul_add` | 1.40-1.42 M/s | 1.79-1.87 M/s |
| `fp_double_fmadd` | 2.39-2.43 M/s | 2.69-2.88 M/s |
| `fp_load_store` | 1.91-1.92 M/s | 7.1-7.4 M/s |
| `matrix_x_vertex` | 0.079-0.091 M/s | 0.174 M/s |
| `int_loop` | 13.0-13.1 M/s | 7.6-8.2 M/s |
| `int_load_store` | 10.2-10.3 M/s | 6.7-7.4 M/s |

Under Rosetta (the JIT worker's figures, million PPC instructions a second): musicin 82 to 156, AFlops 20 to 26,
bzip2 426 to 507, Dhrystone unchanged.

### Open: the integer loop is slower in Amithlon under QEMU

`int_loop` and `int_load_store` are 30-40 % slower with the new `ppc_jit.c`, in every run. What is known:

- It comes from `ppc_jit.c`, not `ppc_cpu.c` (builds with one new and one old file).
- The x86 code for the loop is the same as before, and so is the dispatch loop in substance (disassembly compared).
- A counting build shows nothing odd: 49 block misses and 2166 flushes in 16 million dispatches.
- The same loop takes the same time with the old and the new JIT under qemu-x86_64 user mode (8.0-9.9 s against
  8.3-8.4 s for 300 million iterations), and under Rosetta.
- These variants did not bring the speed back: blocks dropped at a flush as before; the instruction copies outside the
  code pages; no block over a page end.

My guess is the address layout under QEMU's system emulation (its cache of translated blocks), which a real CPU does
not have. It is a guess. **Run `warpos_test bench` with both builds on a real PC before merging.**

## To check on real hardware

- `warpos_test bench`, old against new (above).
- `JIT=1 sh tests/ppc_cpu/run.sh` natively, on a CPU with FMA and one without.
- Warp3D without `glFinish`: Intel, NVIDIA, virtio-gpu; the presenter's frame rate under heavy 3D.
- Quake and a MiniGL title against screenshots from before.

## How to repeat the Amithlon runs

Scripts are in `/Volumes/Data/amithlon/build/optimize-scratch/reg/` (copies of what ran in the VM's home):
`reg.sh SET old|new` (sets wos, bench, bench1, pup, pupb, pup2, w3d), `ab_opt.sh JOBS` (demo pictures, old above
new, into `build/ab-opt`), `stall.sh A B ROUNDS` (short wipEout starts). They expect the old build in
`runtime/build/old` (initramfs, `ppc`, `warp3d`).

## Bugs fixed afterwards

At the user's word: BUG-REG-1 and the register's first section, "wrong results in correct programs". Each has a test
that fails without the fix. What was done is in the register, entry by entry.

| Bug | Test added | Before | After |
|---|---|---|---|
| BUG-REG-1 second open of `powerpc.library` during the first | `tests/ppc/open2.c` (in Amithlon); wipEout starts | FAIL; 13 of 35 starts failed | PASS; 12 of 12 |
| BUG-R3D-1 ES buffers swapped twice | `gl_stream`: a planar buffer, two index ranges | 2 checks fail | pass |
| BUG-JIT-1 faulting native call skipped under the JIT | `jit_test`: handlers that touch a hole | 4 differences | 0 |
| BUG-A3D-1, -2 texture images read late | `w3d_host`: image changed after the drawing; parts through one buffer; update before the drawing | 6 checks fail | pass |
| BUG-A3D-11 mipmap mask | `w3d_host`: mask 1 and a list of one | 2 checks fail | pass |
| BUG-A3D-5 lost flush | `w3d_host`: A draws, B draws, A is flushed | 1 check fails | pass |
| BUG-A3D-3, -4 one current GL context for all | `gl_stream`: two contexts in turn, swap and agl call | 2 checks fail with the context ignored | pass |
| BUG-REG-13 wipEout's menu stays black | `warpos_test`: a second PPC task waits at a port of the 68k program; wipEout starts | FAIL; 4 of 11 starts black (with the renderer's trace on) | PASS; 0 of 12 |

Afterwards, outside Amithlon: `w3d_host` 0 of 106 failed, `gl_stream` 72 of 72, `w3d_compare` 157 cases with 55 known
differences (one less) and 0 failures, the 252 pictures identical, `ppc_cpu` passes on arm64 and x86-64 with and
without the JIT. The scripted Warp3D run (`ring_run.sh`) draws the same pictures as before once BUG-REG-14 is taken
out of the old code; the flush fix then writes pictures the old code lost. `ring-expected.txt` was recorded again.

In Amithlon with all fixes: w3d_test 29/29, agl_test 19/19, es_test 24/24, mgl_test 13/13, clut_test 14/14. ReBirth
and GLSokoban draw byte-identical screenshots to the build before; gears, Cow3D and wipEout 2097 (setup, title, loading,
race) look the same. wipEout now and then stayed black after its title, on the build before the Warp3D fixes too
(BUG-REG-13, fixed after them).

The texture images cost more ring space (the texels travel in it) and no round trip, except for images over 128 KiB,
which the renderer reads as before while the call waits.
