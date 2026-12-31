# Bug register

Suspected bugs noticed during the optimisation assessment (branch `optimize`, 2026-12-31). **None was fixed** at first; the ones fixed since, at the user's word, are
marked **FIXED** with what was done.

- File:line, the scenario and what was checked are in the area report named by the ID prefix: JIT =
  [jit-translator.md](jit-translator.md), CPU/XC = [ppc-core-and-crossing.md](ppc-core-and-crossing.md), R3D =
  [3d-host.md](3d-host.md), A3D = [3d-amiga-side.md](3d-amiga-side.md), M = [measurements.md](measurements.md).
- Confidence: **run** = shown by running code; **read** = confirmed by reasoning over the code, not reproduced;
  **probable**; **suspicion**.
- Entries found by two reviewers independently are merged and carry both IDs.
- I re-read the code myself only for BUG-R3D-1 and BUG-JIT-2. Everything else is as reported.

## Wrong results in correct programs (review first)

| ID | What | Confidence | Severity |
|---|---|---|---|
| BUG-R3D-1 | **FIXED.** ES vertex/index buffers with several layouts or index offsets were byte-swapped twice: garbage geometry. Each value is now swapped once (`es_swap_all`), and the same layout at another offset in step is one way of reading, not a new one. `tests/gl_stream`: positions then colours in one buffer, two index ranges (3 checks failed before, 68 of 68 now) | run | was high |
| BUG-A3D-1, BUG-R3D-6 | **FIXED.** `W3D_UpdateTexSubImage` read the image after the call returned. The texels now go into the ring with the command (`r3d_texture.inline_data`); what does not fit a command is read by the renderer and waited for. `tests/w3d_host`: two parts through one buffer | run | was high |
| BUG-A3D-2 | **FIXED** with the same change: a whole image is copied at the drawing that first uses it (as before, so that programs may fill it after `W3D_AllocTexObj`), `W3D_UpdateTexImage` takes effect at the next drawing as the autodoc says, and nothing in the ring points at the program's memory once a call has returned, so freeing needs no wait. Found on the way and fixed: a part update before the first drawing made the whole first image come from the part's buffer; `W3D_UpdateTexSubImage` without an image now takes the rectangle from the texture's own image, as the original does (one known difference less in `w3d_compare`) | run | was medium-high |
| BUG-A3D-11, BUG-R3D-7 | **FIXED.** The `W3D_ATO_MIPMAP` mask is honoured: the list has the levels the mask does not name, the rest are made from the first image, and the program's levels go on top again after the first image is sent anew (which also covers BUG-R3D-8 for whole images). `tests/w3d_host`: mask 1 with one image in the list | run | was medium |
| BUG-A3D-3 | **FIXED** for agl: the current context is each task's own (a table in `agl_library.c`), and every agl call carries its task's context to the native side, which makes it current if another is. MiniGL and ogles calls already named their context. `tests/gl_stream`: two contexts in turn | run (outside Amithlon) | was medium-high with two programs |
| BUG-A3D-4 | **FIXED.** The swaps (and the finish) name their context: `gln_control`'s third argument. `tests/gl_stream`: a swap after another context was made current | run (outside Amithlon) | was medium |
| BUG-A3D-5 | **FIXED.** A context's flush is sent when it has drawn since its last one, whichever context the last command was for. `tests/w3d_host`: A draws, B draws, A is flushed | run | was medium |
| BUG-JIT-1, BUG-XC-8 | **FIXED.** A native call or `sc` whose handler faulted was skipped under the JIT; the interpreter retried it. `ppc_run` now puts pc back at the call in both (`in_call`, `call_pc` in `struct ppc_cpu`). `jit_test`: handlers that fault (4 differences before, 0 now) | run | was medium |

## PPC: crossing and daemon

| ID | What | Confidence | Severity |
|---|---|---|---|
| BUG-XC-1 | State is visible before its Signal: a late Signal can hit a freed signal bit or an ended task | read | medium |
| BUG-JIT-2, BUG-XC-3, BUG-M-2 | A finished PPC task's JIT memory is never freed (1 MiB table plus used code pages; `ppc_jit.c:55`, `ppc_daemon.c:1374`) | read | medium |
| BUG-XC-4 | 48 mirrors need 12 MiB, the pool has 8 MiB: RunPPC fails after about 31 tasks (about 4 with 2 MiB stacks) | read | medium |
| BUG-XC-5 | A task deleted during a server call leaves `server_busy` set: all independent tasks' 68k calls hang | read | medium |
| BUG-XC-7 | PowerUp ports keep a pointer to an ended task (use after free); ports and timers survive a reset | read | medium |
| BUG-XC-11 | A bad pointer on the daemon's main thread ends the daemon; the next send probably kills the emulator with SIGPIPE | probable | medium |
| BUG-XC-12 | RawDoFmtPPC/PPCRawDoFmt never deliver the final 0; compare with the original libraries first | probable | medium |
| BUG-JIT-8, BUG-XC-21 | JIT code space is not reclaimed at nested depth: a 68k main loop that keeps calling RunPPC ends up interpreted | read | medium, speed only |
| BUG-XC-2 | PowerUp kernel call reads `mask` from the 68k's stack after `done = 1` | read | low-medium |
| BUG-JIT-3, BUG-XC-9 | The host rounding mode of a nested PPC call leaks into the outer code | read / probable | low |
| BUG-XC-6 | Task removal does not wake a task waiting on a semaphore or the server | read | low |
| BUG-XC-10 | A repeating PowerUp timer with period 0 loops forever with the global lock held | read | low |
| BUG-XC-13 | `c_format` cuts `%s` at 511 characters; `spec[32]` can overflow | read | low |
| BUG-XC-14 | A mirror is found by task address only: a new task can inherit old state | read | low |
| BUG-XC-15 | A double `FreeVecPPC` reaches the 68k's FreeVec | read | low |
| BUG-XC-16 | Small leak in RunPPC when the call block cannot be allocated | read | low |
| BUG-XC-17 | PPC system time is UTC, the 68k's is local time | probable | low |
| BUG-XC-18 | `map_emulator` keeps old VRAM values for a new emulator | suspicion | low |
| BUG-XC-19 | A full message queue or FIFO loses the message and the caller hangs | read | low |
| BUG-XC-20 | The Makefile omits four headers from the daemon's prerequisites: stale builds | read | low |

## PPC: interpreter, FPU, JIT

| ID | What | Confidence | Severity |
|---|---|---|---|
| BUG-JIT-4, BUG-CPU-1 | FPSCR underflow (UX) follows x86, not PowerPC, at the edge of the denormals | read for `frsp`; probable for doubles | low |
| BUG-CPU-2 | With FPSCR[VE] = 1 an invalid operation still writes frD | read | low |
| BUG-JIT-5, BUG-CPU-3 | `sync`/`eieio` emit no host fence | suspicion | low |
| BUG-CPU-4 | `lwarx`/`stwcx.` compare by value (A-B-A) and mix byte order in the swapping window | suspicion | low |
| BUG-JIT-6 | A memory size that is not a multiple of 4 KiB gives a garbage stop code; the daemon cannot reach it | read | latent |
| BUG-JIT-7 | The JIT fetches code in video memory without the byte swap; the interpreter swaps | read | negligible |
| BUG-JIT-9, BUG-CPU-5 | FP code is built without `-frounding-math`: the compiler may reorder FP operations across fenv calls | suspicion | none today |
| BUG-M-4 | The JIT's instruction count is not exact (`ppc_jit.c:795`, `ppc_cpu.c:1325`) | read | statistics only |

## 3D: host renderer and GL stream

| ID | What | Confidence | Severity |
|---|---|---|---|
| BUG-R3D-3 | Each buffer swap leaves `GL_INVALID_ENUM` in ES contexts | read | medium |
| BUG-R3D-2 | `glFinish` inside glBegin/glEnd gives the program a false GL error (`render3d_serve.c:185`) | read | low-medium |
| BUG-R3D-4 | A buffer swap with a pixel pack buffer bound shows uninitialised memory | read | low-medium |
| BUG-R3D-5 | ReadZ returns old values when face culling is on | read | low-medium |
| BUG-A3D-12, BUG-R3D-8 | Updating level 0 overwrites or loses the program's own mip levels | read | low |
| BUG-A3D-9, BUG-R3D-9 | `glPopClientAttrib` does not restore the client's state; stale array enables can crash `amithlon-gl` | read / probable | low-medium |
| BUG-R3D-10 | Vertices beyond 2^31 pixels empty the drawn box: the drawing is not copied out | partly run | low |
| BUG-R3D-11 | Scissor sums can overflow | suspicion | low |
| BUG-R3D-12 | Sync objects are never released with their context (table of 256) | read | low |
| BUG-R3D-13 | Shared ES contexts keep separate buffer shadows | probable | low |
| BUG-R3D-14 | A GL window resize clears with the program's scissor and masks active | read | low |
| BUG-R3D-15 | Constant-colour blending always uses 0 but is reported as supported | read | low |
| BUG-R3D-16 | The texture part check can wrap (hardening) | read | low |
| BUG-R3D-17 | The GL decoder does not check the length of scalar arguments | suspicion | low |
| BUG-R3D-18 | A dead size check; clients time out after the 3D thread ends | read | low |
| BUG-R3D-19 | Mip filters 4 and 5 may be exchanged; header and autodoc contradict each other. Do not change without evidence | suspicion | unknown |

## 3D: Amiga-side libraries

| ID | What | Confidence | Severity |
|---|---|---|---|
| BUG-A3D-7 | The GL present step does not check `p96LockBitMap`: a failed lock writes to a random address | probable, unlikely to occur | high |
| BUG-A3D-6 | The clear colour on 8-bit targets is taken as ARGB, not a pen | read | medium-low |
| BUG-A3D-8 | `minigl.library`'s converted textures ignore unpack alignment and row length | read | medium-low |
| BUG-A3D-15 | agl offers `GL_EXT_paletted_texture`, which Mesa probably no longer has (not checked) | probable | medium-low |
| BUG-A3D-19 | `glGetUniform*` always writes four values: overruns small variables, cuts matrices | read | low-medium |
| BUG-A3D-10 | GL calls over 128 KiB in the ring are dropped silently | read | low now |
| BUG-A3D-13 | The draw region goes to wrong memory after `SetDrawRegionWBM` while locked | read | low |
| BUG-A3D-14 | The context is changed before `set_target` can fail; the `DOUBLEHEIGHT` offset can pass the bitmap's end | suspicion | low |
| BUG-A3D-16 | The scale of `MGLSetZOffset` may make it have no effect | suspicion | low |
| BUG-A3D-17 | Leaving GLUT's game mode leaves no current context | read | low |
| BUG-A3D-18 | ES mappings belong to the target, not the buffer | read | low |
| BUG-A3D-20 | `mglResizeContext` leaves the Z buffer and scissor old | suspicion | low |
| BUG-A3D-21 | A renderer silent for 16 s turns 3D off, and the Amiga stands still meanwhile | read | low |
| BUG-A3D-22 | One failed GL start is remembered until the library is expunged | read | low |
| BUG-A3D-23 | The PPC trace assumes 72-byte vertices; they are 64 | read | traces only |

## Tests and build

| ID | What | Confidence | Severity |
|---|---|---|---|
| BUG-M-1 | `tests/ppc_host/build.sh` no longer builds on macOS: `include/amithlon_fb_abi.h:21` includes `<linux/types.h>`, reached from `ppc_daemon.c:38` since commit 995abd6 | run | host tests on the Mac |
| BUG-M-3 | On an arm64 host, 2 of 3000 random FP cases differ from qemu (`frsp.` flags, sign of zero from `fnmsub`); the x86-64 build had none | run | Mac test harness only |

## Found while implementing and testing (2026-12-31)

None was fixed. Details are in [RESULTS.md](RESULTS.md) where named.

| ID | What | Confidence | Severity |
|---|---|---|---|
| BUG-REG-1 | **FIXED.** wipEout 2097 (WarpOS) sometimes never opened its setup window. Cause: `powerpc.library` was "not to be had" for a second program that opened it while the first open was still getting ready (AmiDock's, at Workbench's start); wipEout then ended without a word. Later openers now wait. `tests/ppc/open2.c` fails with the old library and passes with the new; wipEout started 12 of 12 times (before: 13 of 35 failed). Not BUG-XC-1 | run | was medium-high |
| BUG-REG-2 | `int_loop` 30-40 % slower with the new JIT in Amithlon under QEMU only; cause unknown (RESULTS.md) | run | open question, needs a real PC |
| BUG-REG-3 | `build/agl/es2_test` is not rebuilt by `amiga/gl/build.sh` (dated 26 Dec) and fails "the dispatch table" 23/24 on old and new alike | run | test only |
| BUG-REG-4 | `tests/ppc/run_aminet.sh pup`: the boot disk is now too full for its files (`No Free Blocks` for small.lha) | run | test only |
| BUG-REG-5 | Demo recipes with `presskey 8 click ...` miss the screen-mode requester when the program opens it later (Engine, WarpTest; old and new) | run | test only |
| BUG-REG-6 | `rundone`'s line "asking for the sync" is sometimes missing from out.txt (old and new) | run | test only |
| BUG-REG-7 | `trace_all()` in `glstream.c` reads only 1023 characters of `/proc/cmdline`: `amithlon.gl_trace` is missed on a longer line | read | low |
| BUG-REG-8 | `tests/ppc_host/build.sh` fails with x86_64-linux-gnu-gcc 14: `-Werror=format-truncation` at `host_dos.c:865` | run | test only |
| BUG-REG-9 | Uninitialised padding goes into the 3D ring: 4 bytes after each R3D_STATE, up to 3 in R3D_WRITE | run | harmless; upsets byte comparisons |
| BUG-REG-10 | `serve_run` (`ppc_daemon.c`) takes a start pc that is not a multiple of 4 unmasked: the JIT's page-end test never matches | read | low |
| BUG-REG-11 | `readme_ppc.md` lists warpos_test as 20/20; it prints 19 checks and the PASS line | read | docs |
| BUG-REG-12 | With blocks kept over a flush, a thread that keeps loading changed code can touch the whole 16 MiB code buffer before it starts over; with BUG-JIT-2 more is then leaked per ended task | read | low |
| BUG-R3D-3 (update) | Now seen running: Mesa reports `GL_INVALID_ENUM in glGetIntegerv(pname=GL_PACK_SWAP_BYTES)` in the ES swap | run | medium |
| BUG-REG-13 | wipEout 2097 (WarpOS): after the title the menu sometimes never came and the screen stayed black. **FIXED.** Its sound task (made with `CreateTaskPPC`) calls exec's `WaitPort` through `Run68K` at reply ports that the main task made. The ports signal the main task's 68k process, the call ran in powerpc.library's 68k server process, and the `Wait` inside never ended; the sound task held the game's semaphore meanwhile, and the main task stopped at it. It only worked while `audio.device`'s reply was already at the port, which it is not always here (no Paula: the two channels of a pair do not end together). The daemon now watches such a port itself and returns the message at its head (`ppc_daemon.c`, `call_68k`). Test: `warpos_test`, "WaitPort from a second PPC task at a port of the 68k program". The old build's "stuck at the copyright screen" was only its slower start: the test's keys came too early | run | was medium |
| BUG-REG-14 | A part update (`W3D_UpdateTexSubImage`) before a texture's first drawing made the whole first image come from the part's buffer. **FIXED** with BUG-A3D-2 | run | was medium |
