# Amithlon memory model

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

The opt-in10240 profile enlarges private queued/reply heap allocations through
the shared capacity definition. Existing `front_read`/`back_post` replies remain
allocated with `kvzalloc`; no10240-byte kernel stack array, page-table change,
new physical reservation or DMA-address conversion is introduced. Public legacy
process/native SG layouts are unchanged. Owned1042 retains shared-MM/copied-
fd-table IA32 workers and PFN command/data buffers, mapping/saving/restoring
three12288-byte pages at0xc00000 and0x10000000 to contain its10242 guarded bytes.
These are harness buffer changes within the existing reservations; original
runtime1044 retains its previous mappings/append and guest disk unchanged.
Frontend,
owned fixture,
results/limits.

The confirmed root-directory rejection is a CDB policy decision before native
I/O, not evidence of a page mapping failure. Native1013's ordinary userspace
buffers return exact ISO sectors49/50/51 with guards and header pointers intact;
those native buffers are independent of the earlier Amiga-side allocation
reference. An optical LBA49 names a2048-byte sector of the ISO, not address49
in any guest, process or machine-physical address space. No MM/DMA change is
justified by this result. Source and limitations.

The default-off session-descriptor comparison passes its extended owned
helper gate (232 checks across GCC/Clang, ELF32/ELF64). The first guest replay
failed a strict sense-capacity guard; diagnostic994 measured32 bytes, and the
helper now accepts only the measured32/128 capacities. Guest replay998 passes
both full804-byte comparisons with intact guards and cleanup. Replay1000
recognizes AmigaOS XL and reads ISO sector16, but its directory command reports
a read/write error. No complete filesystem success is claimed.
Comparison evidence and retained failures.

Guest TOC reference through historical052/modern987: after each36-byte INQUIRY
seed, the two selected804-byte device requests return exactly the retained
inquiry-seeded buffer reference on both kernels. The eight allocation guards,
ten initialized CDB bytes and0x5a-filled data beyond the requested capacity
remain intact; synchronous completion precedes cleanup. Returned length804
and meaningful TOC lengths12/20 are distinct. Matching history-dependent tails
are evidence against zeroing old allocation bytes as a universal rule, not
proof of DMA translation or arbitrary-buffer parity.
Owned source and paired observations.

Guest CD allocation reference through historical051/modern983: the owned68k
probe allocates2160 bytes using MEMF_PUBLIC|MEMF_24BITDMA513, builds pack2
32-bit SCSICmd pointers inside that block and obtains exact2048-byte ISO data
through synchronous `cdrom.device` I/O on both kernels. Returned guest data
address is visibly0x00c045b8 in each run. The eight guards and original CDB
remain intact and cleanup completes. This confirms one allocated guest buffer
and device transfer under the current mapping profile. It does not establish
that the guest number is a machine-physical/DMA address, prove a general
allocation-address requirement, or justify a kernel MM change.
Layout/source gates,
paired results and full-byte comparison.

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


Replay 883 samples a locked shared watch at Linux VA `0xb7f05004` inside
`0xb7f05000..0xb7f06000`, RW at 30/60 and NONE at 120/235. This differs from
earlier allocations without establishing a physical/Amiga address change.
Dispatch metadata corroborates the existing executable data trampoline;
original legacy return-frame signal-word reads succeed, including the final
11,218 classified signal-32 return entries. Neither observation repairs the
recoverable watched-fault/fault-in gaps below. Measurements and limits.

Instrumented timer replay 873 retains the same locked shared watched VMA.
Complete registered FPF samples report `rw-s` at monitor seconds 60/120 and
`---s` at 235; the second-30 FPF record is interleaved and excluded. The
second-120 protection differs from 866 despite pixel-identical reset captures,
so these two monitor schedules do not establish equal execution progress or
precise protection-transition time. New IRQ counters read no watched/process
pages and change no mapping protections. Snapshots and decoder correction.

Original-runtime native trial 866 measures the watch at Linux user VA
`0xb7fc8004`, inside a shared 4 KiB `/dev/zero (deleted)` VMA at
`0xb7fc8000..0xb7fc9000`. Four registered smaps snapshots report Locked 4 KiB
and VmFlags `lo`; protections are `rw-s` at monitor seconds 30/60 and `---s`
at 120/235. These are sampled protections, not the protection at every fault.
This address is neither a measured machine physical address nor an Amiga-visible
address. Its underlying PFN is not inferred. The native callback changes saved
EIP and user instruction pointer, not the mapping or its protections; native
mprotect remains responsible for protection/TLB changes. The monitor never
reads the owner's watched or instruction pages to manufacture residency.
Actual mappings, counters and earlier-hook limitations.

Residency reference through modern 850 / historical 047: the historical
handler consumes a readable-target fault-in and an untouched RW watched-page
fault before MM; the native late-failure prototype does not. Minor-fault,
saved-EIP, signal and watched-word outcomes distinguish the cases. Direct
historical PTE residency remains unknown because anonymous mincore is
unsupported; modern transitions are measured. Resident and inaccessible
target controls agree. No kernel, runtime or mapping behavior changed.
Measured gaps, setup failures and scoped integration rationale.

Same-task exec reference through modern 844 / historical 044: historical FPF
ownership survives replacement of the process MM. Removing the prototype's
MM-identity predicate makes its copy/exec record match; the callback reads the
target from the current address space. It retains the old MM metadata reference
until replacement/STOP and never uses it for target reads. Native64 remains
excluded; dead-owner/nonowner and explicit rebind controls pass. Nonresident
target handling remains the next memory-semantic gate.
Evidence and limitations.

The privilege reference through modern 747 / historical 038 adds no mapping, frame, kernel or runtime changes. Identical owned ELF32 execution confirms old CPU IOPL versus modern emulated port permission and no-op CLI/STI semantics. The fixed original executable has no decoded flag push/pop or CLI/STI sites; generated/loaded code remains outside that static scope. No additional address-space or usable-startup conclusion follows. See reference and limits.

External fault-signature evidence through modern 744 / historical boot 037 and trace 014: four owned, 64 historical Workbench-stage and 32 original modern reset-stage snapshots retain expected store/target behavior and all measured register fields except EIP. Historical IOPL is 3; modern original-runtime IOPL is 0. Privilege dependency and startup causality remain unknown, and all modern rasters equal the earlier reset screens. Originals/modules are unchanged. Next validate public privilege semantics and actual consumer dependence rather than changing matched fault-register behavior. See method, source evidence, failures and limits.

Native-owner SG evidence through 737: unchanged public fixtures pass fifteen request/completion pairs and a four-record retention control. The original replay has 56 matched native pairs, including 51 TEST UNIT READY polls and two TOC requests, with no completion error or READ(10) in this observed stream. Guest consumption and earlier frontend rejects remain unobserved. Existing proc samples show advancing fault-owner CPU counters; all three reset rasters remain identical to 730. No usable modern startup or timing equivalence is established. Original payloads, supervisor and modules remain unchanged. See observer scope, controls, failures and next gate.

Timer diagnostic controls through 730 change no tracee mappings, signal frames, register contents or timer deadlines. The observed original replay retains 105 paired legacy contexts with nonzero saved FP pointers and zero saved masks, including 32 low frames; the return-off replay cannot establish those fields because observation is disabled. Owned forwarding and fault/low-stack regressions pass. Neither replay establishes usable startup or a new memory-layout guarantee. See controls, evidence and limits.

Argument-selection evidence through 719: four width/mode references, nine supervised cases with 316 contexts, framebuffer workers and eleven SG translations pass. Forty-nine timer cases complete 1,911 measurements; all 42 native timer ioctls bypass tracing and stops fall from 131 to 47. Signal stops remain. The unchanged runtime has 105 nonzero-FP/zero-saved-mask paired legacy contexts; all captured rasters match the prior reset screens, with no usable desktop or valid timing estimate established. Originals/modules remain unchanged and disabled controls reproduce earlier binaries. Next isolate optional timer/sigreturn diagnostics before changing semantics; the native early-FPF/source-recovery requirement remains. See implementation, tests, comparison and limits.

Silent timing controls through 705: 50 rotated-order owned cases and 1,950 measurements pass with byte-identical timer reference, production supervisors and module. Silent selected tracing still delays short waits relative to direct execution; signal stops remain even with diagnostic output removed. This is not a runtime frequency, startup-cause or native FPF-equivalence result. Next validate argument-level selection of actual compatibility mutations, letting native timer ioctls avoid entry/exit stops. See controls, data and limits.

Owned timer reference through modern 702 / historical 036: 234 modern and 39 historical samples complete. Untraced short fits can be negative on both kernels; full/selected supervisor timings still have large overhead. A fresh-channel initial-cancellation setup fails historically, while removing only that call passes; exact failure mechanism and runtime dependency remain unproven. No module, kernel core or original runtime behavior is changed by these tests. Next isolate silent ptrace costs from logging before changing timing. See reference, controls and evidence.

Selective-tracing evidence through 697: four owned width/mode cases and nine supervised scenarios pass. Paired unchanged-runtime runs produce different rasters, but no usable desktop; selected calibration remains negative. Contexts decoded from both runs have nonzero FP pointers and zero saved masks; one selected context remains interleaved/unknown. Full IPC/I/O/SG-lifetime payload observation is disabled equally in this pair. Stop counts cover different scopes and checkpoints, so no speedup or timing cause is established. Next compare the actual IRQ31 sleep interface in owned historical/modern references. See mechanism, observations and limits.

Saved-context evidence through 688: all 73 retained original-runtime legacy returns have nonzero saved FP pointers and zero saved masks, including 32 low frames. Each pointer is entry SP plus 732; payload contents are not read. Matched exits and owned tests pass. The null-pointer version difference does not apply to these samples; no custom sigreturn behavior is justified. Startup still shows the identical reset raster. Next measure/reduce tracing interference before attributing the negative runtime timing fit to a compatibility defect. See saved-context tests, evidence and limits.

Legacy-return edge evidence through 677 / historical 031: external sc.fpstate is a four-byte pointer at context offset 76. Null pointer returns preserve tested handler x87/SSE state historically and reset those fields on modern Linux. Owned PROT_NONE payload pointers cause SIGSEGV on both; pre-return reports do not establish restored masks or FP state. Actual runtime saved pointers/masks still require bounded native reads. See edge reference and next gate.

Legacy-frame reference through 672 / historical 029: copied 732-byte headers and 624-byte legacy-only FP payloads restore tested x87/SSE state and masks on both kernels. Delivered FP offsets are 96 historically and 740 in this modern fixture; those are observed placements, not universal offsets. Current zero masks do not determine saved masks. PFN-backed copied frames and runtime saved fields remain untested. See reference and next gate.

Signal-frame memory evidence through 669, 2026-10-08: native reads identify 32 low word-32 frames at Linux process SP 0x009eec34–0x009eedb4 with matching legacy exits. Their current mask is zero; neither that mask nor the address proves saved context, frame provenance or Amiga-visible addresses. Fixed public context/mask offsets agree. The historical static header is 732 bytes; modern x86-64 Kbuild's IA32 declaration is 736 from alignment, with an explicitly unused inline FP member. This is not the total dynamic frame allocation. See runtime coverage and compile-only layout comparison.

Completion-frame update, 2026-10-08: direct four-byte reads at stopped IA32 ESP minus four (legacy syscall 119) or ESP (RT syscall 173) identify the external signal frame. Public references validate both offsets on historical and modern kernels. This provides no new Amiga/JIT memory-layout guarantee. Native64 frame decoding remains unsupported. See completion evidence.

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

Public semaphore wire decoding now passes on original 2.4.12-ac1 and modern
IA32/native64 with a shared six-byte layout. Original waiting-operation pointers
are preserved, but their live bytes/access permissions are still unmeasured;
no physical-memory or address-layout requirement is inferred from them.
Reference results and mixed-width gate.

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

Latest completed work through 506, 2026-10-07: six exact late optical command
shapes are now opt-in and pass live native comparisons in both packet widths.
The public IA32 worker uses the original shared-MM/copied-fd-table topology,
with high CDB and low data mappings on reserved `/dev/mem`. Twenty-four native
requests match TOC/ISO/header/sense/residual/info; 156 unknown shapes reject.
A parameter-only disabled control rejects all six shapes without buffer changes
and submits zero native work. The original four-command test still passes with
the new module's default setting. Default owner/bootstrap/view/FPF byte controls
pass; native drivers and proprietary bytes remain unchanged.
Late optical ABI, native references and extension tests,
bounded worker-state observation.

Original unextended 600-second runs 479/485/491 establish actual worker
TUR/INQUIRY/capacity traffic, six rejected optical shapes and eventual I/O workers
at depth 3. Run 491 observes six SEMOP waits and one sleeping optical worker;
its final raster remains reset text. These are independent proc reads, not an
atomic deadlock diagnosis. Extended original run 506 completes two actual worker TOC commands natively
with 64-byte write/read and zero status/host/driver/residual. It records 50
native submit/completion markers and 15078 FPF redirects, with six ticket
logging gaps. No original READ(10) appears; the final raster is black. Usable modern AmigaOS
startup/input/CD, broad FPF/timing, historical rebuild, PCI/DMA and the separate
replacement prototype remain unproven.

Original runtime result through 478, 2026-10-07: its parent completes the exact
native CD command through the new frontend, with a reserved-bank CDB, successful
identity ioctls and 64-byte write/read. Seven clone-0xb00 workers and 1257 FPF
redirects are observed. No worker SG request or usable startup is established
within 300 seconds; late raster is black. Timing/wait/scheduling effects remain
unresolved. Measured scope and retained controls.


2026-10-07 private runtime view addition: SG caller copies remain inside the
opening MM, including the public clone-0xb00 worker's shared MM. The native owner
is a separate exec'd process with ordinary native buffers and never dereferences
guest pointers. Frontend identification uses the exact sysfs misc device number;
native major-21 header-count widening is unchanged. Public view tests use ordinary
IA32 memory; reserved-bank correctness for the original runtime must be assessed
separately from actual calls. IRQ/RAM/mem/fb nodes and legacy executable device
mapping semantics are retained in the private view.
Private runtime bridge.


2026-10-07 owner integration addition: the same separately exec'd default native
owner passes unchanged IA32/native64 buffer/packet/identity/signal fixtures, and
an actual late native-success ACK after last close returns ESTALE without ending
service. Public-process observation changes scheduling only; no owner buffers,
registers or instructions are written. Guest header/sense canaries remain intact,
old native state closes and the owner/module terminate cleanly. These private
modern lifecycle interfaces are not historical ABI discoveries or evidence of
physical DMA cancellation. Original runtime integration remains absent.
Persistent owner measurements and scope.


2026-10-07 data-request lifetime addition: a native64 fatal writer can leak an
unaccepted request slot when its negative private ACK arrives later. This is now
measured/fixed with an unchanged-client module counterfactual. Successful native
acceptance survives worker death and remains readable by a surviving reference.
Competing last-close/DONE posts produce both success and ESTALE while the owner
continues; unread buffers remain unchanged. Earlier IA32/native64 identity/packet/
signal/setup/lifetime tests pass with the fixed module. These modern private
transport results do not invent historical error semantics or establish original
runtime integration, all signal orders, stale last-close data ACK or physical DMA
cancellation. Request-race evidence and limits.


2026-10-07 identity-copy addition: public ELF32/ELF64 identity ioctl tests use
ordinary current-caller user copies. Full native output bytes match; RO/NONE
outputs remain unchanged on EFAULT, and cross-page EFAULT effects match the native
reference's full two-page image. An IA32 shared-MM worker closes its copied-table
reference while the parent remains valid. Failed/fatally interrupted setup detaches
the saved MM; late START is rejected, reopening works, and owner-death during setup
wakes open without installing a descriptor. This adds no guest-memory inspector
or new mapping privilege and does not establish original runtime integration.
Native identity/setup implementation and memory/lifetime evidence.

2026-10-07 live permission addition: the private CD device mount initially
added noexec and caused original replay 323 to fault fetching an instruction
at virtual `0x138013f0` (`err=0x15`). A public physical-offset `0x13801000`
mapping with PROT_READ|PROT_WRITE and READ_IMPLIES_EXEC stays rw-s under
noexec, but becomes rwxs and executes its own callback when the historical
mount semantics are retained. Corrected replay 329 clears the early fault
and records 12,654 FPF redirects. Its mount change is confined to the
disposable runtime view; original instructions and host policy are untouched.
The public mapping uses an arbitrary native64 virtual address and does not
prove the failed runtime EIP's exact physical translation. This confirms
executable device-backed guest memory as an environment requirement, without
claiming general JIT, signal or full-startup compatibility.
Permission controls, original failure and corrected replay.

Subsequent live fault tracing
confirms user writes to the protected `0xb0000004` watch address redirect EIP
using the immediate at old EIP+6, including hardware not-present error 6.
This is an active process-context requirement, separate from ordinary memory
mapping and the runtime's SIGSEGV-based anonymous allocation.

Date: 2026-10-05. Phase 4: source and static external-interface analysis.
During Phase 4 no bundled program or kernel was executed, no source/binary
behavior changed, and no modern compatibility implementation was created.
Subsequent historical QEMU/KVM experiments reached Workbench and observed
identity mappings directly; see [HISTORICAL_BOOT.md](HISTORICAL_BOOT.md).
They use a historical guest kernel and do not establish native modern-kernel
compatibility. Original sources and runtime binaries remain unchanged.

Subsequent modern replay 107 captures registered-RAM old_mmap words
`{0x100000,0xaf0000,3,0x11,54,0x100000}` and EPERM, directly confirming the
requested G=U=P relationship on that path. The guarded inspector also enables
one actual JIT FPF redirect. Measured read/mapping evidence.
Public tests with an extra reservation still cannot map this RAM through native
/dev/mem; run 117 confirms BUSY on the merged firmware-start reservation and
no System RAM overlap. Backing/resource diagnosis.
Subsequent optional mapper tests 128/129 demonstrate full extra-RAM G=U=P,
alias coherence, public executable bytes and mapping lifetimes at both widths.
The subsequent adapter passes public tests and original-runtime run 153
successfully maps the first 0xaf0000-byte bank at 1 MiB. Its next request is
16 MiB,0x13530000), partly Linux System RAM, and remains rejected with EPERM.
Reported ranges/runtime exclusions must be reconciled with actual ownership
before expanding support. [Measured adapter result.
Device DMA, full FPF and full guest boot remain unverified.

## Conclusions and evidence boundaries

**Registered guest RAM uses identity addresses:** `amithlon_addmem` maps the
reported physical backing at the same i386 process address and passes that base
to Amiga Exec `AddMemList`. Thus guest, process and historical machine-physical
addresses coincide for this RAM path. This is stronger evidence than the
scratch allocator's nonfixed mapping hint. **The public BT848 example also
programs guest pointers as DMA addresses**, including a descriptor program and
screen pixels. A modern replacement must preserve these numeric relationships
in the compatibility environment or provide explicit translation.

There is no evidence that these numbers must denote the modern **host's** actual
physical addresses. Guest-visible physical offsets could name managed backing
in a compatibility environment; that is a design hypothesis, not an implemented
interface. Mapping CPU pages alone does not satisfy the DMA example.

Confidence labels: **C** confirmed source/metadata/instructions; **I** strong
inference about purpose or consequences; **H** proposed mechanism/experiment;
**U** unresolved. Static execution paths are not live syscall traces. Companion
symbol names identify interfaces, not recovered proprietary source.

Inputs and hashes: inputs.json.
Prior contract: [AMITHLON_ABI.md](AMITHLON_ABI.md).
Primary source classification: [KERNEL_DELTA.md](KERNEL_DELTA.md).
Abbreviations: **K4** = `sources/imported/kernel4-release/linux-2.4.37.9-amithlon/`;
**K0** = `sources/imported/linux_src/linux-2.4.12ac1-amithlon/`;
**BIN** = `sources/imported/amigaos-xl-iso/boot/linuxrc`;
**TEST** = `sources/imported/amigaos-xl-iso/test-sources/`.

Two Phase 3 findings are refined here:

- `0x80000,0x90000)` is named **Chipmem Barrier** and inserted in bookkeeping;
  there is no initial `map_x86_mem` call for it. The four actual initial mappings
  are independently decoded in [fixed-initial-mappings.json.
- `hi_malloc` supplies the selected physical start as both offset and VA **hint**.
  It accepts the returned VA. Guest RAM registration separately uses MAP_FIXED.
  These two allocation paths must not be given the same identity guarantee.

The ABI document has been corrected accordingly. Modern source comparisons use
the **v7.0 tag as a reference**, not a claim about the newest 7.x release or a
tested configuration. Modern references and retrieval limits
identify what was actually inspected; no complete modern kernel source checkout
was acquired in Phase 4. A subsequent read-only host check found matching
installed 7.2.7-1-cachyos kernel headers/build metadata and enabled IA32 support;
see [execution compatibility](MODERN_EXECUTION_COMPAT.md). This is not a build
or runtime validation result.

## Five address spaces, plus device addresses

| Space | Meaning | Historical relationship / evidence |
| --- | --- | --- |
| **G: Amiga-visible address** | 32-bit 68k address interpreted through emulator banks, native helper pointer conventions and guest Exec memory lists. | TEST `amielf_x86.h:4-51` has NATMEM_OFFSET=0 and u32 pointers. Some bank accesses have device/endian behavior. G is not universally ordinary RAM. C. |
| **E: emulator process address** | Address dereferenced by the i386 runtime/JIT/native helpers. Includes guest views, ELF image, code cache, libc allocations and stack. | BIN fixed ET_EXEC and explicit mmap/mprotect calls. E=G for the registered RAM/native-pointer path. Other emulator allocations are not guest RAM. C. |
| **U: Linux userspace VA** | Address in this task's Linux `mm`, translated by x86 page tables. | E and U are the **same process VA namespace** historically; separating their labels identifies the consumer and OS perspectives. No extra E→U relocation layer was demonstrated. C. |
| **K: Linux kernel VA** | Kernel linear mapping, vmalloc/ioremap, kernel/module addresses. | Historical lowmem linear conversion is K=P+0xc0000000; only valid for the corresponding direct-mapped RAM, not arbitrary mappings. K is neither a guest address nor an i386 user pointer. K4 `page.h:129-135`, `io.h:65-96`. C. |
| **P: machine physical address** | RAM or MMIO address behind the historical machine's CPU mappings. | `/dev/mem` offsets and reported PFNs denote P. Boot reservation keeps selected RAM out of Linux's allocator. C. |
| **D: DMA/bus address** | Address programmed into a device; separate from CPU page-table translation. | TEST BT848 writes G-valued addresses into DMA program/register fields. The example assumes a usable device view of those numbers. Successful hardware behavior and bus/IOMMU topology were not measured. C programming / I identity requirement. |

```mermaid
flowchart LR
    G["G: Amiga address"] -->|"bank access / native pointer"| E["E: i386 emulator pointer"]
    E -->|"same address namespace"| U["U: Linux process VA"]
    U -->|"x86 page tables"| P["P: historical physical RAM or MMIO"]
    K["K: Linux kernel VA"] -->|"direct map or ioremap"| P
    D["D: device DMA address"] -->|"bus / IOMMU; no CPU page-table lookup"| P
    G -.->|"BT848 programs numeric pointer"| D
```

For registered RAM, the intended historical equality is **G=E=U=P**. For the
BT848 DMA operands, **D=G** is programmed. Do not extend these equalities to the
kernel's K addresses, every bank, or every modern host physical page. Modern
Linux explicitly distinguishes CPU virtual, CPU physical and device DMA
addresses; an IOMMU can translate the last independently. This supports the
need for a separate device mapping, not a completed passthrough design.
[Linux DMA address model](https://docs.kernel.org/core-api/dma-api-howto.html).

## Historical process layout

The patched i386 kernel uses PAGE_SHIFT=12, PAGE_OFFSET=TASK_SIZE=0xc0000000.
The patch changes TASK_UNMAPPED_BASE to `(TASK_SIZE/12)*11`, exactly
**0xb0000000**. This changes the allocation search base; it does not reserve or
map the whole window. The stock Kernel 4 config disables HIGHMEM and SMP.
Evidence: K4 `include/asm-i386/{page.h:82,129-135,processor.h:262-267}` and
`.config:63-69`; [VMBASE classification](KERNEL_DELTA.md#vmbase).

The following map is a **layout guide**, not a claim that every interval is
populated or guest-readable. Endpoints are exclusive. The ELF addresses below
are exact, with final mappings rounded to page boundaries by the loader.

```text
Historical i386 Linux userspace U / emulator E
0x00000000 ┌───────────────────────────────────────────────────────────────┐
           │ Initial low views and guest RAM selected from reserved pool  │
           │ Guest RAM registration: U = reported P = guest base G        │
           │ Kernel/firmware holes and scratch allocations excluded       │
0x50000000 ├───────────────────────────────────────────────────────────────┤
           │ Relocated PCI MMIO window: selected BAR/framebuffer mappings │
           │ This is a resource-address window, not one giant mmap       │
0xb0000000 ├───────────────────────────────────────────────────────────────┤
           │ Historical default mmap search; selected vec demand faults  │
0xb8048000 │ ELF RX image                                                  │
0xb8188e60 │ RX byte extent ends; loader rounds pages                     │
0xb8189e60 │ ELF RW image, including executable data trampolines          │
0xb8283efc │ RW memory byte extent ends; BSS included                     │
           │ Other runtime allocations; stack toward historical top     │
0xc0000000 └───────────────────────────────────────────────────────────────┘
           Historical i386 kernel K begins here; not a guest RAM bank
```

ELF evidence: segments. RX file/memory size
0x140e60; RW file size 0x170f0, memory size 0xfa09c; entry 0xb80480f0.
The interval `[0xb0000000,0xc0000000)` is 256 MiB and includes the ELF image;
it is not a wholly available code cache or anonymous-memory arena.

### Initial low identity views and physical aliases

| Role / interval | G / U / P relationship | Proven initialization |
| --- | --- | --- |
| Chipmem `[0,0x80000)` | Fixed U=P=0; guest bank installed at that U. Includes guest address 4. | `init_native_mem_fn:0xb8122fc7-0xb8122fd2`; size 512 KiB. C. |
| Chipmem Barrier `[0x80000,0x90000)` | Bookkeeping exclusion, **no initial U mapping** in this path. | `0xb8123058-0xb8123071`; label 0xb817d2fc. C. |
| Configuration page P=0x81000 | Separate unhinted U alias of a physical page inside the barrier; U need not be 0x81000. | `put_config_fn:0xb811fcc3-0xb811fcd4`; other config functions use same P. C. |
| Saved firmware page P=0x82000 | K4 boot copies original page zero here. No base-runtime call to the later getter proved. | K4 `setup.c:1095-1105`, `irq.c`, UAE_GET_ZEROPAGE. C source / U base consumer. |
| Dabblemem `[0x90000,0xa0000)` | Fixed U=P=0x90000; a separately named native/guest view. | `0xb8123078-0xb812308e`; size 64 KiB. Full handoff semantics U. |
| VGA/firmware holes `[0xa0000,0x100000)` | Runtime marks 0xa0000+0x20000 and 0xc0000+0x40000 as unavailable in its list. | `da_find_mem:0xb812058a-0xb8120604`. C. These are x86 low-memory holes, not the Amiga ROM view below. |
| Slow Mem `[0xc00000,0xd80000)` | Fixed U=P=12 MiB. | `0xb8122f63-0xb8122f74`; size 1.5 MiB. C. |
| Rom Area `[0xf10000,0x1000000)` | Fixed U=P=0xf10000; reserved by runtime bookkeeping. | `0xb8122ef2-0xb8122f0a`; size 960 KiB. This is the runtime's ROM-area backing, not proof that every byte is ROM or a host BIOS ROM. C. |

All four initial physical views request RW=3, SHARED|FIXED=0x11 through
`map_x86_mem_fn`. They use byte offsets in i386 old_mmap. The bank-registration
flag is 1. The barrier separates guest-addressable chip backing from shared
configuration/saved-firmware space (I purpose); it does not prevent other U
aliases to that backing.

Page zero is important twice: guest memory is mapped from U=0, and
`amithlon_addmem:0xb812b424,0xb812b464,0xb812b474` reads the big-endian ExecBase
pointer at U=4. TEST `amielf_x86.h:207-220` independently uses address 4 to call
Exec. Replacing only the RAM-range ioctl does not create these mappings.

K4 disables the original standalone page-zero bootmem reservation, saves its
firmware contents, then reserves free RAM for the emulator. The source's BIOS
fallback also omits the low RAM e820 entry. A `startblock==0` sentinel can omit
a zero-start reported interval at a gap. **Reservation, reported interval and
usable guest interval are therefore three distinct facts.** These defects are
preserved; no live machine map or guaranteed page-zero interval was invented.
Evidence: K4 `setup.c:773-774,1098-1105,1254-1284`.

## Physical pool, scratch allocation and guest Fast RAM

### Kernel ownership and reporting

K4 `setup_arch:1254-1284` walks unreserved PFNs below max_low_pfn after initial
kernel/boot allocations. It leaves `leavepages` pages at/above 16 MiB to Linux
(default 5120, 20 MiB), plus 512 free pages at/above 1 MiB (2 MiB), reserving the
remainder. Existing kernel/boot reservations are skipped. Consecutive ranges
are reported with **inclusive** PFN endpoints; up to 16 records are stored.
It is not a fixed contiguous 20 MiB Linux partition or a fixed guest-RAM size.

Later `free_initrd_mem` rounds start upward/end downward, converts historical K
addresses to P, appends `[startPFN,endPFN-1]`, and returns without giving those
pages to Linux. An empty/invalid interval is not validated by add_uae_block.
Range overflow silently drops records. Evidence: K4 `init.c:603-611`,
`irq.c:81-101,1440-1464`; [RAM classification](KERNEL_DELTA.md#ram).

This reservation also matters to **stock** Linux 2.4 mapping semantics:
`mm/memory.c:829-850`, `remap_pte_range`, installs a physical PTE only for an
invalid struct-page index or **PageReserved** backing. `remap_page_range` does
normal cache/TLB work. `drivers/char/mem.c:186-210` invokes it and sets
VM_RESERVED, optionally VM_IO. Thus the pool is both allocator isolation and
eligible physical backing; an arbitrary ordinary Linux RAM page is not an
equivalent historical `/dev/mem` mapping. This code was not an Amithlon patch.

2026-10-10 selected native-helper update: modern1149 verifies the owned helper
entry inside `10000000-13530000 rw-s /dev/mem`, without execute permission.
The original ELF has no GNU_STACK, and read-only1153/1156 traces confirm the
loader initially supplies READ_IMPLIES_EXEC. Original C-library startup then
successfully calls personality(0), clearing that flag. The final high guest-bank
old_mmap packet requests PROT3, SHARED|FIXED, identity VA=physical0x10000000,
length0x03530000; it succeeds with the observed nonexecutable VMA. Thus the
existing loader mechanism is insufficient after this runtime's startup reset.
The JIT cache separately enables execution and remains a distinct mapping.
No permissions are changed by the diagnostics. An explicit execution request
for validated reserved identity guest RAM was designed before implementation.
The userspace adaptation now passes23 owned profiles and original replay1159:
the unchanged native helper executes, six Linux-bracketed waits complete, and
cleanup/Shell0 are observed. Packet/argument-register preservation, shared alias
coherency, final reserved page, mapping lifetime after close and later mprotect
downgrade are checked by owned clients. Ten nonmatch pairs retain native
permissions/errors. No kernel page-table or global personality policy changes;
low-bank/helper generality remains unverified.
Implemented capability and limits.
Measured request sequence,
scoped adaptation design.

With K4's NOHIGHMEM config, `MAXMEM=1 GiB-128 MiB=896 MiB`; `find_max_low_pfn`
caps the pool scan at that limit. This is a bound on this configuration's
physical lowmem scan, not 896 MiB of guaranteed guest RAM or a restriction on
every later release. The original ISO kernel's exact compiled config has not
been established from its image. Evidence: K4 `page.h:88,131-132`,
`setup.c:930,958-1011` and `.config:63-66`.

### Runtime scratch allocation

`da_find_mem` queries range count/start/end, converts PFNs into 4 KiB byte
ranges and constructs a `used_mem` list including holes, VGA/firmware regions
and an upper sentinel. `hi_malloc` searches fitting holes above 16 MiB and
records a selected allocation in that list. It maps its selected physical start
with the **same address as a nonfixed hint**; it stores the returned pointer.
No equality check between the hint and returned VA was found in this path.
Evidence: da_find_mem,
`hi_malloc:0xb81207f0-0xb81208b6`.

The eight calls in `init_native_mem_fn` consume code cache, optional log FIFO,
instruction properties, CPU/compiled-function tables, cache tags and block list.
Their labels are preserved in allocation-labels.json.
These are emulator-owned scratch regions, **not** the guest Fast RAM allocator.
`reserve_mem` only inserts another used_mem record; it is not an OS allocator
or kernel physical reservation. `da_check_mem` is a return-only function in
this BIN. Evidence: `reserve_mem:0xb812c610-0xb812c65f`, `da_check_mem:0xb812c660`.

### Guest RAM registration: identity becomes explicit

The externally visible guest-memory handoff is
`amithlon_addmem:0xb812b210-0xb812b4ac`.
It finds remaining gaps in used_mem, excludes the interval
`[0xbf0000,0x1000000)`, rounds base up and size down to **64 KiB**, then:

1. At `0xb812b3c8-0xb812b3d5`, calls `map_x86_mem(physical_base,size,base,1)`
   with **physical_base=base**. This is a fixed U=P mapping.
2. Chooses names `amithlon chipram` for the low path and `amithlon fastram`
   above 16 MiB, raw attributes 0x303 / 0x105 and priorities -5 / 40.
3. Reads ExecBase at address 4, subtracts **618**, and calls the supplied
   `call68k` trampoline with size/attributes/base/name. TEST's public
   `AddMemList` wrapper uses exactly this -618 vector and parameter convention.
   The registered guest base is the **same mapped base**.

This establishes **G=U=P for the valid registered intervals**, without assuming
that every bank or scratch allocation has this property. The guest range
addresses/sizes are selected from boot-dependent remaining RAM, not a fixed
Fast RAM base in a conventional Amiga diagram. `wrapper_aam` preserves guest
register state around this handoff; its body is an interface excerpt only.

## PCI MMIO, framebuffer and DMA

K4 `pci_fixup_uae` finds a common 32-bit offset putting selected memory resources
in **[0x50000000,0xb0000000)**, rewrites BARs/ROMs and bridge windows, and adjusts
screen_info.lfb_base. I/O-port resources are not moved. It retries without
endpoint ROMs or panics if placement fails. This is relocation of historical
machine resources, not a Linux process-memory mapping.
Evidence: K4 `drivers/pci/pci.c:2144-2340`,
[PCILAYOUT classification](KERNEL_DELTA.md#pcilayout).

Runtime mapping is a separate step: `/tmp/direct_access` parsed records drive
MAP_SHARED|MAP_FIXED views; `make_fb_mapped` maps framebuffer smem_start with
the same numerical U and P. The public BT848 code casts `pci_get_base_start`
directly to a register pointer and accesses offsets within it. Therefore
resource-reporting and MMIO mapping must describe the **same compatibility
address**. Returning a modern host BAR at an unrepresentable address cannot
satisfy this consumer. Exact direct-access producers and every alias remain U.
Evidence: `direct_access_install:0xb81232b3-0xb81233ab`,
`make_fb_mapped:0xb8130500-0xb8130514`, TEST `bt848.c:191-214,371 onward`.

### Positive DMA evidence

TEST `bt848.c`, `setupBt848`, contains these observable address dependencies:

| Consumer evidence | Address programmed / access | Implication |
| --- | --- | --- |
| Lines 198-207 | `pci_get_base_start(handle,0,0)` cast to CPU pointer | Guest-accessible BAR address is a dereferenceable guest/native MMIO address. C. |
| Lines 280,443 | Static `risccode` array pointer written to the device's program address register with swap32 | Device reads guest-resident descriptors at a pointer-valued DMA address. C programming / I DMA intent. |
| Lines 458-474 | Screen pointer + pitch/row offsets placed in capture descriptors with swap32 | Device writes pixels using the guest screen address. Video-memory/DMA reachability must be accounted for. C. |
| Lines 477-478 | Jump descriptor contains the risccode pointer | Descriptor control flow also embeds an address, not just payload data. C. |
| Lines 494-497 | Sets bits explicitly commented as Activate DMA and Start capture | This is a DMA consumer example, not merely a PCI diagnostic. C. |

There is no Linux DMA-map request or pointer→physical conversion between these
steps in this public example. TEST `amielf_x86.h:355-358` exposes guest
CachePreDMA/PostDMA wrappers, but BT848 does not use them. Static code proves
the assumption, not successful operation on a particular machine or that every
Amiga driver uses it. The descriptor array is guest-program storage, not BIN's
ELF data segment; its actual guest load/allocation location is U.

For modern backing, preserving **G=U** does not preserve **D=P_host**. CPU VMA
mapping cannot translate descriptor operands for a device. A device emulator,
or an explicitly owned IOMMU domain with a suitable **D=G→P_host** mapping,
could reproduce this dependency (H). Mapping screen VRAM across PCI devices may
add peer-to-peer/topology restrictions; this example does not establish universal
support. A bounce copy alone does not change the addresses already embedded in
device descriptors. [Modern DMA semantics](https://docs.kernel.org/core-api/dma-api-howto.html).

Any real-device approach must keep backing stable through device access and
stop DMA before removing mappings. Modern user-page DMA uses the pinning APIs
and relevant lifetime rules; historical mlock of an unrelated watched page is
not a DMA pinning protocol. [User-page pinning](https://docs.kernel.org/core-api/pin_user_pages.html).
No IOMMU/passthrough configuration or memory pinning was performed here.

## Faults, protections and JIT memory

### Watched page: a control event, not extra guest RAM

`init_native_mem_fn:0xb8123113-0xb8123132` allocates a shared anonymous 4 KiB RW
page, stores specflags_magic and mlocks it. `da_init_segvhack` registers address
**specflags_magic+4**, nonzero handler gate and current task through SET_FPF.
`da_set_special_fn` changes the **whole page** to PROT_NONE; unset restores RW.
Those mprotect calls are ordinary VM operations, not custom PTE ioctls.

```mermaid
sequenceDiagram
    participant R as i386 runtime
    participant M as Linux VM
    participant F as historical FPF hook
    R->>M: mmap shared anonymous page; mlock
    R->>F: register watched U=page+4, calling task, enable gate
    R->>M: mprotect page PROT_NONE
    R->>M: instruction touches watched address
    M->>F: do_page_fault before normal VMA handling
    F->>F: match task and address; save EIP
    F->>F: read little-endian u32 at old EIP+6
    F-->>R: replace saved EIP; return handled
    Note over R,M: Page remains protected until runtime restores RW
```

K4 `fault.c:129-160` calls `uae_handle_fault` before normal fault handling.
`irq.c:108-125` overwrites error_code with 5, matches task/address/enable,
copies the destination from **EIP+6**, and changes saved EIP. It does not invoke
the supplied handler or change the mapping. Copy failure falls through.
Registration is global, overwritten by another registration and lacks task-exit
cleanup. Sharing VM via clone does not share current task identity. Source
protection tests cannot be interpreted as meaningful access-type filtering.

The complete generating instruction set and timing are U. A replacement must
preserve the supplied context, actual watched address and return EIP, or prove
an observable equivalent. A VMA-backed ordinary fault handler or userfaultfd
cannot simply be assumed to implement this **saved-instruction-pointer change**.
This phase does not prove that a modern core patch is necessary, or that a module
can safely insert a global x86 fault hook.

### Ordinary SIGSEGV and high-window anonymous pages

The runtime installs `vec` through `__bsd_signal(SIGSEGV,vec)` at **0xb81164ef**.
At entry, vec pushes four registers and allocates 40 bytes; saved EIP/CR2 reads
at current ESP+0x78/+0x94 match the historical signal-frame prefix plus
sigcontext offsets **56/84**. The i386 compiler probe
verifies sigcontext size 88. This is a separate path from FPF.

At `vec:0xb80f58d7-0xb80f5907`, an ordinary fault in
**0xb0000000,0xc0000000)** is rounded down with `&0xfffff000` and mapped as a
4 KiB PRIVATE|FIXED|ANONYMOUS RW page (flags 0x32). This creates ordinary
anonymous backing, not an identity physical RAM view. The range check uses
32-bit unsigned wrap of address+0x50000000. Its purpose is high-window demand
allocation (I); full path selection and behavior on mmap failure are untested.

### Execute permissions and self-modifying code

`alloc_cache_fn:0xb811bede-0xb811beea` explicitly mprotects the hi_malloc code
cache RWX=7. IRQ/timer callbacks also execute a six-byte indirect jump at
**0xb819df6c inside the RW ELF segment**, confirmed in
[signal-handler-data.txt.
vec contains writes to a fault-site instruction address (`0xb80f5291` onward);
which mapped regions those sites occupy in practice remains U. Code cache and
executable data are different permission requirements.

No dedicated Amithlon syscall for instruction-cache/TLB flush, replacement page
table format or guest MMU API was identified. Stock physical mapping and
mprotect perform normal Linux VM work. Standard VM APIs must retain translation
and TLB consistency; source coherence assumptions do not justify copying PTEs
or adding unexplained flush hooks. [Linux cache/TLB contract](https://docs.kernel.org/core-api/cachetlb.html).
Cross-thread JIT publication, concurrent code modification and SMP timing still
need experiments; K4's provided config is UP. Guest 68k MMU translation behavior
has not been specified by these external memory interfaces.

Historical `/dev/mem` uses MTRR/CPU checks and O_SYNC to select noncached access;
the observed control mappings open O_RDWR. This does not establish one cache
type for all MMIO and RAM. Modern mappings must keep RAM/VRAM/register cache
types and aliases consistent. [x86 PAT mapping rules](https://docs.kernel.org/arch/x86/pat.html).

## Linux 7.x compatibility assessment

This is a source-based constraints table, **not a modern boot result**. The
reference version is verified by the upstream
[v7.0 Makefile](https://raw.githubusercontent.com/torvalds/linux/v7.0/Makefile).

| Historical assumption | Linux 7.0 source evidence | Assessment / investigation needed |
| --- | --- | --- |
| Execute i386 ELF32 with 32-bit pointers/syscalls | `CONFIG_IA32_EMULATION` supports legacy programs, selects COMPAT_OLD_SIGACTION; can be disabled by default. [x86 Kconfig](https://raw.githubusercontent.com/torvalds/linux/v7.0/arch/x86/Kconfig). | **Feasible candidate**, configuration-dependent. Native ELF64/x32 execution does not substitute for this binary's i386 ABI. No host setting was changed. |
| Historical user limit 0xc0000000 and high mmap base 0xb0000000 | IA32_PAGE_OFFSET is 0xffffe000 unless ADDR_LIMIT_3GB is set. Default mmap uses top-down layout/stack gap/randomization; legacy base differs. [page_64_types.h](https://raw.githubusercontent.com/torvalds/linux/v7.0/arch/x86/include/asm/page_64_types.h), [mmap.c](https://raw.githubusercontent.com/torvalds/linux/v7.0/arch/x86/mm/mmap.c). | **Not reproduced by IA32 alone.** Personality/launcher and selected allocation policy need validation. `legacy_va_layout` alone does not restore the patched 0xb0000000 base. Preserve per-process requirements without shifting the whole host layout. |
| Fixed writable address zero | Low mappings are governed by mmap_min_addr/security policy. [VM sysctl documentation](https://docs.kernel.org/admin-guide/sysctl/vm.html). | **Policy conflict if denied**, not an architectural impossibility. A private guest/compatibility environment needs U=0 support; do not make host physical page zero guest-owned. |
| Read/write host RAM through unrestricted `/dev/mem` | `mmap_mem_prepare` validates range/protection; open requires CAP_SYS_RAWIO and lockdown check. Strict x86 devmem rejects system RAM above 1 MiB. [mem.c](https://raw.githubusercontent.com/torvalds/linux/v7.0/drivers/char/mem.c), [x86 init.c](https://raw.githubusercontent.com/torvalds/linux/v7.0/arch/x86/mm/init.c). | **Not a viable default host backing interface.** Managed memory must expose the compatibility offsets/aliases without arbitrary host RAM access. Root privilege does not erase all configuration/policy checks. |
| K=P+0xc0000000; handles fit in u32 | Modern kernel direct-map bases are high 64-bit addresses, with configurable layout. [x86-64 memory map](https://docs.kernel.org/arch/x86/x86_64/mm.html). | **Incompatible as host arithmetic/raw pointer exposure.** Fixed-width ABI values and validated opaque PCI handles are required. Guest code is not thereby entitled to read host kernel VAs. |
| RAM/MMIO addresses fit 32-bit old_mmap and PCI fields | BIN wrappers and probe establish u32 offsets/fields; modern host resources may be wider. | **Representable compatibility namespace required**. Backing can differ, but guest mappings, config-space BAR readback, resource APIs and DMA must agree. No blind pointer/resource truncation. |
| Execute RW data with no PT_GNU_STACK | v7.0 `elf_read_implies_exec` enables READ_IMPLIES_EXEC for IA32 with EXSTACK_DEFAULT; source documents read mappings becoming executable subject to noexec backing. [elf.h:239-263](https://raw.githubusercontent.com/torvalds/linux/v7.0/arch/x86/include/asm/elf.h). | **Existing compatibility mechanism**, not an automatic NX blocker. BIN has no GNU_STACK header. Verify loaded VMA permissions/LSM policy; retain explicit JIT RWX behavior separately. |
| vec's legacy i386 context offsets | v7.0 UAPI retains sigcontext_32 fields in the same layout, including ip/cr2. [sigcontext.h:185-217](https://raw.githubusercontent.com/torvalds/linux/v7.0/arch/x86/include/uapi/asm/sigcontext.h). | **Strong compatibility candidate**, not proven breakage. Full modern frame construction/return path was not retrieved or boot-tested; verify prefix, flags, FPU state and sigreturn. Native 64-bit signal context is different. |
| Device receives pointer-valued guest DMA address | Modern DMA distinguishes device address from CPU VA/PA. [DMA guide](https://docs.kernel.org/core-api/dma-api-howto.html). | **Host CPU identity mapping is insufficient.** Use an owned translated device view or emulated device path if required; simple privileged mmap does not solve it. |
| Physical backing stays stable because reserved pages never return to buddy allocator | Modern DMA pinning and mapping lifetimes require explicit ownership. [pin_user_pages](https://docs.kernel.org/core-api/pin_user_pages.html). | **Must reimplement lifetime**, including clone/restart and device cleanup. Historical watched-page mlock says nothing about other guest DMA pages. |
| MMIO/RAM cache aliases and protection changes can use old internals | Modern PAT and VM rules maintain cache types/TLB consistency. [PAT](https://docs.kernel.org/arch/x86/pat.html), [cache/TLB](https://docs.kernel.org/core-api/cachetlb.html). | **Use native VM/device APIs** with intentional cache types. No general page-table forward port is evidenced. |

These comparisons distinguish **architecture mismatch** (native ELF64 pointers,
host kernel VAs), **environment mismatch** (layout, policies, RAM ownership),
and **potentially retained ABI** (i386 signals, legacy execute treatment).
None by itself demonstrates complete unmodified-runtime compatibility.

### Later empirical Linux 7.2.7 checks

Modern VM experiments now complement this source analysis.
A separately authored ELF32 at `0xb8048000` passes old_mmap, fixed page-zero
read/write, fixed PROT_NONE `0xb0000000` placement, execution from an RW anonymous
mapping, selected legacy/RT SIG32 context and sigreturn checks, and a pre-exec
`PER_LINUX32|ADDR_LIMIT_3GB` layout check. Every allocator and complete XSAVE state remain untested. A later separate
FPF shim experiment tests selected GP/flags/x87/SSE
context successfully, but fails blocked-SIGSEGV mask/action preservation.

The unchanged runtime advances beyond two previously denied `/dev/mem` mappings
when native boot reservations protect physical `0xc00000..0xd80000` and
`0xf00000..0x1000000`. Syscall payloads prove these offsets and lengths. Those
early calls request user address zero, so they do not prove the later identity
layout or reproduce all memory-bank semantics. Later
range-module experiments report an explicitly reserved
64 MiB pool at physical 256 MiB. The original runtime reads its PFNs and maps
8 MiB code cache at U=P=0x13800000, additional scratch regions, and the initial
ROM/slow/chip/dabble identity views. These later mappings narrow the early
alias question but do not establish all guest bank or DMA semantics.
The code-cache RWX mprotect succeeds; generated-code execution there remains
unproven. No modern AmigaOS boot is claimed. Native reservations are promising for
an isolated VM experiment; they do not make arbitrary host RAM a safe backing
interface or resolve device DMA ownership.

Reserving the entire low region causes a real-mode trampoline allocation panic.
Narrow reservations of chip, shared-config and dabble regions boot successfully,
leaving the intervening Linux memory gap available. Do not assume all low
physical memory belongs to AmigaOS merely because its address fits in 32 bits.
Run 040 reaches SET_FPF with watched address 0xb7f54004 and gate 1; ENOSYS causes
an immediate abort. Thus the redirect must use its registration address, not
hardcode historical 0xb0000004. The separate ptrace FPF tests exercise four
redirects but expose a blocked-signal semantic mismatch. Runtime run 047 passes
registration through that shim, then reset requests a zero-length mapping and
aborts; no runtime fault redirect is measured there. Complete FPF semantics,
startup memory initialization and low-memory/cache alias lifetimes remain unresolved.

## Requirements for the next design phase

The minimal memory-facing compatibility contract must account for:

1. A 32-bit guest/native address namespace with fixed low views, registered
   G=U RAM and a deliberately controlled allocation window.
2. Stable compatibility physical-offset ranges with coherent aliases, shared
   configuration P=0x81000 and clear ownership through restarts/task lifetime.
3. Separately owned scratch/code-cache mappings, JIT RWX and executable data
   callbacks, using the historical ELF compatibility behavior when verified.
4. The FPF saved-EIP protocol and ordinary legacy SIGSEGV frame behavior as
   distinct mechanisms, with measured latency and context preservation.
5. Consistent PCI BAR/resource/framebuffer addresses and **device DMA address
   translation/lifetime**, including pointer-valued descriptors where supported.
6. Modern VM/cache/TLB/device APIs; no relocation of all host PCI BARs or exposure
   of host kernel pointers is justified by the historical equality model.

An isolated x86 guest can make P denote guest-machine physical backing while
its host uses unrelated RAM; a native compatibility layer could instead expose
synthetic offsets and preserve G=U. Both are **hypotheses for Phase 5**. A VM
hosting only the unmodified old kernel is a historical validation environment,
not the completed Linux 7.x modernization objective.

### Remaining uncertainties and discriminating experiments

| Unknown | Evidence to obtain / test after historical build preparation |
| --- | --- |
| Actual guest Fast RAM intervals, exclusions and lowmap ownership | Capture boot RAM/PFN reports, process maps and guest Exec memory lists for both usable initrds; compare with static AddMemList sequence. |
| Whether any scratch allocation must also retain physical identity | Record requested/returned VA/offset tuples and helper uses. A moved code-cache allocation does not prove all guest DMA is relocatable. |
| Every producer of `/tmp/direct_access`, and all guest/device banks | Trace record production and mapping on an isolated historical boot. Validate shared aliases and guest native module addresses. |
| DMA outside the public BT848 example and actual capture placement | Inspect supplied native driver contracts; observe descriptor/register addresses and backing with a device model. Include framebuffer/device-to-device access; do not enable raw host-device DMA to learn the contract. |
| Complete FPF instruction formats, errno/races, task owner lifetime | Trace fault address, EIP+6 destination, old/new register state and protection transitions. Distinguish fast hook from ordinary vec delivery. |
| Modern i386 frame/execute/layout conformance | Selected checks pass in Linux 7.2.7; extend to FPU state, all required frame/context fields and real runtime handlers. Current tests and their limits are in MODERN_VM. |
| Guest MMU assumptions, JIT publication/coherence and SMP | Observe externally visible memory/fault paths and generated-code publication without reconstructing proprietary source. Test scheduling/migration separately from UP baseline. |

## Subsequent measured modern framebuffer boundary

The native graphics experiment distinguishes
address spaces concretely. Linux 7.2.7 Bochs DRM owns QEMU VRAM, while its
fbdev client exposes a mapped shmem pixel buffer and reports smem_start=0.
That scalar does not denote the pixel buffer's machine physical backing.
Original runtime run 067 consumes it and attempts identity mapping
`U=G=P=0`, length 0x3e8000, through /dev/mem; Linux returns EPERM because the
request includes Linux-owned low RAM. Native fb-fd mmap succeeds independently.
Changing physical reservations cannot establish an alias to this native buffer.

A proposed translator must preserve the Amiga-visible/emulator aperture while
mapping native framebuffer-fd backing there. Its namespace token is separate
from host/guest physical RAM; it must not collide with guest chip memory at
zero, JIT/scratch regions or Linux-owned RAM. The subsequent opt-in prototype
advertises token 0x60000000 in the historical device window and redirects
eligible old_mmap calls into native fb-fd mmap2. Independent run 085 validates
pixel aliases and offset-page mappings without changing instruction or mmap
argument-array bytes. Run 081 reveals the runtime already maps
0x50000000,0xb0000000) as a /dev/mem identity view. The translator allows slice
replacement only when VMA permissions, offset and live map_files device identity
prove that backing. Anonymous and existing framebuffer mappings remain
collisions. The test recreates this whole view, closes its original fd and
passes replacement, bounds, permission and fork/close checks.
[Exact contract and evidence.
Later DMA, pan/mode and rendering remain unknown. No new historical assumption
is inferred from the native driver's zero metadata.

## Reproduce and validate this analysis

After Phase 3 extraction and inspection:

```sh
python3 scripts/inspect_memory.py
```

The script verifies the runtime hash, records 93 memory-related direct call
sites, extracts eight memory/interface excerpts, decodes **four** literal
initial mappings and records 16 source/input hashes. It executes only local
inspection tooling. The ranges and ELF extents were checked arithmetically;
no claimed boot-map snapshot was fabricated. Failures, retrieval limits and
scope are recorded in VALIDATION.md.

Phase 5 should evaluate module, small core patch, userspace shim and VMM
approaches against this contract. Historical build preparation still precedes
implementation. No modern architecture was selected or implemented in Phase 4.

## Subsequent coherent range reporting, 2026-10-06

Read-only snapshots 157 confirm that the prototype's single high-pool report
produces overlapping low Linux/fixed-bank exclusions. A separate opt-in
four-bank report of already reserved backing passes native64/IA32 tests,
missing slow/ROM reservation negatives and the one-pool default regression.
Replay 166 has an ordered, nonoverlapping exclusion list and successfully
maps both the low bank and high bank 0x10000000,0x13530000), leaving Linux
System RAM excluded. It records 242 FPF redirects and advances into native
interface lookup before the observer stop budget. This supersedes the earlier
second-RAM abort as the current integration boundary; full FPF, timing and
modern guest boot remain unproven.
[Exact investigation, implementation and evidence.

## Subsequent native storage fault

Replay 178 again maps both banks, then faults at Linux userspace VA
0xe80a0010 in the original libc memchr at 0xb814e330. This is an observed
native data-pointer fault, not a new physical memory reservation or identity
mapping request. Its source value remains unknown; missing legacy storage-proc
input followed by unchecked fgets is a strong causal hypothesis. Do not
allocate/map this address to conceal the failure. Guarded reads and FPF
instruction inspection continue without instruction-read failures.
Exact evidence and confidence.

The guarded userspace filesystem view in replay 192 now supplies legacy EOF
and advances into later original image reads without that native-text fault.
No allocation of the bad pointer or guest/kernel memory permission change was
needed. This supports investigating missing input semantics before changing
memory ownership. It is bounded continuation, not full memory/FPF conformance.
Counterfactual and limits.

Native framebuffer memory readback alone did not initially prove scanout:
public 194 painted/restored a native buffer while QMP still showed firmware
text. Native pan-display in 210 activates that buffer and verifies every
pixel on the actual QEMU surface. Replays 195/208 show the same reset
diagnostics, without a new physical framebuffer reservation or graphics core
hook. The existing synthetic aperture remains a process namespace translated
to native fb-fd backing, not a claimed machine-physical address. General
mode/format/console ownership and guest boot remain separate requirements.
Measured display/memory distinction.

## Observed worker MM sharing

Replay 234 confirms a raw IA32 clone request with flags 0xb00. Parent and
worker require shared Linux userspace mappings, but copied descriptor tables
and distinct task identities; their stacks are different addresses within
the same MM. Historical FPF registration compares the exact task, not the
shared MM. Keep this distinction when designing alias/mmap/close/exec
lifetimes. The current supervisor still rejects the event; no shared-worker
adapter or complete modern guest boot is established.
Evidence, resource diagram and required public tests.

Public reference 236 now verifies actual shared map/unmap visibility and
copied-FD/shared-open-file offsets for clone 0xb00. In 241 a framebuffer VMA
created by the worker is visible to the parent, which rejects its occupied
destination; worker close/replacement preserves the parent's descriptor and
native alias. RAM variant 245 passes mapping/backing/close/replacement/unload
tests with the same shared MM. Supervisor support copies per-task cached
descriptor namespaces and preserves task-specific FPF ownership (238).
These ordered VM tests do not make proc VMA inspection plus fixed mapping
atomic against another task. Evidence and scope.

Replay 254 renders a Workbench-screen raster, then requests a second mapping
of the full synthetic FB aperture `0x60000000,0x603e8000)`. The guard sees an
overlap of exactly that extent and returns EBUSY; map_x86_mem_fn's line-3347
failure path is strongly implicated. An earlier translation mapped that same
range successfully, but reduced logging cannot prove the later overlapping
VMA retains the same backing. A live backing/offset/protection snapshot is
required before narrow repeated-mapping support. The synthetic aperture
remains a userspace namespace, not a physical reservation. [Boundary evidence.


## Confirmed native framebuffer replacement, 2026-10-06

261's live snapshot confirms one rw-s /dev/fb0 VMA spanning the entire
synthetic aperture 0x60000000,0x603e8000), native offset zero, with the same
character-device node as the cached framebuffer descriptor. This is a Linux
userspace alias of native framebuffer memory, not a newly reserved physical
range or a guest-wide address-space requirement. The original runtime repeats
a full fixed/shared writable mapping of that aperture. Historical MAP_FIXED
unmaps prior mappings; independent native tests demonstrate replacement and
pixel preservation on modern Linux.

The opt-in userspace profile requires one exact-extent rw-s VMA, matching
native file offset and device/inode/rdev identity. It uses existing native
mmap2 and preserves the historical request packet/registers. Partial/multiple
VMAs, different backing/protection and unaligned lengths remain unsupported.
Proc inspection followed by MAP_FIXED is non-atomic across shared-MM workers;
ordered tests do not prove general concurrent replacement or hot-unplug safety.
Runtime 270/274 succeeds at the measured replacement, then 274 renders a
CD-device requester. Full startup/timing/input remain unverified.
[Memory evidence, public references and concurrency limits.

## Direct shared-MM storage-worker evidence, 2026-10-07

Original replay 335 confirms KCMP_VM=0 between the SG worker and its parent,
alongside KCMP_FILE=0 and distinct descriptor tables. The worker's SG header
pointer is in their shared process address space; sharing the MM does not
make it valid in a separate broker's address space. A broker needs explicit
header/nested-buffer translation and completion writeback, including reserved
PFN-backed guest buffers. Linux file-object identity, descriptor-table identity,
MM identity and credential-object identity are separate properties. Matching
root UID/GID/capability snapshots do not satisfy the native SG real_cred
pointer check. These findings support one native-session owner with a queue
bridge; they do not change the five address-space categories or prove guest
CD data mappings. Evidence and design gate.

## Observed storage buffer classes, 2026-10-07

Complete read-only replay 365 distinguishes command, transfer and sense pointers.
The parent CDB is in the first reserved guest bank's shared /dev/amithlon_ram
mapping; its output is anonymous Linux memory. The worker CDB is in shared
/dev/mem guest RAM at the high bank, and its INQUIRY output is in the reserved
0x00c00000..0x00d80000 bank. Its 128-byte sense buffer is anonymous Linux memory.
These are current comparison-VM mappings, not required universal addresses or
evidence of host-physical identity on a different machine.

```mermaid
flowchart LR
  guest[Amiga-visible guest RAM] --> low[Parent CDB: first reserved bank]
  guest --> high[Worker CDB: high reserved bank]
  guest --> data[Worker INQUIRY output: reserved low bank]
  process[Shared IA32 process MM] --> low
  process --> high
  process --> data
  process --> regular[Parent output and worker sense: anonymous Linux memory]
  process --> frontend[Required bounded copy frontend]
  frontend --> owner[Separate native-session owner and ordinary private buffers]
  owner --> sg[Unchanged native SG driver]
```

Process virtual addresses in the guest banks are not directly usable by a
separate owner. Read-only inspection uses the tested reserved-VMA fallback;
the public broker has not implemented completion writeback into these banks.
Ordinary process_vm copies, matching MM and VMA paths alone do not prove a
safe writable transfer or physical/DMA translation. Evaluate copy in the
issuing MM versus an explicitly owned alias, with protection/lifetime tests.
Exact mappings, bytes and remaining requirements.

## Public SG writeback and MM lifetime references, 2026-10-07

Public tests through 387 map three small reserved ranges with the same backing
classes as original replay 365. Native SG in a self-opened reference can read a
guest-backed CDB and return data to a writable guest-backed destination. A
separate owner can copy its result through proc/mem, while process_vm_writev
fails on those banks. This is observed behavior of the measured mappings,
not a promise for every PFN mapping or direct hardware/DMA access.

Default proc/mem access writes an anonymous RO page; the VM's explicit never
override policy instead rejects RO and NONE while retaining RW PFN access.
The private SG copy candidate checks this policy and a live self-test before
opening its task-MM descriptor. Role/size limits and exact copy results are
checked. Existing reserved-VMA read guards remain separate and read-only.

```mermaid
flowchart LR
  session[Authorized frontend task and SG session] --> handle[Retained original MM descriptor]
  owner[Native SG owner: private data buffer] --> copy[Bounded copy with never override policy]
  copy --> handle
  handle --> writable[Original MM: writable guest bank]
  handle -. rejected .-> protected[Original MM: RO or NONE]
  handle -. exec reference rejects .-> replacement[Same PID/address: new MM]
```

Public same-PID exec testing proves the old handle cannot read/write the new
MM at the same address; a separately opened handle reads the new baseline
unchanged. Exit and closed-handle cases also reject. Pending frontend requests
must retain original MM associations and must not silently reopen by PID.
Credential changes, PID reuse, partial-prefix copies and concurrent remapping
remain untested. Five address-space categories remain distinct: this copying
mechanism does not turn process virtual addresses into physical/DMA authority.
Exact suite and limitations.

## Joined copies and the separate PFN read check, 2026-10-07

Joined public run 397 copies real owner data into all three guest-bank backing
classes, including a 4 KiB ISO transfer across a page boundary, and copies
headers/sense into ordinary shared process memory. Two IA32 workers remain live
with two native requests outstanding. Protected output faults consume backend
completions; unreadable commands are rejected before submission after the
readability guard is added. MM/exit/close and exact header/sense regressions
pass through 402, including selected FPF with the never VM policy.

Failed 393 proves that raw proc/mem can read a NONE /dev/mem alias even under
never write-override policy. Thus write and read permission guarantees differ.
The current helper retains both maps and mem views, requiring stationary exec/
VMA state during capture and checked reads. A bounded readable-span check
rejects the fixture's NONE CDB, but is not atomic against concurrent mprotect,
remap or unmap. Full runtime integration must enforce mutation exclusion or
use a frontend performing user copies in the issuing kernel context. The
existing physical-resource read inspector remains unchanged and read-only;
none of these tests establish arbitrary physical/DMA mappings or safe
concurrent read access from a maps snapshot alone.
Exact copies, installed-kernel evidence and unresolved semantics.

## Caller-context SG copying, 2026-10-07

The separate module frontend now performs ordinary user copies in the issuing
MM instead of remote PFN .access with a maps check. Actual public ELF32/ELF64
calls copy into three reserved backing classes and reject RO output/NONE CDB
aliases without a proc/mem force_override parameter. A read-copy failure
consumes the completion; the final test checks the read destination header
stays unchanged when the data copy faults. This is not transactional copying
or proof against every concurrent VMA mutation.

The frontend file binds to its opening MM with mmgrab/mmdrop; this pins identity,
not user pages or a completed exec's old mappings. Exact shared-MM clones can
use duplicated/inherited file references; ordinary fork/exec read/write rejects
EXDEV, keeping old saved pointers out of the replacement MM. VFS final release
and generation-tagged backend responses supply separate file/session lifetimes.
No historical address or ABI constant is derived from these public fixtures.
Measured contract and limits.

## Pending SG ownership and no-copy teardown, 2026-10-07

Public original-profile tests validate low-bank CDB/anonymous parent data,
high-bank worker CDBs, low native guest-bank INQUIRY output and anonymous
128-byte sense. Module 404 stays unchanged. With native harvesting held, last
close of an accepted/unreaped request does not copy to saved guest pointers;
a new session in the same MM/buffers succeeds. SIGKILL of a native owner with
another unreaped request wakes a sleeping reader with EPIPE and preserves data,
sense and input header before final reference cleanup/module unload.

This is session/buffer-lifetime evidence, not proof of in-flight hardware DMA
cancellation. Empty-read signal tests exercise actual anonymous SG headers and
preserve them on EINTR/restart; they do not resolve blocked-SIGSEGV FPF behavior.
Cases, counters, native references and precise scope.


## Native watched-fault metadata and MM lifetime, 2026-10-07

The separate diagnostic observer now records the native process address/IP at
page_fault_user before forced signal handling. Public native64 code/handlers
above 4 GiB survive its fixed u64 wire; the watched address remains deliberately
u32. Public same-PID exec with identical IP, handler and watched virtual addresses
is excluded by referenced MM identity. Retaining the MM object uses mmgrab;
it does not preserve old MM users, mappings or protections across exec.
Public source/wire/lifetime evidence.

The unchanged original runtime's first 64 events in run 563 use Linux watched
VA `0xb7f29004`, IPs `0x13801de0` through `0x1393eda0`, and native SIGSEGV action
handler `0xb80f4e50`. The latter lies in the ELF32 RX LOAD beginning at
`0xb8048000` with memory size `0x140e60`; the IP interval lies inside the
previously observed reserved JIT mapping range. These are Linux process
virtual addresses. The entry records do not independently establish a machine
physical address, an Amiga-visible address or an identity relationship between
those address spaces. Raw flags/masks are signal metadata, not page protections.
ELF program headers,
bounded supervisor observation and its limits.

Shared-MM worker tasks do not inherit the diagnostic binding or historical
task-owned FPF registration. Public clone(0xb00) preserves ordinary nonowner
fault behavior while only the registered task's exact watched faults are
observed. Disabled registration, moved watched address and owner exit have
explicit clear/rebind tests. This establishes selected identity/lifetime cases,
not every SMP/exec/signal-writer race or full historical FPF semantics.

## IPC operand addresses are Linux VAs (2026-10-07)

Finalized trace 595 reads original worker six-byte SEMOP operands at syscall
entry using native process_vm_readv. Worker pointers are ordinary high IA32
process addresses near their stacks; the main task's measured post pointer is
`0xbff3b478`. The SEMGET wrapper's stack is `0x009efc3c`, but that call has no
user payload. These are observations within this run, not stable placement
requirements or machine physical addresses. No PFN fallback is used by the
IPC diagnostic. All measured post/decrement operands have index zero and
flags zero. Reused pointer/content equality at later checkpoints cannot prove
identity with an earlier syscall's kernel copy. This reinforces keeping native
SysV IPC rather than mapping semaphore IDs to Amiga or physical-memory ranges.
Entry/exit proof and omitted later invocations.

## Caller reads distinguish stack accessibility from execution (2026-10-08)

The IPC diagnostic verifies live high-address libc wrapper text and reads
ordinary high-address worker/post return words. Seven original SEMGET calls
execute successfully on the low-address stack, but process_vm_readv of their
candidate return words fails EFAULT. The observer deliberately has no physical
fallback; absence of a measured return address does not establish an invalid
runtime stack. Mapping flags and fallback eligibility are not inferred from
that error alone. Successful SEMOP caller associations require a measured
return word and matching direct CALL bytes, rather than a guessed low-memory
layout. Actual records and limits.

## Native fault counter domain (2026-10-08)

Aggregate observation tests task identity, original MM identity, exact watched
Linux user VA and user-mode fault entry. It reads the task's blocked mask under
the sighand lock before native signal forcing; it changes no page tables,
mappings, physical reservations, registers or signal state. Run 618 classifies
29,696 matching faults in closed bindings as unblocked, including omitted
payloads. This is not an assertion about all Amiga addresses, machine physical
memory, other tasks or the final unqueried binding. Omitted IP/error bits are
not inspected, so matching-address counts are not automatically historical
FPF-predicate or supervisor-redirect counts. Same-PID exec/new-MM exclusion
and fixed native64/IA32 wire layout retain public tests.
Counter semantics and unknown boundaries.


## Framed optical reply buffers,2026-10-10

The opt-in stream profile uses a bounded16384-byte data array in queued and
copied heap replies; its16624-byte private frame is sent with backend write,
not an ioctl-size field or a userspace pointer. Kernel copies the complete
frame before queue publication. The owned IA32 fixture maps/saves/restores
five20480-byte pages per reserved command/data region to fit guarded16386 data;
these existing reserved regions already have sufficient capacity. This changes
test-buffer coverage, not runtime page tables, Amiga addresses, physical/DMA
address meanings or memory reservations. Runtime1056 changes only module/owner.
The separate guest file fixture uses public Exec AllocMem26802 with ordinary
Amiga-visible memory and checks26785 logical bytes. Native14-sector allocation,
8+6 transfer lengths and guest logical length are separate quantities.
Protocol/owned fault checks,
implementation,
guest allocation/guards.


## Native persistent carrier, 2026-10-10

The native reference stores a regular9MiB image in ext4 and bind-mounts its
inode over the historical pathname. It leaves the original initramfs member
under that bind mount and compares all bytes before/after reference writes.
The bind changes pathname resolution, not process virtual addresses, Amiga
addresses, physical reservations or the guest RAM mapper. Ordinary kernel
page-cache and native block-driver machinery service this reference; no new
DMA ABI or page-table manipulation is introduced.

```mermaid
flowchart LR
  P[Owned IA32 process] --> F[Regular file and Linux page cache]
  F --> E[ext4 on native virtio-blk]
  E --> V[QEMU virtual block device]
  V --> O[Owned qcow2 overlay]
  O --> B[Immutable ext4 base file]
```

Explicit owned fsync and clean unmount are followed by complete reads in a
fresh VM. This demonstrates the native reference storage lifetime, not
original-runtime or AmigaDOS cache behavior. The native-only reference does not run the proprietary runtime; subsequent
1087 integration is documented below. Evidence and limits.

## Original-runtime carrier lifetime, 2026-10-10

Runtime1087 now uses a bind-mounted ext4 regular file through its existing
IA32 write ABI. The9MiB file's byte offsets identify FFS blocks; they are not
Amiga-visible pointers, emulator virtual addresses or machine physical addresses.
The new virtio device uses native Linux driver/DMA handling. No Amiga RAM-bank,
page-table, JIT mapping, physical reservation or kernel/user split changes.
The native wrapper's guarded8192-byte comparison arrays exist only in its
native64 process before the saved bootstrap executes.

The owned monitor fsyncs its own descriptor, then freezes the carrier filesystem.
QMP pauses the VM only after that successful receipt. This bounds Linux filesystem
writers and retains a verified disk artifact; it does not flush every AmigaOS
cache or preserve the emulated process memory across boots. Fresh1089 starts a
new emulator and reads the marker visibly, but its initramfs disk also contains
the marker. Fresh1092 instead keeps the original marker-free fallback and reads
the exact marker from the retained carrier. Its private expected-block file
changes only the native comparison buffer before bootstrap execution; no guest
RAM-bank or physical-address semantics change.
Lifetime evidence,
source control.

## Separate open-prototype shared data window,2026-10-10

Replacement reference1098/1101/1104 uses guest-visible0x10000000–0x1000ffff
as both a banked68020 data window and identical native ELF32 virtual addresses.
Ordinary anonymous userspace mmap supplies its backing physical pages; those
physical addresses are neither specified nor passed to the helper. Native64
Linux kernel addresses and original-runtime physical RAM reservations are
unrelated to this separate process. Other1MiB guest code/stack RAM stays banked
at a different native address. Only the selected integer-buffer pointer contract
is verified, not identity mapping all guest memory or sharing different processes.
No kernel patch, module or VA0 mapping is introduced.
Layout, guards, full-byte controls and limits.

## Loaded prototype buffer lifetime, 2026-10-10

The separate loaded-buffer gate now exercises the same 64KiB bank with an
ET_REL-loaded helper. Four actual guest/native calls verify all 256 captured
bytes and final native bytes. Loader mappings and borrowed native entry lifetime
remain distinct from the bank: backing is pinned while registered, active close/
bank detach are refused, idle close removes the final entry page and stale calls
are rejected. Empty excluded LLVM metadata is accepted only by a separate
loader derivative and has no allocated mapping payload. No original-runtime
physical reservation, page-fault behavior or hardware DMA changes.
Results, measured rejection and limits.

## Observed historical initrd framing sensitivity,2026-10-10

Failed1164/062 and successful1165/064 decompress to the same image. The latter
adds1054 gzip FEXTRA bytes, matching the previously working4919677-byte compressed
length and ISO extents. This crosses one4KiB size boundary. K0 setup.c:963–972
reserves INITRD_START/SIZE and init.c:574–582 hands rounded initrd pages to UAE,
so framing can affect physical pool geometry. The successful replay's complete
runtime VMA chains are recorded, but no corresponding failed map capture exists.
Read-only sampling and generated ISO metadata also differ. Treat exact failure
causality as unknown; do not require arbitrary compressed-initrd sizes as a
modern ABI contract or change modern explicit reservations on this evidence.
Construction, checked maps and limits.
