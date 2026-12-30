# Optimisation assessment: PPC JIT core and 3D

Branch `optimize`, 2026-12-31. Assessment only: no source file was changed. Suspected bugs found on the way are in
[BUG_REGISTER.md](BUG_REGISTER.md) and were not acted on.

The detail behind every item (file:line, the code as it is, the proposed change, how to verify) is in the area reports:

| Area | File | Item IDs |
|---|---|---|
| PPC JIT translator | [jit-translator.md](jit-translator.md) | JIT-n |
| Interpreter, FPU, PPC/68k crossing | [ppc-core-and-crossing.md](ppc-core-and-crossing.md) | CPU-n, XC-n |
| Host 3D renderer and GL stream | [3d-host.md](3d-host.md) | R3D-S-n, R3D-A-n |
| Amiga-side 3D libraries | [3d-amiga-side.md](3d-amiga-side.md) | A3D-S-n, A3D-A-n |
| Measurements | [measurements.md](measurements.md) | |

## How far the numbers can be trusted

- **No game or 3D program was run or timed.** For those there are static instruction counts only.
- **JIT timings were taken under Rosetta 2 on the Mac.** Ratios are usable, absolute times are not PC times, and runs
  vary by 10-15 %.
- **All 3D and crossing gains are estimates from reading the code**, except where marked measured.
- I checked these claims against the source myself: the JIT has no FP case at all; every RunPPC drops all translated
  blocks (`ppc_daemon.c:1700`); `arith()` calls the glibc `fe*` functions per operation; `glFinish` follows every
  served batch (`render3d_serve.c:185`); JIT memory is only freed on a failed start; the ES buffer swap runs each
  layout to the end of the buffer (`glstream.c:702-716`). The rest is as the reviewers reported it.
- Risk classes: **SAFE** = same behaviour by construction and covered by an existing test. **CARE** = same behaviour
  if done right, and a test has to be added first. **AVOID** = can change what a program sees.

## What the measurements say

Static mix over 186 real PPC binaries (5.25 M instructions; FreeSpace, BlitzQuake, Wipeout 2097, demos):

| | Share of instructions |
|---|---|
| Translated natively | 83.2 % |
| Through the interpreter (`call_step`) | 16.8 % |
| of which FP loads and stores | 7.3 % |
| of which FP arithmetic, compare, convert | 5.0 % |
| of which CR logic | 1.8 % |
| of which FP moves, carry add/sub, `sraw`/`srawi` | 2.0 % |

- The JIT translates **no FP instruction**, not even `lfd`/`stfd`.
- `cror 31,31,31`, a compiler no-op, is about 5.4 % of FreeSpace's code and costs an interpreter call each time.
- Cost per instruction (measured, Rosetta): translated integer 0.25-0.7 ns; through `call_step` 3.6-5 ns; `fadd` 41 ns;
  single-precision FP 125-141 ns.
- JIT against interpreter (both Rosetta): 2.6-4.7x on integer programs, **1.15-1.2x on the two FP programs**. In those,
  FP fallbacks take over 90 % of the time (derived).
- Blocks are short: 7.4 instructions on average, and the dispatcher is entered 64-199 times per 1000 instructions.
  84-99.9 % of block exits have a fixed target.

So for games, which are FP-heavy, the PPC CPU is close to interpreter speed today. FP is the first thing to fix.

## Recommended: SAFE items

### PPC

| ID | Change | Gain | Basis |
|---|---|---|---|
| JIT-4 (part) | `cror`/`crxor` no-op forms emit nothing; native `srawi`, cache hints | `srawi` 9x per instruction; removes about 5 % of FreeSpace's instructions from the fallback path | measured (Rosetta) + static count |
| JIT-2 | Native `lfd`, `stfd`, `fmr`, `fneg`, `fabs`, `fnabs` | 7-27x on these; they are about 8 % of all instructions; removes 58 % of musicin's fallbacks | measured (Rosetta) + counts |
| JIT-1 / XC-1 | After a flush, compare each block with its source words instead of dropping all blocks | about 24 us + 0.4 us per live block, per flush and thread; every RunPPC flushes today | measured parts |
| CPU-1 | FP status through MXCSR, not `feclearexcept`/`fetestexcept`/`fesetround` | several hundred cycles down to a few tens per FP operation, in interpreter and JIT fallback alike | estimate |
| JIT-4 (rest) | Native `cntlzw`, CR logic, `mtcrf`, carry forms | removes practically all integer fallbacks together with `lmw`/`stmw`, `divw` | estimate |
| XC-5 | Repeat a missed signal after 1-2 ms, not 20-40 ms | removes stalls; how often they occur is unknown | estimate |
| CPU-3..5, XC-6..9, JIT-6..9 | Small costs (dead `feclearexcept`, time base, `lmw`/`stmw`, pool allocation, list walks, per-block bookkeeping) | tens to hundreds of ns each; JIT-6 was not visible above noise | estimate |

Prototypes of JIT-1, JIT-2 (without `lfs`/`stfs`), `srawi` and the cache hints matched the interpreter on 40,000 random
sequences. JIT-1 needs one property confirmed in review: `translate()` depends only on pc, the instruction words and
the memory size.

### 3D

| ID | Change | Gain (estimate) |
|---|---|---|
| R3D-S-1 | No `glFinish` after each served batch | 0.5-1 ms per frame at 1000 triangles; also removes BUG-R3D-2 |
| R3D-S-4 | No framebuffer re-attach and completeness check per batch | 1-5 ms at 500-2000 batches |
| R3D-S-2 | No reload of the target for a Z-only clear | 0.5-1 ms per frame for programs that clear Z before colour |
| R3D-S-3 | Read and write whole pictures, not rows | 0.2-0.5 ms per full-screen frame, less tearing |
| A3D-S-1 | Skip a Warp3D state message equal to the last one | 144 bytes, one state apply and one broken batch each |
| A3D-S-3 | No flush and wait when nothing was drawn | one round trip, at least once per MiniGL frame |
| A3D-S-4 | 32-bit swaps and copies instead of byte loops in `warp3d.elf` | 0.2-0.4 ms per 2000 triangles; check the disassembly first |
| R3D-S-10 | 8-bit nearest-colour table computed lazily | 6-7 ms per palette change (measured); 8-bit targets only |
| R3D-S-7 | Notice a screen flip at once | up to 30 ms less delay, no extra fps |
| A3D-S-7, R3D-S-6 | Cache constant `glGet` answers; mipmaps only when used | one round trip per query; tens of us per upload |

R3D-S-1 is the one I would still treat with care: the reviewer's reasoning is that readbacks wait by themselves, which
I did not verify. Compare pictures (`w3d_host`, the Quake recipes) before and after.

## Worth doing, with a test first: CARE items

| ID | Change | Gain | What can go wrong | Test to add |
|---|---|---|---|---|
| JIT-3 | FP arithmetic fast path, round-to-nearest only, without fenv calls | `fadd` 3.4x, single precision 10-12x (measured, Rosetta). Probably the largest gain for 3D programs | FPSCR bits and results at the edges. An earlier prototype had an underflow error | the reviewer's 60 M random-operation comparison against today's `arith()`, as a repo test; BUG-JIT-3 fixed first |
| JIT-2 (`lfs`/`stfs`) | Native single-precision load and store | with JIT-2, about half of all `call_step` uses | denormal and NaN conversion; not prototyped | random loads and stores in `random_test.py` |
| JIT-5 | Direct jumps between blocks | 4x on loops of 5-instruction blocks (measured, synthetic) | the stop and limit checks, and unlinking on flush | loop tests with a stop request and self-modifying code |
| XC-3 | PPC thread spins 20-50 us before it sleeps | 3-10 us per crossing | needs more than one CPU; burns a core if the bound is wrong | XC-0 benchmark |
| XC-2 | 68k side polls before `Wait` | 10-30 us per back-to-back call; largest for Warp3DPPC | lost wake-ups; BUG-XC-1 must be fixed first | XC-0 benchmark, `warpos_test` |
| R3D-S-9 | Join fans and strips into triangle lists | several ms at 1000 polygons; probably the largest for MiniGL and Quake-type programs | last-bit interpolation differences; Z EQUAL multi-pass | `w3d_host` picture comparison, fan/strip against lists |
| A3D-S-2 | Static MiniGL: no `W3D_WaitIdle` per texture upload | 2-5 ms per avoided flush at 640x480x16 | needs BUG-A3D-1 and -2 fixed; only programs linked with our `libmgl.a` | texture reuse test |
| A3D-S-5 | GL: inline arrays up to 64 KiB, 1 MiB ring | one round trip per large draw (Quake III) | BUG-A3D-10 (calls over 128 KiB dropped) | large-array case in `gl_stream` |

## Not recommended: AVOID

| Item | Why |
|---|---|
| Queueing or batching Warp3DPPC calls (A3D-S-9, XC-12) | Programs use the return codes and reuse vertex memory. The two reviewers disagreed (CARE against AVOID); I side with AVOID until one PPC call has been timed |
| Register caching and lazy CR in the JIT (JIT-13) | Precise faults in the middle of a block need every register in memory. 55-86 % of register loads are repeats, so the gain is real, but it is a rewrite of the translator |
| Dropping bounds, flush or stop checks (JIT-14) | Faults and self-modifying code |
| `-march=native`, `-ffast-math` (CPU-6) | Different machines; FP results |
| `W3D_Flush` that only submits, asynchronous swap, swap straight to the window, collecting `glBegin`/`glEnd` in the client | Programs read the frame buffer directly between calls |
| Presenting the 3D texture directly, asynchronous readback, GL converting to RGB565 | Driver differences; ordering against direct drawing |
| W3D_CLAMP border colour (R3D-A-7), mip filters 4 and 5 (BUG-R3D-19) | The Warp3D header and autodoc contradict each other; no evidence which is right |

## 3D accuracy and compatibility

| ID | Change | Class |
|---|---|---|
| A3D-A-1 | `W3D_GetState` with several bits answers "any", as the original does | SAFE |
| A3D-A-2 | `W3D_UpdateTexSubImage` with a null image uses the texture's own | SAFE |
| A3D-A-3 | `W3D_FillStencilBuffer` with depth 16 and 32 | SAFE |
| A3D-A-6, A-7 | More `glGetIntegerv` names and vertex arrays in MiniGL | SAFE |
| R3D-A-4 | Fall back to ES 3.0 (2.0 for ogles2) when 3.1 is missing | SAFE |
| R3D-A-1, A-2, A-3 | Alpha test at 8 bits; chroma key tolerance; destination alpha reads 1 on targets without alpha | CARE |
| A3D-A-4, A-5, A-8 | Release/Flush/UploadTexture do nothing today; `glClear` ignores the depth mask; pens on 8-bit targets | CARE |
| R3D-A-5, A-6 | Dithering (optional, off by default); colour and Z clamping | CARE, no program known to need them |

All 84 Warp3D V4 function offsets, registers and public structures match the SDK.

Three register entries give wrong pictures in correct programs and matter more than any accuracy item above:
BUG-R3D-1 (ES buffers swapped twice), BUG-A3D-1/2 (texture data read after the call returned) and BUG-A3D-11
(mipmap mask ignored).

## Suggested order

1. Measure first: a PPC/68k ping-pong and FP benchmark in `warpos_test` (XC-0), and a per-frame counter of states,
   flushes, texture loads and round trips in the renderer. Both are SAFE and replace most estimates in this report.
2. JIT: the `cror`/`crxor` no-ops and `srawi`, then JIT-2 without `lfs`/`stfs`, then JIT-1.
3. CPU-1, then JIT-3 behind the comparison test.
4. 3D: R3D-S-4, S-2, S-3, A3D-S-1, S-3, S-4; R3D-S-1 with a picture comparison.
5. Time on a real PC, then decide on JIT-5, XC-2/XC-3 and R3D-S-9.

## Gaps in the tests

- `random_test.py` has no loads, stores, branches or rounding modes other than nearest.
- Nothing tests a fault inside a native call, two 3D contexts or programs at once, reuse of an image buffer right after
  a texture update, ES buffers with more than one layout, or very large GL arrays.
- `tests/ppc_host/build.sh` no longer builds on macOS (register: BUG-M-1).

## Not covered

The 68k JIT, the PowerUp ELF loader in `amiga/ppc/ppc_library.c`, and any timing on real hardware.

Scratch programs and scripts are in `/Volumes/Data/amithlon/build/optimize-scratch/` (`jit`, `cpu`, `r3d`, `a3d`,
`measure`; about 110 MB in `measure`). `measurements.md` section 8 says how to repeat the runs.
