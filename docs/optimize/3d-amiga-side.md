# 3D, the Amiga side: speed, accuracy, possible bugs

Scope: `runtime/amiga/warp3d`, `runtime/amiga/ppc/warp3dppc_library.c`,
`runtime/userspace/ppc/ppc_w3dppc.c`, `runtime/amiga/minigl`,
`runtime/amiga/gl`. The host renderer was read only to know what a message
costs there. Review by reading; no source was changed.

**What the figures are.** Nothing here was built, run or timed. Message sizes,
round trips and copies are counted from the code. Every time (us, ms,
cycles) is an *estimate*, and no timing of these calls was found in the docs.
Measure before and after each change (section 6).

Paths are relative to `/Volumes/Data/amithlon/work/amithlon/runtime/`.
Short names: `n.c` = `amiga/warp3d/warp3d_native.c`, `library.c` =
`amiga/warp3d/library.c`, `minigl.c` = `amiga/minigl/minigl.c`,
`gl_client.c`, `gl_surface.c`, `*_library.c` = `amiga/gl/...`.

Risk classes: SAFE (no visible change expected), CARE (needs the named
test), AVOID (not worth its risk).

## 1. The call path today

**Warp3D (68k).** `library.c` takes a semaphore and makes a fastcall into
`warp3d.elf` (`n.c`), an i386 function on the emulator's thread. No Amiga task
runs during a fastcall, so a wait in it stops the whole emulated Amiga. The
native code converts vertices to little-endian (56 bytes each here) and puts
commands into a 256 KiB ring. The ring is submitted every 32 KiB
(`n.c:246`) or at a flush. The renderer reads it through `/proc/pid/mem`, runs
it, and does `glFinish` after each submission (`userspace/gl/render3d_serve.c:185`).

**Flush.** `W3D_Flush`, `W3D_FlushFrame`, `W3D_WaitIdle` and
`W3D_UnLockHardware` send `R3D_FLUSH`. The renderer then reads back the drawn
rectangle and writes it to Amiga memory; if nothing was drawn it returns at
once (`userspace/gl/render3d.c:725`). After a real flush the next drawing
loads the whole target again (`render3d.c:666`) unless a full colour clear
comes first. **A flush in mid-frame therefore costs a read-back plus a full
reload**, the dearest avoidable thing on this side.

**Warp3DPPC.** Each call goes PPC daemon -> signal to a 68k task -> 68k library ->
back (`userspace/ppc/ppc_w3dppc.c:82`, `userspace/ppc/ppc_daemon.c:949`).

**Static MiniGL.** Matrices, clipping and culling run in 68k code, then Warp3D.

**agl, minigl.library, ogles2/3.** Each GL call is a stub, a fastcall and a
message in the same ring. Calls that return something wait. Arrays over 16 KiB
go by address, which also waits. A swap waits, writes the picture into an
off-screen bitmap, and blits that into the window.

## 2. Speed

In order of gain against risk.

### A3D-S-1 Do not send a state that did not change — SAFE
- **Where:** `n.c:522-687` (setters), `n.c:936-961` (`send_state`).
- **Now:** every setter sets `c->state_dirty = 1` without comparing. The next
  draw sends all of `struct r3d_state`.
- **Change:** in `send_state`, compare the finished `s` with the last one sent
  and skip it if equal. Forget the last one where `select_context` sets
  `state_dirty` for a context switch (`n.c:452`).
- **Gain:** per avoided state about 144 ring bytes, one full `apply()` in the
  renderer, and one broken batch. Triangles on both sides of it can then go in
  one draw. Helps programs that set modes again per polygon, and pairs of
  enable/disable that cancel out. Nothing if every state really differs.
- **Risk:** a missed reset after a context or target change. Keep the
  comparison in this one place.
- **Verify:** `tests/w3d_host`, `tests/w3d_compare`, `w3d_test` pictures;
  count states per frame with and without.

### A3D-S-2 Static MiniGL: no full flush for a texture upload — CARE
- **Where:** `minigl.c:1222` (`glTexImage2D`), `minigl.c:1272`
  (`glTexSubImage2D`), `minigl.c:960` (`glDeleteTextures`): `W3D_WaitIdle(g.w3d);`
- **Now:** the wait protects `t->image`, which the renderer reads later. But
  `W3D_WaitIdle` also flushes, so each upload in mid-frame costs a read-back
  and a reload of the picture.
- **Change:** once BUG-A3D-1 and BUG-A3D-2 are fixed (the library has taken the
  data when the call returns), remove the waits. Until then: note in MiniGL
  whether anything was drawn with this texture since the last wait, and wait
  only then.
- **Gain:** estimate 2-5 ms per avoided flush at 640x480x16 (600 KB written,
  600 KB read, plus conversion). Quake-style light maps do several per frame.
  Only programs linked with our `libmgl.a` benefit.
- **Risk:** removed too early, textures tear.
- **Verify:** `tests/minigl/mgl_test.c`, a MiniGL Quake level with moving
  lights, compared by picture.

### A3D-S-3 No wait when nothing was drawn since the last flush — SAFE
- **Where:** `n.c:1451` (`w3dn_flush`); callers `library.c:501`, `509`.
  `minigl.c:754` + `767` does it twice per swap: `unlock();` then
  `W3D_WaitIdle(g.w3d);`.
- **Change:** a "drawn or cleared or span written since the last flush" flag
  per context. If it is clear and `client.done == client.position`, return.
- **Gain:** one round trip (two ioctls, two process switches; estimate
  20-100 us) per needless call. At least one per MiniGL frame.
- **Risk:** low. Every command that changes the picture must set the flag.
- **Verify:** `tests/w3d_host`, `mgl_test`.

### A3D-S-4 Faster byte swapping and copying in warp3d.elf — SAFE
- **Where:** `n.c:38-55` (byte-loop `memcpy`/`memset`), `n.c:62-101`
  (`be32`, `bef`, `bed`), `gl_client.c:227-254` (`convert`). Built with
  `-ffreestanding -fno-builtin -O2` (`amiga/warp3d/build.sh:26`).
- **Now:** `memcpy(&f, &v, 4)` is not a builtin there, and images and arrays
  are copied or swapped one byte at a time.
- **Change:** `__builtin_bswap32` and `__builtin_memcpy` for the scalars,
  `rep movsl` in `memcpy`, 32-bit swaps in `convert`.
- **Gain:** estimate 0.2-0.4 ms per frame of 2000 triangles, and a few times
  faster array and image copies. The generated code was not looked at (no
  build is on this Mac): check the disassembly first.
- **Risk:** very low; keep the odd bytes at the end of `convert`.
- **Verify:** `tests/w3d_host`, `tests/gl_stream`.

### A3D-S-5 GL: a higher limit for inline arrays, a bigger ring — CARE
- **Where:** `gl_client.c:65` `#define INLINE_BYTES 16384u`,
  `gl_client.c:174-182` (`if (wait || call.by_address) return w3dn_ring_finish();`),
  `amiga/warp3d/warp3d_native.h:22`.
- **Now:** any array or image over 16 KiB waits until the renderer has done
  everything, `glFinish` included. That is about 1000 vertices of 16 bytes, or a
  128x128 RGBA light map (64 KiB).
- **Change:** ring of 1 MiB, limit of 64 KiB, and decide by the *total* of the
  call: above a quarter of the ring, go by address as today. The kernel's
  `SET_RING` sets no limit and the server takes any power of two
  (`render3d_serve.c:153`).
- **Gain:** one round trip per such call. Quake III with large surfaces or
  light map updates, ES programs with client arrays. No gain for small draws.
- **Risk:** without the rule about the total, BUG-A3D-10 becomes common. More
  memory is held for good (768 KiB).
- **Verify:** `tests/gl_stream`, `tests/gl/*`, Quake III pictures.

### A3D-S-6 Make mipmaps only when a filter uses them — CARE
- **Where:** `n.c:744` `k.mipmaps = !level && t->mipmaps;`, `n.c:778`;
  renderer `render3d.c:1099-1103`.
- **Now:** every upload of level 0 generates all levels, whatever the filter.
- **Change:** ask for them only if `params.min_filter` is a mipmap filter. The
  renderer already makes them later when such a filter arrives
  (`render3d.c:1120`).
- **Gain:** estimate tens of us per upload on a real card, more with a software
  renderer. Programs that update textures each frame.
- **Risk:** after an update with a plain filter, `has_mipmaps` must be 0 so that
  stale levels are not used later.
- **Verify:** a texture updated under a plain filter, then drawn with a mipmap
  filter; `w3d_test`.

### A3D-S-7 GL: remember constant answers and unchanged pixel store — SAFE
- **Where:** generated getters in `gl_encode.auto.c` (`glc_end(1)`), extra
  queries in `gl_sizes.c`; `gl_client.c:531-556` (`glPixelStore*`).
- **Change:** keep limits that cannot change per context (`GL_MAX_*`). Do not
  send a `glPixelStorei` whose value the client already has. Not `glGetError`.
- **Gain:** one round trip per repeated query; small for programs that ask only
  at start. 24 bytes and a call per redundant `glPixelStorei`.
- **Risk:** low. For pixel store, fix BUG-A3D-9 first: the client's copy is
  wrong after `glPopClientAttrib`.
- **Verify:** `tests/gl/agl_test.c`, `es_test.c`.

### A3D-S-8 ES buffer mapping without three round trips — CARE
- **Where:** `ogles_library.c:556-580` (`map_range`), `ogles_library.c:600`
  (`es_glMapBufferOES` asks for the size, then `map_range` asks again).
- **Change:** pass the size along (saves one, SAFE). Remember buffer sizes from
  `glBufferData` (saves the other, CARE).
- **Gain:** 1-2 of 3 round trips per map. Few programs map buffers per frame.
- **Verify:** `tests/gl/es_test.c`.

### A3D-S-9 Warp3DPPC: queue draws and setters — CARE, the largest possible gain
- **Where:** `ppc_w3dppc.c:82` `cpu->gpr[3] = function_68k(...)`.
- **Now:** one cross-process round trip per call.
- **Change:** in the daemon, copy the arguments and vertices of draws and
  simple setters into a queue and run the queue in one 68k call. Empty it
  before any other 68k call, message, signal or end of that task, and before
  every Warp3D call that is not queued.
- **Gain:** estimate 20-60 us per call, so 40-120 ms per frame at 2000 calls,
  most of which would go. **Measure one call first**; the whole case rests on
  it.
- **Risk:** return codes become guesses (a draw without a texture would report
  success). Vertices and textures changed after the call must have been copied.
  A 68k task that shares the context sees calls late. Put it behind an option
  and do it last.
- **Verify:** all PPC Warp3D programs that work today (FreeSpace, Wipeout
  2097), by picture.

### Small ones
| ID | Where | What | Class |
|---|---|---|---|
| A3D-S-10 | `library.c:726-745` | Semaphore around a single fastcall: two exec calls per draw (estimate 0.1-0.3 us). A fastcall is already atomic for other Amiga tasks. | CARE |
| A3D-S-11 | `minigl.c:246-268` | `glTranslatef`/`glScalef` do a full 4x4 multiply; only one or three columns change. | SAFE |
| A3D-S-12 | `minigl.c:491-495` | `drawn()` calls `DateStamp` per `glEnd`; ask only every 16th time or so. | SAFE |
| A3D-S-13 | `ppc_w3dppc.c:86-95` | String compares per call; compare the index. | SAFE |
| A3D-S-14 | `agl_library.c:91-111` | The stub saves six FP registers for every function; a second stub for functions without float arguments. | SAFE |

### Considered, better left alone (AVOID)
- **`W3D_Flush` that only submits.** The autodoc says it does nothing outside
  indirect mode, so our full flush is more than asked. But programs that
  look at the bitmap after it work today. Wrong pictures against a small gain.
- **Swap without waiting.** The blit needs the finished picture.
- **Swap straight into the window's bitmap.** Breaks clipping by layers.
- **Collecting `glBegin`/`glEnd` into arrays in the client.** Would save about
  two thirds of the messages, but display lists, `glArrayElement`, current
  colour and errors all have to stay exact.
- **`W3D_SYNCHRON` without waits.** The wait is its documented meaning.

### For the renderer's reviewer
Fans and strips are not batched (`render3d.c:1306-1319` takes lists only).
Expanding them to lists there, not here, keeps the ring small. `glFinish`
after every 32 KiB submission also limits everything above.

## 3. Accuracy and compatibility

| ID | Where | Now | Change | Who sees it | Class |
|---|---|---|---|---|---|
| A3D-A-1 | `n.c:545` | `W3D_GetState` with several bits: enabled only if *all* are. The original: if *any* is. | `c->enable & bit` | A listed known difference; rare | SAFE |
| A3D-A-2 | `n.c:829` | `W3D_UpdateTexSubImage` with a null image: `W3D_ILLEGALINPUT`. Autodoc: take the texture's own image, the scissor says what changed. | Use `t->image` at the rectangle, rows of the texture's width | Programs that edit the image in place | SAFE |
| A3D-A-3 | `library.c:916` | `W3D_FillStencilBuffer` takes depth 8 only and answers `W3D_UNSUPPORTED`. Autodoc: 8, 16, 32. | Add 16 and 32 | Rare | SAFE |
| A3D-A-4 | `library.c:636-645`, `718-722` | `ReleaseTexture`, `FlushTextures`, `UploadTexture` do nothing | Set `image_pending` again so the image is re-read; Release and Upload only if `W3D_AUTOTEXMANAGEMENT` is off | Programs that manage textures themselves and change the image in place get the old picture | CARE: images freed after upload would be read |
| A3D-A-5 | `minigl.c:1892-1905` | `glClear` clears depth even with `glDepthMask(GL_FALSE)`; GL does not | Test `g.depth_mask` | Rare; may differ from the original MiniGL, check first | CARE |
| A3D-A-6 | `minigl.c:1960-1968` | `glGetIntegerv` knows three names | Add stack depths, scissor box, bound texture, blend and depth functions from `g` | Ports that save and restore state | SAFE |
| A3D-A-7 | `include/mgl/gl.h`, `minigl.c` | No vertex arrays, `glColorMask`, stencil; `glTexGen` is ignored | Arrays on top of `glVertex4f` first | New ports only; existing programs link already | SAFE |
| A3D-A-8 | `library.c:993`, `1044` | `SetPenMask`, `SetCurrentPen` ignored | On CLUT targets, take the pen's palette colour | 8-bit programs with flat shading | CARE |

Left as they are: the fog parameter checks of the original (New Age passes
values it refuses, and they draw correctly here), its exact error codes for
out-of-range values, logic operations other than COPY, and 8-bit modes in
`W3D_GetScreenmodeList` (would offer programs modes they are not tested in).

Checked and in order: the order and registers of all 84 Warp3D V4 functions
against the SDK's `Warp3D.fd`; layouts of `W3D_Context`, `W3D_Texture` and
`W3D_ScreenMode` against its header; splitting of long fans, strips and loops;
wrapping of the ring; span sizes against the reply area. `envsupmask`
includes `W3D_BLEND` although `SetTexEnv` refuses it, as in the original.

## 4. Suggested order

1. BUG-A3D-1, -2, -5 (wrong pictures), then A3D-S-1, S-3, S-4 and A3D-A-1, A-2.
2. A3D-S-2 (needs BUG-A3D-1 and -2), S-6, S-7.
3. A3D-S-5 with BUG-A3D-10.
4. Measure a Warp3DPPC call; only then decide on A3D-S-9.

## 5. Bug register

Nothing here was fixed or reproduced. "Confirmed" means confirmed by reading
the code (and the autodoc where named), not by a run.

### Wrong pictures likely in real programs
| ID | Where | What is wrong | Scenario | Confidence | Severity |
|---|---|---|---|---|---|
| BUG-A3D-1 | `n.c:855`, `library.c:1050` | `W3D_UpdateTexSubImage` queues only the address; the renderer reads it later. Autodoc: the pointer is "only 'temporary', it may be reused immediatly". | Two updates through one buffer: both show the second content, or a torn one. Fix: copy into the ring, or submit and wait. | Confirmed | High |
| BUG-A3D-2 | `n.c:790-807`, `809-821`, `858` | `W3D_UpdateTexImage` and first images are also read late. Freeing the texture does not wait. | Image changed or freed after the draw but before the renderer gets there: wrong content. | Confirmed | Medium-high |
| BUG-A3D-3 | `agl_library.c:196`, `342-353`; `gl_client.c:119` | The current GL context is one for the whole machine. agl calls carry no context, and only `AmigaMesaMakeCurrent` sets it. | Two agl programs, or agl next to minigl/ogles: calls land in the other's context. | Confirmed | Medium-high with two programs, none with one |
| BUG-A3D-4 | `gl_surface.c:211-257`; `gl_client.c`, `GLN_SWAP` | The swap has no context id. A task switch between making the context current and the swap (`p96LockBitMap` can wait) swaps another context's picture. | Two GL programs at once: a frame of one in the other's window. | Probable | Medium |
| BUG-A3D-5 | `n.c:1455` | A flush is sent only if `client.current == c->id`. | Context A draws, B draws, A unlocks: A's picture is not written. | Confirmed | Medium |
| BUG-A3D-6 | `library.c:1160`, `n.c:1347` | On an 8-bit target the clear colour is a pen (autodoc), ours takes it as ARGB. | 8-bit programs clear to nearly black. | Confirmed | Medium-low |

### Rarer, or in odd cases
| ID | Where | What is wrong | Scenario | Confidence | Severity |
|---|---|---|---|---|---|
| BUG-A3D-7 | `gl_surface.c:246-257` | The result of `p96LockBitMap` is not checked; `info` is then uninitialised and its address is written to. | The lock fails: a whole picture written to a random address. | Probable, unlikely to happen | High |
| BUG-A3D-8 | `minigl_library.c:779-830` | Converted images (`COLOR_INDEX`, `MGL_UBYTE_ARGB`) ignore the unpack alignment and row length. The packed copy is then sent under the same row length. | Paletted upload with `GL_UNPACK_ROW_LENGTH`: skewed, and read past the copy's end. | Confirmed | Medium-low |
| BUG-A3D-9 | `gl_encode.auto.c:388`, `398`; `gl_client.c:502` | `glPush/PopClientAttrib` go to the renderer only; the client's own pixel store and arrays are not restored. | After a pop, image sizes and enabled arrays are wrong. | Confirmed | Medium-low |
| BUG-A3D-10 | `gl_client.c:142-150`, `n.c:219` | A call over 128 KiB in the ring is dropped without a word. | Eight or more arrays near 16 KiB each. Rare now, common if A3D-S-5 is done carelessly. | Confirmed | Low now |
| BUG-A3D-11 | `n.c:779`, `798-804` | The mask of `W3D_ATO_MIPMAPPTRS` is ignored. Autodoc: the list has only the levels the mask names. | Partial mipmap lists: levels swapped, reads past the image. | Confirmed | Low-medium |
| BUG-A3D-12 | `n.c:841-843` | Updating level 0 before the first draw drops the program's own mipmap levels. | Generated levels instead of its own. | Confirmed | Low |
| BUG-A3D-13 | `library.c:779-782` | While locked, going back to the locked bitmap after `SetDrawRegionWBM` uses the W3D_Bitmap's address. | Drawing goes to the wrong memory. | Confirmed | Low (rare) |
| BUG-A3D-14 | `library.c:300-323` | `c->drawregion`, `format` and others are changed before `w3dn_set_target` can fail. With `W3D_CC_DOUBLEHEIGHT`, an offset over half the height reaches past the bitmap. | Failed or odd draw regions. | Suspicion | Low |
| BUG-A3D-15 | `agl_library.c:412` | `GL_EXT_paletted_texture` is offered but passed on to Mesa, which no longer has it (from memory, not checked). minigl.library converts these itself. | StormMESA programs with paletted textures: white or no textures. | Probable | Medium-low |
| BUG-A3D-16 | `minigl_library.c:627-633` | `MGLSetZOffset` becomes `glPolygonOffset` units. If programs pass a depth between 0 and 1, the effect is nil. `W5_GL_APIS.md:140` says it is not used at all. | Decals flicker. | Suspicion | Low |
| BUG-A3D-17 | `minigl_library.c:1662-1667` | Entering GLUT's game mode replaces the current context; leaving sets none. | Drawing in the old window stops. | Confirmed | Low |
| BUG-A3D-18 | `ogles_library.c:518-592` | A mapping belongs to the target, not the buffer, and deleting a mapped buffer keeps it. | The next map on that target fails; an unmap writes to another buffer. | Confirmed | Low |
| BUG-A3D-19 | `gl_sizes.c:330-331`, `341` | `glGetUniformfv/iv` always give back four values. | A one-float variable is overrun by 12 bytes; a matrix comes back cut. | Confirmed | Low-medium |
| BUG-A3D-20 | `minigl.c:725-741` | `mglResizeContext` does not allocate a new Z buffer or set `g.sc_w/sc_h`. If opening fails, a context without a display stays. | Later drawing uses a null screen. | Suspicion | Low |
| BUG-A3D-21 | `n.c:175-201` | After 8 waits of 2 s, 3D is off, and the Amiga stands still meanwhile. | A very slow renderer or a debugger. | Confirmed | Low |
| BUG-A3D-22 | `*_library.c`, `native_state = -1` | One failed start is remembered until the library is expunged. | A program started before the renderer: no GL later either. | Confirmed | Low |
| BUG-A3D-23 | `ppc_w3dppc.c:39`, `55` | The trace takes a vertex as 72 bytes; it is 64. | Misleading traces only. | Confirmed | None |

## 6. Tests

The existing tests cover calls and pictures of one program at a time. Missing,
and needed for the items above: two contexts and two programs at once
(BUG-A3D-3, -4, -5); an image buffer reused straight after an update
(BUG-A3D-1, -2); arrays over 16 KiB and over 128 KiB in one call (A3D-S-5,
BUG-A3D-10); a counter of states, draws, flushes, loads and round trips per
frame, which would turn the estimates here into measurements.
