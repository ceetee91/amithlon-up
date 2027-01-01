# AmithlonUp: 3D and PowerPC on Amithlon

AmithlonUp is a fork of [m6502/amithlon](https://github.com/m6502/amithlon).
It adds two things to the runtime of [README.md](README.md):

- **3D graphics through the PC's GPU.** Warp3D, MiniGL, StormMESA's
  agl.library (OpenGL 1.2), minigl.library (PiStorm3D's shared MiniGL) and
  OpenGL ES 2.0 and 3.x are all drawn by Mesa on the host. These are the
  same APIs that QuarkTex NG offers under WinUAE.
- **A PowerPC card.** powerpc.library (WarpOS), ppc.library (PowerUp) and
  Warp3DPPC.library run PPC programs on an emulated PowerPC CPU with an
  x86-64 JIT. The CPU runs next to the 68k emulator and shares its memory.

As in the rest of the project, nothing of Amithlon or AmigaOS is in this
tree. The 68k emulator stays the unmodified original. Everything here is
either a Linux program next to it or an Amiga library loaded from LIBS:.

## The pieces

```
 68k program ─► Warp3D.library / agl / minigl / ogles2 / ogles3.library (68k)
                      │ fastcall into warp3d.elf (i386, loaded by the emulator)
                      ▼
                 ring of commands in Amiga memory + /dev/amithlon_3d doorbell
                      ▼
                 amithlon-gl (x86-64, Mesa: GBM, EGL, GL/GLES)
                 ├─ Warp3D renderer (render3d.c), GL stream (glstream.c)
                 └─ GPU presenter: shows the Amiga screen through KMS

 PPC program ─► powerpc.library (WarpOS) / ppc.library (PowerUp) (68k)
                      │ powerpc.elf (i386, in the emulator) → FIFO /run/amithlon-ppc
                      ▼
                 amithlon-ppc (x86-64): PPC CPU + JIT, one thread per PPC task,
                 the WarpOS and PowerUp kernels, Warp3DPPC → Warp3D.library
```

### Kernel module `amithlon_fb` (kernel/amithlon_fb)

- Video memory with tracked writes, and the emulator's drawing commands
  (fill, copy, template, line) done in the kernel.
- `/dev/amithlon_3d`: the doorbell of the 3D renderer.
- `AMITHLON_FB_SET_POINTER`, with `POLLPRI` when the pointer moves: the
  pointer is shown as a KMS cursor.
- `AMITHLON_FB_GET_MODE` (ioctl 6) gives the mode shown. The PPC daemon
  uses it to know when video memory holds a 16-bit PC-format screen.
- Fixes:
  - a race that made pages stop being shown after one write (seen as bands
    in windows);
  - template colours on 16-bit screens (text drawn in the wrong colour).

### Supervisor (userspace/supervisor)

- **The GPU presenter.** `amithlon-gl` (userspace/gl) shows the screen
  through the GPU:
  - colour conversion and scaling run in a shader;
  - only changed rows are uploaded;
  - frames are page-flipped at vertical blank.

  If it can't start, the supervisor's own CPU presenter takes over. That
  happens on graphics chips without OpenGL ES 3: Intel's before Sandy
  Bridge (2011), Radeons before the HD 2000, GeForces before the 8 series.
- **OpenGL 2.1 on those older chips.** Before amithlon-gl gives up it tries
  desktop OpenGL 2.1. So without any option the order is OpenGL ES 3,
  OpenGL 2.1, and then the CPU. The shaders for it are small, one for each
  combination of drawing modes. The oldest chips allow 64 instructions; all
  9,344 combinations go through Mesa's real compiler for the Radeons of
  2002 to 2006, with 22 at most. A self-test draws a small
  picture first (Z buffer, texture, blending, reading back); if that is
  wrong, the log says what, and the CPU draws. If the program dies later,
  the CPU presenter takes over and the Amiga goes on; 3D works again after
  a reset of the Amiga. OpenGL ES programs get no context on OpenGL
  2.1 (ogles2/ogles3 report "no GPU"); Warp3D, StormMESA and MiniGL work.
  `amithlon.gl21=0` leaves OpenGL 2.1 out: for a chip that shows faults or
  hangs with it, for OpenGL ES programs, or if the CPU is the faster one.
  **Nobody has run this on such a chip yet**: it was tested with Mesa's
  software renderer held to OpenGL 2.1. Reports are welcome, with the log's
  lines that start with `display:`. On a chip with OpenGL ES 3 nothing of
  this is used.
- **Old Radeons.** The middle row was checked with Mesa 25.0.7's driver on
  pretended cards, eight models of those years (`radeon_noop_drm_shim`, which
  draws nothing); the others are from Mesa's lists of chips. No real card yet:

  | Radeon | Drawn by |
  |---|---|
  | 7000 to 9250 (R100, R200) | the CPU: Mesa has no driver for them any more |
  | 9500 to X1950, and the Xpress and X1200 in chipsets (R300 to R500) | OpenGL 2.1, all 205 chips of Mesa's `r300` driver; the CPU if the monitor is wider than 2048 pixels and the chip is older than the X1000 series |
  | HD 2000 and later | OpenGL ES 3, as before |

  All of them need their firmware on the stick (`amithlon/firmware/radeon/`).
  `mkusb.py` copies it from the machine that builds the stick and says how
  many files it found; with none, the CPU draws.
- **3D without the GPU presenter.** The renderer of the 3D libraries needs
  no screen. Beside the CPU presenter the supervisor starts it as a
  process of its own (`amithlon-gl --3d-only`), on Mesa's software
  renderer: slow, but Warp3D, StormMESA, MiniGL and OpenGL ES work on
  every PC. If it dies, the Amiga goes on without 3D. The two processes
  take turns with the video memory by a `flock()` on the page they share
  (render3d_serve.c).
- **More screen modes for Picasso96:**
  - four 320-pixel-wide modes (320x200, 320x240, 320x256, 320x400);
  - 15-bit screens (R5G5B5PC, R5G5B5);
  - 16-bit screens in the Amiga's byte order (R5G6B5), next to the usual
    PC order (R5G6B5PC);
  - 32-bit screens in the Amiga's byte order (A8R8G8B8, CyberVision's
    ARGB32), next to the usual B8G8R8A8. Picasso96 lists them as their own
    modes ("32bit ARGB"); the Workbench keeps its mode. Some PPC programs
    pick ARGB32 by name (Universe's PowerUp demo asks BestCModeID for it).
    Both presenters show it; the 2D fills and copies are the same in both
    orders. `amithlon.argb=0` turns it off.
- Write access to the sound card's recording buffer, and better reports of
  fatal faults.
- **Injected calls stop only at their own syscall.** After the sound
  driver's mmap the supervisor injects an mprotect into the emulator. A
  signal handler that runs first is now let through: before, its syscalls
  were taken for the injected call, the handler never returned, every
  signal stayed blocked and the emulator slept forever (MKD DeathTrial hung
  at startup in about one run of three).
- **Amithlon's sound driver is fixed on the setup CD.** `mksetupcd.py`
  passes Devs/AHI/amithlon.elf (update 1.31) and Devs/AHI/amithlon.audio
  through `runtime/ahi_driver_fix.py`, which fixes two bugs of the native
  half and one of the 68k half:
  - *A start while the card plays.* AHI calls the driver's Start for every
    `AHI_ControlAudio(AHIC_Play, TRUE)`, and the driver reopened the card
    without stopping the process that follows it. That process waits in
    poll() on the card, which keeps the old file open. ALSA's OSS
    emulation refuses the new open at once (EBUSY), where a driver of 2001
    waited, and from then on every start failed: no sound. The symbol
    setupDSP now names a stub in place of the unused nextFreq2(). It
    stops the card first (trigger(0x103)) and then runs the original
    setupDSP().
  - *AHI_FreeAudio while the card plays.* uninstallHook_forcable() pushed
    the argument of trigger(0x103) on the stack, but trigger() takes it in
    %eax. It got 13, what write_log() had just returned, and turned the
    stop into a start of an unmapped card: EPIPE, then the emulator died.
    It now passes 0x103 in %eax.
  - *A start while the card plays, in amithlon.audio.* Start allocates the
    play software interrupt anew, cleared, and publishes it in the driver's
    data before it fills it in. The driver's process, which runs Cause()
    on it for every free buffer the card reports, has a higher priority
    than the program that calls AHI. When a buffer came free in between,
    Exec ran an interrupt whose code was 0. The 68k jumped to 0, ran the
    vector table, and the emulator died a moment later (a CHK exception
    at pc 0xc, then a jump into the middle of an x86 instruction of the
    JIT's code). The process now calls a routine appended to the code
    hunk. Under Forbid(), it causes the interrupt only once it is filled
    in (is_Data set), and otherwise ends the round, until the Start's own
    Signal() begins the next. Stop takes the interrupt out of the driver's
    data before it frees it, instead of after.

  With `amithlon.sound_trace` the supervisor logs the driver's opens,
  mmaps, closes and ioctls on the card with their results. After a failed
  open it also logs what still holds the card.

### 3D libraries (amiga/warp3d, amiga/gl, amiga/minigl)

| Library | Version | API | Install as |
|---|---|---|---|
| Warp3D.library | 4.0 | Warp3D V3 plus V4's vertex arrays and face culling | `LIBS:Warp3D.library` |
| warp3d.elf | | the i386 half of every library below; it encodes the commands | `LIBS:warp3d.elf` |
| agl.library | 2.0 | StormMESA 3.1, OpenGL 1.2 (489 LVOs) | `LIBS:agl.library` |
| minigl.library | 29.1 | PiStorm3D's shared MiniGL (dispatch ABI 5, 205 entries) | `LIBS:minigl.library` |
| ogles2.library | | OpenGL ES 2.0 (PiStorm ogles2 SDK 1.3) | `LIBS:ogles2.library` |
| ogles3.library | | OpenGL ES 3.0/3.1 (380 entries) | `LIBS:ogles3.library` |
| libmgl.a | | MiniGL 1.x on Warp3D, linked into 68k programs | (link library) |

- ogles2 and ogles3.library need OpenGL ES 3.0 of the PC's graphics chip;
  where it has no 3.1 (Intel's Sandy Bridge, the HD 3000), ogles3.library
  refuses a context of 3.1 as unsupported. The one of release 0.1.2 and
  before makes it and says 3.1 all the same, until
  `execute PC0:AmithlonSetup/install` renews it.
- StormMESA's aglu, aglut, agle and aglsmap libraries run on our
  agl.library unchanged. Take them from Aminet (util/libs/StormMesa_*).
  wipEout 68k needs aglu and aglut.
- A context on a window draws into a bitmap of its own. On swap it is
  copied into the window, so other windows clip it. A fullscreen context
  draws into the screen's bitmap.
- Behaviour checked against Warp3D 4.2a and its drivers (Aminet
  driver/video/Warp3D-4.2a):
  - A new context's front face is clockwise (`W3D_CW`, as 4.2a's
    zero-filled context has it). With W3D_CULLFACE on, counter-clockwise
    triangles are not drawn.
  - Fog start and end are W values (1/z), as the ViRGE driver's
    SetFogParams treats them; MiniGL converts its GL distances.
  - Without W3D_GOURAUD, V4 vertex arrays are drawn in
    W3D_SetCurrentColor's colour, and the colour array is ignored.
  - W3D_AllocTexObj takes the image's address, not its texels: they are
    read at the first draw that uses the texture, so a program may fill
    the image after allocating it.
- Limits:
  - Warp3D V4 draws texture unit 0 only.
  - minigl's MGLLockBack returns FALSE.
  - Paletted textures are expanded when they are uploaded.
  - 8-bit (CLUT) screens and the 8-bit Workbench are Warp3D destinations:
    the library sends the screen's palette (re-read at every
    W3D_LockHardware), the renderer maps each colour to the nearest pen.
    Expect the banding of 256 colours. W3D_GetScreenmodeList and
    W3D_BestModeID still offer 15 bits and more only. The GL libraries
    (agl, minigl) do not draw into CLUT bitmaps through Warp3D: they keep
    their own pen conversion (GLN_SWAP_PENS).

Design and details: work/docs/W3_GPU_PRESENTER.md, W4_3D_NOTES.md and
W5_GL_APIS.md.

### PowerPC (amiga/ppc, userspace/ppc)

| File | What | Install as |
|---|---|---|
| powerpc.library | WarpOS (68k side) | `LIBS:powerpc.library` |
| powerpc.elf | its i386 half: the FIFO to the daemon, and the wake-up hook | `LIBS:powerpc.elf` |
| ppc.library | PowerUp: the ELF loader, tasks, the 68k side of ports | `LIBS:ppc.library` |
| Warp3DPPC.library | version 4: 84 PPC stubs that call Warp3D.library | `LIBS:Warp3DPPC.library` |
| runelf | starts a PowerUp ELF program from the Shell: `runelf PROGRAM [ARGS]`; with no arguments it only opens ppc.library, which makes ELF programs start by name (put `runelf` in S:User-Startup) | `C:runelf` |
| wbrun | starts a program as Workbench would (for tests): `wbrun DRAWER NAME [STACK]` | `C:wbrun` |
| amithlon-ppc | the daemon with the PPC CPU (in the initramfs) | `/amithlon-ppc` |

- **The CPU:**
  - a PowerPC 604e interpreter with FPU, compared with qemu-powerpc, plus
    an x86-64 JIT of basic blocks;
  - the JIT's code is flushed on icbi, on the cache calls and at every
    RunPPC.
- **WarpOS:**
  - RunPPC, WaitForPPC and Run68K, nested both ways;
  - tasks (CreateTaskPPC, and CreatePPCTask from the 68k);
  - signals, semaphores, ports, messages and memory;
  - XMsgs both ways. The 68k answers a PutXMsgPPC message with exec's
    ReplyMsg, and exec cannot signal a PPC task, so PutXMsgPPC gives the
    message the library's 68k process as its reply port, and that process
    passes each reply on to the MsgPortPPC it belongs to;
  - programs started from Workbench.
- **PowerUp:**
  - an ELF loader with REL/RELA, SDA and imports;
  - all 150 kernel functions of EGCS-WarpUP's protos;
  - timer objects, threads, message ports and port lists on both sides;
  - the symbol scan hook of PPCGetObjectAttrs;
  - objects with no `_start` start at .text, after GCC 2.7's traceback
    status word if there is one (a first word with no opcode), as
    ppclibemu does (Demoskope's feanor.elf);
  - PPCGetTaskAttr takes PPCTASKTAG_STACKSIZE and _PRIORITY as well as the
    PPCTASKINFOTAG_ numbers: vbcc 0.8's startup asks for the stack size
    that way and quits with 20 when it gets 0 (Glare);
  - runelf gives a program the startup data layout its startup reads:
    vbcc 0.6's (marked "VBCC 0.6") and vbcc 0.8's V3.30 read stdin,
    stdout and stderr at +4, +8 and +12, found by their code
    (`lwz r4,4(r3)`, `lwz r5,8(r3)`, `lwz r6,12(r3)`);
  - ELF programs by name: once ppc.library is open it patches LoadSeg and
    NewLoadSeg. An ELF file that dos.library cannot load becomes a small
    68k segment that loads the object and runs it as runelf does, from
    the Shell (`lha v x.lha`) or from a Workbench icon;
  - exception and task hooks: PPCSetAttrs takes PPCINFOTAG_EXCEPTIONHOOK,
    PPCINFOTAG_TASKHOOK and PPCINFOTAG_REMTASKHOOK, PPCCreateTask and
    PPCSetTaskAttrs a task's own PPCTASKTAG_EXCEPTIONHOOK. A crash reaches
    the hooks as an ExceptionMsg with all registers, DAR and SRR0
    (EXCEPTION_DACCESS, _IACCESS, _PROGRAM), a normal end as
    EXCEPTION_FINISHTASK. Task hooks hear of create, delete and set. A
    crashed task cannot be resumed, so a hook's return value is ignored.
- **Waking the 68k:** the daemon puts "Signal(task, mask)" in a ring in
  the control area and sends the emulator signal 63. The emulator's
  amithlon_x86cb task (priority 127, x86callback.resource) then runs the
  hook chain: powerpc.elf's (which calls Signal() for each entry), the
  sound driver's x86 half, and the emulator's own.
- **A race in the emulator's signal handler, mended by powerpc.elf.**
  When a signal comes in the middle of a native call (i386 code that 68k
  code called, running on that 68k task's stack), the emulator's handler
  x86_interrupt_fn runs the 68k's interrupts at once and resumes the call
  afterwards. It writes the 68k frame that resumes the call (the function
  and the a7 before the call) 0x78 bytes below its own esp, unblocks all
  signals, and only then longjmps to the emulator's loop. A second signal
  in between gets its kernel frame written over those two words. The
  emulator then takes the resumption for a new native call whose return
  address is garbage, and the 68k jumps to 0 when the call ends: the
  dead-end alert (CHK at pc 0xc in task amithlon_x86cb) that ended about
  one in three 30-minute runs of FreeSpace's PPC version. The daemon's
  thousands of signal 63s a second make that window likely; in 2001 the
  emulator's signals were few.
  - powerpc.elf replaces that one call to sigprocmask (at 0xb8121190 in
    the emulator of update 1.31, checked byte by byte first) with its
    own: signals stay blocked (the handler's sa_mask blocks them all),
    and powerpc.elf unblocks them on the emulator's own stack, at the next
    68k exception, the interrupt that the handler ran the 68k for. When
    there was none, the handler's own return unblocks them as before.
  - Undone when powerpc.library closes, and left alone (with a line in
    the log) if the bytes there are not the ones expected.
  - Tested with `amithlon.ppc_sigstorm`: with a signal 63 every 300 or
    500 µs, FreeSpace crashed this way within 5 minutes without the
    change (2 runs of 2), and ran 25 minutes with it (2 of 2, through
    more than 4000 resumed native calls each).
  - powerpc.elf checks the x86cb task's frame on each call of its hook and
    logs a wrong one ("x86cb frame wrong").
- **Memory:** the daemon maps the Amiga's memory, video memory included,
  at the same addresses.
  - Reads of the custom chip registers (0xdff000) and CIAs (0xbfd000) see
    idle chips instead of faulting.
- **The byte-swapping window of a PPC graphics card.** CyberVision PPC and
  BVision let PPC code write big-endian pixels into a 16-bit PC-format
  screen, and the card swapped the bytes. MKD DeathTrial and wipEout 2097
  depend on this.
  - While the screen shown is 16 bits in PC byte order, PPC reads and
    writes of video memory (0x60000000–0x63ffffff) swap each 16-bit pair.
    The interpreter and the JIT both do this.
  - 68k code sees video memory unchanged.
  - It follows mode switches within 20 ms.
  - Through the window the PPC sees big-endian pixels, so it is also told
    so: when a PPC program asks cybergraphics.library for the pixel format
    of a bitmap in video memory (LockBitMapTagList's LBMI_PIXFMT,
    GetCyberMapAttr's CYBRMATTR_PIXFMT), RGB16PC becomes RGB16 and
    RGB15PC RGB15 (BGR likewise). Glare reads the format and writes pixels
    in it; told the PC format, its pixels were swapped twice.
  - Picasso96's bitmaps keep their pixels elsewhere than Planes[0], so
    for GetCyberMapAttr the daemon asks CYBRMATTR_DISPADR where they are.
  - The answer goes by the video memory, not by the mode shown at that
    moment: a program asks right after OpenScreen, before the window has
    seen the new mode.
  - A Warp3D context that draws into video memory gets the big-endian
    format in its format field after W3D_CreateContext, W3D_SetDrawRegion
    (WBM) and W3D_LockHardware, so Warp3D's own answers about the
    destination (W3D_Query, W3D_GetTexFmtInfo) are for that format too.
    The 68k side draws by the format that SetDrawRegion gave it.
  - FreeSpace's PPC version reads both: it swaps its own 2D pixels for a
    PC format, and with either answer left PC its screens came out
    swapped twice.
- **AllocBitMap from the PPC:** bits 16-23 of its flags are cleared.
  No graphics.library gives them a meaning (the top byte is
  BMF_SPECIALFMT's pixel format); CyberGraphX ignored them and Picasso96
  refuses the bitmap. Universe's PowerUp demo passes 0x00050017.
- **Bitmap locks from the PPC behave as CyberGraphX's did: they hold up
  nobody.** While any bitmap is locked with Picasso96's LockBitMapTagList,
  its ScrollVPort and Intuition's screen arranging (ScreenToFront,
  WBenchToBack, dragging a screen) wait, even in the task that holds the
  lock, and input.device waits behind them: the whole GUI stands still.
  Picasso96 also counts the locks of a bitmap. CyberGraphX did neither, and
  PPC programs of its time keep a bitmap locked while they run (demotron++
  draws into its locked screen for the whole demo; Universe's PowerUp demo
  double-buffers with ScrollVPort with its screen locked, and locks it
  twice and unlocks it once). So the daemon passes a lock from the PPC on
  (Picasso96 fills in the tags and finishes its drawing in the bitmap) and
  gives Picasso96's lock back at once. The PPC keeps its handle, and its
  unlock is not passed on. Picasso96 could move an unlocked bitmap that is
  not shown out of video memory, but only when video memory runs short
  (`amithlon.vram`). tests/ppc/bmtest.c shows the Picasso96 behaviour in
  68k code.

Design and details: work/docs/PPC_DESIGN.md, PPC_API_RESEARCH.md and PPC.md.

## Building

Everything builds on Linux, or in the build VM from macOS (work/tools/vm).
You need:

- clang/LLVM, for the kernel and the modules;
- an x86-64 gcc with glibc, a static glibc, and the Mesa and libdrm
  development files (`:amd64` packages when cross-building);
- i686 binutils and gcc (`i686-linux-gnu-*`), for warp3d.elf and
  powerpc.elf;
- bebbo's m68k-amigaos-gcc (`$HOME/opt/amiga/bin`);
- clang and ld.lld with the PowerPC target, for the PPC halves of the
  tests;
- amitools (`xdftool`), for the disk images of the tests.

```
cd runtime
export PATH=$HOME/opt/amiga/bin:$HOME/venv-amitools/bin:$PATH

# Amiga side: libraries, i386 halves and the 68k tests, into build/<dir>
sh amiga/warp3d/build.sh     # build/warp3d: Warp3D.library, warp3d.elf, w3d_test, screen_test, ...
sh amiga/gl/build.sh         # build/agl: agl, ogles2, ogles3, minigl.library and their tests
sh amiga/minigl/build.sh     # build/minigl: libmgl.a, mgl_test
sh amiga/ppc/build.sh        # build/ppc: powerpc/ppc/Warp3DPPC.library, powerpc.elf, runelf, wbrun, tests

# Linux side: kernel, modules, supervisor, amithlon-gl (GL=1), amithlon-ppc (PPC=1)
make GL=1 PPC=1 TARGET_CC="x86_64-linux-gnu-gcc -m64" GL_CC=x86_64-linux-gnu-gcc initramfs

# a USB stick image, as in README.md
python3 mkusb.py -o build/amithlon-usb.img
```

- `make gl` builds only amithlon-gl, and `make ppc` only amithlon-ppc.
- With GL=1 the initramfs is about 84 MB instead of 13, because Mesa and
  LLVM come with it. Under QEMU give it 1 GB or more (`boot.py --memory 1024`).
- `boot.py --pool N` gives the Amiga N MiB of fast memory
  (`amithlon.memory=allocated amithlon.pool=N`, without the `memmap=`
  reservation). The default leaves about 75 MB free, which demos that
  allocate 64 MB and more (demotron++, Demoskope) run out of; `--pool 384`
  with `--memory 1024` gives about 380 MB.
- `glgen.py` (amiga/gl) and `mkw3dppc.py` (amiga/ppc) generate the
  `*.auto.*` files and `include/amithlon_w3dppc.h`. Run them again when
  the GL function list or Warp3D's functions change. `amiga/ppc/build.sh`
  checks that the header is current.

Put the Amiga files into the Amiga's LIBS: and C:, using the "Install as"
names in the tables above. Do it from the Amiga, or with
`tests/amiga_run.py --file build/ppc/powerpc.library:LIBS/powerpc.library ...`
for a test disk.

## Settings

The settings below are kernel command-line options:

- on a stick, `mkusb.py --append "..."` (every entry) or `--options`
  (one entry);
- under QEMU, `boot.py --append "..."`.

| Option | Default | What it does |
|---|---|---|
| `amithlon.presenter=cpu` | GPU | Show the screen with the supervisor's CPU presenter instead of amithlon-gl; 3D is drawn by the CPU too then (up to 0.1.2 there was none) |
| `amithlon.gl21=0` | on | On a graphics chip without OpenGL ES 3, do not use OpenGL 2.1: the CPU draws (needed there for OpenGL ES programs) |
| `amithlon.settle=1` | off | Wait for a program's direct writes to the screen to end before showing them (1 to 5 ms): against a strip of the next frame at the top of the picture, as in Velocity. Only with the GPU presenter |
| `amithlon.scale=fit\|integer\|stretch` | fit | How the Amiga screen is scaled to the panel |
| `amithlon.cursor=0` | KMS cursor | The emulator draws the mouse pointer itself |
| `amithlon.accel=off` | on | amithlon_fb refuses the emulator's drawing commands (the emulator draws itself) |
| `amithlon.accel=none` | | No amithlon_fb at all: plain framebuffer, no GPU presenter, no 3D |
| `amithlon.vram=N` | 64 | Video memory in MiB (16–256) |
| `amithlon.rgb15=be\|pc` | both | Offer 15-bit screens only in the Amiga's (be) or the PC's (pc) byte order |
| `amithlon.argb=0` | on | No 32-bit ARGB (big-endian) screens, only B8G8R8A8 |
| `amithlon.memory=allocated` | reserved | Take the Amiga's fast memory from Linux's own memory at boot instead of a `memmap=` reservation |
| `amithlon.pool=N` | 256 | With `amithlon.memory=allocated`: the fast memory pool in MiB |
| `amithlon.3d=0` | on | No Warp3D/GL renderer, neither in amithlon-gl nor beside the CPU presenter |
| `amithlon.trace3d=1` | off | Log Warp3D state changes, texture uploads (format, size, mean colour) and samples of vertices; after 100 Z clears, whether 24 Z-tested batches drew anything, and if not, whether they would without the Z test or the scissor |
| `amithlon.gl_trace=N` | 0 | Log the first N GL calls (otherwise each function's first call only) |
| `amithlon.count3d=N` | 0 | Every N frames, log what the 3D renderer did for them: batches, draws, triangles, states, texture uploads, loads of the bitmap, readbacks, Z clears, glFinish calls |
| `amithlon.sound_trace` | off | Log the sound driver's opens, mmaps, closes and ioctls on /dev/dsp0 and /dev/mixer0 with their results; after a failed open, the processes that may hold the card |
| `amithlon.ppc_nojit` | JIT | Run PPC code in the interpreter only |
| `amithlon.ppc_sigstorm=USEC` | off | For testing: the daemon sends the emulator a signal 63 every USEC microseconds besides the ones that carry ring entries, so that signals come in the middle of native calls far more often (the signal handler race above) |
| `amithlon.ppc_swap=0` | on | Never swap video memory for the PPC (no PPC-card byte-swapping window) |
| `amithlon.ppc_trace` | off | Log every Run68K and Warp3D call from the PPC, with arguments and results; every 30 s the 68k tasks, the emulator's threads and its timer (deadline, events delivered and dropped). With `amithlon.ppc_nojit` as well, the code that stores into the first W3D_DrawTriFan's vertices is logged with the instructions around it. (Without it too, once a PPC program has run: the first three 68k exceptions of each kind other than interrupts and privilege violations, with the task, the registers and the code at the pc, and for a jump to nowhere (pc below 0x400) the emulator's mixed-mode state and the stack; and at a reset, the 68k registers and stack then.) |

- The PPC daemon starts when `/amithlon-ppc` is in the initramfs (PPC=1).
  The 3D renderer starts when `/gl` is in it (GL=1).
- The 15- and 16-bit modes appear in ScreenMode prefs and BestModeID like
  the others. For 3D in a window, set the Workbench to a 16-bit mode.

## Testing

Most tests need no Amithlon. They run on the build machine, which is
faster and never gets stuck:

| Test | What | Command |
|---|---|---|
| tests/ppc_cpu | the PPC CPU against qemu-powerpc: C programs and random instructions, interpreted and JIT | `HOST=x86_64 JIT=1 sh tests/ppc_cpu/run.sh` |
| tests/ppc_cpu/fp_test, jit_test | the FPU against the code before its short path (results and FPSCR); the JIT against the interpreter on single instructions, loads and stores at the edges, random sequences and flushes. Built and run by run.sh; x86-64 only | `HOST=x86_64 JIT=1 sh tests/ppc_cpu/run.sh` |
| tests/ppc_cpu/swap_test | the byte-swapping window, interpreted and JIT | `cc -O2 -o swap_test tests/ppc_cpu/swap_test.c userspace/ppc/ppc_cpu.c userspace/ppc/ppc_jit.c -lm && ./swap_test && ./swap_test --jit` (in runtime/) |
| tests/ppc_host | real 68k PPC programs on Musashi with exec/dos in C and the real libraries; jobs in parallel | `sh tests/ppc_host/build.sh && tests/ppc_host/run_jobs.py --out build/host-jobs tests/ppc_host/jobs_aminet.txt` |
| tests/gl_stream | GL commands through the encoders into glstream.c on llvmpipe | `sh tests/gl_stream/run.sh`; with `MESA_GLES_VERSION_OVERRIDE=3.0` as on a chip without OpenGL ES 3.1 |
| tests/w3d_host | Warp3D's renderer on llvmpipe | `sh tests/w3d_host/run.sh` |
| tests/w3d_host/pictures.sh | 252 pictures of the renderer, byte for byte against `pictures.txt` (recorded on llvmpipe of Mesa 25.0.7; `--record` writes it again); `--counts N` prints the counters | `sh tests/w3d_host/pictures.sh` |
| tests/w3d_host/gl21.sh | the renderer's OpenGL 2.1 side on a Mesa held to 2.1: w3d_host, gl_stream, and the 252 pictures against the OpenGL ES 3 side's (rounding may differ) | `sh tests/w3d_host/gl21.sh` |
| tests/w3d_compare/ring_run.sh | what warp3d_native.c writes into the ring for a scripted run of calls, against `ring-expected.txt`; with an older warp3d_native.c as argument, old against new with pictures | `sh tests/w3d_compare/ring_run.sh` |
| tests/w3d_compare | our Warp3D.library against the original 4.2 with its Permedia2 driver: the same calls, results and drawing compared; intended differences and open gaps are in `known-differences.txt`; needs `amiga/warp3d/build.sh` first | `sh tests/w3d_compare/run.sh` |

In Amithlon under QEMU:

- `tests/amiga_run.py` boots a copy of the disk, puts files on it, runs
  Shell commands and takes screenshots. `--after-wb SECONDS` runs the
  commands after the Workbench is up, so windows open in front of it.
  `--wb-depth 16` sets a 16-bit Workbench.
- `tests/run_parallel.py` boots several runs at once. Each stops as soon
  as its commands are done (`rundone`, `boot.py --until`).
- 68k tests: w3d_test, clut_test (Warp3D on an 8-bit screen and in a
  window on the 8-bit Workbench), agl_test, es_test, mgl_test, screen_test
  (a band per pixel format), warpos_test, powerup_test.
- tests/ppc/jobs_loadseg.txt: lha and arc started by name after a bare
  `runelf` (run with `tests/run_parallel.py --jobs 1`).
- tests/warp3d/presskey: `presskey SECONDS EVENT...` sends input.device
  events: key names (return, esc, space, up, a-z, 0-9, f1-f10, kp0-kp9 on
  the keypad...), `click X Y` at a position of the front screen, `move DX DY`
  and `button` for a game that looks only at the mouse's movement
  (BlockQuest), `wait S`, and `hold TICKS` (how long the keys and buttons
  after it stay down, and the pointer rests on its spot before a click, in
  50ths of a second; 5 at first). It gets demos past their screen-mode
  requesters. The list in such a requester grows with the modes the machine
  has, so look at a screenshot before reusing a click position. A game that
  looks at the input once a frame, at a few frames a second, misses
  short presses: FreeSpace needs `hold 25`.
- tests/warp3d/trapcatch: `trapcatch PROGRAM` runs a 68k program and, when
  a CPU exception stops it, writes where to `RAM:trapcatch-PROGRAM`: the
  hunk and offset, the code, the registers and the stack.
- tests/warp3d/carry_test: C, X and Z after ADDX, SUBX and the bit
  instructions, compiled by the emulator's 68k compiler
  (`userspace/supervisor/jit.h`; 264,000 cases).
- Demos with music need an AHI mode the machine has. The disk's own
  ahi.prefs selects VIAAC97, which QEMU's ICH card is not, so AHI fails
  quietly; demos that follow their music (Planet Potion's dbplayer sync)
  then stay at their first fade. Put the prefs that mksetupcd.py writes
  (`ahi_prefs()`, the Amithlon mode) in Prefs/Env-Archive/Sys/ahi.prefs.

### Results (December 2026)

| Test | Result |
|---|---|
| gl_stream | 73/73; with OpenGL ES 3.0 only 71/71 |
| w3d_host | 107/107 |
| gl21.sh | w3d_host 107/107, gl_stream 73/73, 244 pictures the same, 8 differ by rounding |
| w3d_compare | 157 cases, 56 known differences, 0 failures |
| ppc_cpu (both hosts, interpreter and JIT, 300,000 random instructions) | pass |
| swap_test (interpreter and JIT) | pass |
| w3d_test (in Amithlon) | 29/29 |
| clut_test (in Amithlon, 8-bit Workbench) | 14/14 |
| jobs_loadseg (lha, arc by name, in Amithlon) | 2/2 |
| agl_test | 19/19 |
| es_test (ES 2 / ES 3) | 24/24, 37/37 |
| carry_test (in Amithlon) | 264,000 cases, 0 wrong (119,024 wrong before the fix) |
| warpos_test | 20/20 |
| powerup_test (with the hook checks) | 32/32 |
| open2 (in Amithlon, before anything else opens powerpc.library): two programs open it at once | PASS |

### Software

| Program | API | State |
|---|---|---|
| wipEout 2097, WarpOS port (CD image) | WarpOS + Warp3D | intro, menus and races draw with correct colours (needs the byte-swapping window) |
| MKD DeathTrial | WarpOS + Warp3D | draws with correct colours; opens its screen every time since the supervisor fix (6 of 6 runs; one in three hung before) |
| gears_ppc (3.9 CD) | WarpOS + Warp3D | runs at 640x480 and 320x240 |
| MKD ProGearSpec | WarpOS | runs from Workbench (needs dbplayer.library V2) |
| wipEout 68k | agl + aglu/aglut | runs, no banding |
| gears68k | MiniGL | fullscreen and in a window |
| GLSokoban | agl | in a window and fullscreen |
| Bounce, Cybermand | Warp3D | draw (Cybermand with the swapping window on) |
| PiStorm3D gears, cube, warp, library_test | minigl.library | draw |
| BlockQuest | GL | its menu, the generated world and the game draw (presskey `move` and `button`: it looks only at the mouse's movement) |
| GLBench | GL | draws |
| DSoaB (CdBSSoftware, VIP 1999; Aminet) | WarpOS + Warp3DPPC, dbplayer on AHI | plays: its sound and screen-mode requesters, titles, chapel, crypt and landscape. Its scenes have accents in their file names (`crédits_complets.tts`), which must be Latin-1 on the Amiga's side: unpack the archive on the Amiga, not on the PC |
| Mini Metal Slug 1.01 (Aminet game/actio/Minislug-wos) | WarpOS, SDL | title, how-to-play and high scores, in the right colours on a 16-bit Workbench. The archive holds only the program: the levels, pictures and sounds are in game/actio/MiniSlug, the music (`sfx/mus_*.ym`) in the original's own archive. presskey's keys did not start a game; not looked into |
| Lamintvro (New Amiga E-mag invitation) | 68k, Warp3D, ptreplay on AHI | plays, with a 16-bit mode clicked in its requester. Before, it died with error 80000004: it is packed with CRUa, whose bits come through the carry after ADDX, which the emulator's 68k compiler lost (`userspace/supervisor/jit.h`) |
| crc2, PPCUnArj, AFinch, AFlops, bzip2, lha, arc, siod, musicin, dhry | WarpOS / PowerUp | run (in ppc_host and in Amithlon) |
| ppclibemu timerobj, threadtest, hello_world, msgtest, portlists, objattr_demo | PowerUp | run |
| bzip2 writing to FFS, mpencode | PowerUp | fail through bugs of their own (also on real hardware) |
| ImuBox (68k) | agl through aglut | plays in its window on the 8-bit Workbench; with nobody at the keys it reaches Game Over and quits after about 18 s |
| PixelOMania | WarpOS | fills its borderless 200x100 window with stripes of pens 1 and 3 (the source flips the pen every pixel), then quits by itself, as written |

Demos from Pouet's Amiga PPC/RTG list (under QEMU's emulated CPU, so slowly):

| Demo | API | State |
|---|---|---|
| Planet Potion (Potion) | WarpOS + Warp3DPPC, dbplayer on AHI | about 3 minutes of precalculation, then its scenes, credits and colour passes in time with the music (needs the AHI prefs above; without them it stays at the white start of its first fade) |
| Option (Potion, 64k) | WarpOS | the raytraced scenes animate |
| Future Visions (Potion, 64k) | WarpOS | loading screen for about 3 minutes, then the intro with correct colours |
| Cull Bazaar (MadWizards) | WarpOS + Warp3DPPC | after its screen-mode requester (presskey clicks a 16-bit mode and OK) the scenes draw, up to 230,000 vertices a minute |
| Heavy Traffic (MadWizards) | WarpOS + Warp3DPPC | plays to its end and returns to the Workbench (needs Warp3D 4.2, tp_Msgport and XMsg replies); about 4 minutes of black screen while it loads under QEMU |
| Fate fits karma (MadWizards) | WarpOS + Warp3DPPC | works; first scene at about 150 s under QEMU |
| Sulaco (Encore) | WarpOS + MiniGL/Warp3DPPC | `sulaco.wos -screen`: works, with its music |
| Rebirth (Push, 4k) | Warp3D (68040) | works: tunnel, sprites and texts (needs the AHI prefs above; it relies on Warp3D's clockwise default front face) |
| By Night (Encore) | WarpOS + Warp3DPPC | `bynight.wos -screen`: works |
| Kheshkhash (Encore & Scenic) | WarpOS + StormMESA PPC (aglppc, agluppc, aglutppc from Aminet's StormMesa_LibsPPC) + Warp3DPPC | after its AHI and screen-mode requesters (presskey clicks them) the scenes draw with fog, textures and lighting |
| Third eye conqueror, New dawn fades, Till I feel you (MadWizards) | WarpOS + Warp3DPPC | work |
| Cruel karma forms (MadWizards) | WarpOS + Warp3DPPC | works after its screen-mode requester, with its music. Before the fixes of the sound driver it played 0.06 s of music, and the emulator died in about half of the runs (see the driver's third bug) |
| Another dream away (MadWizards) | WarpOS + Warp3DPPC | plays and quits by itself after 168 s (its mp3 lasts 215 s) |
| No Sync, No Sync is Back! (Universe) | WarpOS, software rendering; AHI | play to their ends with music |
| The Unbelievable Truth, 2004 version (Mankind) | WarpOS, software rendering; dbplayer on AHI | plays to its end after its requester (presskey clicks CyberGraphics) |
| Logik!, UltraPunch (Mankind, 64k) | WarpOS, software rendering; Paula | play; their music needs `Paula` (docs/SOUND.md) |
| Plus (Encore & Nah-Kolor), Serial Interference (Encore) | WarpOS + StormMESA PPC + Warp3DPPC; AHI | play with music after their AHI and screen-mode requesters. Plus lost the background tiles at the edges until Z was ignored without the Z test: StormMESA's clipper leaves garbage in it |
| AtLast (Harvester & Nah-Kolor) | WarpOS + Warp3DPPC; AHI | plays with music |
| New Age (Encore) | WarpOS + StormMESA PPC + Warp3DPPC | title and tunnel as in pouet.net's picture. It took three things: W3D_BLEND as texture environment is refused, as Warp3D 4.2a's Permedia 2 and ViRGE drivers refuse it (the mode before it, MODULATE, stays); without W3D_GOURAUD every primitive has W3D_SetCurrentColor's colour, not its vertices'; a negative fog start counts. Its loading screen shows white squares: letters whose shape is in the alpha channel, drawn with ONE/ONE; not known what the original cards showed. In 1 of 5 runs the screen stayed black after the title: the demo did not load its tunnel's textures and never left the title part; cause not known |
| Velocity (Creative Minds) | PowerUp; Paula | after a bare `runelf`, with `Paula`'s sound. It crashed the emulator in most starts: the demo writes 298 bytes past its polygon list for `event/ring2dots.lwo`, over exec's list of free memory; ppc.library now leaves 512 bytes behind each block of a 68k program |
| Drowned Offshore (Venus Art) | PowerUp; AHI | runs to its end, with music. Needs its preferences saved first: `VA3D_Prefs.exe`, which needs MUI (screen mode; Sound: an AHI mode and Play Music). The music is broken up in QEMU, and in 1 of 8 runs there was none; cause not known |
| 212 (MadWizards) | WarpOS, Warp3DPPC; AHI | runs to its end, with music (`Assign LIBS: detached/libs ADD`) |
| The Field Where I Died (Venus Art) | PowerUp; AHI | runs, with music. Needs its preferences saved first, as Drowned Offshore. In 2 of 3 runs the PPC task stopped in the last scene, before the credits. A fault of the demo: in some frames `VA3D_RenderTxtPrsGurFace` draws past the end of its picture, over its perspective table, and then reads far outside another table. Two such frames, replayed, left the same memory with our interpreter, our JIT and qemu-ppc |
| Absolon (Venus Art & MadWizards) | PowerUp; AHI | runs, with music, up to the scrolling credits. Needs its preferences (`.prefs`, with an AHI mode of this system) and xpkmaster.library with the RAKE compressor (Aminet, util/pack/xpk_User.lha) |
| nIASSE (Greuh!) | WarpOS + StormMESA PPC; `-forcefs` | runs (seen up to its first effects; it counts frames, so it is very slow in QEMU). Choose 640x480 16bit PC in its requester: in any other mode it ends at once |
| Zillement (Greuh!) | WarpOS, Warp3DPPC; Paula | does not start: it opens the fixed CyberGraphX mode 0x40c20041, which does not exist here. With that number changed to 0x50061100 (640x480, 16 bit) it draws its first scenes, with `Paula` switched on first. Without `Paula` it nearly stands still as soon as its music starts: see [docs/SOUND.md](docs/SOUND.md#programs-that-play-through-paula) |
| Glare (MadWizards) | PowerUp, software rendering into a locked bitmap | plays in correct colours (it reads the pixel format, see the swapping window above); needs a PNG datatype (akPNG from Aminet's util/dtype/akPNG-dt.lha), which Amithlon's disk lacks: without one it gives up, and as it ends its main task waits for ever for a reply from its sound server, which has already ended (Glare's own error path; it would hang on any machine) |
| Universe (PowerUp version) | PowerUp, software rendering into a locked 32-bit ARGB, then 16-bit, screen; dbplayer on AHI | title, then its effects with `--pool 384` and presskey clicking its AHI requester; needs the ARGB32 screens, the AllocBitMap flags fix and the CyberGraphX lock behaviour above |
| demotron++ (Creative Minds) | WarpOS, software rendering into its locked screen; dbplayer on AHI | plays with `--pool 384` (`demo_buggy_ahi_req.exe`, the AHI version; presskey clicks its requester). It keeps its screen's bitmap locked for the whole demo, and with Picasso96's locks the GUI stood still: the Workbench, brought to the front for the requester, never went back, and the demo played unseen behind it (see the bitmap locks above) |
| Demoskope (Creative Minds) | PowerUp | plays its 3D scenes and texts with `--pool 384`; with the default ~75 MB of fast memory its PPCAllocVecs run out and it crashes |
| FreeSpace demo, PPC version (Volition / Hyperion; Aminet game/demo/FreeSpaceDemo) | WarpOS + Warp3DPPC, fsoundPPC on AHI | pilot screen, main hall, briefing and the first training mission (targeting, radar, gauges, the instructor's messages) in correct colours, at 3-4 frames a second; needs `--pool 384`, and presskey `hold 25` (it looks at the input once a frame). Before the swapping-window fixes above its 2D screens were swapped twice. Its ships are low-detail and dimly lit at a distance (the Instructor at 200 m: a grey wedge with an 8x8 texture); the Z probe of `amithlon.trace3d` showed them drawn. presskey's kp4 turns the ship. Two of six long runs ended in a dead-end alert (CHK at pc 0xc in amithlon_x86cb) before the emulator's signal handler was mended (above) |

68k Warp3D demos and diskmags from Aminet and ADA:

| Demo | State |
|---|---|
| Cow3D | works (dithered on the 8-bit Workbench) |
| Microbe3D | works after its requester |
| The Vague #1 (diskmag) | works after its screen-mode requester |
| FreeSpace demo, 68k version (built for the 68060) | runs on the emulator's 68k: pilot screen, main hall and briefing in correct colours, at well under a frame a second; the mission took longer than the runs. presskey raises itself to priority 5 to get its turn |

## Still open

- Cruel karma forms has a use-after-free of its own, in the teardown of
  its scenes (mwi-ckf.exe, file offset 0x24842). It frees a node and then
  reads a pointer from it to destroy what that pointed to. Its malloc
  gives such big blocks back to Exec at once, so when another task
  allocates in that moment, the pointer is garbage. About one run in
  thirteen died so after the sound driver fix. The same race exists on
  real hardware.
- The Amiga's clock runs about three times slow while the 68k FreeSpace
  keeps the emulator's 68k busy: presskey's waits of 60 s came 60 s
  apart by DateStamp, but only nine of them in 23 minutes. The kernel
  delivers all of the emulator's timer events (about 51 a second, none
  dropped; `events_delivered` in /sys/module/amithlon_compat/parameters),
  so the emulator itself takes fewer of them as ticks. Not attributed
  further; the PPC version, with the 68k mostly idle, keeps time.
- Real hardware: everything above was tested under QEMU, with Mesa on
  llvmpipe and virtio-gpu. Intel, AMD and NVIDIA GPUs still have to be
  measured, and the OpenGL 2.1 side needs its first chip of that age.
- The OpenGL ES 3 side reads a Z value of exactly 1.0 back as 0.99609
  (`depth_fragment_source` in render3d.c); the OpenGL 2.1 side reads 1.0.
- PPCStartTask and PPCStopTask (PowerUp's debugger interface) do nothing;
  exception hooks cannot resume a crashed task.
- Programs that end on their own need screenshots taken while they run:
  ImuBox and PixelOMania looked as if they opened no window, but they had
  already quit before the screenshots at 120 s.
