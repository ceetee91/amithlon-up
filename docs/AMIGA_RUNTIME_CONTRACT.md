# Amiga-facing runtime contract and replacement feasibility

Latest paired original-runtime reference: historical078 and modern1224 pass
native local64-byte buffers accessed/transformed by actual guest callback code,
with complete byte/guard/context checks and Shell0. This is a single slow call;
overlapping stack-buffer callbacks and replacement aliases remain unproven.
Evidence and next gate.
Work is paused at the user's request; Claude handoff.

Two actual Amiga tasks now pass overlapping slow native calls on original
Linux2.4.12-ac1 and modern7.2.7 with identical owned helper/probe media. A resumes
and returns while B remains suspended inside its Signal callback; both task
identities, native canaries, caller SP and selected registers survive. Child join,
three controls and separate Shell0 verify. No kernel/runtime/shim change was
needed. The public header's CreateNewProc−954 entry is contradicted by matching
primary source and runtime success at−498; imported source remains unchanged.
Paired reference and corrected failures.
The separate replacement now passes independently suspendable native contexts
with linked and loaded owned helpers in GCC/Clang/UBSan profiles. Crossed return
order, stack canaries, selected guest registers, errno/signal masks, stack
reclamation and loaded-module close refusals verify. The fixture supplies its
own scheduling and owner tokens; actual Exec/FPU/CCR/interrupt semantics, general
pointer banks and replacement AmigaOS boot remain open.
Implementation and limits,
preceding design.

Real Exec-vector callbacks now pass in slow mode with the original runtime on
historical 2.4.12-ac1 and modern 7.2.7. FindTask matches direct guest task queries;
selected context checks and separate Shell status0 pass. A selected top-level
fast callback fails: modern1197 prints the original missing-context error and
aborts with SIGABRT, while historical070 stops after the corresponding entry
marker. Historical error output is not directly captured. This establishes a
context prerequisite for the selected path, not complete fast/task scheduling.
Reference, observed failure and limits.
A separate context adapter now preserves the selected slow-mode references and
reproduces the measured missing-context fatal outcome. Pure fast native calls
still return normally. GCC/Clang/GCC-UBSan, repeated32 and nested100 callbacks,
loaded lifetimes and reaped negative controls pass. Earlier both-mode synthetic
fixtures remain mechanism results; they do not establish historical fast callback
compatibility. No new Linux patch is justified by this userspace constraint.
Implementation and limits.
Real slow DOS Delay callbacks now return on both kernels for0,1,5 ticks,
with preserved task identity, caller SP and selected registers, each followed
by Shell0. No new compatibility change was required for this waiting path.
Paired original-runtime reference.
The two-task original-runtime reference and separate integer context mechanism
now pass. Shared guest/native data-bank integration now passes across suspended linked/
loaded contexts, with byte and lifetime checks. Next reference native stack
buffers in the original runtime before exposing stack data-bank aliases.
Integration evidence,
next reference.
Overlap design,
public implementation evidence.

The separate replacement prototype now executes genuinely loaded ELF32 helpers
through guest lookup/open/call/close with100 nested callbacks and the128-frame
boundary. GCC/Clang objects and GCC UBSan pass; active close attempts refuse,
final code backing is unmapped, and all1,368 register records match the linked
reference after explicit address normalization. This is a selected owned
mechanism, not complete historical unloading/task/FPU semantics or AmigaOS boot.
Execution, independent evidence and limits.
The subsequent real Exec reference above establishes a selected context requirement.
Original preimplementation design.

Earlier checkpoint statements below retain their original scope.

Public service subset through 810: the separate CPU executes actual guest
register lookup, open/selected-module lookup, tagged calls and close/reload.
Final normal/UBSan profiles match. The retained resolver's unsuccessful module
lookup branches to global search; the prototype tests that fallback for open_elf.
This implements selected services and an owned opaque-handle/lifetime policy,
not all historical services, successful historical dlclose or the zero-offset
pointer-buffer ABI. The wider contract below remains required.
Guest program, evidence, implementation and limits.

The prior internal-loader checkpoint follows.

Public loader follow-up through 800: the owned ELF32 reference now loads the
public ET_REL objects and resolves their selected symbols without linking helper
functions into the executable. Normal/UBSan scalar and callback records match
linked controls; section protections and explicit pin/unbind/unload/reload tests
pass. This implements an internal loader subset, not the public dff1fc gateway,
guest open_elf/find_symbol/close_elf services or their historical error/lifetime
semantics. The broader contract below remains required.
Loaded paths, evidence and remaining integration gates.

The prior linked-function checkpoint follows.

Public bridge follow-up through 796: selected rebuilt test1/native_test2
functions now run in an ELF32 CPU reference on Linux 7.2.7. Tagged scalar calls
and actual call68k returns pass, including per-callback register capture in the
final sanitized run. Helpers are linked into the fixture; open_elf/find_symbol,
relocation, module lifetime and general pointer buffers are not implemented.
The contract below remains the wider required interface.
Executed subset, registry design, retained evidence and remaining gates.

Independent CPU prototype follow-up through 778 passes targeted normal/UBSan
arithmetic and bitfield references with retained counterexamples and staged GPL
fixes. The native lookup/callback contract below is not yet implemented by that
prototype. The next bridge must resolve existing ELF32 helpers versus its ELF64
host process; installed i386 static build libraries are present, but no ELF32
replacement core/bridge has been built or executed.
CPU reference and next integration gate.

Date: 2026-10-05. Static investigation authorized after the memory-model phase.
This extends the [kernel ABI](AMITHLON_ABI.md) with guest/native interfaces.
During this static investigation no supplied executable, ROM, kernel or module
was run. No emulator replacement was implemented and no proprietary source was
reconstructed. Subsequent [historical boot experiments](HISTORICAL_BOOT.md)
reached Workbench and executed guest shell commands. Public mixed-mode tests
and individual native helper ABIs had not yet been exercised at the time of
this static investigation; the subsequent functional references are described below.

## Assessment

**Enough evidence exists to specify an initial mixed-mode compatibility
experiment. Complete replacement compatibility is not established.** The CPU
core is only one component. Guest boot resources, virtual registers, device
entry points, native ELF loading and callbacks also form the runtime contract.

The supplied public headers and programs describe the principal native bridge.
The shipped driver objects show additional dependencies on emulator data and
hooks. Reusing an open 68k core while replacing the host-service backends is a
plausible direction (**I**). Loading every old x86 driver and JIT repair patch
unchanged is a considerably broader requirement (**I/U**).

Confidence: **C** = confirmed bytes, public source or decoded interface;
**I** = strong inference; **H** = proposed mechanism; **U** = unknown.
An imported symbol, string or test program is evidence of a dependency or an
intended contract, not evidence of successful execution.

Follow-up functional reference tests now validate
selected original ELF helper loading, symbol lookup, 1/2/3 native arguments,
Linux file I/O and guest pointers. A new small test using unchanged public
native helpers passes 32 callbacks and 100 nested 68k/x86 levels. These results
support the selected bridge contract, not all native modules or unloading;
the long original benchmark remains incomplete.

References below use **TEST** for
`sources/imported/amigaos-xl-iso/test-sources/`, **BIN/SYM** for
`sources/imported/amigaos-xl-iso/boot/linuxrc{,.symbols}`, and **RECOVERED** for
`sources/imported/guest-contract/`. These are inspection copies, not new source
implementations. The extraction manifest
records each original container/member, size, hash and local path.

## Material examined

The reproducible inspector records:

- **84 selected inspection copies** from the ISO, BootPartition.rar, the nested
  AmithlonUpdate131 payload, the separate AmigaXL source archive and two valid
  initrds. Original containers remain unchanged; copies remain outside Git.
- **105 public source reference sites**, including symbol lookup, native calls,
  callbacks and fixed guest register addresses. This is a filtered reference
  inventory, not a complete call graph.
- **35 ELF objects, 28 distinct byte contents**: 34 i386 objects (27 distinct)
  and one PowerPC object. All are ELF32 relocatables. There are duplicated
  examples across distributions; counts do not mean 35 independent components.
- **98 entries / 95 distinct names** in the built-in export table at BIN
  `0xb819e300..0xb819e610`. The final address is its zero terminator. Duplicate
  names include ordinary libc/math services. A dynamic table pointer initially
  contains zero; main populates it from the companion symbol listing. This
  table of 98 entries is not the complete name-accessible runtime surface.
- **13 selected external-interface excerpts**, including guest register handlers,
  symbol lookup and the native-to-68k callback boundary.

Evidence: inputs,
public consumers,
ELF metadata summary,
built-in exports,
interface bounds,
validation.

The PowerPC `openpci.library.elf` is explicitly identified as the
MorphOS/Pegasos component in RECOVERED
`update/data/InstallData/Farm/OpenPCI_library/openpci1-20.readme`.
Its filename does **not** make it an Amithlon i386 plug-in. The readme says the
Amithlon path uses powerpci.library. This prevents treating a mixed-platform
update package as one homogeneous emulator ABI.

## Execution boundaries

```mermaid
flowchart TD
    A["AmigaOS and 68k applications/drivers"] --> B["68k CPU execution and guest memory banks"]
    A --> C["amithlon.resource and extended guest registers"]
    C --> D["Named symbol lookup and tagged native calls"]
    B --> D
    D --> E["i386 native ELF helpers/drivers"]
    E -->|"call68k: callbacks and Exec/library calls"| B
    E --> F["Linux services: files, audio, network, serial"]
    D --> G["Runtime services: storage, PCI, configuration"]
    G --> F
    A --> H["Direct PCI/MMIO and pointer-valued DMA consumers"]
    H --> I["Owned hardware or compatible device model"]
```

These are observed interface families, not an assertion that every application
uses every route. The kernel-facing contract and physical/DMA constraints are
specified separately in [MEMORY_MODEL.md](MEMORY_MODEL.md).

## Public mixed-mode ABI

| Interface | Arguments and observable semantics | Lifetime, errors and unresolved details | Evidence/confidence |
| --- | --- | --- | --- |
| Environment detection | Read big-endian ExecBase at guest address 4; call OpenResource through vector -498 with name in A1, base in A6. Require `amithlon.resource`, then read word `0xdff07e` = `0xbabe` and write that value back. | `check_emulation` returns 0 if either test fails; `assert_emulation` exits 1. Preserve the active header path; its `#if 0` alternative omits resource discovery. | TEST `amielf.h:35-58`; C public consumer. |
| Available stack query | Call resource vector **-36**, A1=0, A6=resource base; return available bytes. | Missing resource produces 0. `assert_stacksize` requires **strictly greater** than the requested bytes. Mixed-mode example requests 45000; loader examples 10000. Other resource vectors are U. | TEST `amielf.h:76-98`, `mixedmode.c`, `elftest.c`; C. |
| Native lookup gateway | Guest **longword read at 0xdff1fc** supplies the symbol resolver entry token. Resolve by `(name, object, 0)` through tagged calls. | Register read returns `elftoami(elf_find_symbol) OR 3`; this is an emulated register operation, not proof of ordinary RAM at that address. | TEST `amielf.h:117-134`; BIN `extended_lget_fn:0xb8123b10-0xb8123b36`; C. |
| Native call tags | `fastcall(p)` = p OR 3; `slowcall(p)` = (p AND ~2) OR 1; both preserve null. Guest call typedef assigns first three integer arguments to D0/D1/D2. | Bit 0 marks these special native-call targets; bit 1 distinguishes modes in the public encoding. The complete dispatch, interrupt/preemption rules and arguments beyond these three still need observation. These are not ordinary 68k instruction addresses. | TEST `amielf.h:6-18,101-110`; C encoding / I dispatch purpose. |
| Scheduling-sensitive mode | Examples choose slow calls for module loading and a native loop that sleeps in the guest task; fast calls for short helpers. | Do not collapse fast/slow modes without checking task identity, blocking and interrupt delivery. Precise differences are U. | TEST `elftest.c`, `mixedmode.c`; RECOVERED `iso/Extras/puhderbaer/baer.c:215-228`; C choices / I scheduling purpose. |
| Native function convention | Public x86 header requires `ELFFUN`, GCC `regparm(3)`, on functions called from guest code. All declared cross-boundary parameter values use unsigned 32-bit words. The resolver adapter pushes ECX/EDX/EAX into a cdecl call. | Distinguish guest-callable adapters from ordinary libc/internal native calls. Header rules do not establish one calling convention for every exported symbol. Native x86-64 calling conventions cannot execute these i386 objects unchanged. | TEST `amielf_x86.h:4-14`; BIN `elf_find_symbol:0xb812c7b0-0xb812c7bb`; C. |
| `open_elf(name)` | Resolve `open_elf` globally, then call it with guest filename pointer and two zeros; return opaque object. Examples use `elftest.elf`, `mixedmode.elf`, `fastcopy.elf`, `xcat.elf`, `puh.elf`. | Public callers test null; exact filesystem/relocation failure behavior is not fully specified. Required guest drivers also use Amiga assign paths such as `DEVS:...`. | TEST `amielf.h:120-126`, examples; update readmes/strings; C. |
| `find_symbol(object,name)` | Global lookup uses object 0; module lookup uses the object handle and a slow resolver call. Native function results are tagged by find_fastcall/find_slowcall wrappers. | Missing name reaches zero return in inspected resolver; consumers check null. Built-in table is a baseline, not the complete set available after loading symbols/modules. Exact search precedence across every dynamic case is U. | TEST `amielf.h:128-149`; BIN `elf_find_symbol_1_fn:0xb812c280-0xb812c3cc`; C/U. |
| `close_elf(object)` | Resolve global close function and pass object plus zeros. | Hooks/callbacks must stop referring to module code/data before unloading. Puh closes only after restoring both hooks successfully; snoop example explicitly keeps module loaded. Reference-count and failure behavior are U. | TEST `amielf.h:152-158`, `snoopscsi.c:20-21`; RECOVERED `baer.c:124-145`; C consumer lifetime. |
| ELF format/imports | Supplied i386 ET_REL modules use **R_386_32 and/or R_386_PC32**. Imports bind runtime functions/data; exports provide guest-callable entry points. Makefile.x86 uses GCC -c then `ld -d -r`. | These relocation types are a demonstrated minimum; unsupported-type behavior and the loader's complete supported set are U. Absolute 32-bit relocations constrain address representation. | TEST `Makefile.x86`; ELF reports; C. |
| Guest/native pointer convention | NATMEM_OFFSET=0; `atox`/`xtoa` preserve null and otherwise add/subtract zero. Native code dereferences guest buffers using those values. | On this path guest pointers and native pointers coincide numerically. A new implementation needs a compatible namespace or explicit adapters for rebuilt helpers. Native pointer passthrough is not automatically suitable for a 64-bit process. | TEST `amielf_x86.h:4-51`, `fastcopy_x86.c`, `xcat_x86.c`; C. |
| Byte order | Guest word/long/pointer data are big-endian; native helpers use explicit swapping. 32-bit scalar registers have numeric values in host state, not big-endian memory representation. Puh swaps all six AHI command words before guest callback. | Do not apply one byte order to both shared guest structures and Linux/native ABI structures. Detailed unaligned access/fault semantics across banks remain U. | TEST `amielf_x86.h:54-155`; RECOVERED `puh.c:92-110,633-644`; C. |
| Native → 68k `call68k` | Public wrappers pass `(target,D0,D1,A0,A1,A6)`. Callback boundary writes D0/D1/A0/A1, sets A6 if nonzero, executes guest target, returns callback D0 and restores those saved registers. | A6=0 leaves its prior value for the callback. Other registers may intentionally be updated through exposed state; do not promise full register preservation. Native callback requires an established mixed-mode context; unprepared entry reaches the runtime fatal path. | TEST `amielf_x86.h:198-218`, `mixedmode_x86.c:15-35,59-68`; BIN `call68k_fn:0xb8115cc0-0xb8115e70`; C. |
| Shared register prefix | Global `uaeregs` exposes `regs[16]`: D0..D7 followed by A0..A7. SAVE/RESTORE changes additional registers around callbacks. Built-in alias `uaeregs` points at **0xb8242080**, also named `regs` in SYM. | The public prefix is 64 bytes. Header explicitly says further emulator fields exist. Their layout is not established by that prefix, and shipped modules importing `regs` may require more. Global state/thread ownership needs validation. | TEST `amielf_x86.h:161-188`; export table/SYM; C prefix / U full structure. |
| Exec-vector patching | `fastcopy.c` replaces longword targets at ExecBase-630+2 and ExecBase-624+2 with tagged native functions for CopyMemQuick/CopyMem. | Native callbacks can be installed directly in guest OS vectors; dispatch must work when entered by ordinary guest library calls, not just a special demo caller. Program leaves the module resident. | TEST `fastcopy.c:6-40`, `fastcopy_x86.c`; C consumer / I required dispatch reachability. |

The mixed-mode test explicitly exercises native→guest callbacks, native→native
calls using an untagged resolved address, and **100-deep alternating recursion**.
It provides intended conformance cases, not measurements made here.
`call68k` and guest register prefix access are consequently more substantial than
a one-way RPC API. Additional register arguments in Exec wrappers and the
five-argument CopyMem native prototypes still require dispatch validation.

## Guest virtual register contract

Guest address `0xdff100..0xdff1ff` contains extensions overlaid on the custom
register namespace. Access width matters: the byte, word and long handlers are
distinct, and the inspected extended word-read handler returns unhandled.
Do not replace all accesses with a shared RAM page or presume widths alias.

| Guest interface | Public consumer / static semantics | Evidence and limits |
| --- | --- | --- |
| IRQ status bytes `0xdff100+N`, N=0..31 | intdump treats bit 0x10 as active, low nibble as Amiga interrupt number, 0x20 buffered, 0x40 edge, 0x80 pending. **Byte read masks the corresponding runtime state word with 0x7f**, clearing bit 0x80. | TEST `intdump.c:4-43`; BIN `extended_bget_fn:0xb81236a0-0xb81236e1`. Bit interpretations are public consumer labels; complete trigger/rearm semantics U. |
| IRQ control byte writes at same slots | Dispatch invokes a runtime interrupt configuration helper with index/value. Kernel interface details are in AMITHLON_ABI. | BIN `extended_bput_fn:0xb8123c21-0xb8123c30`. Do not equate guest bit encodings with kernel IRQ_REQUEST flags without checking the helper. |
| Byte `0xdff180` | Next timer index, 255 for no timer according to intdump; timertest polls signed byte -1 for completion. | TEST `intdump.c`, `timertest.c`; BIN `extended_bget_fn:0xb81236b0`. |
| Long reads `0xdff180/184` | First read samples RDTSC and latches high/low halves; second returns latched high half. | BIN `extended_lget_fn:0xb81239f4-0xb8123a19`; TEST `timertest.c:6-25`. Sample order is observable. |
| Long reads `0xdff188/18c` | Public test treats +8 as clock frequency; handler returns stored low/high frequency words. | BIN `extended_lget_fn:0xb8123a20-0xb8123a39`; TEST `timertest.c`. Exact calibration/epoch remains U. |
| Long reads `0xdff190/194` | Read +0x10 computes microseconds/seconds using current counter and frequency state, latching seconds for +0x14. Microseconds clamp at 999999. | BIN `extended_lget_fn:0xb8123a40-0xb8123ac1`; TEST `timertest.c`. Monotonicity and relation to guest wall clock U. |
| Long writes `0xdff180..19c` | Public test programs four interval pairs: low word microseconds, high word seconds. Handler calls set_timer_rel using channel and the staged pair. | TEST `timertest.c`; BIN `extended_lput_fn` jump-table cases `0xb8123f10-0xb8123f3b`. Complete write-order, cancellation and interrupt configuration still U. |
| Timer status bytes `0xdff1a0..1a3` | Public consumer reports bit 0x10 active and low nibble Amiga interrupt; reads clear pending top bit through the same state handler. | TEST `intdump.c`; BIN `extended_bget_fn:0xb81236c0-0xb81236e1`. Long +0xa0 packs four status bytes; preserve distinct widths. |
| PS/2 bytes `0xdff1e0..1e5` | Public test uses +2 command/status, +4 queued data, +5 queue reset. Runtime distinguishes raw controller I/O and buffered queue operations, with conditional handling. | TEST `ps2test.c`; BIN `extended_bget_fn`, `extended_bput_fn`. Full keyboard/mouse protocol and updated patch behavior U. |
| Mouse bytes `0xdff1f0/1f1` | movemouse reads/writes X/Y bytes to synthesize movement. | TEST `movemouse.c:6-35`; extended byte handlers. Reset, overflow, event timing and button/wheel encoding U. |
| Long `0xdff1fc` | Resolver entry as described above; this is the central public escape into native services. | TEST `amielf.h`; BIN `extended_lget_fn`. |

**Instrumentation implication:** intdump is an active consumer of read-sensitive
status. Its output cannot be collected as a passive interrupt trace without
accounting for the read side effects. Some addresses have unrelated semantics
at different widths (notably 0xdff180).

## Named services and native module dependencies

The built-in export table exposes configuration, guest memory access, PCI,
storage, network, logging, display setup, libc/math functions and shared data.
It does not give every service a complete prototype. The following concrete
consumers narrow that uncertainty.

BIN `main:0xb811e5a0-0xb811e634` fills the dynamic table from linuxrc.symbols;
`elf_find_symbol_1_fn:0xb812c324-0xb812c3b8` scans that table before the built-in
aliases. Thus the companion listing also exposes internal symbols to name
lookup. Its 7703 listed records are not automatically 7703 mandatory ABI
elements: actual consumers and entry conventions still need evidence.

| Consumer family | Demonstrated contract | Replacement implication |
| --- | --- | --- |
| Configuration tools | amiga_get_config(key,buffer,unused), amiga_set_config(key,value,unused), amiga_get_key(previous,keybuffer,unused). Public get/enumerate callers test nonzero success; prior phase establishes shared configuration storage. | Specify buffer size, missing-key behavior and reboot commands separately. Public callers' 256-byte buffers do not imply bounds enforcement. TEST getconfig/setconfig/dumpconfig; BIN guest adapters; C/U. |
| Linux file access | xcat.elf exports xopen/xread/xclose and imports open/close/saveread. Guest filename and output buffer are passed as pointers. xopen uses O_RDONLY\|O_NONBLOCK. | Linux path access is separate from the Amiga filename used to load the module. Rebuilt adapter can use normal host file APIs; old object needs import and pointer compatibility. TEST xcat pair; C. |
| PCI libraries/direct drivers | pciscan/bt848 resolve pci_* functions globally. powerpci.library contains the same PCI service names plus amithlon.resource and atirq.resource. BT848 directly programs pointer-valued DMA. | Library/vector ABI and device ownership matter beyond name lookup. Preserve translated DMA/device semantics only where needed; CPU mmap alone is insufficient. TEST/strings/MEMORY_MODEL; C dependencies / U complete library vectors. |
| Puh sound redirection | Public source replaces custom_wget_1_HOOK/custom_wput_1_HOOK; imports INTREQ, call68k, sleep_on_sleeplist/wakeup_sleeplist. Native FIFO passes six 32-bit command fields back to a guest AHI handler. | Described source can be adapted rather than retaining these specific internal hook pointers. Sleep/wakeup and callback lifetime are real requirements. RECOVERED puh.c/baer.c; C. |
| Linux-backed AHI | amithlon.audio loads devs:ahi/amithlon.elf; strings include /dev/dsp0 and /dev/mixer0. Object imports clone/semaphores, ioctl/mmap, call68k, amithlon_x86cb_HOOK, customreset_HOOK and cpu_mhz. | A Linux-backed audio path already existed, but modern ALSA/audio service translation and callback/reset behavior must be specified. Import/strings are not a complete OSS ioctl or timing trace. Update README.sound + ELF metadata; C/U. |
| Linux-backed network | amithlon1_net.device requires DEVS:networks/amithlon1_net.elf. Native module imports regs/mem_banks, clone/semaphores, aio_interrupt, amithlon_x86cb_HOOK and call68k; it defines socket/sendto/recvfrom wrappers. Readme documents SANA II units and exclusive ownership versus powerne2k. | Guest requests can plausibly be bridged to modern Linux networking, but callback completion, packet framing and full request semantics remain U. README.network + ELF metadata; C/I. |
| Linux-backed serial | amithlon1_com.device requires DEVS:amithlon1_com.elf; module imports regs/mem_banks, clone/semaphores, read/write/open64, callbacks and aio_interrupt. Exports include tcsetattr and guest device entry points. | Host terminal APIs are a candidate backend. Guest request/cancellation/reset and unsupported historical modes need explicit decisions. README.serial + ELF metadata; C/I/U. |
| Picasso96 graphics | powerfb.card names powerfb.elf, powerfb2.elf and vesa.elf. Native objects import guest banks/registers, callbacks, map_x86_mem, configuration and display state; vesa exports BIOS-mode helpers. | Existing graphics plug-ins depend on runtime internals and old video APIs. A new guest/backend contract is plausible; unchanged binary compatibility is harder. README.gfx + ELF metadata; C/I. |
| Runtime repair patches | 12 inspected patch objects export install and patch identification/obsolescence fields. FPU/JIT patch imports include internal translation helpers; timer patch imports intfd/intnum/intdis and rearm hook. | Behavioral fixes belong in a replacement CPU/runtime where applicable. Loading old implementation repair code should not be a default goal. A complete compatibility promise would require these internals too. ELF metadata + README.contrib*; C/I. |

The public Puh sleep-list prefix has six i386 words: guest task, guest signal,
awaiting_wakeup, next, basesl, nextsll (RECOVERED `puh.c:612-625`). Its action
loop sleeps on guest signals and calls a 68k handler on the same logical guest
task path. On exit it checks that both hooks still point to its functions,
restores them and reports a failure bitmask if another hook has intervened.
This supplies a concrete lifetime/reentrancy case, not a general locking model.

The SCSI snoop source reads guest IORequest command at +28, data pointer at +40,
and a SCSI descriptor's transfer/CDB/sense fields. It is useful format evidence,
but lacks the declared activate_snoop implementation and does not specify every
device command/completion. Do not declare the entire guest storage ABI recovered
from those offsets alone (TEST `snoopscsi.c`, `snoopscsi_x86.c`).

## Boot payloads and guest initialization

The initrds supply more than `/linuxrc`. Read-only listings and selected hashes
show that ISO smallird and integrity-passing supplemental bigird contain
**byte-identical** versions of these eight payloads:

| File in `/newdisk/uaefiles/` | Bytes | Identification / limits |
| --- | ---: | --- |
| shape.rom | 524288 | Guest ROM payload, hashed and retained outside Git; subsequently used in historical boot/reference tests. Exact required ROM changes remain U. |
| 0xf00000.bin | 1972 | Strings identify bootstrap 2.21, memory startup, amithlon_addmem and amithlon.device. |
| 0xf10000.bin | 616 | Strings identify battclock.resource and battmem.resource. |
| 0xf11000.bin | 524 | Strings identify x86callback.resource and amithlon_x86cb. |
| 0xf12000.bin | 640 | Strings identify amithlon.resource and open_elf. |
| 0xf13000.bin | 684 | Strings identify atirq.resource. |
| uaehard.img | 560 | Strings name amithlon.device and hardopen/hardclose/hardbeginio/hardabortio/hardinit entry points. |
| uaesana.img | 564 | Strings name amithlon_net.device and corresponding sana entry points. |

The hexadecimal filenames suggest installation locations (**I**); they are not
live mapping evidence. The payloads prove that the guest bootstrap/device side
must also be accounted for, rather than assuming a stock ROM plus a new CPU
core automatically reproduces Amithlon. Complete resident/vector initialization
and ROM dependencies remain **U**. Available local GNU/LLVM objdump targets do
not include m68k; these guest payloads were inspected by metadata/strings only.

Supplemental bigird also has **diskfile_haage, 9437184 bytes**, observed by
debugfs stat, not extracted here. The CD readme describes HDH0 as its boot image
and amithlon.device boards: 0 IDE, 1 images, 2+ SCSI controllers, plus NSD/TD64
support and board aliases. This is a historical stated contract, not tested
command coverage. See RECOVERED `iso/Readme.txt`,
initrd listings,
disk stat and
payload/interface strings.
An incidental file named links was recovered; its text is personal commentary,
not a filesystem mapping specification.

Official update documentation says AmithlonSetup activates system drivers and
loads valid files from S:amithlon_patches after configuration. The supplied
BootPartition startup-sequence is explicitly a user's customized 2005 example,
not the original mandatory boot sequence. Its third-party patches, USB stack,
and desktop additions cannot all be treated as emulator requirements.
README.insmod documents the guest insmod/minsmod/pciinsmod → native insmod.elf →
Linux insmod.linux path and conflict with direct guest hardware drivers. Modern
Linux module discovery should replace that historical installation mechanism
where the hardware belongs to Linux; guest service behavior must still be met.

Public update generation is partly specified: creup emits opcodes 1 delete,
2 create (NUL filename, little-endian u32 length, bytes), 3 wipe configuration,
4 wipe memory, 5 execute (NUL filename). Amithlon_updater combines files into a
guest allocation and writes its decimal pointer under updateaddr, followed by
rebootforupdate. Consumer parsing, restart-buffer lifetime and malformed-input
behavior remain U; no update stream was applied. These maintenance interfaces
need not be part of an initial replacement experiment.

## Source availability and open-core implications

The initial open CPU reference now runs owned integer
programs with archived UAE dispatch/exception code on native x86-64 Linux.
It does not implement this document's Amithlon lookup/register/callback contract.
Guest u32 addresses indexing high native RAM are measured; bridging native
helpers that expect numeric guest/native pointer equality remains a separate
design requirement.

2026-10-08: all 307 files and four internal symlinks from the local GPL archive
are now recovered unchanged in a separate source directory and checked against
every archive member. CPU generator sources are present, but their generated
tables are absent; the shipped config embeds the original absolute build path
and 32-bit host assumptions. No replacement CPU or runtime has been compiled.
Recovery evidence, build boundary and prototype sequence.

The local `amigaxl-uae-source.tgz` readme identifies the **AmigaXL** executable
as UAE-JIT based. The archive has 355 entries and QNX-specific source/target
files. A bounded source scan finds NATMEM_OFFSET references, but no amithlon,
call68k or dff1fc matches. It supplies public CPU/JIT ancestry/context;
it does not establish source for the Amithlon-specific runtime bridge.
Evidence: archive audit,
RECOVERED `amigaxl/readme.txt` and `amigaxl/src/targets/t-qnx.h`.

The current [Amiberry repository](https://github.com/BlitterStudio/amiberry)
documents a WinUAE core, Linux support and x86-64 JIT. That establishes an open
core candidate, not an Amithlon-compatible ABI or measured performance here.
The separately inspected [Musashi project](https://github.com/kstenerud/Musashi)
is a 680x0 CPU emulator candidate; its availability alone does not supply the
Amiga environment and host-device bridge. Candidate selection still needs
source-level integration, CPU/FPU/exception coverage and workload checks.

This investigation does not assume that modern UAE native interfaces implement
Amithlon's tags/register layout. Several attempted primary-source fetches for
native-interface files failed, so no such source comparison is claimed.
README.utilities mentions sources.lha for additional utilities; that archive
was not identified in the inspected nested update. A limited Internet search
did not recover it. Availability outside the inspected material remains open.

## Compatibility choices to evaluate

| Target | Evidence-based feasibility assessment | Consequence |
| --- | --- | --- |
| AmigaOS with ordinary 68k applications and newly implemented host services | **Plausible, unproven.** Existing open CPU/Amiga cores provide a starting point. | New guest graphics/storage/audio/network integration may avoid most old native imports and kernel quirks. A compatible boot environment still needs work. |
| Public Amithlon bridge and helpers with source | **Specific enough for a bounded prototype.** Tags, lookup, pointer/endian conventions, register prefix and callbacks have concrete consumers. | Rebuild/adapt public helpers; preserve task/blocking behavior; replace required service backends progressively. Do not promise all binary modules. |
| Existing 68k driver fronts paired with new native adapters | **Promising intermediate hypothesis.** Driver strings/readmes establish named entry points and pairing. | Recover complete guest IORequest/library/vector contracts before implementing adapters. Source absence for several drivers remains a gap. |
| Every original i386 driver/module/patch unchanged | **High uncertainty and effort.** Modules expose implementation globals, hook pointers and native Linux syscall behavior. | Likely requires a 32-bit execution environment or a separate native execution mechanism, validated shared layouts and old helper services. x86-64 JIT alone does not provide this. |

There is no evidence-based schedule or performance estimate yet. No preferred
replacement architecture is selected here. Phase 5 should compare preserving
the existing binary with these replacement scopes explicitly; replacing the
runtime changes which historical kernel interfaces remain necessary.

## Next experiments and decision gates

1. Establish a reproducible historical boot baseline in an isolated machine
   model. Record guest resources, vectors, memory lists, task identities and
   available modules. Separate the original pairing from later updates.
2. Capture the public lookup/tag/callback tests with small counts rather than
   assuming their benchmark loops are mandatory. Check native return values,
   register preservation, 68k→native→68k recursion and task switching.
3. Trace guest register accesses by width and order, including destructive IRQ
   reads, latched counter halves, timer programming and reset. Trace completions
   without raw host-device DMA.
4. Inventory resident vectors for amithlon.resource, atirq.resource,
   x86callback.resource and storage/network devices. Determine guest pointer,
   request, callback and cancellation layouts for each selected driver front.
5. Define the smallest replacement scope and an open-core integration plan.
   An interpreter-first bridge experiment would separate interface correctness
   from JIT performance, but implementation awaits the design/build work.
6. Require storage read/completion plus a display/console milestone before
   claiming guest boot feasibility. Add audio/network next, then measure CPU/FPU
   correctness, self-modifying code and performance against the baseline.

Full ROM requirements, guest device request coverage, fast/slow scheduling,
native varargs/extra-register dispatch, SMP/reentrancy, DMA reachability and
reset/unload semantics are the principal remaining blockers to a complete
replacement claim. Understanding every private instruction in BIN is not a
prerequisite; establishing these external contracts is.

## Reproduce this static inspection

```sh
python3 scripts/extract_runtime_media.py
python3 scripts/inspect_guest_contract.py
```

Required local tools: Python 3, isoinfo, unrar, 7z, debugfs, readelf, objdump and
strings. The second script verifies pinned containers, extracts named copies,
checks the runtime hash, records public references and inspects interface
metadata. It neither mounts images nor launches anything from the media.
