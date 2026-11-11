# Modern Amithlon compatibility design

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

The existing userspace guest-bank permission adaptation now also passes the
historical nested-callback fixture on Linux7.2.7 with the original runtime and
supplied mixedmode.elf:32 callbacks, selected preserved registers and100 exact
nested levels, followed by Shell0. No new kernel/module change is needed for
this measured capability. Full context/FPU/task and unloading remain open.
Modern callback reference.
The read-only startup-frequency diagnostic separately confirms initial-calibration
text delivered to the runtime after refined calibration; clock causality remains
unresolved and no correction is applied.
Diagnostic evidence.

Native ELF helper compatibility has a new concrete gate: an owned import-free
ELF32 helper, built with modern GNU assembler metadata explicitly omitted, loads
and reads Linux time through the historical runtime. The identical helper/probe
reached Workbench in the unadapted Linux7.2.7 baseline but triggered SIGSEGV at
a low instruction address in the guest-memory bank when the test started.
That failed baseline supplied no modern timing result.
Replay1149 captures the exact owned helper entry in a shared RW mapping that
lacks execute permission. Traces1153/1156 confirm original startup clears the
loader's READ_IMPLIES_EXEC flag and the guest bank requests PROT3/SHARED|FIXED.
Prefer an explicit execute request at that validated reserved guest-bank mapping
boundary, using the existing userspace adapter and ordinary IA32 mmap2. The
feature is default-off and now passes23 owned profiles and the original-runtime
native-helper/timing replay1159; no new module/core patch is
justified by these observations. Other native-helper banks need separate
evidence. Capability design and required controls,
verified requests.
Original binaries/historical source/kernel/modules remain unchanged. The
userspace supervisor adds the scoped request adaptation and restores original
argument registers/packet semantics. Later mprotect and ten paired nonmatches
retain native behavior. The six short Linux-bracketed timing observations complete
without a clock/date adjustment; calendar/drift and other helper banks are open.
Implemented capability and evidence.
Evidence, controls and limits.

The existing8-sector bridge also passes a larger164798-byte supplied archive:
unchanged-runtime1059 records ten8-sector reads and one1-sector read; separate
1060/1061 verifies every CD0/RAM byte using an8192-byte reusable guest buffer,
EOF0, guards, unused tail, Close, cleanup and Shell0. Kernel/owner/native drivers
remain unchanged. Larger-file evidence.
Replay1077 confirms seven successful1024-byte i386 write4 calls on measured
FD54, correlated with the9MiB boot-image pathname/device/inode before and
after observation. PID/FD values are per-run, not fixed ABI. Flush and
fresh-VM persistence remain open. Evidence.

The framed backend reply now passes strict builds1052/1053, the owned64-case
native/frontend gate1054 and original-runtime replay1056 on Linux7.2.7. The
unchanged emulator copies a26785-byte shipped archive from CD0 to guest RAM,
lists its expected size, deletes it and confirms absence. Actual native requests
are8 sectors at LBA53163 followed by6 at53171, with zero completion error
fields and ISO-matching logged prefixes. The separate owned guest fixture1058 now compares every26785 byte for CD0
and RAM, checks EOF0, padding/guards, Close, cleanup and Shell exit0.
Complete guest-file evidence.
Public SG headers and modern native drivers remain unchanged. The default-off
five-sector build controls match the previous module/owner implementation.
Framed reply implementation and gates,
original-runtime result,
earlier measured refusal.

The original runtime now copies `README.native` from CD0 to RAM on Linux7.2.7,
lists its9879-byte size, deletes it and confirms absence in terminal replay1044.
The measured five-sector READ(10) at LBA53182 now reaches native SG with zero
completion error fields. Original emulator, FFS boot disk, ISO and native
drivers remain unchanged; only the compatibility module/owner differ.
Five-sector implementation and evidence,
copy/size screenshot.

The separate default-off profile carries10240 bytes, uses private reply10480
and broker version6, and accepts exact zero-option counts1..5. Public historical
SG headers64/88 remain unchanged. Strict build1041 preserves disabled module
sections/relocations and byte-identical owned/runtime owner controls. Owned1042
passes64 native/frontend comparisons including48 complete data and16 error
comparisons,84 malformed/write refusals, previous size/version rejections and
stop/join. No MM/DMA or native-driver change is introduced.
Owned gate,
design.

The earlier5870-byte `Disk.info` reference remains verified through complete
CD0/RAM byte comparisons, EOF/guards/Close/cleanup and Shell exit0 in1033.
A separate9879-byte guest fixture now passes both complete CD0/RAM comparisons,
EOF0, guards, Close, cleanup and Shell exit0 in terminal1048. This establishes
all logical bytes for this file; arbitrary files/media remain unproven. Replay1044
logs the measured file read before its64-record cap, then marks first omission65;
later native history is incomplete. Persistent storage, historical rebuilding,
general FPF parity and full modernization remain incomplete.
Earlier complete guest reference,
complete larger-file result,
storage maintenance.

The default-off session-descriptor comparison passes its extended owned
helper gate (232 checks across GCC/Clang, ELF32/ELF64). The first guest replay
failed a strict sense-capacity guard; diagnostic994 measured32 bytes, and the
helper now accepts only the measured32/128 capacities. Guest replay998 passes
both full804-byte comparisons with intact guards and cleanup. Replay1000
recognizes AmigaOS XL and reads ISO sector16, but its directory command reports
a read/write error. No complete filesystem success is claimed.
Comparison evidence and retained failures.

The unchanged original runtime now runs interactive Workbench on Linux7.2.7.
Replay969 verifies mouse, keyboard, Shell and visible `avail`/`info` results;
replay974 additionally verifies Kickstart40.63/Workbench45.1, a visible boot-file
read and creation/read/deletion/absence of a file on the guest RAM disk.
Filesystem results and reproduction,
RAM-file screenshot,
input IRQ bridge.

CD0 is the virtual optical drive inside QEMU, backed by the supplied ISO opened
read-only. No physical host optical drive is attached and no physical disc is
needed. Baseline974 `dir cd0:` produces “Not a DOS disk in device CD0”. Directory
replay974 records no READ(10); its meaningful TOC reply prefixes match the
public historical and modern references. Historical049 now reproduces the same
Not-DOS requester with the original ISO inserted read-only. This is a shared
reference failure, not an established modern-kernel regression.
Historical control and configuration investigation.
The supplied preferences program also rejects the handler on both kernels
(modern975/historical050); its fields are not a usable settings route.
Application control and retained failures.
The owned read-only Amiga-side probe now passes on both historical051 and
modern983: exact2048-byte ISO LBA16 comparison, unchanged command/buffer guards,
zero device errors and completed cleanup. Modern983 also records the expected
native READ(10) pair. Device reference and retained failures.
Historical052/modern987 also pass both Amiga-side TOC observations: all804
bytes match their native references, with compatible lengths/errors and intact
guards. The zero session-track descriptor reaches AmigaOS unchanged on both
kernels. Paired TOC results and source limits.
The reply comparison is now measured; the next gate is single-sector read
support with owned boundary/error references. Current design.

974 preserves969's kernel, initramfs, command line, ISO and runtime; only input
timing/commands, duration and capture schedule change. The separate IRQ1/12
bridge passes both-width owned ABI/event/lifecycle tests and strict GCC/Clang
builds. The new filesystem evidence proves volatile guest RAM operations, not
persistent host storage. Full storage, historical rebuilding, general ABI/FPF
parity, broader hardware and the full open-source replacement remain incomplete.

The full audit through894
passes 892 retained attempts, 9,039 curated hashes, 9,652 source snapshots and
201 display captures. SHA256:
`f0ab238f88988b860a3ba51fc7f391d371094886e388d8068943c8d470725305`.
Previous883 audit remains unchanged. All build/VM/curation/audit handles are
terminal. The full goal remains active and incomplete.


Read-only watched-MM milestone through modern894, 2026-10-09: both-width
owned normal-store/owner/address/gate/STOP tests and two forced post-registration
init rejection/reload cases pass, alongside the existing fault/IRQ/dispatch/
RAM/range references. The new variant corrects the previous init-error cleanup
defect without changing its FPF consumption decisions. Original replay records
zero matching MM entries, 15,319 native redirects and 11,184 signal32 dispatches/
legacy return entries. General early-fault equivalence remains incomplete; the
known recoverable-MM gap is not observed in this bounded reset-stage run.
Final capture shows Reboot in progress phases0/1/2. Later rasters differ from
previous controls by 574 pixels on y59 only; preserve that inequality and its
unknown cause. Initial strict fixture build and validator failures are retained.
Contract, source, measurements and corrections.

The native VESA BIOS gate fails actual mutable-palette scanout despite
successful software palette roundtrip. Userspace conversion passes an owned
shared-worker visible-palette fixture, and the separate public IA32 palette
packet boundary now passes real remote-copy/error/FD/width tests. The
design records direct native mapping and copied
worker FD-table constraints. The separate shared indexed backing routing now
passes worker/fork/exec/FD/protection tests. Independent live presentation now
passes real mapped-pixel and palette-only screenshot tests. Historical mode/pan,
captured seed palette,16 MiB capacity and exact remaps are now integrated;
the complete selector reaches correctly rendered Workbench in original replay950.
Universal initial palette and interactive/storage operation remain unverified.
Preserve truthful geometry/stride and historical mode/pan failures. No speculative
MM fault consumer follows from the zero-entry observation.


Dispatch replay 883 rules out a wholly absent signal-32 dispatch/return-entry
path in its bounded reset run: 11,218 dispatches and legacy returns select the
documented x86_interrupt trampoline, with zero frame-read failures. Retain
context-restoration/timing limits and the existing controls. The next gate is
read-only measurement of recoverable watched faults before normal MM resolves
them. Static pinned-image evidence finds a recorded handle_mm_fault site and
exact header prototype; it does not prove live eligibility, safe consumption
or general early-fault equivalence. Verify filter and owned callbacks first,
then measure runtime dependence before any behavior change.
Dispatch results and candidate MM boundary.

Read-only IRQ31 observations through run 873 establish ongoing native timer
submissions, expirations and accepted signal-32 sends while the unchanged
runtime still shows the same reset pixels. No send error or suppression is
recorded; a wholly inactive timer path is excluded in this run. This does not
justify a timer-semantic change. Next distinguish later kernel dispatch and
handler return with a narrowly scoped observer verified in owned fixtures.
Preserve all existing timing/early-FPF requirements and the previous module
as controls. Diagnostic contract, evidence and limits.

Native integration is exercised through experiment 866. An isolated combined
module and opt-in supervisor profile run the unchanged original ELF32 runtime
on the pinned Linux 7.2.7 x86-64/IA32 VM; the last sample records 15,329 native
fault redirects without target-copy failures. Its measured watch is locked and
shared. Display captures still match reset controls, so this is a compatibility
capability rather than completed startup. Preserve the two broader early-fault
requirements below; this later helper remains unsuitable as the whole ABI.
Implementation, strict builds, controls and remaining gates.

Residency gate through modern 850 / historical 047 confirms that the recorded
failure-helper module lacks historical readable-target fault-in and pre-MM
consumption of recoverable watched faults. Keep these requirements explicit;
the module is not generally equivalent. A full implementation needs an earlier
valid hook and matching source/core-build verification. Do not sleep inside
its RCU ftrace callback or bypass known instrumentation exclusions.

Separately proceed toward an isolated native-backend runtime trial after
combined-device reference tests. Existing runtime evidence identifies an
mlocked shared watched page and ten-byte C705 stores with embedded targets,
which differ from the wider residency cases. Preserve the production module/
supervisor as controls, verify actual VMA locking/protection and native
copy-failure counts, and retain the general earlier-hook requirement even if
the trial boots. Original-runtime dependence on the wider cases is unknown;
usable modern Workbench remains unproven.
Comparison and evidence for this distinction.

Lifetime gate through modern 844 / historical 044: the native module now
matches same-task exec persistence and the five tested partial-copy/recovery
rows, with native64 exclusion and error regression passing. Preserve task
ownership when integrating SET/GET into the existing IRQ31 device; an MM
identity requirement would introduce a measured historical incompatibility.
The recorded failure helper permits this isolated module approach on the
pinned 7.2.7 kernel, but no general Linux 7.x eligibility or complete early-hook
equivalence is established. First resolve target residency/recoverable-fault
semantics, then integrate the native backend while retaining framebuffer/RAM/
storage adapters. Original-runtime replay and usable boot remain requirements.
Comparison, correction and next gate.

Historical error-state gate through modern 837 / historical 043: the original
blocked-SIGSEGV reference passes, while first normal/worker comparisons expose
a missing standard device node in the recovered initrd. Corrected isolation
uses identical owned ELF32 bytes and shows that failed full SET copies
deactivate the historical watch. The native prototype is corrected to clear
its RCU-held watch while retaining saved EIP; all five error returns and
twelve measured fields now match. Keep partial-copy/residency/exec/MM and
original-runtime integration as remaining gates, and retain unsuccessful
comparisons rather than treating older owned tests as the historical ABI.
Design, source evidence, failure isolation and exact comparison.

Native IA32 failure-path prototype through 831, 2026-10-09: the earlier entry
now has a validated live argument/state reference, and a separate GPL module
consumes owned protected-page failures before native thread/signal writes.
Four VM profiles complete 14 fixture lifetimes with 18 successful redirects,
two intact blocked-SIGSEGV mask/action cases, six expected consume-disabled
negative outcomes and enabled/disabled unreadable-target fallback references.
Strict builds, exact saved-EIP/close/owner/FP-state tests and detach/unload pass.
Original inputs and the existing compatibility module are unchanged; latest
original-runtime replay 744 stays at reset. This establishes a practical
module candidate for the measured IA32 protected-page protocol, not complete
historical earliest-fault equivalence. Keep native SET/GET integration behind
the next residency/task-MM/exec/reference gate, and retain the userspace
backend for comparison. No usable modern AmigaOS boot is claimed.
Design before implementation, tested source, causal controls and limits.

The preceding design checkpoints are retained below.

Forced-signal references through 819 confirm typed argument observation and
pre-mutation blocked state, but also produce eight stale thread/register-pointer
counterexamples and eight recoverable faults without a forced signal. Equal
aggregate counts do not establish matching origins. Static inspection now
finds a recorded `__bad_area_nosemaphore` entry before the thread-state writes,
with direct regs/error/address arguments. Test that earlier entry's eligibility
and arguments before a consumer; it may offer a narrower protected-page module
route without reconstructing forced-signal provenance. Recoverable-fault/MM
equivalence and the early core-hook alternative remain open. Original runtime
startup is still at reset; no native consumer was added.
Cases, controls, prototype and next design gate.

Native ftrace eligibility through 812: the pinned kernel accepts an exact
`force_sig_info_to_task` filter, while the two selected fault-entry filters
return `EINVAL`. Only an owned callback is attached, tested and removed in two
VM load/unload cycles. Compiled BTF establishes the candidate's prototype;
selected disassembly shows earlier thread fault-state writes. This keeps a
possible module experiment open without establishing historical equivalence.
Compare watched-page protection and recoverable-fault behavior before choosing
between a later signal intervention and the early core-hook alternative.
Original runtime, existing compatibility modules and historical trees are
unchanged. Evidence and design gates.

Guest ELF gateway through 810: emulated-bank lookup, bounded guest name reads
and deferred idle registration/teardown connect the selected loader to actual
68k calls on the modern kernel. Final normal/UBSan profiles match and include
module-to-global fallback supported by retained historical control flow. This
requires no new kernel endpoint, but the banked RAM still does not implement
public zero-offset guest/native buffer pointers. Establish that memory profile
before general helper/device use. Historical close/task semantics and unchanged
runtime native FPF remain unresolved; no replacement boot is claimed.
Implementation, comparison records and next memory gate.

Public ET_REL prototype through 800: the separate ELF32 process loads both
pinned public helper objects, applies their observed R_386_32/R_386_PC32
relocations and executes selected scalar functions and callbacks. Normal/UBSan
records match linked controls. Explicit imports and separate RX/RO/RW pages
need no additional kernel interface. Owned pin/unbind/unload behavior is tested,
but the actual historical ELF gateway, errors and lifetime semantics remain
unestablished. Next connect public guest-side load/lookup/close references and
compare with the historical runtime. Original-runtime native FPF remains a
separate gate; no replacement AmigaOS boot is claimed.
Mechanism, input identity, tests and remaining work.

Public native-call prototype through 796: the separate CPU also runs as ELF32
under the modern x86-64 kernel. Selected rebuilt public i386 helper functions
execute through owned tagged calls and actual guest callbacks; normal/UBSan
profiles and ELF64 regression pass. This supports an ELF32 process for the first
public helper bridge without a new kernel interface. It does not settle general
guest/native pointer buffers, ET_REL loading, task scheduling or boot services.
The registry/dummy-prefetch mechanism is a stepping experiment, with documented
private bounds. Next implement bounded load/lookup and compare against these
linked controls. The unchanged-runtime native FPF/reset gate remains separate.
Design, source evidence, executed paths and limits.

Targeted CPU follow-up through 778: identical owned NBCD/BFEXTS diagnostics
pass 1,000 cases in each normal and UBSan profile; the prior sanitized
reference also passes twelve cases and two memory guards. A negative shift
and a register-wrap counterexample justify small recorded GPL build-copy
changes. This supports the next bounded public guest/native bridge experiment;
it does not supply a complete CPU or AmigaOS replacement. Fourteen debug-format
priority warnings and other legacy diagnostics remain. ELF32 helper execution
versus the ELF64 prototype requires an explicit choice and tests. The original
runtime's native FPF/startup requirement is unchanged.
Counterexamples, corrections, coverage and next gate.

The earlier checkpoints follow.

Open CPU reference through 765: the archived GPL integer interpreter now builds
for native x86-64 with generated instruction files and a separate banked-RAM
adapter. Owned programs execute without an Amithlon fault module or identity
mapping; native backing is above 4 GiB while guest addresses remain u32. This
supports investigating ordinary userspace memory callbacks for a replacement.
It does not establish native-helper compatibility, AmigaOS boot, FPU/JIT or
performance. Keep the unchanged-runtime architecture and its native FPF gate
separate. Diagnostic failures and build-copy edits are explicit; remaining CPU
warnings need targeted references before public bridge work.
Prototype, retained failures and next gate.

Native FPF boundary through modern 750: a successful owned-function probe and
two VM load/unload cycles confirm that even disabled registration on
`do_user_addr_fault` returns EINVAL. The matching linked kernel lists it in its
blacklist; the supported tracepoint callback has no consume return value.
Keep observation separate from fault consumption. A small explicit core hook
remains the preferred experiment, requiring full source recovery, safe task/MM
lifetimes and native blocked-signal/timing reference tests. Signed cached
packages match seven installed artifacts and pin the build-recipe digest,
but matching full source and a reproduced core build remain absent. No original
runtime replay or native fault implementation is added.
Evidence, failures, limits and next gates.

Independent replacement preparation: the complete locally shipped GPL AmigaXL
CPU/JIT source is recovered with exact archive-member verification. Missing
generated CPU tables, an original absolute config path and QNX/i386 host choices
are explicit build gates. This supplies open CPU ancestry, not the proprietary
Amithlon bridge. Next build an interpreter/reference harness before the public
helper/callback integration; no CPU prototype is implemented yet.
Source recovery and replacement gate.

Privilege reference through modern 747 / historical 038: ten identical-owned-executable cases confirm successful level-3 virtual port access on both kernels, actual IF changes under old IOPL 3 and modern kernel no-op CLI/STI handling. The fixed original executable scan finds port sites but no decoded CLI/STI or flag push/pop sites. Generated/loaded code is outside that scope. Keep native port permission and require specific runtime evidence before any privilege compatibility patch. See tests, matching vmlinux evidence and limits.

External fault-signature evidence through modern 744 / historical boot 037 and trace 014: four owned, 64 historical Workbench-stage and 32 original modern reset-stage snapshots retain expected store/target behavior and all measured register fields except EIP. Historical IOPL is 3; modern original-runtime IOPL is 0. Privilege dependency and startup causality remain unknown, and all modern rasters equal the earlier reset screens. Originals/modules are unchanged. Next validate public privilege semantics and actual consumer dependence rather than changing matched fault-register behavior. See method, source evidence, failures and limits.

Native-owner SG evidence through 737: unchanged public fixtures pass fifteen request/completion pairs and a four-record retention control. The original replay has 56 matched native pairs, including 51 TEST UNIT READY polls and two TOC requests, with no completion error or READ(10) in this observed stream. Guest consumption and earlier frontend rejects remain unobserved. Existing proc samples show advancing fault-owner CPU counters; all three reset rasters remain identical to 730. No usable modern startup or timing equivalence is established. Original payloads, supervisor and modules remain unchanged. See observer scope, controls, failures and next gate.

Design checkpoint through 730: quiet forwarding and disabled return-observer controls reduce measured waits while preserving owned compatibility regressions. Both original replays still show reset screens. Ptrace signal-delivery stops remain even after diagnostic work is removed, so further logging changes cannot supply native historical timing. Keep the existing module/userspace design provisional; recover matching full kernel source for the independent early-FPF requirement and investigate the reset-stage ABI/I/O boundary with narrowly scoped observation. See controls, evidence and limits.

Argument-selection evidence through 719: four width/mode references, nine supervised cases with 316 contexts, framebuffer workers and eleven SG translations pass. Forty-nine timer cases complete 1,911 measurements; all 42 native timer ioctls bypass tracing and stops fall from 131 to 47. Signal stops remain. The unchanged runtime has 105 nonzero-FP/zero-saved-mask paired legacy contexts; all captured rasters match the prior reset screens, with no usable desktop or valid timing estimate established. Originals/modules remain unchanged and disabled controls reproduce earlier binaries. Next isolate optional timer/sigreturn diagnostics before changing semantics; the native early-FPF/source-recovery requirement remains. See implementation, tests, comparison and limits.

Silent timing controls through 705: 50 rotated-order owned cases and 1,950 measurements pass with byte-identical timer reference, production supervisors and module. Silent selected tracing still delays short waits relative to direct execution; signal stops remain even with diagnostic output removed. This is not a runtime frequency, startup-cause or native FPF-equivalence result. Next validate argument-level selection of actual compatibility mutations, letting native timer ioctls avoid entry/exit stops. See controls, data and limits.

Owned timer reference through modern 702 / historical 036: 234 modern and 39 historical samples complete. Untraced short fits can be negative on both kernels; full/selected supervisor timings still have large overhead. A fresh-channel initial-cancellation setup fails historically, while removing only that call passes; exact failure mechanism and runtime dependency remain unproven. No module, kernel core or original runtime behavior is changed by these tests. Next isolate silent ptrace costs from logging before changing timing. See reference, controls and evidence.

Selective-tracing evidence through 697: four owned width/mode cases and nine supervised scenarios pass. Paired unchanged-runtime runs produce different rasters, but no usable desktop; selected calibration remains negative. Contexts decoded from both runs have nonzero FP pointers and zero saved masks; one selected context remains interleaved/unknown. Full IPC/I/O/SG-lifetime payload observation is disabled equally in this pair. Stop counts cover different scopes and checkpoints, so no speedup or timing cause is established. Next compare the actual IRQ31 sleep interface in owned historical/modern references. See mechanism, observations and limits.

Saved-context evidence through 688: all 73 retained original-runtime legacy returns have nonzero saved FP pointers and zero saved masks, including 32 low frames. Each pointer is entry SP plus 732; payload contents are not read. Matched exits and owned tests pass. The null-pointer version difference does not apply to these samples; no custom sigreturn behavior is justified. Startup still shows the identical reset raster. Next measure/reduce tracing interference before attributing the negative runtime timing fit to a compatibility defect. See saved-context tests, evidence and limits.

Legacy-return design gate through 677 / historical 031: positive historical-format FP/mask cases still pass, but null saved FP pointers have a measured state-preservation/reset difference. Determine actual runtime use before selecting any compatibility mechanism. Compare userspace adaptation with a small core change if a dependency is demonstrated; the observer remains read-only. The separate blocked-SIGSEGV early-fault requirement remains open. See edge reference and next gate.

Legacy-return design update through 672 / historical 029: all 18 identical-binary basic FP/mask/frame-relocation cases pass on native IA32 and the original kernel. No signal-return compatibility patch is justified by these positive cases. Next compare null/invalid FP pointers, then bounded external runtime context fields. The independent early blocked-SIGSEGV requirement remains unresolved. See reference and next gate.

Signal-frame design update through 669, 2026-10-08: the default-off native observer now works through actual supervisor/private-node lifetimes, with eight normal and nine low-retention public scenarios passing. The runtime's 32 low word-32 returns are paired; their current masks are zero. Usable startup remains unproven. Public declarations preserve fixed mask/context offsets but describe out-of-line modern FP state; owned historical-format frame/mask/FP references are the next gate before semantic changes. The early blocked-SIGSEGV core-hook requirement remains independently unresolved. See integration and layout evidence.

Completion design update, 2026-10-08: public tests reproduce signal-63 delivery and both IA32 return paths using native modern Linux interfaces. No custom signal-return kernel patch is justified by those tests. A default-off observer now measures the unchanged runtime before considering any semantic change. See completion investigation.

Linux I/O investigation through 627 / historical 026, 2026-10-08: seven public
cases pass, and the identical ELF32 file/pipe/wide-seek/vector/error fixture
passes on original 2.4.12-ac1 and modern 7.2.7. The unchanged modern runtime
performs 16 retained successful disk-image seek/read pairs; the SCSI worker
has 16 known read returns and 11 known write returns. Six console-interleaved
return records remain unknown. The final checkpoint counts 188,111 entries,
with 187,903 omitted payloads and an unreported final tail. Optical TOCs still
match; no recorded READ(10), usable desktop or input is established. The final
raster matches 618 exactly. Historical tracer 006 then reproduces 26 public
syscall returns in identical order. Original sample 007 captures 509 successful
seeks and 508 full reads on FD 49, plus six 64-byte reads; its last read remains
unreturned at the record bound. The historical descriptor path and matched
startup phase remain unknown. Next identify task/descriptor roles and compare
completion delivery across semaphore/signal boundaries. No storage/semaphore
behavior change is justified by these observations.
Scope, tests, failures, measured results and next gate.

Selective IPC/caller investigation through 602, 2026-10-08: seven public
cases pass, including later counters, bounded retention and direct/indirect
caller checks. The original trace identifies 53 hard-I/O posts, four SCSI
posts and 63 worker waits from verified external call sites. Its counter
prefix covers 1832 SEMOP plus seven SEMGET entries with no SEMCTL. Modern
startup still ends at the same reset raster. One proc checkpoint now catches
SIGSEGV blocked; all 336 retained native faults are unblocked, leaving the
uncaptured intervals unresolved. Next count blocked native faults across each
binding before changing fault behavior, then compare worker I/O with the
historical boot. Original inputs/modules are unchanged and failures retained.
Results, signal finding and next gate.

Bounded original IPC tracing through 595, 2026-10-07: all five public cases
pass, including record exhaustion, invalid operands, task death, native64
filtering and unchanged FPF regression. The original trace retains seven
semaphore creations and proves 250 successful posts/consumes on one worker.
Four initial waits remain open. Its last counter reports 1363 omitted calls,
so later commands/GETPID use remain unknown. Two historical-native TOCs and
the final reset raster still match; usable modern startup is unproven.
Next add selective later retention and identify actual producer call sites,
keeping native semaphore behavior. Original inputs/modules are unchanged;
failed builds/bootstrap remain retained and documented.
Results, coverage limits and next gate.

Read-only original semaphore observation through 587, 2026-10-07: mixed-width
public buffers/queries and namespace/capability/task guards pass, followed by
the storage/signal regression. Twelve original samples at 240/480 seconds show
six index-zero decrement waits, each on value zero with one decrement waiter.
This supports empty work-token waits, not a demonstrated lock cycle. The run
retains 528 unblocked fault-entry samples across 59 windows, two matching TOCs
and the same final reset raster; no sector read or usable startup is established.
Next trace actual IPC producers and commands before considering changes to
native semaphore behavior. Failed reservation launch and validation framing
attempt remain documented; original files and kernel/modules are unchanged.
Measured waits, controls, coverage limits and next gate.

Public semaphore references through modern 580 / historical 025, 2026-10-07:
the identical ELF32 passes on original 2.4.12-ac1 and modern 7.2.7; native64 also
passes. Semaphore values and waiter counts match for decrement and zero waits.
Two historical PID assumptions fail and are retained; imported source explains
the observed SETVAL and pending-zero PID differences. No original-runtime
semaphore was read or changed. Next validate mixed-width live-buffer observation
before measuring the original waiting workers. Usable modern startup remains
unproven and the full modernization goal remains active.
Reference results, failures and next gate.

Bounded native fault observation through 573, 2026-10-07: public window,
prefix, disabled and budget-one controls pass the same 1104 redirects and saved-EIP
checks. The unchanged runtime supplies 488 successful fault-entry samples across
54 windows in a 600-second run; all sampled faults have SIGSEGV unblocked and the
original handler intact. Coverage gaps remain unknown. The run logs 27323 FPF
redirects, completes the same two TOCs with no sector read, and ends at the same
reset raster. Usable modern startup remains unproven. Subsequent public
historical/modern semaphore references pass; a mixed-width live observer remains
the next gate before inspecting actual waiting operations and queue state.
No runtime semaphore will be changed.
Window controls, results and limits.

Created 2026-10-05; updated 2026-10-07. Preferred **experimental** architecture,
grounded in source, binary-interface evidence and live observations. Linux 7.2.7
now boots and runs the unchanged runtime's early startup. The first IRQ31 range
module and logical event/TSC timer extension are tested; a modern-kernel AmigaOS
boot remains unachieved. Historical kernel
build reproduction and broader public guest/native execution tests remain incomplete.
Those are explicit validation gates, not assumptions of successful reproduction.

## Decision

First target an **x86-64 Linux 7.x guest VM with IA32 compatibility**, running
the unchanged i386 runtime. Use modern Linux drivers, a narrow compatibility
module for the historical control/memory interface, and a small optional
architecture patch for the observed fast-fault redirect. Userspace prepares
the environment and supplies device translations where their protocols are
established. Keep the working historical VM as the comparison baseline.

The decisive evidence for considering a core patch is active FPF behavior:
five observed user-write faults at `0xb0000004`, hardware error 6, resume at
the immediate at old EIP+6 without delivering ordinary SIGSEGV.
Trace and exact template.
This behavior is more specific than ordinary memory allocation or mapping.
A module-only design must demonstrate a supported way to reproduce it before
claiming that core changes can be omitted.

The VM boundary gives the legacy process its own device/physical-address
namespace and contains its root/direct-I/O assumptions. It is a deployment and
test environment, not a claim that running the existing 2.4 kernel under a 7.x
host already constitutes a modern kernel port.

```mermaid
flowchart TB
  host[Host Linux and QEMU/VMM] --> vm[Linux 7.x x86-64 guest with IA32]
  vm --> drivers[Native modern guest hardware drivers]
  vm --> compat[Amithlon compatibility module]
  vm --> fault[Optional small compat-only fault hook]
  users[Userspace launch and device services] --> compat
  drivers --> users
  compat --> runtime[Unchanged ELF32 runtime and native helpers]
  fault --> runtime
  runtime --> amiga[AmigaOS and existing boot resources]
```

This is a preferred investigation path; direct-device access, memory-device
binding and exact anonymous mapping placement remain design decisions to
resolve experimentally. They are not specified here as completed mechanisms.

## Evidence that controls scope

| Confirmed requirement | Consequence | Workspace evidence |
| --- | --- | --- |
| Static ELF32/i386 ET_EXEC, high fixed text at `0xb8048000`; no interpreter or GNU_STACK | Keep a 32-bit process. Do not recompile proprietary code or assume native ELF64. | ELF metadata, [execution compatibility](MODERN_EXECUTION_COMPAT.md). |
| Up to 16 inclusive PFN ranges, count query -1, starts odd/ends even | Preserve the 32-bit wire format and selector semantics. Values are per environment, not historical addresses to hardcode. | [ABI RAM specification](AMITHLON_ABI.md#ram-mappings-and-shared-configuration), live trace 002. |
| Guest-visible RAM often has G=U=P in the historical VM | A modern backing-store design must define a guest physical namespace explicitly; it need not equal host machine PFNs. | [Memory model](MEMORY_MODEL.md), live maps in run 008. |
| IRQ31 control endpoint uses major/minor 60:31 and timer signal 32 | Existing Linux drivers do not provide this ioctl/signal ABI. Implement the logical event interface separately. | Live IRQ/timer trace. |
| Deadline is absolute u64 TSC, not a timespec | A modern timer backend needs a measured TSC/clock conversion and specified replacement/cancellation behavior. | ABI timer section; trace 003 and GPL timer code. |
| Watched-page store redirects EIP using its own immediate | Preserve instruction/context semantics; ordinary runtime SIGSEGV allocation is a different path. | Live trace 005. |
| Native helpers use regparm(3), tagged pointers, guest/native numeric pointer equality and call68k callbacks | An open-source CPU core alone cannot replace the runtime. Test the bridge independently. | [Guest contract](AMIGA_RUNTIME_CONTRACT.md), public headers/test sources. |
| Driver-specific framebuffer ioctls have documented fallback paths | Start with a conservative framebuffer/backend; add only demonstrated needed operations. | ABI graphics section and VIDEOABI records in KERNEL_DELTA. |

## Alternatives A–D

| Approach | What fits | What prevents selecting it alone | Assessment |
| --- | --- | --- | --- |
| **A. Module only** | Character-device ioctls, fixed-width compat translation, bounded backing pages, timer/event ownership; a pinned native IA32 failure-path prototype now passes protected-page, blocked-signal and target-read fallback references. | This later entry does not cover recoverable faults. Target residency, exec/concurrency, kernel-version portability, original-runtime integration, device binding and direct I/O remain unresolved. | Preferred next experiment for the measured protected-page protocol; a complete module-only architecture remains unproven. |
| **B. Small core patch plus module** | An earlier opt-in per-task fault redirect could cover historical semantics that the measured later failure entry cannot; module retains ordinary services. | Requires matching full source, a maintained patched guest kernel, lifecycle/locking design and correct fault-hook placement. Must not become a driver forward port. | Retain if actual runtime dependencies require earlier interception or the module fails the next semantic/integration gates. |
| **C. Userspace shim plus minimal support** | Boot/configuration setup, software rendering, storage discovery and device brokers; debugger interception can test a fault substitute. | Static linking rules out ordinary LD_PRELOAD interposition. Ptrace/seccomp approaches need full syscall/lifetime handling and measurable timing overhead; syscall notification cannot intercept a CPU page fault directly. Existing SIGSEGV registration must be preserved. | Evaluate as a measurable alternative for eliminating the FPF patch or binding synthetic devices; do not promise transparent compatibility yet. |
| **D. KVM/QEMU/VMM** | Isolated physical namespace, reproducible PC devices, direct I/O containment and historical comparisons. | The historical guest is still Linux 2.4. Replacing its kernel with 7.x still needs Amithlon ABI support. A standalone runtime VMM would need to reproduce additional Linux process/syscall/signal services. | Use QEMU as the test/deployment boundary. Existing KVM/TCG baseline is proven; a custom VMM is a separate, larger alternative. |

Modern x86 fault handling runs permission checks and ordinary VM processing
before final signal/error handling. The user-fault routine is marked
NOKPROBE_SYMBOL, and the pinned build rejects its selected tracing filters.
The userspace FPF experiment loses blocked SIGSEGV
mask/action before ptrace can consume the fault. The newer
native failure-path reference uses a different,
recorded exact-name ftrace entry before thread fault-state and forced-signal
writes, with a correctly typed return stub. It passes that blocked reference
without changing the user-fault routine or bypassing its instrumentation
restrictions. This makes the narrower module route the next integration
candidate; earlier MM effects and recoverable-fault semantics remain different.
[Pinned Linux v7.0 fault.c](https://raw.githubusercontent.com/torvalds/linux/v7.0/arch/x86/mm/fault.c).
The native helper is an internal kernel interface, not a stable production ABI.
Each target kernel needs prototype/entry verification and regression tests;
no general 7.x portability is inferred from one build. A small core hook remains
an alternative if historical dependencies exceed this later path.

KVM provides guest physical memory slots independently of host userspace
addresses, and I/O/MMIO exits for VMM device servicing. These are useful for
isolating the namespace; they do not implement Amithlon's Linux character
devices or signal frames automatically.
[Pinned KVM API](https://raw.githubusercontent.com/torvalds/linux/v7.0/Documentation/virt/kvm/api.rst).

## Minimum compatibility capabilities, in order

### 1. Fixed-width wire definitions and RAM enumeration

Use explicit u32/s32 fields and the observed ioctl numbers; never expose a
native 64-bit `unsigned long` or kernel pointer. Add compile-time size/offset
checks for both 32-bit and 64-bit test builds. Implement -1 count, odd start,
even inclusive end, copy faults and documented invalid-selector behavior.

A proposed pool uses logical guest PFNs mapped onto owned modern pages.
It must report real available backing, not invented PFNs with no allocation.
Prototype the simplest bounded pool first and keep it separate from any actual
machine-physical/device aperture. Historical low RAM, shared config at 0x81000
and chip/ROM views need their own named regions; enumerating bulk guest RAM
alone is not sufficient for a runtime boot.

Kernel candidates are modern character-device registration, compat_ptr for
ioctl arguments, copy_from/to_user, normal page allocation and supported VMA
mapping helpers. Choose the mmap helper according to backing type rather than
using remap_pfn_range on arbitrary host physical addresses.

**First measured implementation target:** modern VM run 028 reaches the
original child's `/dev/irq31` open and -1 GET_RANGE count query, then aborts
because the device is absent. Native boot reservations already allow the two
observed bootstrap physical mappings. For the first isolated-VM capability,
evaluate reporting a bounded, explicitly reserved VM-RAM interval and retaining
native `/dev/mem` for that interval. Validate the boot resource ownership and
inclusive PFNs before exposing it. Never report Linux-owned allocator memory
as reserved, invent a physical pool, or disable STRICT_DEVMEM to hide ownership
errors. This experiment may avoid a custom memory mapper initially; it does not
resolve every later bank, alias or DMA requirement.
Measured failure and limits.

**Implemented first capability:** range module and native64/IA32 tests
now pass using a 64 MiB pool at 256 MiB reserved before Linux allocation.
Original runtime replay reads the pool and maps code-cache/scratch and initial
identity views. The next abort is SET_FPF -ENOSYS; no redirect backend exists.
The initial module's e820/ownership checks and trusted-VM limits are explicit;
the general host memory namespace remains unresolved.

### 2. Memory-device binding and address layout

Resolve this before a full unchanged-runtime boot. The runtime opens
`/dev/mem`; its offset argument and mapped user VA are separate ABI values.
The modern module's memory device must actually receive those opens/maps.
Do not assert that placing a differently named device in /dev achieves that.

Investigate runtime mknod behavior, a private device filesystem and narrowly
scoped syscall interception. Do not replace the host's global memory device.
If filesystem binding cannot preserve the unchanged consumer, document the
smallest guest-kernel endpoint change explicitly instead of hiding it.

Use the existing compatibility personality/address-limit facilities first.
Test stack, brk, anonymous mappings and fixed low mappings against the five
address spaces in MEMORY_MODEL. The old `TASK_UNMAPPED_BASE=0xb0000000` is not
automatically reproduced by IA32 execution. Determine whether a launcher or
device-specific unmapped-area selection suffices before proposing another
core layout patch. Required privileges/settings belong only in the test VM.

Follow-up modern VM experiments validate ADDR_LIMIT_3GB before
exec for the test's stack/anonymous mappings, fixed high-address ELF32, page
zero as guest root and selected signal returns. Native boot memmap reservations
also move original-runtime startup past specific STRICT_DEVMEM mapping failures.
They do not reproduce the old PFN pool or historical mmap base. Descendant
tracing confirms the next barrier is IRQ31/range enumeration; early mappings
and later bank semantics still require measurement before selecting a complete
memory binding.

### 3. IRQ31 timer and event ownership

Start with synthetic timer events; physical IRQ numbers are not automatically
the legacy logical IRQ namespace. Use a modern high-resolution timer backend,
cancel/replacement synchronization, referenced task ownership and fixed 32-bit
signal semantics. Scope state to the dedicated runtime environment while
preserving the original single-owner task behavior in reference tests.

Keep the absolute-TSC input. Measure TSC frequency and relation to the chosen
Linux monotonic clock on the VM CPU, pin the initial experiment to one CPU,
and record suspend/migration limitations. Do not treat `/proc/cpuinfo`'s dynamic
MHz display as a universally reliable conversion. Test future, expired and
replaced deadlines, close/exit and signal masks against the old implementation.

Timer trace 003 shows that delivering a signal before the runtime's unguarded
wait can stall its calibration. Use the original `nosleep` option for controlled
initial experiments and record the resulting busy waiting. Do not silently
reinterpret a past deadline or introduce an arbitrary delay as the historical
contract. Default-option behavior and acceptable lateness still require tests.

### 4. Per-task fast-fault redirect

The candidate architecture patch is restricted to an explicitly registered
IA32 task and exact watched address. Read the old EIP+6 u32 safely, record
old EIP and update the saved instruction pointer before ordinary SIGSEGV
delivery. Handle the observed not-present user-write case (error 6); checking
only hardware protection faults would break it.

Use explicit registration lifetime and task-exit/exec cleanup. Avoid an
unreferenced global task_struct pointer. Define safe invalid-target/read-failure
behavior from reference tests. Consider validating the observed ten-byte store
template and target mapping, but document such validation as a deliberate
restriction: the original kernel did not validate that instruction family.
No claim is made that this one captured site defines every legal template.

A ptrace-based SIGSEGV interceptor can be a comparative prototype: detect the
registered watched-page event, read its immediate, alter saved user registers
and suppress that signal while preserving unrelated faults. This changes
process control, not the proprietary executable bytes. Its speed and signal
ordering must be measured; it is not yet an implemented replacement.

### 5. Display, storage, input and optional devices

Use native modern drivers. Reproduce observed external interfaces through
bounded services/adapters, starting with a software display and a disposable
guest disk. Translate only confirmed framebuffer commands/fallback errors;
map compatible backing without relocating all physical PCI BARs.

Storage requires old discovery conventions as well as actual command traffic:
SG reserved removable field and private IDE-name ioctl need explicit translation
if the original runtime consumes them. Modern native storage replaces IDE-SCSI
internals. Input must account for the runtime's PS/2-facing expectations and
native Linux device transports; USB/MSI hardware is not presumed to present
legacy IRQ1/IRQ12 semantics. Audio/networking can follow a display/input/disk
milestone, with their protocols investigated separately.

PCI compatibility must use validated opaque u32 handles, ownership and bounded
resource/config access. Historical raw pci_dev pointers are not a valid modern
UAPI. Defer direct DMA/device passthrough until a real consumer requires it;
CPU address equality is not an IOMMU mapping. If used, VFIO provides an
existing controlled device-access framework.
[Upstream VFIO documentation](https://raw.githubusercontent.com/torvalds/linux/v7.0/Documentation/driver-api/vfio.rst).

## Native execution, signals and security

The process remains ELF32. A 64-bit kernel and module must decode its fixed
pointer widths and compatible signal/context structures; x32 is a distinct ABI
and is not the target. Keep native ELF helpers i386, regparm(3), and test callback
stack/register preservation before loading rebuilt helpers broadly.

The missing GNU_STACK header is not itself an automatic NX incompatibility:
upstream's IA32 ELF loader sets READ_IMPLIES_EXEC for that historical case.
Verify actual executable data/JIT mappings, noexec backing and policy in the
modern VM rather than disabling NX globally.
[Pinned ELF loader policy](https://raw.githubusercontent.com/torvalds/linux/v7.0/arch/x86/include/asm/elf.h).

Modern iopl(3) permits ports through a bitmap without granting userspace
CPU CLI/STI privilege. Its protection-fault path handles CLI/STI as no-ops at
emulated level 3. The identical owned reference confirms that IF remains enabled
on the pinned modern kernel while historical CLI clears it. The fixed original
executable has port instructions but no decoded CLI/STI or flag push/pop sites;
generated/loaded code remains unknown. Retain native port permission and require
specific consumer evidence before extending privilege compatibility.
[Pinned ioport.c](https://raw.githubusercontent.com/torvalds/linux/v7.0/arch/x86/kernel/ioport.c).
[Pinned fixup_iopl_exception](https://raw.githubusercontent.com/torvalds/linux/v7.0/arch/x86/kernel/traps.c).
Owned cross-kernel reference and actual vmlinux evidence.

Limit privileged compatibility devices to the runtime's VM/session. Expose no
kernel addresses, unowned RAM or unrestricted host PCI configuration. Bound all
sizes/offsets and use checked arithmetic, explicit u32 pointer translation and
referenced lifetimes. Module unload must wait for mappings/timers/users; faults
must not retain stale registrations. Initial testing uses VM snapshots and no
host device passthrough, kernel replacement or host-setting changes.

## Historical code to discard

Discard old IDE/SATA/NIC/audio/GPU register implementations, old hotplug fixes,
logo/config/build artifacts, obsolete cli/sti locking and outdated PCI resource
relocation mechanics. Retain required external behavior separately: custom
graphics ioctls, discovery metadata, logical IRQ signals and teardown semantics.
The distinction is per behavioral record in [KERNEL_DELTA.md](KERNEL_DELTA.md),
not a blanket removal of every driver-file hunk.

## Gates, tests and remaining risks

The native framebuffer experiment further
narrows graphics work: installed Bochs DRM fbdev queries/mmap work, but its
smem_start is zero. Original-runtime run 067 continues past unsupported
acceleration probes, then /dev/mem mapping of that address fails EPERM.
A bounded opt-in userspace aperture/mapping translator with native fb-fd
backing now passes independent run 085. It preserves original fd permissions
and replaces only free VMAs or a verified slice of the historical device
identity view. Original-runtime replay 081 rejected that whole-window overlap;
the failed run drove the narrowed replacement rule and realistic public test.
Disabling STRICT_DEVMEM or porting old acceleration engines does not resolve
this distinct memory namespace. Exact rendering, pan/mode, production launch
and later fallback behavior remain gates.

Guarded read-only inspection now passes public tests and allows one actual
original-runtime FPF redirect in run 107. This supports userspace experimentation
but does not remove the demonstrated blocked-signal mask/action mismatch: 109
still fails both. Read capability.
The exact additional-RAM packet is now known, and reservation alone still
fails native mapping. Resource diagnostic 117 confirms a BUSY firmware-start
reservation with no System RAM overlap. Optional module mapper 126 now claims
the specific boot-reserved child and preserves G=U=P; public 128/129 pass both
process widths, alias coherence, public native execution and mapping lifetimes.
Missing reservation and preexisting BUSY-child negatives reject, with parent
restoration verified. Subsequent reader tests 139/140 and register adapter
tests 148/151 pass. Runtime 153 maps its first bank through this endpoint, then
requests 16 MiB,0x13530000) and aborts on EPERM because that span intersects
Linux System RAM. Reconcile reported ranges, low-bank exclusions and actual
owned backing before a broader profile.
[New adapter contract and measured next boundary.
Confirmed diagnosis, mapper results and remaining requirements.

| Gate | Passing evidence required | Current status |
| --- | --- | --- |
| Historical boot and critical ABI | Original runtime reaches shell; timer request/notification and actual FPF redirect are observed. | KVM/default and TCG/nosleep boot verified; live interfaces traced. General latency/error/lifetime tests remain. |
| Historical source reproduction | Supported toolchain, isolated reproducible 2.4.37.9 build, then original-runtime boot comparison. | GCC 16 guard preserved; supported compiler unavailable locally; no rebuilt kernel. |
| Guest/native helper reference cases | ELF load/lookup/close, regparm arguments, recursive call68k, memory translation; bounded runs. | Original xcat/elftest execute; 1/2/3 arguments and completion logged. Small probe passes 32 callbacks and 100 nested levels. ELF unload remains unresolved; rebuilt helpers untested with warnings. Evidence. |
| Modern capability tests | 32/64-bit wire tests, malformed arguments, owner exit, close/unload, VM mapping checks, future/expired timer, exact FPF sample. | Standard primitives/layout tests pass. Reserved-pool and logical IRQ31/TSC timer tests pass for native64/IA32, including copy faults, aliases, fork/dead-owner ownership, replace/cancel and armed unload; unreserved pool rejected. Selected ptrace FPF/context tests pass; blocked-SIGSEGV mask/action test fails. General timer topology/timing, full FPF and exec/clone cases remain. Capabilities. |
| First original-runtime Linux 7.x boot | Documented modern guest image/kernel/config; unchanged runtime hashes; shell/input and reference helpers pass. | Runtime 107 reads ROM/bootstrap, passes IRQ31 timer setup, maps native graphics and performs one actual JIT FPF redirect. Replay 153 maps the first identity bank through the tested adapter; its second 16 MiB,0x13530000) request intersects Linux System RAM and returns EPERM. Reporting/exclusions and ownership need reconciliation. Blocked-signal semantics still fail. No modern AmigaOS shell/input/helper run. Tracing distorts calibration. |
| Open-source replacement comparison | Separately implemented bridge + selected CPU core, same payloads/reference tests, licensing/provenance and measurable differences. | Candidate evidence collected; no replacement prototype. |

Major risks are memory-device binding, 3 GiB placement, fault-hook correctness,
signal frames/ownership, TSC calibration, unbounded legacy DMA/PCI assumptions
and incomplete device/native-loader protocols. None is resolved merely because
the historical desktop boots.

Implementation belongs in `modern/{kernel,userspace,include,tests}`. Each small
capability needs its historical reference, modern API choice, build/test record
and semantic differences before broader integration. Keep a Linux 7.x source
revision/config pinned, compile W=1, check pointer/address-width warnings, and
use sparse/clang/debug VM/lockdep where available. An independently buildable
wire or memory capability does not justify claiming full runtime compatibility.

## Subsequent coherent range reporting, 2026-10-06

Read-only snapshots 157 confirm that the prototype's single high-pool report
produces overlapping low Linux/fixed-bank exclusions. A separate opt-in
four-bank report of already reserved backing passes native64/IA32 tests,
missing slow/ROM reservation negatives and the one-pool default regression.
Replay 166 has an ordered, nonoverlapping exclusion list and successfully
maps both the low bank and high bank [0x10000000,0x13530000), leaving Linux
System RAM excluded. It records 242 FPF redirects and advances into native
interface lookup before the observer stop budget. This supersedes the earlier
second-RAM abort as the current integration boundary; full FPF, timing and
modern guest boot remain unproven.
[Exact investigation, implementation and evidence.

## Subsequent legacy storage discovery boundary

The longer, tested logging profile reaches storage initialization in replay
178: the original image opens/reads successfully, then missing legacy
`/proc/scsi/sg/host_strs` is followed by a native libc fault. An unchecked
fopen64/fgets interface path gives a strong causal hypothesis, not a confirmed
live call-argument trace. Public 180 loads the unchanged native 7.2.7 SG module
and verifies that its zero-host proc namespace still lacks the old path.

Prefer evaluating a guarded userspace filesystem view for that legacy
read-only format over changing storage drivers. Historical source defines the
zero-host result as EOF. Verify actual native host inventory before testing
this narrow profile; do not treat it as nonzero topology or physical storage
support. Real SG/PCI/DMA, dynamic topology, error behavior and native driver
loading remain separate requirements. The invalid native pointer is not a
request for more guest RAM. No additional core-kernel functionality has been
established by this crash.
Evidence and next causal check.

The default-off standalone userspace mount-view candidate now passes native64
and IA32 public tests, preserves both measured native proc inodes and rejects
a real nonzero-host fixture before publication. Its selected FPF regression
passes too. Replay 192 opens/reads the EOF file and continues original disk-image
reads without the native libc fault, until the VM deadline. This supports the
narrow compatibility placement without adding kernel storage code. It does
not establish guest boot or nonzero-host support.
See contract and retained tests.

## Measured native display activation

Public 210 verifies all-pixel scanout through native FBIOPAN_DISPLAY plus
fb-fd mmap, without special console setup. The original blob already calls
that ioctl; QMP replay 195 confirms actual reset diagnostics on the modern
native framebuffer. A separately tested userspace VT owner is optional:
replay 208 shows identical later reset pixels and no later visible milestone.
Prefer retaining native fbdev/DRM activation and the established query/mapping
adapter; no extra kernel display hook or owner process is established as
necessary in the quiet dedicated VM. General display coexistence, mode/palette
changes, input and full guest boot remain open.
Matrix, provenance, limits and next experiment.

## Reduced observation and task creation boundary

A second opt-in diagnostic policy preserves every syscall stop, adapter, fault
redirect and signal while omitting generic syscall records/payload dumps.
Independent public low-path, reserved-code/ordinary FPF, RAM-register and
framebuffer adapter tests pass; compiling it off reproduces the previous
supervisor byte-for-byte. Original replay 224 reaches logical DOS-drive
scanning but exits at the unchanged FB-enabled non-fork event rejection
(status 140), before its 500000-stop bound. Workbench is not established.

The event is either vfork or clone; flags and MM/FD sharing are unobserved.
Record that lifecycle interface and validate public sharing/cleanup cases
before extending task support. Keep the existing rejection meanwhile.
No extra core-kernel/hardware-driver change follows from this log alone;
full FPF signal conformance, timing, input and replacement work remain open.
Exact contract, controls, retained failure and next step.

## Measured worker profile supersedes the event ambiguity

234's default-off raw task diagnostic resolves the prior guard failure:
IA32 clone 120 requests 0xb00, shared MM/FS/signal dispositions and copied
FD tables, with exit signal zero. Linux supplies these native semantics;
userspace adapter lifetimes need exact-profile tests before enabling it.
Ordinary fork state-copy tests and ptrace event names do not prove sharing
support. The diagnostic passes both process-width references, retained
FB rejection and ordinary FPF regression; default-off bytes match 223.
The guard still returns 140 and modern Workbench remains unverified.
Live ABI, provenance, ownership design and next capability.

Exact-worker reference tests 236/238 and adapter variants 241/245 now pass.
Default-off userspace support accepts only measured IA32 clone 0xb00/event 3
and ordinary raw fork; unsupported clone flags still fail even when the event
is FORK. Descriptor namespaces are copied without transferring FPF ownership.
Ordinary-fork regression 251 passes and compiling the profile off reproduces
233's binaries. No clone kernel patch or historical driver port is needed for
this measured step. Shared-MM mapping checks remain non-atomic across tasks;
the ordered public fixtures do not establish general concurrent mapping
safety or complete guest boot. Contract and controls.

Replay 254 with that support renders the first Workbench-screen title and
background, then aborts after a repeated full-framebuffer mapping returns
EBUSY. The next compatibility question is mapping lifetime/replacement,
not an identified graphics driver requirement. Capture actual overlapping
VMA/file/offset/protection evidence before selecting a precise remap policy;
do not broadly accept MAP_FIXED over occupied mappings. Input, completed
startup, signal conformance, timing and the replacement comparison remain
independent requirements. Observed boundary.


## Native framebuffer remap and next storage gate, 2026-10-06

The measured 254 failure now has a tested userspace solution: 261 establishes
the overlapping VMA's native framebuffer backing; 263/265 validate exact
native and translated remapping, worker lifetimes and negative cases. 270/274
successfully replace the original runtime's full aperture through native
mmap2/MAP_FIXED, without a new core hook or graphics driver change. This
supports the minimal-footprint design for this capability. The profile is
narrower than general historical MAP_FIXED, and inspection across shared-MM
workers remains non-atomic.
Contract, alternatives, controls and runtime result.

Extended 274 remains running until the VM deadline and renders Cache CDFS's
`Cannot open "cdrom.device" unit 0`. No optical media is attached. Next use
a separate disposable VM and native modern storage/SCSI/SG/CD drivers with
the supplied read-only ISO, measuring real topology, node names and legacy
SG write/read semantics before adding a truthful nonzero-host view. Retain
the current zero-host rejection; do not port old IDE/SCSI drivers or assume
media attachment alone resolves the requester.
Storage investigation and implementation gates.
Full FPF signal conformance, accurate timing, working input/startup/apps,
historical rebuild and the separate replacement comparison remain open.

## Native optical references identify a narrow SG width boundary

Finalized 278/282 confirm native optical reads and native64 SG write/read,
while the IA32 64-byte SG submission returns EINVAL. Exact native-module
disassembly places the failure before its ABI-aware converter: the write
path requires count 88; the completion path already accepts 64 for compat
tasks. Public 280/284 verify count-88 compat submission with 64-byte read,
matching ISO/native data and preserved pointers/canaries. In 284 the header
ends at PROT_NONE and is read-only during submission. No older SG/controller
code or SG_IO substitution is needed for this measured reference behavior.

Next test an opt-in register-count adapter on a verified native SG fd,
restoring count/return 64 after native success and preserving errors. A
small native SG guard fix is an alternative for direct production execution,
requiring the exact full source/build and regressions; replacing drivers is
not justified. Nonzero-host topology and legacy node aliases are independent
remaining prerequisites for an original-runtime optical replay.
Measured ABI, scope and implementation gates.

The count adapter now passes public 302 and preserves native SG errors and
queues; FPF/framebuffer-worker regressions pass and default-off original
runtime bytes match the prior image. A separate untraced native reference
shows inherited SG writes reject EPERM even with matching UID 0. An original
worker dependency on that lifetime must be traced before choosing per-task
opens or a queue-owning userspace service. Reopening changes file/queue
semantics and is not a transparent general substitute. Native64 calls under
the same supervisor retain their native sizes. Next implement truthful
nonzero-host discovery/node aliases and perform the read-only optical
runtime replay. Implementation, retained failure and scoped references.

## Tested native-host discovery addition, 2026-10-06

The separate userspace native-CD launcher now passes public 32-bit/64-bit
references, including private host_strs, native SG letter alias, preserved
native proc data, exec inheritance and parent isolation. Disabled publication
and disabled count controls isolate their respective dependencies; an
untrusted host-filesystem fixture is rejected. This supports keeping native
storage drivers and adding a bounded userspace discovery view rather than
porting ide-scsi. Its five-node public device view cannot yet serve the
original runtime; integrate its additional verified nodes and native CD
module loading before a media replay. General hotplug/topology, actual
runtime private-ioctl branch behavior and inherited SG worker queues remain
unverified. Consumer evidence and tested architecture.

## Original worker storage-session requirement, 2026-10-07

Native CD integration now preserves the original device nodes and executable
guest-memory mappings. An added noexec device mount was incompatible; public
RIE controls and the corrected original replay establish the required mapping
permission. In original run 329, a parent SG submission succeeds before seven
clone-0xb00 workers are created. One worker subsequently receives 80 native
descriptor-credential EPERM errors. This is an observed additional runtime
dependency, not a reason to port old hardware-driver updates. Exact shared
file identity and opener/caller credential values still need direct tracing.

Evaluate a minimal loadable native-session wrapper and a userspace queue
broker. The wrapper could retain a single native file and operate in the
caller's MM/IA32 context, with delegation restricted to a verified shared-MM
and unchanged-permission contract. The broker avoids kernel forwarding but
must translate nested buffers and reproduce asynchronous shared queue,
poll/error/signal/close semantics. Reopening per worker is not equivalent.
Neither design is implemented or established by local API availability;
record file identity/method lifetimes and test the permission model before
selection. The native SG driver and its rule remain unchanged for ordinary
clients. The preferred footprint remains narrow compatibility services with
normal modern hardware drivers. Evidence, preserved inputs, risks and next
gate.

## SG session design revised by direct evidence, 2026-10-07

Read-only original replay 335 now establishes shared native file and MM with
copied descriptor tables, matching UID/GID/capability values, one successful
parent completion and 32 credential-rejected worker writes. These are direct
comparisons rather than fd-number inference. Crucially, the installed native
SG module compares file.f_cred with current->real_cred; exact kernel BTF maps
its operands to those fields. override_creds/revert_creds change current->cred
only. The preceding direct-forwarding/scoped-override candidate is therefore
insufficient for this kernel, even with verified shared MM and permission
values. Do not mutate objective credentials or patch the driver to rescue it.

The preferred next experiment is a **single-owner userspace native SG broker**.
That owner opens each native session itself and retains its credential context;
every frontend reference to that session shares its request/completion queue.
Neither reopening in each guest worker nor handing a parent-opened native fd
to a new broker satisfies this contract. Session identity must follow an
open-file description across copied fd tables and close/reuse, rather than a
numeric descriptor or PID alone.

Before original-runtime integration, public callers must establish commands
and completions with nested-buffer translation, preserved pack_id/usr_ptr,
queued requests, readiness, errors, interruption, inherited-reference close
and final release. The worker submits both no-data opcode-0 requests and a
36-byte opcode-0x12 request, so a no-data-only proxy is insufficient. The
bounded replay observes no worker read/poll/close; public exercises and
historical interfaces still require those paths to be evaluated. Query
ioctls, SG_IO, fasync/mmap and cancellation remain gates, not inferred support
from passing a simple write/read command.

Compare userspace interception with a small module frontend once those tests
pass. The module frontend could retain Linux file/release/poll semantics and
perform user copies in the original caller's MM, useful for PFN-backed guest
buffers; a backend service would still issue native operations as their real
opener. A userspace-only bridge has less kernel code but must provide valid
frontend descriptor identity, perform nested pointer/data/sense copies, and
handle reserved-memory writeback without altering instructions or weakening
protection. An IPC format would be internal implementation, not a claimed
historical ABI. Bound queue/buffer sizes and authorize only the tested native
read-only optical inventory in the disposable VM. Shared MM alone is not a
general host permission/security-domain contract.

This is an evidence-based choice of **next prototype**, not a completed bridge
or a final frontend architecture. Native drivers remain unchanged. Full guest
startup, general device/hotplug behavior and replacement remain outstanding.
Direct evidence, exact offsets, coverage and public controls.

## Public broker results and actual buffer requirements, 2026-10-07

The single-owner experiment now passes public native64/IA32 command/data,
queued and out-of-order completion, duplicate guest pack_id, wide pointer/cookie,
readiness, selected error/protection and orderly close tests. Final run 372
accepts 43 requests and consumes 42 before closing one unconsumed request.
Forwarding-disabled 373 fails at the first exact-profile worker request with
identical clients, init and native driver bytes. The owner retains its one
backend session and real credentials throughout. The native SG rule is unchanged.

Native references exposed two important details: error data can retain earlier
session payload, and unreadable FROM_DEV data fails at completion rather than
submission. The prototype now follows those measured paths. Internal protocol
version 4 is serialized and bounded; it is not a completed historical device
frontend. Implementation, retained failures, controls and limits.

Complete read-only original replay 365 gives the actual parent CDB rather than
only its opcode. It also establishes worker sense capacity 128, long timeout
arguments, and guest-backed command/INQUIRY-output mappings. The public broker
now tests those exact argument profiles, including the successful parent query.
It still operates on ordinary public buffers. The active read-only PFN fallback
can inspect commands but cannot write completed data to the worker's guest bank.
Packet/VMA evidence and scope.

Compare two concrete frontend candidates next. A small module frontend can
perform user copies in the issuing MM and preserve file/release/poll semantics
while a userspace owner operates the native backend. A userspace frontend needs
an equally bounded copy or owned-alias mechanism, correct session identity and
concurrent reply routing; ordinary process_vm copies alone are insufficient
for the observed mappings. A VMA check alone does not authorize general remote
or physical writes. Changing guest RAM to ordinary shared pages could avoid
some PFN-specific handling, but is a broader architecture change that must
first settle the original physical-address/PCI/DMA dependencies.

Do not integrate before public guest-backed buffer, concurrent-client and
session teardown/security tests establish the selected mechanism. Blocking
reads, signals, permission changes, owner death, cancellation, ioctl/fasync/mmap
and hotplug remain unproven. The full original runtime still has no verified
usable modern startup, guest CD reads or open-source replacement comparison.

## Measured guest-buffer mechanism, 2026-10-07

Public tests through 387 establish a narrower userspace candidate before adding
a new copy service to the kernel. On the exact Linux 7.2.7 VM, proc/mem access
copies into writable module-owned and native /dev/mem PFN guest mappings,
including page boundaries. process_vm_writev fails EFAULT on these same banks.
The default proc/mem policy can override anonymous RO protection, so the private
SG helper requires explicit `proc_mem.force_override=never` and a live protection
probe before opening a target. Paired archives isolate this policy difference.
Existing module/native driver bytes remain unchanged.

Complete 64/88-byte headers, guest CDB reads, 128-byte sense and selected data
copies/protection errors pass independent public fixtures. A retained MM handle
cannot read/write a replacement MM after same-PID exec, nor after exit. Copies
are SG-role bounded; the readonly PFN inspector remains unchanged. These tests
support retaining a userspace frontend candidate for the dedicated VM, without
an arbitrary memory service or instruction modification.

The next prototype should connect that helper to the owner broker, authorize
tasks at session creation and keep pending requests tied to their original MM.
Frontend references must follow the actual open-file description, across copied
fd tables, dup, close and reuse. A worker reopen is still not equivalent to the
original queue. Serialized large pipe replies cannot be shared among concurrent
workers without explicit routing. Validate interleaved data/completions,
consumed copy faults, exec invalidation, last-close/owner-death and signal/wait
semantics before original replay. Neither component is currently connected to
the unchanged runtime.

A module frontend remains an alternative if the deployment cannot adopt the
VM's global no-override policy or userspace cannot reproduce needed file/poll/
permission semantics. PFN writeback alone no longer proves that such a module
is required. This does not settle PCI/DMA translations, broader FPF/timing or
the final production architecture. Sources, native references, policy controls,
bound-MM test and unresolved semantics.

## Joined frontend and read-protection boundary, 2026-10-07

The public owner and copier now work together in run 397: two live IA32
clone-0xb00 workers and a native64 caller use one native backend queue, with
reverse completion, guest-backed ISO/error-data, anonymous sense, preserved
headers/cookies and consumed output faults. Tagged small replies use private
worker channels; large owner RPC remains serialized. Paired disabled 399 and
copy/MM-exec/selected-FPF regressions through 402 establish these bounded cases.
The default owner executable remains byte-identical to its earlier tested build.

The combined experiment also narrows the userspace-copy assumption. Native
queued error data differs from the earlier serialized prefix; forward actual
native results rather than synthesize a fixed history. More significantly,
never policy does not prevent raw reads of a NONE physical alias via proc/mem.
The helper now checks a retained maps view, but check and read are not atomic.
The public fixtures keep exec/VMA mutators stationary; this condition must be
enforced rather than assumed for the original runtime.

Compare two concrete paths next: a supervisor that excludes relevant mutations
for every task sharing the bound MM during descriptor capture and checked reads,
or a module frontend whose issuing tasks perform ordinary kernel user copies.
The latter can also supply VFS file/ref/poll/release behavior while the native
backend owner stays in userspace. Do not bypass the native SG credential rule
or treat a maps snapshot alone as an authorization/protection barrier. The
userspace design has less kernel code but is not yet proven to provide these
atomic/lifetime semantics. The module is an evidence-driven alternative, not
required merely to transfer writable PFN data.

Real frontend open-file identity across dup/close/reuse/copied tables, pending
exec, blocking/signals and owner death remain gates. The tested private pipe
frontend is not a device/ioctl/fasync/mmap or original syscall interceptor.
Only tested read-only commands/media are supported; broaden transport based
on actual ABI evidence. Full original modern startup, FPF/timing/PCI/DMA,
historical rebuild and replacement comparison remain unverified.
Implementation, retained failures, native references and limits.

## Caller-context SG module frontend: design and measured implementation

This design specified a separate experimental module to compare with the
stationary-VMA pipe frontend. Its SG-compatible write/read entry points use
copy_from_user/copy_to_user in the issuing task, removing reliance on remote
device .access or a non-atomic maps snapshot. Bind each frontend open-file
description to its opening MM: measured clone-0xb00 workers share it, whereas
fork/exec with a different MM must not receive old pending pointer writeback.
Kernel VFS references determine final release; generation IDs reject stale
backend completions after close/reopen.

A private separate backend endpoint serves a single userspace native SG owner.
Native-submit acknowledgement precedes frontend write success; completed data
is queued for caller-context read. Keep explicit read-only command/buffer/queue
limits and do not modify native driver credentials. Poll, copy faults, file
duplication, last close, MM changes and backend loss require independent public
tests. Start only in the explicit QEMU VM profile, with default-off module load.
Implementation now passes bounded public device tests: nine native optical
requests across both widths, caller-context RO/NONE faults, fork/exec binding,
VFS dup/last-close, stale session replies and a sleeping-reader wakeup on backend
close. Default load rejects; final disabled-forwarding controls fail before
native submission. Full signals/cancellation/ioctl conformance and original
integration remain unproven. No final architecture is selected from these tests
alone. Implementation, controls and remaining gates.
Existing compatibility module and historical/proprietary sources remain intact.

Next measured capability: send the original run-365 parent ten-byte MODE SENSE
packet with null sense/1,000-ms timeout through the module, comparing the full
returned payload to an independently owned native SG reference. Then an actual
shared-MM IA32 worker sends the observed zero TUR and INQUIRY, with pack_id and
cookie zero, 128-byte sense capacity and 3,600,000-ms timeout. Keep these tests
separate from the previous fixtures so the default image/program controls can
remain byte-identical. This checks the existing allowlisted module behavior;
it does not change original runtime instructions or native SG credentials.

Next lifetime reference: compare empty-queue blocking reads against a native SG
file opened by the issuing worker. Test SIGUSR1 with and without SA_RESTART for
both widths, including a second signal after disabling restart to finish the
wait. Observe the reader asleep before each signal; verify returned EINTR and
unchanged input/empty queue. Then hold native completion harvesting in the public
owner, close an accepted/unreaped frontend request, reopen and read a new request,
and finally SIGKILL the owner with another accepted/unreaped request and a sleeping
reader. These are actual descriptor/lifetime tests, not guessed historical signal
semantics or proof that the physical device is still performing DMA.


Measured follow-up, 2026-10-07: the original argument profiles and the signal/
pending-request design above now pass public runs 424/428/432, with no new
kernel code. Signals cover empty-read SIGUSR1 with SA_RESTART off/on and preserve
input/queue state, including a final shared return flag. Final close of an
accepted/unreaped native request, reopen, and actual owner SIGKILL with a sleeping
reader preserve buffers and tear down cleanly. This does not prove physical DMA
cancellation, write-before-ACK restart or uncontrolled late-DONE handling.

The next integration contract is now concrete: provide successful native
SCSI_IOCTL_GET_IDLUN and SG_GET_SCSI_ID before the original first MODE command,
preserve the unsupported HDIO_SET_UNMASKINTR result, and separate misc frontend
identity/observer binding from native major-21 count widening. Current owner
opens native SG lazily on COMMAND; frontend open does not convey native-open
failure. Specify/test that setup and a persistent owner/launcher before changing
the original private device view or replaying the unchanged runtime.
Observed ioctls, exact packet/native references and next gates.

## Next capability: acknowledged native session and identity

Use a separate explicit `session_vm` profile, keeping legacy module behavior
available for the pinned earlier experiments. Frontend open publishes an OPEN
work item and waits for the credential-bound owner to open the native SG file,
query SG_GET_SCSI_ID/SCSI_IOCTL_GET_IDLUN and configure its queue. Native failure
must reach open before a frontend fd is installed. Failed/interrupted open must
detach the MM/session, notify the owner to close any late native file, and reject
late responses by session ID. Do not consume a data-request slot for setup.

Add a typed 56-byte private START reply: session ID, errno, reserved word and
40 bytes of native identity (the 32-byte sg_scsi_id plus 8-byte idlun). Fetch/post
generation and credential checks remain. Successful setup snapshots identity
for that one native session; frontend identity ioctls use ordinary caller-context
user copies, returning EFAULT on invalid/protected outputs. This initial fixed
QEMU/media profile does not establish hotplug or dynamic queue-depth updates.
Preserve the observed unsupported HDIO_SET_UNMASKINTR result.

Test both widths, shared-MM workers, full native-byte comparison, RO/NONE/cross-
page destinations, read-only open, real missing-native-node failure and failed-
open cleanup/reopen. Reuse existing packet/signal/pending-request regressions
with unchanged fixtures. No original private-view/device routing is changed
until this setup/identity capability passes.


Measured native-session follow-up, 2026-10-07: module 437 and public runs 440/444
implement/test the setup design above. Both-width identities and native copy-fault
references, actual native ENOENT/cleanup, fatal opener cancellation/late START/
reopen, and setup-owner SIGKILL pass. Prior packet/signal/pending-request fixtures
remain unchanged and pass; paired disabled controls submit no native data.
This is a public integration prerequisite, not original runtime device routing.
Next resolve data ACK and uncontrolled CLOSE/DONE races, then a persistent owner
and separately bound misc frontend diagnostics/private view before actual replay.
Sources, retained strict-build failures, evidence and limits.

## Next measured gate: data acknowledgement after fatal writer exit

Module 437's `front_write` marks `write_returned` after a killable wait; a negative
ACK changes DISPATCHED to FAILED, normally cleared by the waiting writer. If the
writer exits before that ACK while another file reference survives, no waiter
remains to clear FAILED. This is a source-supported hypothesis, not a measured
failure yet. Test actual shared-MM writer SIGKILL before delayed negative ACK
for all eight slots, then poll writable/submit another request. The negative ACK
is an explicitly controlled private-backend rejection; it is not evidence of a
historical native SG error or physical-device behavior. Retain failing run before
changing module semantics. If confirmed, clear an unaccepted request when the
writer has returned, under the existing guard, covering both ACK/waiter orders.

Keep successful native submissions separate: an accepted request must remain
available for completion/read by surviving references, not be silently discarded
because the submitting worker died. Hold positive ACK after native acceptance,
kill the actual worker, then acknowledge/reap/read through the surviving file.
Also race real frontend last close against native completion harvesting and
ASG_POST; ESTALE after close is a normal private-owner lifecycle outcome. Validate
that persistent servicing can continue into a new generation, without suppressing
other protocol/native errors or claiming physical DMA cancellation.


Measured data-ACK follow-up, 2026-10-07: 448 confirms the writer-first negative-ACK
slot leak; 449 fixes both guard orders and unchanged-client 451 passes. 453 retains
actual successful native acceptance after writer death and exercises 32 competing
last-close/DONE posts with both success and ESTALE; owner continues. Earlier
identity/setup/packet/signal/lifetime binaries pass unchanged in 457, using the
fixed module. Next implement the persistent owner/private frontend view, including
stale data ACK after last close, and real original-runtime replay. These are
bounded public native64 fatal-write races, not full Amithlon/DMA conformance.
Failure/fix, scope and implementation evidence.

## Persistent native owner and runtime launch contract

Replace the fixture-specific owner with a separately exec'd native64 `sgowner`.
Its backend and native SG files must be opened after exec in that owner context.
Use one frontend/native session at a time and eight routed requests; native
acceptance and completion remain separate. Treat module ESTALE after close as
an expected lifecycle outcome for START/ACK/DONE, preserving other errors. Close
native state and routes on CLOSE before servicing the next OPEN. Preserve the
existing native handler/allowlist and original packet/pointer semantics.

A separate supervisor supplies a ready pipe on fd 3 and a control pipe on fd 4,
keeps control alive during the workload, drains lifecycle notes, then stops/joins
the owner. New notes are private typed IPC, not Amithlon ABI. Readiness precedes
frontend callers. First execute the unchanged basic/observed/signal/identity
fixtures through this exec'd owner and test the disabled native-forwarding pair.
Then exercise last-close-before-ACK via a narrowly enabled test control, without
making controlled backend timing part of the default runtime service.

For the actual runtime, load module 449 alongside native hardware modules, preserve
both misc nodes in the private device view, and bind `/dev/sga` to the frontend
while retaining `/dev/sg0` for the owner. Existing `scsi_native_view.c` proc/IRQ/
RAM/fb preservation and executable mapping semantics must be retained. Observer
matching must bind to the actual frontend device identity; native major-21 count
widening must never affect its IA32 64-byte writes. Validate the public private-view
profile before unchanged `/linuxrc` replay. Unknown later CDBs/data sizes must be
captured and evaluated, not silently generalized beyond the measured allowlist.

Persistent-owner last-close ACK test: preserve the default owner executable and
use read-only ptrace syscall stops on that public process. After native write
acceptance and before its ASG_POST ACK, observe the sole frontend writer asleep,
kill/join it, then resume the same owner. Verify the actual ACK syscall returns
ESTALE and normal service consumes CLOSE/continues/stops cleanly. Do not alter
owner registers, buffers or instructions and do not inspect proprietary code.
This controls scheduling only; it tests the default service binary rather than
introducing a test-specific ACK implementation.


Measured persistent-owner follow-up, 2026-10-07: separately exec'd default owner
passes unchanged IA32/native64 fixtures in 462, and its actual stale last-close
ACK path under read-only public-process scheduling observation in 467. Same owner
bytes are verified between those experiments; matched disabled 465 differs only
in that executable and submits no native data. Next supervisor/private view and
frontend observer binding precede unchanged-runtime replay. No runtime integration
or complete modern startup is established by this public service capability.
Evidence, retained errors and recovery.


## Private device view and runtime launcher, 2026-10-07

The SG runtime bridge now implements the
private view/supervisor/observer gate specified above. Exact sysfs misc identity
validation, frontend alias, native owner device, preserved runtime nodes and
executable device mappings pass the public IA32 shared-MM worker test. The
launcher drains typed lifecycle notes throughout the workload and stops/joins
the reused native owner. Native major-21 count widening remains byte-identical.
Base-364 default init/view/FPF binaries are identical with new options disabled.
Matched no-forwarding changes only owner bytes and sends no native requests.

The original workload remains unmodified. Its runtime comparison must use the
original tested TCG options `console_level=4 nosleep`; omitted-option runs are
retained separately. Unknown later CDBs, data sizes and queue behavior require
observed evidence before any allowlist or module extension. Public wiring does
not establish usable modern AmigaOS startup, input or guest CD operation.

## Exact optical extension and original wait diagnosis, 2026-10-07

Evidence supports reusing the caller-MM frontend plus credential-bound native
owner, with a default-disabled predicate for six actual observed READ TOC/READ(10)
shapes. The unchanged modern hardware driver returns the data; no core-kernel
patch, physical DMA exposure or obsolete optical-driver port is introduced.
Public tests compare both packet widths with live native SG, and IA32 uses the
original worker topology and reserved CDB/data buffers. Its direct native reference
uses the independently verified 88-byte submit-count workaround. A parameter-only
control rejects the extension; the module's original allowlist still passes its
four-command regression. Scope and retained failures.

A bounded read-only tree sampler is validated on a controlled pipe wait and reaches
all seven original workers one generation below the emulator child in run 491.
Independent SEMOP/nanosleep observations neither prove deadlock nor justify
changing guest scheduling/IPC semantics. The original extension replay is a
separate gate. General CDB forwarding and short/error responses remain outside
this measured capability; unknown commands stay rejected.
Wait evidence and limits.

Original run 506 subsequently confirms two worker TOC completions, with no
original READ(10) during 600 seconds and a black final raster. Before expanding
commands or altering response data, observe the external worker/completion
boundary. Identical public ELF32 references on the working historical kernel
and modern 7.2.7 now agree on every TOC byte and completion field, with exact
ISO sector reads. Native submit count differs as already measured; this gives
no evidence for modifying response data or porting the historical IDE-SCSI
driver. Reference and limitations.
The request sequence changes after the measured acceptance fix;
its cause is not yet established.

Run 513's bounded read-only completed-buffer captures match the short native
TOC records but contain inquiry text in the remaining allocation. Preserve
these tails as observations; do not zero them or fabricate different residuals.
Native INQUIRY-seeded sequences on both kernels now reproduce every captured
original buffer byte and completion field. No owner/frontend correction follows
from this observation. Next diagnose the guest-progress/FPF/timer/worker boundary
around the missing sector read. Completed-buffer scope.


## Exact INQUIRY hypothesis result and next observation gate, 2026-10-07

An owner-only, default-disabled adjustment of INQUIRY version/response format
passes public native64/IA32 live tests and the entire optical regression. The
600-second unchanged-runtime replay applies it once but retains the same two
TOC completions, no sector read and reset diagnostics. It does not justify a
general driver or response rewrite. Preserve default native replies.
Evidence and limits.

Next add a default-disabled, bounded read-only proc signal-state observation
to the existing tree sampler. Read SigPnd/ShdPnd/SigBlk/SigIgn/SigCgt only,
report read/parse errors rather than inferring zero, and validate independently
on controlled IA32/native64 public workers. Preserve the default launcher bytes
and change only that launcher in the original image. These masks are independent
proc observations, not atomic with faults or action snapshots; SigCgt reveals
caught signals but not flags/restorer/handler addresses. No mask/action repair,
new fault hook or scheduling change is authorized by a sampled mask alone.
This will assess whether the demonstrated blocked-SIGSEGV FPF discrepancy occurs
in the active original workload before considering a core fault-hook experiment.


## Signal checkpoints and precise fault-entry observation gate, 2026-10-07

The read-only proc observer passes both-width known-mask/pending/action controls.
Original replay 533 retains the caught SIGSEGV bit with sampled masks unblocked,
including after thousands of redirects and on all seven late workers. It still
completes only two TOCs and no sector read. These checkpoints do not establish
state at each fault, and the public blocked-mask/action FPF failure remains.
Finalized results and static tracepoint preflight.

Prefer a separate diagnostic module using supported tracepoint enumeration and
registration exports for the next read-only test; native BPF is an alternative.
The pinned binary calls page_fault_user before do_user_addr_fault, and the
tracepoint supplies address/regs/error. Register only an explicitly authorized
private-VM task/watched address; record bounded current-task mask metadata at
entry, and synchronize detach, owner exit and unload. Compare public blocked and
unblocked faults with existing shim results before original replay. Do not change
registers or signal state in this observer or treat callback mutation as a
supported redirect API. A successful observer is diagnostic evidence, not the
core fault hook or a complete compatibility capability.


## Native early observation validated, 2026-10-07

The separate supported tracepoint observer now passes public IA32/native64
blocked/unblocked references and paired disabled controls through 550.
It sees the original blocked mask and intact handler before native forced
signal handling; subsequent native query results are identical with the module
disabled, including blocked-mask/action loss. Fixed u64 wire values preserve
code/handler addresses above 4 GiB. Task/MM identity excludes same-PID exec,
and bounded-prefix/ownership/clear/close/task-death/unload tests pass.
Exact semantics, failed experiments and evidence.

Next integrate only opt-in diagnostic binding/draining into the existing
supervisor and establish public/default-off controls before original replay.
Coverage is first-prefix only unless another explicitly tested sampling policy
is introduced. No core-fault or proprietary changes follow from these tests.
The supported callback cannot consume the fault, so the preferred narrow core
fault hook for complete historical semantics still requires the full pinned
kernel source, reproducible build and its own reference tests.


## Supervisor observation and matching source recovery, 2026-10-07

The read-only observer now integrates with the existing supervisor in public
FPF/worker references and a genuine disabled control. It binds only after
successful SET_FPF registration, clears on disable/replacement/owner exit or
exec, and drains bounded metadata before the existing redirect. The private
`/dev` view explicitly verifies/preserves the diagnostic node. Both-width
optical regression passes with that view. Retained launch/mislabel/interruption
mistakes are documented; original replay results are recorded separately.
Integration contract and evidence.

First-prefix observation leaves later startup faults unknown. Prefer a new,
explicitly tested bounded observation window policy before treating the
blocked-signal mismatch as the cause of startup. A successful diagnostic is
not a replacement for the historical early fault-consumption semantics.

An official 7.2.7-1 packaging/source archive candidate has been identified;
local acquisition failed DNS. Full matching source, signature verification and
installed-build reproduction remain outstanding.
Primary-source provenance and retained acquisition error.

## Native semaphore decision after producer tracing (2026-10-07)

Keep standard IA32 SysV IPC. Original run 595 proves seven one-element set
creations and 250 successful measured post/consume pairs on set 4. The known
historical SETVAL/PID differences have no evidenced role in the retained
original prefix; later command usage remains unknown after trace exhaustion.
Do not add semaphore emulation or manually release original waiting workers.
Next observe selective later events and actual caller coordinates, then compare
request-production boundaries against the working historical guest. The new
trace is opt-in supervisor diagnostics, not an emulator ABI or additional
kernel compatibility requirement. Its strict public tests pass, while modern
startup still ends at the same reset raster.
Tests, failures, graph and limits.

## Prioritize full fault coverage after signal observation (2026-10-08)

Selective producer tracing demonstrates hard/SCSI post/consume paths, and
counter-covered startup has no SEMCTL/GETPID attempt. Keep native SysV IPC.
A newly retained original proc checkpoint blocks SIGSEGV, while sampled native
fault entries remain unblocked. First extend the read-only native observer with
aggregate blocked-match counts across each binding, including events omitted
from payload retention. Validate public blocked/unblocked masks before another
original replay. This directly tests the remaining coverage gap without
changing proprietary instructions, registers or signals. If blocked watched
faults occur, the known userspace ptrace counterexample makes exact historical
early fault consumption a core-kernel requirement; do not treat successful
unblocked samples as full ABI conformance. Exact matching full kernel source
and its reproducible build remain requirements for that implementation.
New evidence and investigation order.

## Fault aggregation narrows the startup investigation (2026-10-08)

Run 618 counts 29,696 unblocked watched faults across closed bindings, including
29,176 previously unsampled payloads. A proc checkpoint independently catches
SIGSEGV blocked, but no blocked watched fault is established in the measured
closed windows. The final open binding remains unknown. These results do not
support choosing a signal-restoration change to fix this startup stall. Keep
the known full historical early-fault semantic requirement and its narrow
core-hook/source-build gate separate from startup-cause attribution. The new
module/query is default-off read-only diagnostics, with legacy private wires
and aggregation-disabled supervisor bytes preserved; it is not that core hook.
Next observe actual worker Linux I/O arguments/returns and completion delivery
against the historical boot, retaining native SysV IPC and modern hardware
drivers. Modern startup and the full modernization/replacement goal remain
incomplete. Tests, final replay and limits.


## Measured optical transport improvement,2026-10-10

The eight-sector refusal1049 came from our private inline completion capacity,
not the native Linux driver or emulator's public SG header. The chosen framed
backend write now passes strict/default-off controls,64 native/frontend cases,
84 refusals and live payload-fault/stale-ticket retries in both header widths.
The original runtime1056 copies the selected26785 file and records successful
8+6-sector requests using unchanged drivers/runtime/disk. Full guest-byte
verification is a separate gate. This requires a module/userspace-owner change;
no core-kernel patch, DMA mapping change or obsolete driver port is justified.
Design and alternatives,
implementation and bounded evidence.


## Native persistent backing gate, 2026-10-10

Owned stages1080–1082 validate the proposed virtio-blk/ext4 carrier without new
kernel functionality. The complete9MiB regular image matches its pinned
derivative; binding it at the historical pathname preserves inode/device/type.
GCC/Clang IA32 references flush files/directories, cleanly unmount and pass
complete fresh-VM reads with a read-only overlay. Independent ext4 inspection
confirms clean state and exact files. Existing optical modules and sg0/sr0
discovery remain intact. This supports a userspace launcher placement; it does
not establish original-runtime persistence or complete optical I/O in this
profile. Next integrate an opt-in wrapper using a separate writable overlay,
then verify AmigaDOS marker persistence and its actual checkpoint semantics.
Design, failed build and evidence.

## Original-runtime native carrier integration, 2026-10-10

The launcher placement now passes the original-runtime write gate1087. Preserved
binary/module/driver payloads reach Workbench, issue seven correlated IA32 writes,
and leave the exact marker with all883 prior entries unchanged. A native fsync
and filesystem-freeze checkpoint follows a positive native freeze/thaw reference.
No new compatibility/kernel implementation or old driver port is required for
this storage placement; the reused metadata module provides diagnostics only.

Fresh1089's Type HEX/exit0/list64 and unchanged-reader-image checks pass, but its
initramfs image duplicates the marker. Strict1091/fresh1092 now keep the fallback
marker-free, use comparison-only expected blocks and pass the complete fresh
AmigaDOS read. This verifies the controlled carrier-source gate without a kernel
change. The expected-delta file is experiment verification data, not a new
Amithlon ABI. Source control. General storage/hardware, original
flush semantics, full FPF parity, historical rebuilding and a full open-source
replacement remain requirements. Results.

## Separate replacement buffer gate,2026-10-10

The selected shared-bank architecture was recorded in
OPEN_SHARED_BUFFER_DESIGN.md before implementation.
The separate prototype now verifies its integer pointer sharing using ordinary
ELF32 mmap, a checked data bank, an owned helper built with the unchanged public
header and actual68020 instructions. GCC/Clang/UBSan results and the ordinary
CPU regression pass. Keep this userspace memory mechanism separate from the
original-runtime kernel compatibility path. It neither changes existing runtime
RAM reservations nor establishes a replacement boot. Next use actual ET_REL
loading for this buffer helper; linked calls do not prove that integration.
Evidence and limits.

## Loaded replacement-buffer gate, 2026-10-10

The separately designed userspace prototype now verifies unchanged GCC/Clang
ELF32 helper objects loaded through the guest gateway, complete shared-buffer
bytes, reload/close controls and UBSan harness execution. A measured Clang
metadata rejection led to a separate restricted loader derivative; the old
loader/gateway remain unchanged. The earlier scalar/callback regression passes
with the derivative. This advances public helper integration without adding
kernel support. It does not establish replacement boot, full helper services or
original-runtime timer/FPF parity. Design,
failed experiment and evidence.

## Native public clock evidence, 2026-10-10

The original runtime's IA32 time13 interface is serviced by Linux 7.2.7's native
time32 dispatch. Positive owned references verify pointer width, EFAULT and
exact returns; explicit-child runtime replay 1133 captures 198 paired successful
NULL calls whose values all match Linux realtime seconds. Six integer steps of
two span only 1.16–1.25 elapsed seconds. A clock correction layer or IRQ31
multiplier is not supported by those measurements. The new VM-only observer is
instrumentation, not compatibility functionality or a required runtime ABI.
Its controls are serialized in the measured profile; general parameter/unload
concurrency is not certified. Next compare actual Amiga timer/VBlank behavior
with a public guest fixture and historical baseline. Guest date correctness,
independent calibration, general FPF parity and historical rebuilding remain
open. Measurements and evidence.
