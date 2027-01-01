# 3D, host side: speed, accuracy and bug register

Scope: `runtime/userspace/gl/` (`render3d.c`, `render3d_serve.c`, `glstream.c`, `amithlon_gl.c`), the parts of
`runtime/kernel/amithlon_fb/main.c` and `runtime/userspace/supervisor/framebuffer.h` they depend on, and the
clients (`runtime/amiga/warp3d`, `runtime/amiga/gl`) where the two ends meet. Paths below are under `runtime/`.
Short names: `render3d.c`, `serve` = `render3d_serve.c`, `glstream.c`, `presenter` = `amithlon_gl.c`.

**How to read the numbers.** This was analysis by reading. No Amithlon, no GPU and no repo test was run, and nothing
in the sources was changed. Gains are *estimates* unless marked *measured*. *Measured* means small programs on the
development Mac, built from functions copied out of the sources: `swap_test.c`, `box.c` and `pack.c` in
`/Volumes/Data/amithlon/build/optimize-scratch/r3d/`. The x86_64 figures there run under translation with Apple's
clang, not the shipped gcc build, so they only show the order of magnitude. **Before acting on any speed item, take a
profile of a real program on real hardware**: no share of frame time is known today.

Risk classes: SAFE (same pixels by construction), CARE (pixels or driver behaviour may change; needs the comparison
named), AVOID.

---

## 1. The frame path today

Warp3D:

1. The client writes 56-byte vertices and whole `R3D_STATE` blocks into a 256 KiB ring, and submits every 32 KiB
   (`amiga/warp3d/warp3d_native.c:243-248`), about 170 separate triangles.
2. The server thread wakes, copies the chunk out of the emulator's memory (`serve:177`), executes it
   (`render3d_execute`, 182), calls `glFinish()` (185) and reports completion (186).
3. The renderer joins consecutive triangle/line/point *lists* with equal state (`render3d.c:1306`); fans and strips are
   drawn one by one (1318). One shader does everything (134-186).
4. `W3D_UnLockHardware` / `W3D_WaitIdle` flush and wait. `flush()` (718-778) reads the changed rectangle back as RGBA,
   converts it, and writes it to video memory row by row, each row a `pwrite` under a mutex (`serve:63-82`).
5. After a flush the target counts as not loaded (775), because the program may draw on the bitmap. The next drawing
   reads the whole target back in (666-688), unless it starts with a full colour clear.
6. The kernel module notes written pages by write fault. The presenter collects them, uploads the band of rows, converts,
   scales and flips (`presenter:528-598`, loop 825-887).

agl / MiniGL / ogles: GL calls are decoded and replayed on the PC's GL. `swap_command` (`glstream.c:381-426`) does the
same readback, conversion and row-by-row write. OpenGL ES buffers have a big-endian shadow which is byte-swapped once
the attribute layout is known (702-849).

Fixed cost at 640x480, 16 bit, per frame: 1.2 MB readback, 0.6 MB written in 480 calls, 0.6 MB uploaded again by the
presenter; plus a 0.6 MB read and 1.2 MB upload when the target is reloaded.

---

## 2. Speed

Ranked by gain against risk.

### R3D-S-1 Drop the glFinish after every submitted chunk -- SAFE
- **Now:** `serve:185` `glFinish();` before `AMITHLON_3D_COMPLETE`, for every wake-up.
- **Why it is not needed:** results reach the Amiga only through CPU writes made after `glReadPixels` (flush, spans,
  swap, replies), which waits by itself. Input (ring, textures, arrays) has been copied by the time the GL call returns.
- **Change:** `glFlush()` when the Warp3D context is current; nothing when a GL-stream context is current (this also
  removes BUG-R3D-2).
- **Gain (estimate):** one CPU-GPU round trip per 32 KiB: about 6 a frame at 1000 triangles, perhaps 0.5-1 ms per
  frame; the CPU and GPU can also overlap. Largest for programs with many triangles and for GL immediate mode.
- **Risk:** a GPU error shows up later than today. The readback each frame still limits how far the GPU can lag.
- **Verify:** `tests/w3d_host`, `tests/gl_stream` (same pixels); chunk timing before/after on Intel, NVIDIA and
  virtio-gpu.

### R3D-S-2 Do not reload the target for a Z- or stencil-only clear -- SAFE
- **Now:** `render3d.c:1334-1338`: `whole` needs `R3D_CLEAR_COLOR`, so `W3D_ClearZBuffer` runs `prepare(r, memory, 0)`,
  which loads the whole colour target.
- **Change:** without a colour clear, call `context_storage` and set the viewport, but leave `loaded` alone.
- **Gain (estimate):** one full load per frame (480 reads, conversion, 1.2 MB upload; roughly 0.5-1 ms at 640x480)
  for programs that clear Z *before* a full colour clear. Nothing for the others: their load happens at the first draw.
- **Risk:** low; `loaded` must stay 0 so that the next draw still loads.
- **Verify:** `w3d_host`, plus a new case: draw on the bitmap, clear Z only, draw a triangle, check the background.

### R3D-S-3 Write and read whole pictures, not rows -- SAFE
- **Now:** one `pwrite` and one lock/unlock per row: `render3d.c:760-770`, `glstream.c:417-424`. Reads per row:
  `render3d.c:674` (load) and `1068-1074` (textures).
- **Change:** when the rectangle is as wide as `bytes_per_row`, convert everything, then make one call. Otherwise keep
  the rows.
- **Gain (estimate):** about 480 system calls per flush, 0.2-0.5 ms per full-screen frame. It also closes the window in
  which the presenter can collect a half-written picture, which costs repeated write faults and shows as tearing.
- **Risk:** the lock is held for one longer copy (well under 1 ms) while the presenter waits.
- **Do not** switch to `process_vm_writev`: it does not reach device mappings the way `/proc/pid/mem` does here.
- **Verify:** `w3d_host`, `gl_stream`; the presenter's minute statistics (`presenter:874`), write faults before/after.

### R3D-S-4 Do not re-attach and re-check the framebuffer for every batch -- SAFE
- **Now:** `prepare()` calls `context_storage()` for each batch (787), which ends with `attach()` and
  `glCheckFramebufferStatus` (606-607) even when nothing changed.
- **Change:** remember that this context's framebuffer is bound and complete; repeat only after a change of size or
  buffers, a context switch, a span/probe, or a flush.
- **Gain (estimate):** 1-3 us of driver work per batch: 1-5 ms per frame at 500-2000 batches, little below 100.
- **Risk:** a missed invalidation draws into the wrong framebuffer. Mitigation: one function that binds, used everywhere.
- **Verify:** `w3d_host` with two contexts drawing alternately, spans between draws, and a resize.

### R3D-S-5 Set the vertex layout once -- SAFE; stream through one buffer -- CARE
- **Now:** `render3d.c:1210-1221` sets four attribute pointers and calls `glBufferData` for each batch, often a few
  hundred bytes.
- **Change (a, SAFE):** set enables and pointers once in the vertex array object. `quad()` uses array 0, so it does not
  disturb it.
- **Change (b, CARE):** one large buffer with a moving offset, replaced when full.
- **Gain (estimate):** (a) about 1 us per batch; (b) a few us per batch, depending on the driver.
- **Risk of (b):** overwriting data still in use, if the replacement rule is wrong.
- **Verify:** `w3d_host`; a scene with over 2000 batches.

### R3D-S-6 Generate mipmaps only when they are used -- SAFE
- **Now:** `render3d.c:1099-1101` calls `glGenerateMipmap` at every level-0 upload when `t->mipmaps` is set. The client
  sets it whenever the program gave no list of its own (`warp3d_native.c:744, 778`), so also for textures that never use
  a mip filter, and for each partial update.
- **Change:** mark the levels stale; generate just before a batch that uses the texture with a mip filter.
- **Gain (estimate):** one chain of small GPU passes (about a third more texels than level 0) per update; not measured. Matters for programs that
  update textures every frame (lightmaps, video, plasma effects) and on llvmpipe.
- **Risk:** the check must also run when only the filter changes (`texture_params`, 1120, already does this).
- **Verify:** `w3d_host` with a minified texture after an update; a demo with animated textures.

### R3D-S-7 Notice screen flips sooner -- SAFE
- **Now:** the presenter sleeps in `poll(&wait, 1, 30)` (`presenter:886`). A pan goes through
  `framebuffer.h:547-577` to `AMITHLON_FB_SET_MODE`, which only stores the mode (`kernel/amithlon_fb/main.c:549-562`):
  it neither wakes `fb.wait` nor makes `control_poll` report anything. Checked in the source.
- **Effect:** when a double-buffered program flips to a buffer whose pixels were already collected, the flip appears at
  the next write, or up to 30 ms later.
- **Change:** wake the waiter from `SET_MODE` with a "mode changed" flag, cleared by `GET_CHANGES`; or, without touching
  the kernel, poll with 2-4 ms for a second after each pan.
- **Gain (estimate):** no more frames per second, but up to 30 ms less delay and steadier motion.
- **Risk:** the kernel version changes the poll contract; the user-space version costs some wake-ups.
- **Verify:** log the time from pan to flip with a double-buffered Warp3D program.

### R3D-S-8 ES buffers: no wasted uploads -- SAFE / CARE
- **Now:** `glstream.c:1064-1066` uploads the raw data with `glBufferData`, then uploads all of it again byte-swapped.
  `glBufferSubData` (1077-1081) swaps and uploads the *whole* buffer for any partial change.
- **Change:** (a, SAFE) pass NULL to `glBufferData` when a swapped upload follows; (b, CARE) swap and upload only the
  changed range.
- **Gain (estimate):** (a) one of two copies per `glBufferData`; (b) large for programs updating small parts of a large
  buffer each frame.
- **Order:** only after BUG-R3D-1, which is in the same code.
- **Verify:** `tests/gl_stream` with added cases for planar and shared buffers.

### R3D-S-9 Join fans and strips into triangle lists -- CARE
- **Now:** `render3d.c:1306` and `1318`: only lists are joined; each fan or strip is a draw call.
- **Change:** expand to triangles: fan `(v0, v[i+1], v[i+2])`; strip with odd triangles as `(v[i+1], v[i], v[i+2])`.
  Both keep the winding and the last vertex, which flat shading uses.
- **Gain (estimate):** the largest for programs that send one fan per polygon (MiniGL and Quake-style engines): hundreds
  of draw calls per frame become tens. At 5-10 us per draw on the CPU, several ms per frame at 1000 polygons. Nothing
  where each polygon also changes the texture.
- **Risk:** the vertex order inside a triangle can change interpolation by the last bit; with Z test EQUAL (multi-pass)
  both passes must go the same way. More vertices are copied.
- **Verify:** `w3d_host` picture comparison of fan/strip against lists, flat and Gouraud, culling on, Z EQUAL second
  pass; the Quake recipes with screenshots.

### R3D-S-10 CLUT table only for colours that occur -- SAFE
- **Now:** `palette_update` (616-645) rebuilds a 32768-entry nearest-colour table at each palette change.
- **Gain:** *measured* 5.7 ms (arm64) and 7.2 ms (x86_64, translated) per rebuild for the same loop. Only for Warp3D on
  8-bit bitmaps with palette fades or cycling; nothing otherwise.
- **Change:** clear a "known" bitmap on a palette change and search per colour on first use.
- **Risk:** none in the result (same search). The worst case costs the same as today.
- **Verify:** `tests/warp3d/clut_test.c`.

### R3D-S-11 Specialised pixel conversion -- SAFE, small gain
- **Now:** `pack_row`/`unpack_row` (463-520) use generic shifts per pixel.
- **Gain:** *measured*, 640x480: `pack_row` to R5G6B5PC 0.17 ms, special loop 0.04 ms (x86_64, translated); 0.05
  against 0.04 ms on arm64. The special loop gave identical output. So about **0.1 ms per frame**, far less than it
  looks from the code. gcc `-O2` may do worse than clang; measure with the shipped build before doing this.
- The per-texel `switch` in `texels()` (958-1016) was not measured.

### R3D-S-12 Skip uploading unchanged rows on reload -- CARE
- **Now:** after each flush the whole target is loaded again at the next draw (775, 789).
- **Change:** keep the bytes last written, compare after reading, and upload only rows that differ.
- **Gain (estimate):** the conversion and upload, not the read; for programs that lock and unlock several times a frame.
- **Risk:** visible differences: the GPU copy would keep 8-bit colours and drawn alpha where today it gets the values
  rounded to 16 bits back. Blending over several flushes changes slightly.
- **Verify:** count loads per frame first. If programs show one or none, drop this.

### R3D-S-13 Small items
- Texture lookup is a linked list (929): a hash helps only with hundreds of textures. SAFE.
- `glGetUniformLocation` six or more times per presented frame (`presenter:586-589, 643-647`): look up once. SAFE,
  microseconds.
- 32-bit targets: read back as BGRA to skip the conversion. SAFE where supported; *measured* conversion cost is only
  0.07 ms.
- Shader variants without `discard`/unused branches (134-186) allow early Z. CARE: compile pauses at first use, and
  differences between variants; helps llvmpipe most.

### Looked at and advised against -- AVOID
- **Presenting the 3D texture directly, without going through video memory:** programs draw with the CPU over or under
  the 3D picture, take screenshots, and flip buffers; all depend on the pixels being in the bitmap.
- **Asynchronous readback (pixel buffers):** the client waits for the pixels at the unlock anyway.
- **Letting GL convert to RGB565 on readback:** it rounds, the present code cuts; colours would shift.
- **Using the kernel's dirty pages to skip reloads:** they have one consumer, the presenter; sharing them risks lost
  updates.
- **`glgen.py`'s decoder:** it is already one jump table and one call. No gain.

---

## 3. Accuracy and compatibility

### R3D-A-1 Alpha test at 8 bits -- CARE
- **Now:** the shader compares floats (180-184). Interpolated alpha of 0.99999 fails `GEQUAL 1.0`, and `EQUAL` nearly
  never passes.
- **Change:** round alpha and reference to 1/255 before comparing.
- **Fixes:** holes or speckles in surfaces with alpha test at the limits; EQUAL/NOTEQUAL.
- **Risk:** pixels exactly at the threshold change.
- **Verify:** `w3d_host` with all eight functions at 0, 0.5 and 1; screenshots of a program with cut-out textures.

### R3D-A-2 Chroma key tolerance -- CARE
- **Now:** exact comparison of the sampled colour with the bounds (158). With bilinear filtering or 15/16-bit textures a
  key colour can miss by a rounding step.
- **Change:** widen the bounds by half an 8-bit step. Comparing at the texture format's precision instead needs evidence
  from the original driver.
- **Fixes:** single key-coloured pixels. Mixed edge pixels of a filtered key remain, as on real hardware.
- **Verify:** `w3d_host`; the programs used for commit 45a9985.

### R3D-A-3 Destination alpha on targets without alpha -- CARE
- **Now:** the framebuffer is always RGBA8, so blending with `DST_ALPHA` sees alpha drawn earlier, until the next reload
  turns it into 1. On a 16-bit bitmap there is none and it should read 1. The result now depends on when the program
  unlocks. The same holds for agl contexts without alpha.
- **Change:** for those formats, mask alpha writes and clear alpha to 1.
- **Benefits:** only programs that use DST_ALPHA factors. None is known.
- **Verify:** `w3d_host`: two DST_ALPHA passes, with and without a flush between, must match.

### R3D-A-4 Accept OpenGL ES 3.0 where 3.1 is missing -- SAFE
- **Done** on branch `old-gpu` (2027-01-01): 3.1, then 3.0; ogles3.library asks a 3.1 context for its version and
  refuses it if it is less. `gl_stream` with the override: 46 of 72 checks before, all after.
- **Now:** `glstream.c:265` asks for ES 3.1 only; on failure ogles2/ogles3 programs get no context.
- **Change:** try 3.1, then 3.0; for ogles2 programs also 2.0. ogles3 must then report the version it got.
- **Benefits:** older GPUs. Machines with 3.1 take the same path as today.
- **Verify:** `MESA_GLES_VERSION_OVERRIDE=3.0` with `tests/gl_stream`.

### R3D-A-5 W3D_DITHERING -- CARE, optional
- **Now:** accepted and ignored; colours are cut to 16 bits, giving bands in gradients.
- **Change:** ordered dither while converting, when the program enabled it.
- **Risk:** the picture is loaded again after a flush, so a dithered picture is dithered twice where it is blended over.
  Changes the look of programs that work today; should be an option, off by default.

### R3D-A-6 Clamping -- CARE
- Vertex colours outside 0..1 are not clamped before MODULATE. Results may differ from the original driver.
- Z slightly outside 0..1 is clipped, leaving holes; `EXT_depth_clamp` would keep it, where the driver has it.
- No program is known to need either. Do them only when one shows the artefact.

### R3D-A-7 W3D_CLAMP border colour -- AVOID without evidence
- **Now:** `W3D_CLAMP` becomes `GL_CLAMP_TO_EDGE` (1126-1127). The Warp3D autodoc says "the border is filled with the
  color given in border".
- Following it to the letter could put visible seams in programs that look right today. Leave it unless a program shows
  the difference.

### R3D-A-8 Not proposed
- Logic operations beyond the simple ones need desktop GL. The accumulation buffer for agl is reported as 0 bits, which
  is honest.
- Client-side differences listed in `tests/w3d_compare/known-differences.txt` belong to the Amiga-side review.

**Checked and found right:** blend factors, compare and stencil functions, the texture environments per texture kind,
the 565/555 round trip, colour mask bits, cull direction.

---

## 4. Bug register

Nothing here was fixed. "Confirmed" is by reasoning on the source unless it says *run*. Severity is for the programs
that hit it.

### BUG-R3D-1 ES vertex buffers with several layouts are swapped twice -- HIGH
- **Where:** `glstream.c:702-751`, `829-849`.
- **What:** each attribute layout swaps from its offset to the *end* of the buffer. Layouts that overlap undo each
  other.
- **Scenario:** an ogles2/3 program with positions followed by normals in one buffer; several meshes in one buffer;
  several index ranges in one element buffer. Garbage geometry.
- **Confidence:** confirmed, *run* on the extracted functions: planar buffer, 12 of 12 normals wrong; second index range
  at byte 12 reads 1792 instead of 7; interleaved layout right. Not run through the full chain.
- **Why tests miss it:** `es_test.c` and `gl_stream.c` use only one interleaved layout and index offset 0.

### BUG-R3D-2 glFinish between glBegin and glEnd -- LOW/MEDIUM
- **Where:** `serve:185`.
- **Scenario:** an agl/MiniGL program's chunk ends inside glBegin/glEnd. GL records GL_INVALID_OPERATION, and the
  program's next `glGetError` reports an error it did not make.
- **Confidence:** confirmed. Removed by R3D-S-1.

### BUG-R3D-3 Buffer swap leaves GL_INVALID_ENUM in ES contexts -- MEDIUM
- **Where:** `glstream.c:397-398` asks for `GL_PACK_SWAP_BYTES` in every context; ES has no such name. The setting and
  restoring code below it is guarded by `R3D_GL_API_COMPAT`, the query is not.
- **Scenario:** an ogles program that checks `glGetError` in its frame loop sees an error after each swap.
- **Confidence:** confirmed by the GL rules. The tests call `glGetError` only before the swap.

### BUG-R3D-4 Buffer swap with a pixel pack buffer bound -- LOW/MEDIUM
- **Where:** `glstream.c:393-411`: the binding is neither saved nor cleared.
- **Scenario:** an ES 3 program leaves a `GL_PIXEL_PACK_BUFFER` bound; `glReadPixels` takes the pointer as an offset and
  fails, and uninitialised memory is shown.
- **Confidence:** confirmed.

### BUG-R3D-5 Reading Z with face culling on -- LOW/MEDIUM
- **Where:** `render3d.c:1412-1430`, `quad` 1387. `GL_CULL_FACE` is not switched off.
- **Scenario:** `W3D_CULLFACE` on, and the front face set so that the quad is a back face: `W3D_ReadZSpan`/`ReadZPixel`
  return old contents (lens flares, picking). The stencil path uses the same quad.
- **Confidence:** confirmed.

### BUG-R3D-6 Texture updates are read after the call returns -- MEDIUM/HIGH
- **Where:** `warp3d_native.c:823-859` sends only the address; the host reads it at `render3d.c:1068-1074`, up to 32 KiB
  of ring later.
- **What the contract says:** the autodoc of `W3D_UpdateTexSubImage` (on the AmigaOS XL CD): the pointer "is only
  'temporary', it may be reused immediatly".
- **Scenario:** a program fills one scratch buffer for each of several lightmaps, calling `W3D_UpdateTexSubImage` after
  each: all get the last contents. Freeing the buffer gives rubbish.
- **Confidence:** the contract violation is confirmed; no program is known to show it. For `W3D_UpdateTexImage` the
  autodoc lets the driver read later, so only changes in place within a frame matter there.
- **Note:** copying the rectangle into the ring avoids a wait; waiting would cost speed.

### BUG-R3D-7 Partial mipmap lists: the mask is ignored -- MEDIUM
- **Where:** `warp3d_native.c:776-784` (`(void)mipmap_mask;`), `790-807`; host 1099-1104.
- **What the contract says:** `W3D_ATO_MIPMAP` marks the levels to *generate*; `W3D_ATO_MIPMAPPTRS` lists only the
  others, ending with NULL. The autodoc's example gives mask 0x6B and the maps for levels 3 and 5.
- **Now:** entry *n* is always taken as level *n*+1, and with a list nothing is generated. In that example the two maps
  land in levels 1 and 2, read with the wrong size, and the levels above 2 are missing.
- **Scenario:** any program with a mask and a list, or with a list that stops early. With a mip filter the texture is
  incomplete and samples black.
- **Confidence:** confirmed. A full list with mask 0 works.

### BUG-R3D-8 Updating level 0 overwrites the program's own levels -- LOW
- **Where:** `render3d.c:1099`: the second half of the condition ignores that the levels came from the program.
- **Confidence:** confirmed. Usually hardly visible.

### BUG-R3D-9 Array enables go stale after glPopClientAttrib -- LOW (rare), effect possibly a crash
- **Where:** `glstream.c:485-497` (`c->enabled_arrays`); `gl_client.c` forwards Push/PopClientAttrib but does not save its
  own array and pixel-store state.
- **Scenario:** an agl program pushes client attributes, changes arrays, pops, and draws: arrays missing, or GL reads
  through an old pointer and `amithlon-gl` crashes.
- **Confidence:** probable.

### BUG-R3D-10 Far-off vertices lose the drawing -- LOW
- **Where:** `render3d.c:1292-1293`: `(int)ceilf(x1 + grow)` with x1 above 2^31.
- **Scenario:** a triangle reaching far off screen; the box becomes empty and what was drawn is not copied out, unless
  something else widens the box.
- **Confidence:** conversion result *run* on x86_64 (INT_MIN for 5e9); the rest by reasoning.

### BUG-R3D-11 Scissor sums can overflow -- LOW
- **Where:** `render3d.c:1289-1290`, `1336-1337`, `1346`: `scissor_x + scissor_width` as int.
- **Scenario:** a program passes a huge width with x above 0. **Confidence:** suspicion; client limits not traced.

### BUG-R3D-12 Sync objects are never released with their context -- LOW
- **Where:** `glstream.c:54, 109-117, 1385-1396`: one global table of 256.
- **Scenario:** programs that end without `glDeleteSync`; after 256 leaked objects `glFenceSync` fails until restart.
- **Confidence:** confirmed.

### BUG-R3D-13 Shared ES contexts have separate buffer shadows -- LOW
- **Where:** `glstream.c:269-293, 667`.
- **Scenario:** a buffer filled in one context and drawn in a sharing one is not swapped. **Confidence:** probable.

### BUG-R3D-14 Resizing a GL window ignores the program's state -- LOW
- **Where:** `glstream.c:310-346`: the clear uses the program's scissor and masks, and the picture's framebuffer is bound
  even if the program had its own bound.
- **Confidence:** confirmed for the state; effect is short-lived garbage at the edge after a resize.

### BUG-R3D-15 Constant-colour blending always uses 0 -- LOW
- **Where:** `render3d.c:798-807`: the factors are mapped but `glBlendColor` is never called; the query reports them as
  supported.
- **Confidence:** the missing call is confirmed; where Warp3D takes the constant from is not known.

### BUG-R3D-16 Texture part check can wrap -- LOW
- **Where:** `render3d.c:1028-1029`: `x + width > t->width` in uint32. No memory error found; hardening only.

### BUG-R3D-17 The GL decoder trusts scalar arguments' length -- LOW
- **Where:** `take_u32` and relatives in `glstream.c`: no check against the end of the command. Arrays are checked.
- **Confidence:** suspicion; needs a client that sends a short command.

### BUG-R3D-18 Dead check, and clients wait when the 3D thread ends -- LOW
- **Where:** `serve:173` can never be true (171-172 already limit `chunk`). After "no more 3D" (189) the doorbell stays
  open, so clients run into their timeouts instead of failing at once.
- **Confidence:** the dead check is confirmed; the waiting is by reasoning.

### BUG-R3D-19 Mip filters 4 and 5 may be exchanged -- SUSPICION
- **Where:** `render3d.c:1111-1113`; `amiga/minigl` (`w3d_filter`) uses the same reading.
- **What:** Warp3D's own documents contradict each other. The header says `W3D_NEAREST_MIP_LINEAR` is "mipmapping,
  bilinear filtering" (as the code has it). The autodoc of `W3D_SetFilter` says that of `W3D_LINEAR_MIP_NEAREST`.
- **Effect if wrong:** blocky textures with a smooth change between levels, or the reverse.
- **Next step:** `tests/w3d_compare` cannot decide it with the Permedia2 driver, which refuses filters 3 to 6
  (`original.txt:80`). Another original driver would be needed. Do not change it on the text alone.

---

## 5. Suggested order

1. Profile one Warp3D and one MiniGL program on hardware (draws, loads, flushes per frame).
2. R3D-S-1, S-2, S-3, S-4, S-5a: small, local, same pixels.
3. Review BUG-R3D-1, 6 and 7 first: they give wrong pictures in correct programs.
4. R3D-S-9 only if the profile shows many fans or strips; with picture comparison.
