# Amithlon kernel/runtime ABI investigation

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

Modern replay1187 now passes the byte-identical historical bridgeprobe with
the supplied original mixedmode.elf. Public ELF loading/lookup,32 callbacks
with zero D0/D1/A0/A1, D7/A3 preservation and100 exact nested callback levels
complete with Shell0. Actual imports are call68k, write_log and time. Original
runtime/modules remain unchanged; only the copied guest disk adds fixtures.
This verifies selected nested callback compatibility, not full context/FPU/task
preservation or unloading. Result and limits.

Startup-frequency replay1185 now records the actual IA32 read3 bytes delivered
from `/proc/cpuinfo` to the unchanged original runtime. Two1072-byte streams,
each with EOF and successful close, contain2993.446MHz, matching initial Linux
calibration rather than the same boot's refined2998.269MHz. Owned controls and
default/archive identity pass; Workbench remains visible. This confirms the
external input, not effective subsequent conversion or clock causality. No
frequency substitution or production timer change is applied. Timing stays open
while the subsequent functional gate above replays the historical callback fixture.
Diagnostic evidence and limits,
next callback design.

The owned40-byte native counter helper executes through the unchanged original
runtime's public resolver/object/regparm path on historical2.4.12-ac1 and
modern7.2.7. Historical067 and modern1180 pass selected argument controls,
guarded reads, six waits, cleanup/status0 and complete numbered548-byte exports.
This confirms selected helper integration, not full timing/calibration parity.
Earlier modern console capture failures remain preserved. Measured discrepancy
direction varies across the retained tests; no fixed correction or production
ABI change is justified. The startup input observation above follows this
counter checkpoint; it adds no new kernel ABI.
Complete evidence and limits,
next diagnostic design.

A separate owned native-helper test protocol now reads realtime and bounded
TSC samples with explicit CPUID ordering. Its40-byte regparm(3) contract is
our test ABI, not a historical Amithlon interface. Direct GCC/Clang IA32 gates
validate selected buffer/error/register semantics; loading in the proprietary
runtime and historical execution subsequently pass the selected integration
controls described above. No production ABI or timer behavior is changed.
Counter helper evidence and limitations.

The owned native clock helper now also has a full30-second reference on both
original2.4.12-ac1 and Linux7.2.7. Complete356-byte records, raw statuses, guards,
cleanup and both Shell returns validate. Modern waits occupy30.213990–30.227924
Linux seconds for30-second Amiga requests and sampled clock residual increases
by0.865213s across125.018175s; historical behavior differs. This is a measured
profile discrepancy, not an ABI rate requirement or isolated kernel cause.
The helper remains byte-identical and the original runtime is unchanged. No
clock correction is implemented. Counter conversion and delivery remain
separate hypotheses requiring measurement.
Complete evidence and limitations,
owned counter-domain design.

The public native ELF helper path now has a bounded original-runtime reference:
an owned import-free ELF32/i386 object reads Linux gettimeofday78 into a guarded
big-endian guest buffer on historical2.4.12-ac1. The same machine code with an
allocated GNU property note returns a null object from open_elf; explicitly
omitting that generated note is sufficient for this object to load. This is an
observed format constraint, not a recovered general ELF rejection rule.
The identical helper on Linux7.2.7 triggers SIGSEGV/SEGV_ACCERR at low
EIP=fault-address0x102e54f4 during test startup. Replay1149 verifies its exact
owned helper-entry bytes in a nonexecutable shared RW guest-memory mapping.
Traces1153/1156 confirm original startup clears READ_IMPLIES_EXEC through
personality(0); the complete high guest-bank old_mmap request uses PROT3 and
SHARED|FIXED, returns the identity address and installs `rw-s /dev/mem`.
Executable native code in guest RAM is thus a verified observable dependency
for this helper. It does not depend on an Amithlon-specific mem.c patch.
The explicit permission adaptation now passes its owned gate and original-runtime
replay1159. The unchanged regparm(3) ELF32 helper executes its argument controls
and raw IA32 gettimeofday78 into the guarded big-endian buffer; six paired waits
complete with cleanup and Shell0. This verifies that selected native execution
path, not general helper banks, imports/relocations or timer/calendar accuracy.
Selected implementation and tests.
Request and permission evidence.
Reference, preserved failures and next gate.

The measured boot-image output interface is ordinary Linux i386 write4:
`write(int fd, const void *buf, size_t count)` with count1024 and successful
signed return1024 in replay1077. Saved syscall FD54 matches VFS metadata and
guarded before/after stat identity for `/newdisk/uaefiles/diskfile_haage`.
Offsets match the FFS geometry and positions advance1024. FD/PID are dynamic,
not ABI constants; the public owned error/positional controls are modern Linux
references, not proof of every historical error branch. Original open creation
flags and runtime flush/close assumptions remain unknown. Native Linux already
provides this regular-file write interface; persistent backing belongs in the
launcher/native filesystem design rather than an invented compatibility ioctl.
Evidence and limits.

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

Modern private bridge protocol, separate from the historical runtime ABI:
`ASG_MULTI_SECTOR_READ=1` preserves data6144/reply6384/version5, while the
separate `ASG_FIVE_SECTOR_READ=1` additionally selects data10240/reply10480/
version6. Both disabled selects4096/reply4336/version4. Public historical
headers64/88 and original call counts stay unchanged. Owned1042 observes
previous POST sizes4336/6384→`-ENOTTY`, current POST with invalid pointer
→`-EFAULT`, and previous broker versions4/5→`-EPROTO`, then completes normal
work at version6. These are our private owner/module checks, not proprietary
runtime requests. Module and owner check exact ioctl size encoding at compile
time. Candidate eight-sector fixed replies would exceed its14-bit size field;
the current profile fits. A future larger transport requires separate design.
Shared definitions,
wire test,
implementation/results.

Native1023's out-of-media count3 reply has driver8/sense18/info1/residual0,
but its6144 data bytes equal the preceding successful file read despite a zeroed
user input buffer. Owned1027 matches this actual native reply after the same
valid request history. Do not replace returned error data with universal zeroes;
the mechanism and behavior under other histories remain unknown.

Observed optical ABI detail:1009's `front_write` policy hook records a64-byte
IA32 SG header with FROM_DEV-3, CDB length10, data capacity2048, timeout3600000,
flags0 and `28000000003100000100`. Four submissions receive `-EOPNOTSUPP`
before owner/native forwarding. The LBA argument is49, not a guest pointer.
Native1013 uses count88 for submission in both process widths and64/88 for
completion reads; its returned header prefix preserves the original pointers,
cookie and pack ID. Those native count rules are distinct from the runtime's
legacy frontend contract. Frozen source, headers and results.

Native1016's first-out-of-media READ(10) completes with main status0, driver
status8, sense-written18, info1 and residual0. Completion read succeeds64/88;
no errno substitutes for those output fields. This is a measured error reply,
not successful data I/O. Preserve the full output structure and written sense
bytes when forwarding. Exact native boundary contract and limits.

The default-off session-descriptor comparison passes its extended owned
helper gate (232 checks across GCC/Clang, ELF32/ELF64). The first guest replay
failed a strict sense-capacity guard; diagnostic994 measured32 bytes, and the
helper now accepts only the measured32/128 capacities. Guest replay998 passes
both full804-byte comparisons with intact guards and cleanup. Replay1000
recognizes AmigaOS XL and reads ISO sector16, but its directory command reports
a read/write error. No complete filesystem success is claimed.
Comparison evidence and retained failures.

Guest TOC reference through historical052/modern987: both exact804-byte
READ TOC commands pass after a36-byte INQUIRY seed using the public32-bit,
pack2 SCSICmd API. Data-actual804, command-actual10, zero error/status and
sense-actual0 match, and all804 returned buffer bytes compare exactly with
the retained inquiry-seeded native references. Length words describe12/20
meaningful record bytes; returned allocation bytes are a distinct quantity.
Do not zero historical tails or infer other commands' short-transfer semantics.
Commands, fixture, source evidence and paired results.
The session descriptor reaches the guest unchanged on both kernels; its
filesystem-consumer effect remains unknown. No Linux ABI behavior changed.

Guest CD reference through historical051/modern983: the identical owned68k
HUNK program opens `cdrom.device` Unit0 and submits public HD_SCSICMD28 with
READ|AUTOSENSE3 and a READ(10) of ISO LBA16. Both runs return zero errors,
data-actual2048, command-actual10 and sense-actual0, preserve owned guards/CDB,
match all2048 expected bytes and clean up. Modern983 independently logs the
exact native request/completion. This validates this bounded guest-device-to-
native-SG path, not arbitrary SCSI commands or the CacheCDFS filesystem.
Public layouts/API evidence,
fixture, paired results and limits.
This public guest device API is distinct from the emulator's Linux SG ABI;
the existing native frontend/kernel services were not changed for the test.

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


Replay 883 independently observes signal-32 kernel dispatch to the documented
data trampoline `0xb819df6c` and legacy return entries 119. The last snapshot
records 11,218 of each with zero frame-read errors. This confirms ongoing
dispatch/return entry while reset pixels remain unchanged, not restoration of
every original context or precise timer/signal pairing. Private diagnostic
`0x808050fb` is 128 bytes at both widths and is not a runtime ABI requirement.
Metadata contract, reference gates and interpretation.

Original replay 873 confirms ongoing use of the unchanged global timer and
IRQ31 signal-32 path: the last monitor sample records 12,590 successful timer
submissions and 11,135 expirations/accepted sends, without recorded suppression
or send errors. Accepted sends do not prove handler completion. The new
`NATIVE_IRQ_STATS` (`0x808050fc`, 128 bytes) is a private observation ioctl,
not an original ABI or runtime requirement. Its fixed-width payload, capability
checks, errors, lifetime and counter semantics are documented separately.
Private contract and measured limits.

Native original-runtime integration through 866 now confirms real SET/GET
device use with the scoped failure-helper backend and no userspace FPF owner.
Last sampled counts are 15,329 candidates/redirects and zero target-copy
failures. The watched shared page is measured locked; protections sample RW
then NONE. This does not prove all historical early-fault semantics below.
Exact measurements and original/control preservation.

The new `NATIVE_FPF_STATE` (`0x801850fd`) is a private diagnostic output ioctl,
not an original-runtime dependency. Its pointed-to payload is exactly six u32
fields (24 bytes), in order: owner PID, watched Linux user address, gate, saved
EIP, registered, callback attached. Both IA32 and native64 use this fixed wire.
GET copies under the configuration mutex; it does not expose kernel pointers.
A held task reference may survive task reaping while its PID reports zero;
registered therefore does not prove owner liveness. Bad output pointers return
EFAULT without changing the watch. Wrong sizes return ENOSYS. Native disabled
returns ENOSYS; after private STOP it returns ESHUTDOWN. Access requires
CAP_SYS_RAWIO and the explicitly selected private VM module profile.
Interface declaration,
implementation and
guarded width/error/owner tests.

Residency reference through modern 850 / historical 047 confirms two wider
historical semantics missing from the late-failure prototype: a readable
target can fault into memory during the EIP+6 copy, and the watch can consume
a recoverable RW-page fault before normal MM/store execution. Resident-target
and inaccessible-target controls agree. Historical anonymous mincore is
unsupported; the fault-in interpretation has measured minor-fault and source
support without direct historical PTE observation. Proprietary-runtime
dependence on these wider cases remains unproven. Preserve them as ABI
requirements, separately from a scoped trial of the observed locked-page,
ten-byte-store runtime protocol.
Exact outcomes, failures and implications.

Lifetime observations through modern 844 / historical 044: historical SET_FPF
is owned by the calling task and persists across same-task exec into a new MM.
The corrected native prototype matches this behavior. Tested readable prefixes
0/4/8/11 of its twelve-byte request deactivate the watch on EFAULT, preserve
saved EIP, and allow valid re-registration; prefix 12 is the positive control.
These partial-copy results cover dummy token 0xdeadbeef only. Parent nonowner
and explicit rebind controls pass after child death. No general partial-pointer,
residency or original-runtime dependency conclusion is made.
Fields, source predicate, correction and limits.

Failed full SET-copy behavior is now confirmed through historical 043 and
modern 837: EFAULT deactivates the watch, leaves saved EIP unchanged and the
next watched store reaches the ordinary SIGSEGV handler. The corrected native
prototype matches the identical ELF32 reference. This supersedes its earlier
atomic-preservation assumption. Failed partial-copy state remains unknown.
Returns, fields, source/disassembly, setup failures and scope.

Native reference through modern 831, 2026-10-09: a separate IA32 module
implements the existing 12-byte SET/four-byte GET transport and consumes
owned protected-page failures before native thread/signal state writes.
Eighteen redirects, two blocked-SIGSEGV mask/action cases, unchanged open
fixtures, unreadable-target saved-EIP/native fallback and disabled controls
pass. Private stats/STOP commands are explicitly modern test interfaces.
This is implementation evidence for the measured failure-path subset, not
new historical ABI behavior or original-runtime integration. Historical
earliest-hook/recoverable/residency/exec equivalence remains open.
Protocol, preimplementation design, source and exact test scope.

Privilege reference through modern 747 / historical 038: the identical owned ELF32 passes five cases per kernel. Both permit the measured virtual port read at iopl(3); historical CLI clears IF while modern Linux handles CLI/STI as no-ops with IF enabled. Matching modern vmlinux confirms that fixup. The fixed original executable scan identifies 63 port sites but no decoded CLI/STI or flag push/pop sites; dynamic/loaded code and startup causality remain unknown. Native port permission is retained without a privilege patch. See reference, exact evidence and scope.

External fault-signature evidence through modern 744 / historical boot 037 and trace 014: four owned, 64 historical Workbench-stage and 32 original modern reset-stage snapshots retain expected store/target behavior and all measured register fields except EIP. Historical IOPL is 3; modern original-runtime IOPL is 0. Privilege dependency and startup causality remain unknown, and all modern rasters equal the earlier reset screens. Originals/modules are unchanged. Next validate public privilege semantics and actual consumer dependence rather than changing matched fault-register behavior. See method, source evidence, failures and limits.

Native-owner SG evidence through 737: unchanged public fixtures pass fifteen request/completion pairs and a four-record retention control. The original replay has 56 matched native pairs, including 51 TEST UNIT READY polls and two TOC requests, with no completion error or READ(10) in this observed stream. Guest consumption and earlier frontend rejects remain unobserved. Existing proc samples show advancing fault-owner CPU counters; all three reset rasters remain identical to 730. No usable modern startup or timing equivalence is established. Original payloads, supervisor and modules remain unchanged. See observer scope, controls, failures and next gate.

Timer diagnostic controls through 730: two nine-case supervisor gates retain tested forwarding, handler counts, fault redirects and cleanup; the observed profile has 316 matched native contexts. Sixteen rotated timer cases complete 624 measurements. Quiet forwarding skips metadata reads/output for signal 32 while retaining its delivery stop and signal value; optional return observation is disabled independently. Original replays remain at reset, and missing final counters stay unknown. No kernel ABI change or native timing equivalence is claimed. See controls, evidence and limits.

Argument-selection evidence through 719: four width/mode references, nine supervised cases with 316 contexts, framebuffer workers and eleven SG translations pass. Forty-nine timer cases complete 1,911 measurements; all 42 native timer ioctls bypass tracing and stops fall from 131 to 47. Signal stops remain. The unchanged runtime has 105 nonzero-FP/zero-saved-mask paired legacy contexts; all captured rasters match the prior reset screens, with no usable desktop or valid timing estimate established. Originals/modules remain unchanged and disabled controls reproduce earlier binaries. Next isolate optional timer/sigreturn diagnostics before changing semantics; the native early-FPF/source-recovery requirement remains. See implementation, tests, comparison and limits.

Silent timing controls through 705: 50 rotated-order owned cases and 1,950 measurements pass with byte-identical timer reference, production supervisors and module. Silent selected tracing still delays short waits relative to direct execution; signal stops remain even with diagnostic output removed. This is not a runtime frequency, startup-cause or native FPF-equivalence result. Next validate argument-level selection of actual compatibility mutations, letting native timer ioctls avoid entry/exit stops. See controls, data and limits.

Owned timer reference through modern 702 / historical 036: 234 modern and 39 historical samples complete. Untraced short fits can be negative on both kernels; full/selected supervisor timings still have large overhead. A fresh-channel initial-cancellation setup fails historically, while removing only that call passes; exact failure mechanism and runtime dependency remain unproven. No module, kernel core or original runtime behavior is changed by these tests. Next isolate silent ptrace costs from logging before changing timing. See reference, controls and evidence.

Selective-tracing evidence through 697: four owned width/mode cases and nine supervised scenarios pass. Paired unchanged-runtime runs produce different rasters, but no usable desktop; selected calibration remains negative. Contexts decoded from both runs have nonzero FP pointers and zero saved masks; one selected context remains interleaved/unknown. Full IPC/I/O/SG-lifetime payload observation is disabled equally in this pair. Stop counts cover different scopes and checkpoints, so no speedup or timing cause is established. Next compare the actual IRQ31 sleep interface in owned historical/modern references. See mechanism, observations and limits.

Saved-context evidence through 688: all 73 retained original-runtime legacy returns have nonzero saved FP pointers and zero saved masks, including 32 low frames. Each pointer is entry SP plus 732; payload contents are not read. Matched exits and owned tests pass. The null-pointer version difference does not apply to these samples; no custom sigreturn behavior is justified. Startup still shows the identical reset raster. Next measure/reduce tracing interference before attributing the negative runtime timing fit to a compatibility defect. See saved-context tests, evidence and limits.

Legacy-return edge evidence through 677 / historical 031: null sc.fpstate preserves tested handler x87/SSE state on original 2.4.12-ac1, but modern 7.2.7 resets those fields. Both reject owned unreadable FP pointers with SIGSEGV. This is a confirmed version-to-version behavior difference, not an identified Amithlon patch. Actual runtime use/dependency is unknown; current masks and frame tags cannot establish the saved pointer. See edge reference and next gate.

Legacy-return reference through 672 / historical 029: the identical owned ELF32 passes 18 signal-10/32/63 cases on both kernels. Native IA32 restoration accepts copied historical headers, explicitly legacy-only FP payloads, relocated FP pointers and saved masks, including zero current/nonzero saved masks. Actual runtime saved fields and null/invalid FP pointers remain unknown. See reference and next gate.

Signal-frame ABI evidence through 669, 2026-10-08: actual supervisor integration reads and pairs 32 low word-32 legacy return frames previously unreadable by process_vm_readv. Their current blocked mask is zero; saved masks, frame origin and Amiga callback completion remain unknown. Public lifetime, exec, gate-clear and low-retention controls pass. This private diagnostic adds no original-runtime dependency. Fixed context/mask offsets are preserved in the public layout comparison; out-of-line modern FP state is documented, but a runtime dependency on inline state is unproven. See integration evidence and public layouts and reference-test gate.

Completion ABI update, 2026-10-08: historical tracing confirms worker `kill(main,63)`, the exported `aio_interrupt` trampoline and legacy syscall 119 returns. Identical public ELF32 RT/legacy references pass on 2.4.12-ac1 and 7.2.7. Signal 63 is separate from IRQ31 signal 32. See COMPLETION_SIGNAL_INVESTIGATION.md for arguments, frame offsets, evidence and remaining limits.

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
Current results and explicit coverage gaps.

Read-only native fault-entry references through 550, 2026-10-07: the separate
QEMU-only module captures the original SIGSEGV mask/action before native forced
signal handling in IA32 and native64 public fixtures. Disabled controls give
identical later native results, including the known blocked-mask/action loss.
Full native64 addresses above 4 GiB, bounded retention, ownership guards,
clear/close/task death, same-PID exec MM exclusion and clean unload pass.
This validates observation only; original-runtime integration and a full FPF
redirect remain pending. Failed builds/tests and the decoder framing failure
are preserved. Results, scope and next gate.

Earlier original-run checkpoints through 533 remain valid: 43 samples show
unblocked masks and later caught SIGSEGV bits; two TOCs complete, no sector read
appears, and the final raster matches the reset diagnostics. Checkpoint samples
cannot establish state at fault entry.
Original signal-state investigation.

Completed INQUIRY comparison through 528, 2026-10-07: the optional userspace
owner adjustment passes live native comparisons at both widths, changing only
two bytes for the exact observed request/response. Its paired disabled control
and full optical regression pass. Original 600-second replay applies the
adjustment once and completes the same two TOCs, but submits no sector read
and ends on reset diagnostics. Full original TOC data still matches the
INQUIRY-seeded historical reference. This does not establish a startup dependency;
normal response behavior remains the default.
Controls, retained failures and next signal-state investigation.

Original runtime result through 478, 2026-10-07: its parent completes the exact
native CD command through the new frontend, with a reserved-bank CDB, successful
identity ioctls and 64-byte write/read. Seven clone-0xb00 workers and 1257 FPF
redirects are observed. No worker SG request or usable startup is established
within 300 seconds; late raster is black. Timing/wait/scheduling effects remain
unresolved. Measured scope and retained controls.


2026-10-07 private-view implementation addition: the original `/dev/sga`
name can now route to the separate caller-MM compatibility module while the
exec'd native owner uses `/dev/sg0`. Public IA32 syscall tests prove 64-byte
headers, matching native identity bytes, shared-MM/shared-file/distinct tables,
four optical requests and independent ISO bytes through the actual runtime
mount view. The separately bound read-only observer does not widen frontend
requests. These modern private supervisor/device interfaces are distinct from
the historical ABI; original-runtime conformance requires its own observations.
Runtime view and lifetime evidence.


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


Date: 2026-10-05. Phase 3: static interface inspection. During Phase 3 no
historical boot, runtime execution, proprietary source reconstruction, binary
modification, or modern implementation was performed. This is a compatibility
specification with explicit evidence limits, not a claim of tested conformance.
Subsequent [historical QEMU/KVM boots](HISTORICAL_BOOT.md) reached Workbench
with the original kernel/runtime and validated input and selected mappings.
They do not yet validate every interface or native modern-kernel compatibility.

Subsequent 2026-10-06 modern IRQ31 tests validate
the implemented logical event/TSC subset for native64 and IA32 in a one-CPU
Linux 7.2.7 VM. Unchanged-runtime run 060 makes 20 successful timer submissions
and receives 20 signal-32 notifications before reaching graphics; tracing
invalidates its frequency calibration. Native framebuffer run 067
confirms unsupported acceleration probes are nonfatal at initialization, but
DRM fbdev's smem_start=0 cannot supply the evidenced /dev/mem framebuffer mapping.
The opt-in translator passes independent tests and original-runtime run 107
maps the native pixel buffer at namespace token 0x60000000. A separately tested
guarded read-only inspector permits one actual FPF redirect from JIT EIP
0x13801de0 to 0x138013c0, watched address 0xb7f1f004. It also recovers the
low-stack old_mmap packet `{0x100000,0xaf0000,3,0x11,54,0x100000}` → EPERM.
Read/redirect evidence and limits.
Reserving that additional guest RAM alone still fails native mapping: run 117
confirms the interval lies under a BUSY merged reservation, with no System RAM
overlap. Resource diagnosis.
Subsequent original-runtime replay 153 uses a separately tested register-only
old_mmap adapter to map its first bank at 1 MiB successfully. Its next request
16 MiB,0x13530000) intersects Linux System RAM and remains native EPERM.
The new char 60:32 mapper and inherited launcher fds are experimental modern
interfaces, not historical ABI elements. [Exact binding contract and limits.
Blocked-SIGSEGV preservation still fails in 109; no complete modern AmigaOS
boot or full FPF conformance is established.

## Results and confidence

2026-10-07 public implementation addition: the two identity ioctl requirements
observed in original run 365 now have a separately tested module implementation.
Opt-in native-session setup acknowledges open only after a credential-bound owner
opens native SG, queries both identities and configures the queue. Both widths
match complete native bytes and copy-fault effects. Real native ENOENT, fatal
open cancellation/late START/reopen and setup owner-death pass. The 56-byte START
message and misc-device endpoints are new private modern interfaces, not historical
Amithlon ABI discoveries. Original identity output bytes remain uncaptured;
original-runtime routing/replay through this frontend remains absent.
Contract, source evidence and measured scope.

2026-10-07 original-runtime addition: native-CD replay 329 accepts one parent
SG submission from `0x009efc04`, then records 80 EPERM submissions by an
accepted clone-0xb00 worker on the same numeric fd. Native SG reports its
descriptor-credential mismatch. Supporting worker submissions is now a
confirmed runtime need; shared open-file identity is a strong inference
awaiting direct instrumentation. A noexec device mount also broke executable
guest-memory mappings; public RIE controls and a corrected original replay
establish the required mapping permission. No successful guest optical read
or Workbench startup is claimed. Packet counts, evidence and limits.

Latest storage discovery evidence: public real-host view/alias tests 306/309
pass against native Linux 7.2.7 drivers. `SCSI_IOCTL_GET_IDLUN` returns real
host 1 in both process widths. Selected consumer instructions show private
IDE identification is conditional on the historical 49-byte emulation
description. Using actual `ata_piix` identifiers is therefore a justified
public compatibility representation, with original-runtime optical startup
still unverified. Evidence, implementation and counterfactual controls.

The runtime is `/linuxrc` inside the original small initrd: **ELF32, little-endian
Intel i386, statically linked, ET_EXEC, stripped**, entry `0xb80480f0`. Its SHA-256
is `5359685582c9b74103434651246e6d68c7dd81e7f721b80f39cd8827d638786b`.
The ISO small initrd and both integrity-passing supplemental initrds contain
identical runtime and companion symbol-list bytes. Their filesystem/guest
payloads are distinct. The ISO big initrd fails CRC and was not used as a trusted
runtime input. See variants and
runtime metadata.

This runtime was extracted, not compiled for this investigation. Its companion
symbols include `init_m68k`, `m68k_go_fn` and `compemu_reset`, supporting its
identification as the 68k emulator/JIT and Linux-integration executable. Static
linking describes how libraries are included; it does not establish source
availability. Complete runtime source has not been identified in the recovered
material. The four tar archives and one patch in `AmigaOS XL/emubox/` contain
Linux kernel sources/changes despite the directory name; see the
archive audit.
Public integration helpers and kernel source explain external interfaces, but
are insufficient to rebuild `/linuxrc`. This is a finding about our recovered
material, not proof that runtime source exists nowhere else.

The recovered executable contains machine code, rather than C or assembly
source. The NUL-terminated `direct_access.c` string at file offset `0x1342da`
and the observed line-3347 diagnostic support a C source component; they do
not establish the language of every component or identify the compiler.
Disassembly renders those machine-code instructions as i386 assembly even
when the original code was C. Decompilation would provide inferred C-like
pseudocode, not recovered original source. This investigation uses selected
external-interface disassembly and runtime observations; no proprietary
source reconstruction or full decompilation is required.
Binary metadata,
observed source-file diagnostic.

The source archive actually bundled in the ISO is byte-for-byte identical to our
recovered `linux_src.tar.bz2`: source pairing.
The accompanying kernel is 2.4.12-ac1. **Kernel 4 is a later interface superset,
not the original runtime's exact release.** Its additional ioctls must not be
declared mandatory just because they occur in the later source.

Confirmed static consumer dependencies include physical-memory mappings, reserved
RAM enumeration, fast-fault registration, absolute timer deadlines, IRQ signal
registration/rearming, PCI commands/cleanup, framebuffer control, and private
storage discovery. Fixed low mappings, writable/executable JIT memory, executable
data trampolines and a legacy signal-frame layout are also evidenced. Whether a
particular conditional path executes on particular hardware remains untested.

Evidence labels throughout:

- **C**: confirmed source semantics, metadata, or decoded instruction/call site.
- **I**: strong inference connecting evidence to purpose or broader requirements.
- **H**: hypothesis requiring an experiment or additional consumer evidence.
- **U**: unknown. Absence of a decoded literal is not proof of non-use.

Consumer assertions mean **static use**, not an observed syscall trace. The
inspection records direct-call argument windows; selected findings were checked
against complete interface-function excerpts. Indirect calls, relocated helper
modules and generated native code prevent an exhaustive runtime-coverage claim.

Source references abbreviated below:

- **K4**: `sources/imported/kernel4-release/linux-2.4.37.9-amithlon/`.
- **K0**: `sources/imported/linux_src/linux-2.4.12ac1-amithlon/`.
- **BIN**: `sources/imported/amigaos-xl-iso/boot/linuxrc`.
- **SYM**: adjacent `linuxrc.symbols`, used as address/name metadata.
- **TEST**: `sources/imported/amigaos-xl-iso/test-sources/`.

Disassembly addresses are BIN virtual addresses. Excerpts are in
`evidence/abi/interface-disassembly/`.
Kernel implementation findings remain independently detailed in
[KERNEL_DELTA.md](KERNEL_DELTA.md).

The follow-up [Amiga-facing contract](AMIGA_RUNTIME_CONTRACT.md) documents the
guest resource/register gateway, tagged calls, native ELF helpers, callbacks,
boot payloads and replacement feasibility. Those interfaces are distinct from
the Linux kernel ABI and add requirements for replacing the runtime itself.

Historical helper execution validates selected native
ELF loading/lookup, arguments, guest-pointer file I/O and 32/100 callback cases.
These guest/runtime interfaces provide reference tests for both proposed paths;
they do not establish kernel ABI conformance on modern Linux or ELF unloading.

## Process, executable and syscall transport

| Interface | Direction / arguments and semantics | Layout, lifetime, errors | Evidence / confidence |
| --- | --- | --- | --- |
| ELF loading | Linux loads an ordinary i386 ET_EXEC. RX LOAD at `0xb8048000`, file/memory size `0x140e60`; RW LOAD at `0xb8189e60`, file size `0x170f0`, memory size `0xfa09c`. | Fixed absolute addresses; no PT_INTERP, dynamic section, relocations or GNU_STACK program header. Execution must provide i386 instruction/register and syscall semantics. Native ELF64 substitution is not supported by this binary. | ELF segments, dynamic metadata, relocations; C. |
| Static libc syscall boundary | Linux i386 `int 0x80`; number in EAX, arguments in EBX/ECX/EDX/ESI/EDI/EBP as appropriate. `ioctl` wrapper uses syscall 54. | Source kernel errors are negative errno; libc exposes `-1` and errno. Structure pointers and native longs are 32-bit. No dynamic import/LD_PRELOAD interception point exists for these statically linked wrappers. | `__ioctl:0xb8151c50-0xb8151c73`; int80 sites; C. |
| `old_mmap`, syscall 90 | EBX points to six 32-bit words: address, length, protection, flags, fd, **byte offset**. `mmap` and `mmap64` name the same wrapper. | Offset is not mmap2's page index or a demonstrated 64-bit physical offset. Return `MAP_FAILED` is checked by many consumers and can enter an abort path. | `__mmap:0xb8151d10-0xb8151d2f`, K0 `include/asm-i386/unistd.h`, `arch/i386/kernel/sys_i386.c`, `old_mmap`; C. |
| Companion symbol file | Runtime reads `<argv[0]>.symbols`, falling back to `/linuxrc.symbols`; builds its name/address dictionary. | `main` exits with status 1 if neither opens. The companion file is a functional boot asset for native helper/hook resolution. This is userspace loading, not a kernel ELF-loader patch. | `main:0xb811e53f-0xb811e634`; C. |
| Clones and SysV semaphores | Disk worker paths use `clone`, `semget`, `semop`; cleanup uses `semctl`. One decoded clone call uses flags `0xb00` = CLONE_VM\|CLONE_FS\|CLONE_SIGHAND, without CLONE_FILES. | Shared memory/signal dispositions with separate task identities and descriptor tables affect IRQ ownership and fast-fault owner matching. Worker/event ordering and semaphore identifiers are not completely specified by this static inspection. | `add_disks:0xb812aa01,0xb812aa68,0xb812aaff`; `stop_the_clones_fn:0xb8124493`; call records; C/I. |

All normal libc code linked into BIN is not automatically an emulator dependency.
The recorded 59 `int 0x80` sites include library stubs and fallback paths. No
custom syscall-table entry is identified. No direct vm86 syscall site was found
in the decoded `.text`; generated/helper code and external BIOS use remain U.

## Device namespace and file operations

Device identities are confirmed from ext2 inode metadata, not guessed from names.

| Path / identity | Operations and direction | Semantics / lifetime / errors | Consumer evidence and confidence |
| --- | --- | --- | --- |
| `/dev/irq31`, char **60:31** | Open O_RDWR; RAM/FPF/timer/PCI ioctls; IRQ request and signals. | A regular IRQ endpoint, also used as a control descriptor. No custom `.mmap`, `.read`, or `.write` implementation. Open without IRQ_REQUEST is sufficient for UAE/PCI control operations. | `da_find_mem:0xb81202de`, `da_init_timer:0xb8121709`, `da_init_segvhack:0xb812c6df`; inode; C. |
| `/dev/irq%d`, char **60:N** | Open O_RDWR, IRQ request/free/enable; asynchronous delivery. | K4 accepts N < NR_IRQS; stock non-IOAPIC NR_IRQS=32. Minor N specifies hardware/logical IRQ, not signal. Invalid non-255 minor returns ENXIO on open. | `map_x86_irq_fn:0xb812094b-0xb81209f1`; IRQ1 inode; C. |
| `/dev/amipci`, char **60:255** | Open; **any ioctl**; close. | Any ioctl or final file release calls global PCI cleanup. The PCI command ioctl must use an ordinary IRQ minor: sending it to 255 only cleans up. No per-owner cleanup namespace exists historically. | `reset_amipci:0xb811eac0-0xb811eb4f`; K4 `irq.c:1242-1250,1300-1304`; inode; C. |
| `/dev/mem`, char **1:1** | Open O_RDWR, mmap/munmap of machine physical memory, shared RW views. | Physical byte offset is the mmap offset. Mappings outlive closing the descriptor. The original driver permits RAM mappings; the Amithlon patch adds no special mem.c mmap handler. | `hi_malloc:0xb8120847-0xb8120887`, `map_x86_mem_fn:0xb812db8d-0xb812dbf2`; inode, K0 `drivers/char/mem.c`, `mmap_mem`; C. |
| `/dev/fb0`, char **29:0** | Open; standard and custom framebuffer ioctls. Framebuffer storage also mapped through `/dev/mem`. | Fixed screen info's physical `smem_start` and `smem_len` guide mappings. Hardware capability/error paths vary. Mapping only a framebuffer fd is not the evidenced historical memory path. | `init_fb_picasso:0xb812ee46`, `make_fb_mapped:0xb8130500-0xb8130514`; inode; C. |
| `/dev/console`, char **5:1** | Open/ioctl KDSETMODE `0x4b3a`. | Switch text/graphics console ownership around emulator display/handoff. | `picasso_SetDisplay:0xb8130435-0xb8130481`, `set_fbused:0xb8134aa4-0xb8134ae9`; inode; C. |
| `/dev/rtc`, char **10:135** | Open/ioctl RTC_SET_TIME `0x4024700a`, pointer to 36-byte `rtc_time`. | Clock update, separate from high-resolution emulator timer. Availability/error consequences are path-dependent. | `set_hardware_clock_fn:0xb812dd0b-0xb812dd3b`; inode, K0 `include/linux/rtc.h`; C. |
| `/dev/hd[a-h]`, `/dev/sd[a-k]`, `/dev/fd%d`, `/dev/sg[a-p]` | Storage discovery, block seek/read/write and SG command/result traffic. | Names and indices are old Linux naming assumptions; not a requirement for old controller drivers. In the initrd, numeric sg names are aliases to lettered sg nodes. See storage section. | BIN path table and `add_disks`; paths, device listing; C. |

The observed control opens require privileges on the supplied filesystem. The
global driver additionally exposes unsafe raw hardware access; an implementation
must distinguish externally observable behavior from its historical lack of
ownership/argument validation. Invalid pointer/overflow crash behavior is not a
defined compatibility contract.

## Exact custom ioctl transport

Encoding is the historical i386 `_IOC`: direction bits 30..31, size bits 16..29,
type `'i'` = 0x69, ordinal bits 0..7. Direction notation is from userspace:
**W** user→kernel, **R** kernel→user, **RW** both. Encoding does not always match
actual copies. All payloads are little-endian i386-native representations.

`wire-layouts.json` was compiled from actual
public headers using `gcc -m32 -ffreestanding -nostdinc -Wall -Wextra -Werror`.
Only a metadata object was built; it was neither linked nor executed. This avoids
inventing layouts from the current host's `unsigned long` and pointer widths.

| Interface | Exact value | Payload / direction | Actual semantics, errors and consumer status |
| --- | --- | --- | --- |
| IRQ_REQUEST | `0x40086901` | W, 8 bytes: signed `sig`, signed `flags`. | Request IRQ on current fd/task; sig=-1 means poll only, otherwise 1..64 checked. Flags SHARED=1, SKIPPING=4, CONSENT=8. Requires O_RDWR; EACCES otherwise, EINVAL bad values, EBUSY duplicate task IRQ, ENOMEM allocation failure; native request_irq errors propagate. **C consumer** at `0xb81209f1`, `0xb8121813`, `0xb8122d06`. |
| IRQ_FREE | `0x00006902` | No payload. | Free registered channel. EPERM if no channel, EACCES if another task owns it. Closing also frees it. **C consumer** `unhook_int_fn:0xb812d574`. |
| IRQ_ENABLE | `0x00006903` | No payload. | If global disable count >0, decrement and call enable_irq; otherwise succeeds without action. Ownership errors as FREE. **C consumer** `0xb8121065`, `0xb8122d56`, `0xb812d782`. |
| IRQ_DISABLE | `0x00006904` | No payload. | Increment global disable count and call disable_irq; ownership errors as FREE. No decoded literal call in base BIN; available source ABI, U consumer. |
| SKIPPING_ON / OFF | `0x00006905` / `0x00006906` | No payload. | Increment/decrement channel and IRQ skipping counts. OFF returns EPERM if no matching count. Ownership checked. No decoded base consumer; U. |
| CONSENT_ON / OFF | `0x00006907` / `0x00006908` | No payload. | Set/clear channel consent flag. Consenting channels suppress events while IRQ skipping count is nonzero. Ownership checked. U consumer. |
| IRQ_STAT | `0x80146909` | Encoded R, 20-byte `irq_stat`. | **Always returns EOPNOTSUPP (95)**; Fedorov ENOTSUP aliases EOPNOTSUPP. It does not fill the encoded structure. U consumer. |
| IRQ_SIMULATE | `0x0000690a` | No payload. | O_RDWR required; simulate this IRQ, respecting disable/consent counts. EACCES otherwise. Source ABI, no decoded base call; U. |
| UAE_SET_TIMER | `0x4008690b` | W, pointer to u64 absolute TSC deadline. | Replace global deadline and arm PIT/TSC mechanism; EFAULT on failed copy. No IRQ_REQUEST prerequisite for this command. **C consumer** `0xb81218ed`, `schedule_timers_fn:0xb812d376`. |
| UAE_GET_RANGE | `0xc004690c` | RW, pointer to signed 32-bit index/result. | -1→range count; 2n→inclusive end PFN; 2n+1→start PFN. EFAULT on bad copy or decoded range index outside 0..15. Capacity check differs from populated-count check. **C consumer** `0xb8120302,0xb8120385,0xb81203d0`. |
| UAE_SET_FPF | `0x400c690d` | W, 12-byte `fpf_data`. | Copy task/addr/handler, then replace task with current. Nonzero handler enables special fault redirect; destination comes from instruction bytes, not this field. EFAULT on failed copy. **C consumer** `0xb812c701`. |
| UAE_GET_FPF_EIP | `0x8004690d` | R, u32 pointer. | Return last saved fast-fault EIP, global. EFAULT on failed copy. **Uses ordinal 13**, despite GET enumeration at 14. No decoded base call; U. |
| UAE_READ_IOPORT | `0x400c690f` | W, 12-byte `ioport_data`; nested user output pointer. | Sample supplied port/count with interrupts off; pack truncated TSC/port bit 3 into u16 values. Initial copy EFAULT; inner direct writes do not define safe invalid-pointer errors. No decoded base call; U. |
| UAE_PCI_OP | `0xc05c6910` | RW, 92-byte `pcidata`; nested pointers. | Dispatch PCI command, copy full struct back; EFAULT on outer/selected inner copies, EINVAL unknown command. Native operation status often appears in `result`, with ioctl return 0. **C consumer** throughout `pci_*` wrappers, e.g. `0xb812c9e4`. |
| UAE_SET_IRQHANDLER | `0xc0046911` | Encoded RW; actually reads u32 PID only. | K4 sets global process_to_elevate; EFAULT copy failure. Later extension, absent K0 header and no decoded base call; U later consumer. |
| UAE_STOP_IRQHANDLER | `0xc0046912` | Encoded RW; argument ignored. | K4 clears elevation, requests reschedule, returns 0. Later extension; U consumer. |
| UAE_GET_ZEROPAGE | `0x80046913` | R, u32 pointer. | K4 returns constant 0x82000 for saved BIOS page; EFAULT copy failure. Later extension, absent K0 header; U consumer. |

Unknown commands on ordinary IRQ endpoints return **ENOSYS**, not a modern
assumed ENOTTY. Seek returns ESPIPE. Source: K4 `drivers/char/irq.c:1280-1560`,
`do_request`, `irq_poll`, `ENABLE_IRQ`; `irq.h:44-162`;
`include/linux/compat/errno.h`. See
consumer matrix. Conditional and
indirect callers can use more commands than this literal matrix detects.

## RAM, mappings and shared configuration

| Interface / direction | Arguments, exact behavior and layout | Timing/lifetime, errors | Evidence / confidence |
| --- | --- | --- | --- |
| Reserved physical RAM → runtime | Kernel reports up to 16 PFN intervals. Runtime queries count then start/end, shifts by 12, computes `(end-start+1)<<12`. PFNs describe machine physical backing, not a ready-made user VA. | Boot reservation and initrd reclamation populate global pool. `leavepages=` affects available ranges. Failures of queries enter diagnostic/abort paths. Range count stability after boot is inferred, not tested. | `da_find_mem:0xb81202d0-0xb8120477`; K4 `setup.c`, `free_initrd_mem`, `add_uae_block`; C/I. |
| Reserved RAM → process mapping | `hi_malloc` opens mem and maps selected physical backing with PROT_READ\|WRITE and MAP_SHARED. Requested VA is a hint **equal to the selected physical start**; it stores returned VA and checks MAP_FAILED. | Closing fd preserves mappings. This scratch allocator can accept a different returned user VA. The separate guest RAM registration path uses fixed identity mappings; see [Phase 4](MEMORY_MODEL.md). | `hi_malloc:0xb8120847-0xb81208b6`, `init_native_mem_fn` allocator calls; C. |
| Fixed physical views → process | `map_x86_mem_fn` calls old_mmap with PROT=3, flags=0x11 (SHARED\|FIXED), separate physical offset and VA arguments. | Existing mappings may be replaced. Abort path on MAP_FAILED. Four static initial identity views: chipmem `0,0x80000)`, dabblemem `[0x90000,0xa0000)`, slowmem `[0xc00000,0xd80000)`, ROM area `[0xf10000,0x1000000)`. The barrier `[0x80000,0x90000)` is **bookkeeping, without a mapping call in this path**. Guest bank-level behavior can still intercept accesses. | `map_x86_mem_fn:0xb812db70-0xb812dc4c`; `init_native_mem_fn:0xb8122ef2-0xb812308e`; [decoded initial mappings; C. |
| PCI/native hardware mappings | `/tmp/direct_access` drives memory maps using `%x:%x=%x` parsed triples, physical offsets and fixed VAs; direct-access code also supports swapped bank handlers. | Input file generation/protocol is partly recovered; its full producer grammar and all address choices remain U. PCI BARs are relocated into `[0x50000000,0xb0000000)` by historical kernel. Framebuffer maps smem_start at the same process VA. | `direct_access_install:0xb81232b3-0xb81233ab`; `make_fb_mapped:0xb8130500-0xb8130514`; K4 `pci_fixup_uae`; C/I. |
| Shared configuration page ↔ consumers | `/dev/mem` physical offset **0x81000**, length 4096, SHARED/RW, unhinted process VA. Packed sequence `key\0value\0key\0value\0\0`; empty key terminates. Functions get/put/wipe/enumerate keys map this same backing. | Repeated mappings share contents across runtime/helpers and restart paths. `get_config_fn` returns 1 + copied value on match, or 0 + empty output if absent. No cross-process locking protocol demonstrated. Mapping failure enters abort. Overflow/unterminated input behavior is not a specified valid contract. | `put_config_fn:0xb811fcc3-0xb811fcd4,0xb811fed0-0xb811fefa`; `get_config_fn:0xb811ffb0-0xb812002b`; `get_next_key_fn`; C. |
| Userspace guest pointer convention | Native helper header defines NATMEM_OFFSET=0 and 32-bit `elf_u32`; x86↔68k translation preserves null or applies the zero offset. Native function calls use GCC regparm(3). | Same numeric guest/native pointers are intended for the exposed native integration path. This does not make all machine physical addresses identical to guest pointers. Guest big-endian data helpers swap bytes; Linux ioctl structures are little-endian. | TEST `amielf_x86.h:4-50,57 onward`; `pciscan.c:71-116`; C/I. |

The kernel retains a 3 GiB process limit and 0xc0000000 kernel boundary; default
mmap base moves to 0xb0000000. BIN's code/data live at 0xb8..., leaving lower
addresses for guest memory and PCI mappings. Phase 4 must draw guest, process,
kernel and physical views separately and resolve guest-visible Fast RAM/DMA.
Follow-up [MEMORY_MODEL.md](MEMORY_MODEL.md) confirms fixed identity mapping in
`amithlon_addmem` and pointer-valued DMA programming in the public BT848 example.
The original generic DMA uncertainty is narrowed by those concrete consumers.

## Fast faults, signals and executable memory

**Live update:** historical trace 005
confirms active redirects for a ten-byte `mov dword [0xb0000004], immediate`
instruction. Hardware error 6 is accepted; the u32 immediate at EIP+6 becomes
saved EIP, and the handler gate is 1. This resolves one generating template,
not all possible formats or lifetime/error behavior.

**FPF protocol, C:** a global registration records the calling task, watched fault
address and enable field. `da_init_segvhack` supplies watched address
`specflags_magic+4`, where specflags_magic is the base of an anonymous shared
4096-byte page allocated and mlocked during native-memory initialization.
`da_set_special_fn` changes that page to PROT_NONE; `da_unset_special_fn` restores
PROT_READ\|WRITE. Evidence: `0xb8123122-0xb8123132`, `0xb812c6e6-0xb812c701`,
`0xb812dc59-0xb812dc9d` and SYM `specflags_magic:0xb8282d84`.

K4 `uae_handle_fault` runs before normal VMA/fault processing. If current matches
the registered task, the address matches and handler is nonzero, it saves EIP,
reads a little-endian u32 at **old EIP+6**, sets saved EIP to that value and
returns handled. It does not invoke the supplied handler pointer or advance EIP
by an assumed instruction length. Other registers are unchanged in this hook.
The implementation sets error_code=5 before checking it, so the apparent
protection/user tests are always true. Copy failure falls back to normal fault
handling. No instruction validation is performed. EIP+6 is a confirmed wire
dependency; the full set of generating instruction templates is still U.

Registration is global and task-specific, not inherited by a clone merely
because it shares VM. Re-registering overwrites it. Closing a control fd does
not clear it; setting handler=0 gates it off. The kernel code does not establish
a safe task-exit ownership cleanup. Global saved-EIP behavior is source-confirmed,
but no base-runtime getter call was decoded. These distinctions matter when
evaluating any SIGSEGV replacement: matching return register state, masks,
reentrancy and latency is untested.

**Ordinary SIGSEGV context, C/I:** BIN `vec` saves four registers and allocates
40 stack bytes, then reads saved EIP at current ESP+0x78 and fault address at
ESP+0x94. Adding this 56-byte prologue displacement to the old signal-frame
arguments exactly matches i386 `sigcontext.eip` offset 56 and `cr2` offset 84.
The compiler probe verifies an 88-byte sigcontext. Evidence:
`vec:0xb80f4e50-0xb80f4e81`, K0 `include/asm-i386/sigcontext.h:57-82`, and
wire layouts. This is a concrete dependence
on a legacy **32-bit signal frame**, not a generic native x86-64 ucontext handler.

The exception path contains a fixed/private/anonymous RW 4096-byte mapping for
fault addresses selected by unsigned `(address+0x50000000)<=0x0fffffff`, i.e.
`0xb0000000,0xc0000000)`, at `vec:0xb80f58d7-0xb80f5907`. Purpose is I: demand
allocation in the high process window. It must not be confused with the FPF hook
or claimed as general physical guest-RAM mapping.

**JIT permissions, C:** `alloc_cache_fn:0xb811bede-0xb811beea` calls mprotect with
PROT=7 on its code-cache mapping. Writable+executable mapped memory is an explicit
consumer request. No custom JIT cache-flush syscall was identified; architecture,
self-modifying-code coherency and timing still need a controlled runtime check.

**Executable writable data, C:** IRQ/timer sigaction handlers point to
`0xb819df6c` inside the RW ELF segment. Six bytes there are
`ff 25 9c 2e 28 b8`, an indirect jump through a runtime hook pointer. This is an
actual callable trampoline, not just a misleading symbol type. See
[trampoline disassembly,
`map_x86_irq_fn:0xb8120993-0xb81209a9` and `da_init_timer:0xb8121777-0xb8121797`.
An execution environment that enforces the segment's RW-only flags without
legacy execute treatment will fail this path. How to provide appropriate
execute semantics safely is a Phase 4/5 question; BIN was not altered.

## IRQ and timer event contract

**Live update:** initial ioctls and timer order
confirm signal-32 registration, successful absolute-TSC deadline submission,
kernel trigger and delivery before a subsequent empty-mask sigsuspend in one
instrumented run. The original nosleep option enables a working uninstrumented
TCG baseline; no general latency guarantee is inferred.

The runtime associates hardware IRQ N with **signal 32+N** in its mapped IRQ
path and installs the handler with SA_RESTART (`0x10000000`). Its timer attaches
**signal 32** to the synthetic IRQ 31 endpoint. Shared request flag=1 is present
in both decoded request paths. Do not infer timer signal 63 from minor 31.
Evidence: `map_x86_irq_fn:0xb812098e-0xb81209f1`,
`da_init_timer:0xb8121760-0xb8121813`.

Source-defined event flow (K4 `irq_handler`, `do_irq`, `irq_simulate`, `irq_poll`):

1. Hardware handler disables its line, increments global disable count and
   channel IRQ count. Consenting/skipping state can suppress delivery.
2. Delivery increments selection count, wakes poll waiters, and sends the
   chosen signal to the request's owner task unless sig=-1. Successful send sets
   the scheduler-elevation flag. It requests rescheduling.
3. Runtime explicitly rearms via IRQ_ENABLE. Nested disable counts are meaningful;
   rearm is not necessarily one enable per queued signal.
4. Poll consumes the channel selection count atomically; returns POLLIN\|POLLRDNORM
   when nonzero, otherwise 0. An unrequested channel yields POLLERR\|POLLNVAL.
5. Simulation respects global disabled/skipping counts. In the stock unexported
   configuration, it temporarily disables/enables around delivery; this differs
   from the hardware handler's persistent disable until consumer rearm.

The ABI is task-owned with per-open channel state and global per-IRQ counters.
Sharing an fd across different tasks does not transfer ownership. Actual signal
queue/coalescing, interruptions during native/68k execution, shared IRQ fairness
and delivery latency have not been measured.

Timer input is a **u64 absolute TSC value**, low word followed by high word.
New requests overwrite a single global deadline. K4 computes an early alert as
`when - (cpu_khz/HZ)*2000`, clamps unsigned underflow to zero, and calls
schedule_hiprec. The PIT handler balances Linux jiffies and emulator deadlines;
at expiry it resets the deadline and simulates IRQ 31. No per-open timer,
relative-timespec API or timer-cancel-on-fd-close behavior is defined.

Runtime obtains frequency information through `/proc/cpuinfo` and uses RDTSC in
timer paths. Exact calibration, migration, wrap behavior and latency guarantees
are U; they must be measured, not assigned an invented modern nanosecond contract.
Evidence: `parse_proc_mhz`, `da_init_timer`, `schedule_timers_fn`;
K4 `irq.c:1423-1438`, `time.c`, `do_hiprec_timer`, `schedule_hiprec`.

## PCI command and cleanup protocol

`pcidata` is **92 bytes** on i386. Its input pointers are process pointers; its
handles historically contain `struct pci_dev *` cast to u32. `handle` is an
output; **starthandle** supplies the enumeration cursor or device to operate on.
Zero is the no-match/null cursor. Enumeration and handles should be treated as
opaque by consumers; TEST `pciscan.c` passes them back and reports returned
resource information. Whether other guest modules perform handle arithmetic is U.

| Command | Inputs / outputs | Errors and observable behavior |
| --- | --- | --- |
| 1 FIND_SLOT | busnum/devnum/funnum → handle | No match gives 0 handle; ioctl succeeds. |
| 2 FIND_SUBSYS | vendor/device/subsys_vendor/subsys_device/starthandle → handle | Enumeration after cursor; 0 on no match. |
| 3 FIND_DEVICE | vendor/device/starthandle → handle | Same cursor convention; native helper demo uses wildcard -1 IDs. |
| 4 FIND_CLASS | class/starthandle → handle | Matching class enumeration. |
| 5 FIND_CAPAB | starthandle/capability → cappos | PCI capability offset, 0 when absent. |
| 6 SET_POWER | starthandle/powerstate → oldpowerstate | Native pci_set_power_state return stored in this field. |
| 7 ENABLE | starthandle → result | Native pci_enable_device status in result. |
| 8 DISABLE | starthandle | Disable device; outer return 0. |
| 9 RELEASE | starthandle | Release recorded regions; **does not execute cleanup stream**. |
| 10 REQUEST | starthandle/res_name/releasecode → result | Request all device regions, then record name/cleanup stream globally on success. result contains native status. |
| 20/21/22 READBYTE/WORD/LONG | starthandle/offset → confdata/result | Zero confdata then 1/2/4-byte config read; native PCI BIOS status in result. |
| 23/24/25 WRITEBYTE/WORD/LONG | starthandle/offset/confdata → result | Low 1/2/4 bytes written to configuration; native status in result. |
| 30 GETBASE | starthandle/basenum → start/end/flags | Machine resource start and **inclusive** end, Linux resource flags. |
| 31 GETINFO | starthandle → busnum/devnum/funnum/irq | Linux IRQ number and PCI slot/function identity. |
| 32 GETNAME | starthandle/res_name | Copies NUL-terminated device name to user buffer. No output-buffer length field exists. |

Unknown command returns EINVAL. Other dispatches usually return ioctl success
even when result reports failure. The raw pointer/basenum implementation does
not define reliable errors for invalid handles or resource indices. A modern
implementation must not dereference arbitrary supplied kernel pointers.
Evidence: K4 `drivers/char/amithlon_pci.h:6-60`, `irq.c:371-525,1514-1526`;
BIN `pci_find_device:0xb812c9c0-0xb812c9ff`, `pci_request:0xb812cb80-0xb812cbdf`.

Cleanup stream is a compact **interpreted hardware-operation bytecode**, not x86
machine code. At each record: byte 0 BAR index, byte 1 operation, byte 2 type.
Types 0xa0/0x90/0x80 select 1/2/4-byte values with an 8-bit offset in byte 3.
Types 0xe0/0xd0/0xc0 select the same widths with a 16-bit big-endian offset in
bytes 4..5 (byte 3 is skipped). Values follow the header, big-endian; one-byte
values consume a two-byte slot. Total record sizes are 6/6/8 or 8/8/10 bytes.
Operations 0=write, 1=read/discard through dummy accumulator, 2=delay via repeated
outb(0,0x80). I/O-vs-memory access comes from the BAR's Linux resource flags.

Unknown type ends interpretation. **Historical parser excludes that terminator
from its allocation/copy, so execution can read beyond the copied stream.**
Lengths, BAR bounds and allocation/user-copy failures also lack adequate checking.
The protocol's intended effects are specified; invalid/truncated stream behavior
is U and not a deterministic ABI to reproduce. Stream consumer examples and
required device-reset effects need later inspection.

Any ioctl on minor 255 and its close release the **global** recorded device list
and execute cleanup streams; explicit command 9 skips streams. Runtime opens
`/dev/amipci` in main/reset paths, showing cleanup is a real consumer operation.
Evidence: K4 `find_code_size`, `execute_release_code`, `release_device`,
`release_all_devices`; BIN `reset_amipci`, `main:0xb811e7ed-0xb811e817`.

## Direct I/O ports

BIN calls **iopl(3)** in `direct_access_reset:0xb81228ec` and
`direct_access_install:0xb8123238`, with failure leading to diagnostics/abort.
The Linux i386 syscall is 110. This grants the old runtime/native integration
path direct port-I/O privilege; it is separate from UAE_READ_IOPORT. PS/2 and
emulated ISA hardware handlers contain direct input/output instructions. TEST
`ps2test.c` exposes keyboard/mouse guest-register operations; kernel MKBD is not
established as the base runtime's input path.

The identical owned reference confirms a successful level-3 port read on both
old and modern kernels. The modern kernel consumes CLI/STI protection faults
as no-ops at emulated level 3 and retains IF; old CPU IOPL 3 permits CLI/STI to
change IF. A fixed-section linear disassembly of BIN finds 37 `in`, 26 `out`
and no decoded CLI/STI or flag push/pop instructions. This supports direct port
access as the visible consumer requirement; generated/loaded/alternate-entry
code and runtime dependence on actual interrupt privilege remain unknown.
Cross-kernel reference, pinned disassembly and inventory.

UAE_READ_IOPORT, if used by another consumer, takes user pointer addr, u32 count,
u16 port (two bytes trailing padding). Each u16 output is
`(low_TSC & ~0x000f) | (inb(port) & 0x08)`, truncated to 16 bits. It samples with
local interrupts disabled. Count and output-buffer validity are unchecked inside
the loop. A VGA-retrace interpretation is H; the caller chooses the port and no
base literal call was decoded. Source: K4 `irq.h:35-39`, `irq.c:1487-1512`.

## Graphics ABI and capability fallback

Standard framebuffer calls are confirmed: GET_FSCREENINFO 0x4602,
GET_VSCREENINFO 0x4600, PUT_VSCREENINFO 0x4601, PUTCMAP 0x4605 and PAN_DISPLAY
0x4606. The exact i386 structures are included in the layout appendix. Resource
addresses are physical, color bitfields/pitches affect guest-visible pixels, and
console mode transitions are separate KDSETMODE operations.

| Custom command | Payload / direction | Defined behavior, backend errors and consumer evidence |
| --- | --- | --- |
| FILL_RECT `91827364` / `0x05792ca4` | W, `amithlon_fill`, 24 bytes | Pixel rectangle/color/virtual stride. Base runtime probes at `0xb812f120`, uses at `0xb812fda5`; failure leaves acceleration disabled. |
| COPY_RECT `91827365` / `0x05792ca5` | W, `amithlon_copy`, 28 bytes | Source/destination rectangle, stride; overlap handling matters. Probe `0xb812f1b0`, consumer `0xb812ff5f`. |
| BLIT_TEMP `91827366` / `0x05792ca6` | W, `amithlon_blittemplate`, 44 bytes; nested data pointer | Monochrome template, two colors, source offset/pitch, ROP3. Probe `0xb812f2b0`, consumer `0xb81302c9`. Matrox implementation returns EINVAL immediately; RIVA supports selected architectures. |
| SET_CURSOR `91827367` / `0x05792ca7` | W, four user pointers, 16 bytes | RIVA consumes 64 u32 words (32×32 two planes) and four entries in each RGB u8 array; palette entry 0 transparent. Consumer `fb_SetSpriteImage:0xb81340be`. |
| POS_CURSOR `91827368` / `0x05792ca8` | W, x/y/on u32, 12 bytes | Set cursor visibility/location, with console cursor ownership priority. Probe `0xb812f31c`, further consumers `0xb8134bcc,0xb8134ef3,0xb8134fa1`. |
| COMPLETE_COPY `91827369` / `0x05792ca9` | W, 44-byte `amithlon_copy_complete` | Later header/backend addition; independent source/destination pitches and ROP. Matrox supports replace=0x0c/XOR=0x06; Radeon switch is commented out. No base literal call found; U later consumer. |
| DRAW_LINE `91827370` / `0x05792caa` | W, 32-byte `amithlon_line` | Later addition; offset/Bpp/color/stride. RIVA and Radeon have backend implementations; no base literal call found, U. |
| CROSS_4MB `0x76287492` | R, backend-specific scalar output | Matrox capability query. No base call found; U later consumer. |
| MAXCLOCK `0x76287493` | R, backend-specific scalar output | Backend clock limit: e.g. Radeon/3DFX return 240000. Units and consumer fallback need validation; no base call found. |

These are plain numeric commands: the kernel has no encoded structure-size check
for them. Specific implementations copy structures/user data and return EFAULT or
EINVAL for invalid/unsupported operations. Synchronous engine-idle waits occur
in several drawing paths; assuming asynchronous completion would change semantics.
The full success/error matrix is in KERNEL_DELTA's VIDEOABI/backend records.

Base BIN explicitly probes fill/copy/template support and stores capability
flags; drawing functions branch between acceleration and software paths.
Evidence: `init_fb_picasso:0xb812f0df-0xb812f2e0` and the subsequent drawing
excerpts. Thus a compatible unsupported-operation response is meaningful; **all
historical GPU acceleration engines are not established minimum requirements**.
Pixel layout, panning and display memory semantics remain requirements even when
software drawing is selected. Cursor fallback completeness still needs testing.

K4 VESA metadata override: PUT_VSCREENINFO with `nonstd=19690901` replaces the
cached mode description without programming hardware. GET_VSCREENINFO returns
that description. K4 also relaxes several backend pan/virtual-size checks while
common fbmem checks remain. No decoded BIN literal establishes this particular
VESA magic as a base requirement; external native/display helpers remain U.
Source: K4 `drivers/video/vesafb.c:251-258`, `fbmem.c`; PAN/VESA records.

## Storage and late driver loading

The base runtime invokes the private **UAE_GET_IDENT=0x54785683** command during
disk enumeration (`add_disks:0xb812a543`). IDE-SCSI copies exactly four drive-name
bytes, e.g. the drive->name storage; source does not promise additional output
length or a fifth terminating byte. EFAULT on failed copy; unknown commands
EINVAL. K4 `drivers/scsi/ide-scsi.c:959-973` is the implementation evidence.

SG_GET_SCSI_ID=0x2276 returns a 32-byte `sg_scsi_id`: host/channel/target/lun/type,
two s16 queue-depth fields, and two reserved ints. Amithlon writes **removable
into unused[0]**, offset 24. BIN requests this struct at `0xb812a660`. Its later
use must be checked before claiming that every field is indispensable. K4
`drivers/scsi/sg.c:831-849` and K0 `include/scsi/sg.h:150-160` specify the extension.

Standard discovery calls also include HDIO_GET_IDENTITY
(0x030d), SCSI_IOCTL_GET_IDLUN (0x5382), and CDROM/SG controls. Legacy SG command
paths use **64-byte SG v3 `sg_io_hdr` write/read packets**, not the older 36-byte
`sg_header`. `do_scsi_command_fn:0xb81247a2` sets interface_id='S';
`0xb812486c` writes 64 bytes and `0xb8124888` calls the `saveread` trampoline
for a 64-byte completion, checking both return lengths. It sets timeout=3600000
milliseconds and direction to -1 (none), -2 (to device), or -3 (from device).
Command, transfer and sense buffers are nested process pointers. These details
match K0 `include/scsi/sg.h:95-129`, `drivers/scsi/sg.c`, `sg_new_write` and
`sg_new_read`. The layout appendix covers the complete submission/completion
structure. An SG_IO-only replacement is not demonstrated equivalent to this
write/read transport. `/proc/scsi/scsi` and `/proc/scsi/sg/host_strs` are
parsed for topology/IDE-SCSI identification. Modern naming/discovery translation
is required if these paths are retained; old storage-controller drivers need
not be copied to reproduce this interface.

Extended replay 178 finds the supplied image, then opens `host_strs` with
O_RDONLY|O_LARGEFILE and receives ENOENT. A native memchr fault follows.
The saved add_disks excerpt passes fopen64's result to fgets without a NULL
check, making absence of this path a strong causal hypothesis. Public run 180
loads the matching modern native SG module, verifies zero SCSI hosts and
current proc endpoints, and confirms this legacy path remains absent.
Historical sg_proc_hoststrs_info emits one line per host and EOF for an empty
host list. This read-only topology interface must be evaluated independently
of physical SG transport and historical controller drivers. A guarded userspace
zero-host view is a candidate, not yet validated runtime compatibility.
Exact calls, source locations, fault and native-driver evidence.

Guest startup calls `pciinsmod S:pci_modules`; its configuration associates PCI
IDs with Linux module names/parameters and supports PATH=. The supplied
`insmod.linux` is a separate static ELF32 at 0x08048000 with old module syscalls
create_module=127, init_module=128, delete_module=129, query_module=167. See
module syscall excerpts,
bootpartition manifest, original
`sources/imported/amigaos-xl-bootpartition/{startup-sequence,pci_modules}`.
These helpers are **not the core emulator executable**. Old Linux .o module
formats/internal APIs cannot be presumed compatible with a modern kernel.

The runtime also loads native user ELF relocatables/hooks. Supplied patch1_timer.o
imports ioctl/intfd/da_maybe_reenable_HOOK; patch2_vec.o imports signal/mmap64 and
emulator hook names. These are userspace hook dependencies, not kernel EXPORT_SYMBOL
requirements. Timer patch symbols,
fault patch symbols. Whether later
updates introduce additional kernel commands remains U; no global absence claim
is justified by inspection of base BIN alone.

## Boot/proc/configuration contract

| Interface | Direction and content | Lifetime / failure / confidence |
| --- | --- | --- |
| Kernel command line | Bootloader→kernel/runtime: `init=/linuxrc`, `root=/dev/ram0`, `initrd`, `ramdisk_size`, `leavepages`, `vga`, `console_level`; `video=dovesa` chooses fallback backend. Original small recipe uses leavepages=5000; big uses 7400. | Kernel parameters configure environment; runtime also opens `/proc/cmdline`. Exact original recipes in isolinux.cfg. C. |
| Runtime key=value boot parsing | `/proc/cmdline` whitespace-separated tokens containing '=' are split into key/value and supplied to put_config. Runtime reads options such as loadroms, cachesize, do_noflags/do_hardflush/do_constjump/do_fpu, logfifosize, goldengate, ioblix, asynchronous_io, unmask_intr, readonly, maxalign. | Stored through the 0x81000 page. Exact option value meanings are partly opaque emulator configuration, not new kernel ioctls. Mapping errors can abort; missing proc read logs and skips parse in parse_boot. C/I, boot/config strings. |
| `/linuxrc.symbols` | Filesystem→runtime name/address dictionary. | Required startup asset; failure exits. Native module compatibility depends on matching symbol addresses. C. |
| `/proc/cpuinfo` | Kernel→runtime CPU/frequency text. | parse_proc_mhz reads frequency; calibration/fallback/precision must be verified. C static use, U exact timing tolerance. |
| `/proc/%d/cmdline`, `/proc/sysvipc/sem` | Kernel→restart cleanup enumeration. | kill_brethren has a confirmed static 1..32767 target bound (0xb811dc60, 0xb811dd05); modern runs 168/176 observe three complete ranges. Imported 2.4.12-ac1/K4 PID_MAX is 0x8000. Cleanup matching, general modern PID namespaces and restart behavior remain untested; keep runtime isolated. Evidence. C bound/selected calls, U broader cleanup semantics. |
| `/tmp/direct_access`, `/tmp/cmdline` | Runtime/helper configuration and restart handoff. Both are present in the supplied verified initrd: 729-byte loader/device records and 7-byte `<nada>` placeholder. Original xcat confirms Linux-side reads in historical run 019. | Original inode bytes and live comparison. Startup producer is the supplied filesystem, not a newly required kernel writer. Complete parsing/restart grammar remains U. C presence/content and selected use. |
| Environment variables | getenv direct calls decoded only in linked libc machinery: locale, allocator, timezone, loader/PATH handling. | No Amithlon-specific getenv call is established in the decoded base-runtime portion. This does not exclude helper/generated consumers. C negative finding, U broader requirements. |
| `/proc/kmsg`, private syslog 102 | K4 nonblocking kmsg uses operation 102 and returns 0 on empty log. | Source interface exists; no base BIN kmsg path/direct syslog stub identified. amithlon_readlog uses its own FIFO/hook. U consumer dependency. |
| `/dev/mkbd`, `/proc/mkbd` | Optional kernel raw keyboard byte stream/injection/counters. | K4 optional/config-disabled interface; no base BIN path identified. Direct PS/2/iopl path has positive evidence. U later consumer. |
| `/proc/version` and exported symbols | K4 branding and optional irq_simulate kernel export. | No base consumer dependence established. Native user hook names must not be confused with kernel exports. U. |

## Boundaries for a future compatibility implementation

The evidence supports an **i386 compatibility target**, with fixed 32-bit wire
structures and syscall semantics. Any x86-64 host implementation must evaluate
IA32 execution and explicitly marshal the historical payloads; native pointer
widths or native ioctl sizeof values would break the interface.

Minimum behaviors to validate first: boot/symbol assets; RAM enumeration and
physical-view mappings; shared config page; executable cache and data trampolines;
FPF watched-page dispatch; legacy signal context; IRQ/TSC notification/rearm;
PCI enumeration/ownership/cleanup; bounded framebuffer storage and capability
fallback; storage discovery/traffic. This is a validation sequence, not a final
architecture or a promise that every historical mechanism belongs in a module.

Unresolved items requiring Phase 4 or an isolated historical experiment:

1. Complete guest/native/physical/DMA address relationships, including Fast RAM,
   page-zero firmware use, PCI MMIO aliases and every direct-access producer.
2. FPF generating instruction formats, registration call chain, signal masks,
   task lifetime and whether a signal shim can match required context/latency.
3. Exact timer calibration, acceptable lateness/jitter and SMP/TSC assumptions.
4. Complete graphics fallback/error matrix, palette/offset formats and BIOS/VESA
   mode-switch path; no direct vm86 dependency was proven here.
5. Helper/module/update consumers beyond base BIN, actual Linux module ownership
   and native Amiga driver access/DMA. Source absence of a dedicated DMA ioctl
   does not mean no DMA requirement.
6. Modern execution policies for fixed address zero, RW data execution, JIT RWX,
   direct I/O privilege and legacy signal frames. They have not been tested here.
7. Live errno/return behavior on malformed requests and race paths: retain known
   valid behavior without assigning meaning to historical undefined accesses.

## Exact i386 structure appendix

Numbers below are compiler-verified **byte offsets**, followed by field size.
All unspecified padding remains padding; do not pack structures differently.
Signedness/pointer meaning is defined by K4 `irq.h`, `amithlon_pci.h`,
`amithlon.h`, `include/linux/fb.h`, `include/scsi/sg.h`, `include/linux/rtc.h`,
and i386 sigcontext.h.
All layouts here align to 4 bytes. Pointers are process u32 addresses except the
ignored fpf.task and historically exposed PCI handles. Complete machine-readable
fields are in wire-layouts.json.

### `struct __irq_request_arg` — 8 bytes

| Field | Offset | Bytes |
| --- | ---: | ---: |
| `sig` | 0 | 4 |
| `flags` | 4 | 4 |

### `struct irq_stat` — 20 bytes

| Field | Offset | Bytes |
| --- | ---: | ---: |
| `kstat_interrupts` | 0 | 4 |
| `irq_handler_interrupts` | 4 | 4 |
| `irq_handler_sent_interrupts` | 8 | 4 |
| `irq_count` | 12 | 4 |
| `sig_count` | 16 | 4 |

### `fpf_data` — 12 bytes

| Field | Offset | Bytes |
| --- | ---: | ---: |
| `task` | 0 | 4 |
| `addr` | 4 | 4 |
| `handler` | 8 | 4 |

### `ioport_data` — 12 bytes

| Field | Offset | Bytes |
| --- | ---: | ---: |
| `addr` | 0 | 4 |
| `count` | 4 | 4 |
| `port` | 8 | 2 |

### `pcidata` — 92 bytes

| Field | Offset | Bytes |
| --- | ---: | ---: |
| `command` | 0 | 4 |
| `busnum` | 4 | 1 |
| `devnum` | 5 | 1 |
| `funnum` | 6 | 1 |
| `vendor` | 8 | 4 |
| `device` | 12 | 4 |
| `subsys_vendor` | 16 | 4 |
| `subsys_device` | 20 | 4 |
| `class` | 24 | 4 |
| `starthandle` | 28 | 4 |
| `capability` | 32 | 4 |
| `powerstate` | 36 | 4 |
| `basenum` | 40 | 4 |
| `offset` | 44 | 4 |
| `res_name` | 48 | 4 |
| `releasecode` | 52 | 4 |
| `cappos` | 56 | 4 |
| `handle` | 60 | 4 |
| `oldpowerstate` | 64 | 4 |
| `result` | 68 | 4 |
| `confdata` | 72 | 4 |
| `start` | 76 | 4 |
| `end` | 80 | 4 |
| `flags` | 84 | 4 |
| `irq` | 88 | 4 |

### `amithlon_fill` — 24 bytes

| Field | Offset | Bytes |
| --- | ---: | ---: |
| `sx` | 0 | 4 |
| `sy` | 4 | 4 |
| `width` | 8 | 4 |
| `height` | 12 | 4 |
| `colour` | 16 | 4 |
| `vxres` | 20 | 4 |

### `amithlon_line` — 32 bytes

| Field | Offset | Bytes |
| --- | ---: | ---: |
| `sx` | 0 | 4 |
| `sy` | 4 | 4 |
| `dx` | 8 | 4 |
| `dy` | 12 | 4 |
| `offset` | 16 | 4 |
| `Bpp` | 20 | 4 |
| `colour` | 24 | 4 |
| `vxres` | 28 | 4 |

### `amithlon_copy` — 28 bytes

| Field | Offset | Bytes |
| --- | ---: | ---: |
| `sx` | 0 | 4 |
| `sy` | 4 | 4 |
| `dx` | 8 | 4 |
| `dy` | 12 | 4 |
| `width` | 16 | 4 |
| `height` | 20 | 4 |
| `vxres` | 24 | 4 |

### `amithlon_copy_complete` — 44 bytes

| Field | Offset | Bytes |
| --- | ---: | ---: |
| `sx` | 0 | 4 |
| `sy` | 4 | 4 |
| `dx` | 8 | 4 |
| `dy` | 12 | 4 |
| `width` | 16 | 4 |
| `height` | 20 | 4 |
| `spitch` | 24 | 4 |
| `dpitch` | 28 | 4 |
| `op` | 32 | 4 |
| `oldpitch` | 36 | 4 |
| `Bpp` | 40 | 4 |

### `amithlon_blittemplate` — 44 bytes

| Field | Offset | Bytes |
| --- | ---: | ---: |
| `sx` | 0 | 4 |
| `sy` | 4 | 4 |
| `width` | 8 | 4 |
| `height` | 12 | 4 |
| `colour0` | 16 | 4 |
| `colour1` | 20 | 4 |
| `offset` | 24 | 4 |
| `pitch` | 28 | 4 |
| `data` | 32 | 4 |
| `rop3` | 36 | 1 |
| `vxres` | 40 | 4 |

### `amithlon_setcursor` — 16 bytes

| Field | Offset | Bytes |
| --- | ---: | ---: |
| `data` | 0 | 4 |
| `red` | 4 | 4 |
| `green` | 8 | 4 |
| `blue` | 12 | 4 |

### `amithlon_poscursor` — 12 bytes

| Field | Offset | Bytes |
| --- | ---: | ---: |
| `x` | 0 | 4 |
| `y` | 4 | 4 |
| `on` | 8 | 4 |

### `struct fb_bitfield` — 12 bytes

| Field | Offset | Bytes |
| --- | ---: | ---: |
| `offset` | 0 | 4 |
| `length` | 4 | 4 |
| `msb_right` | 8 | 4 |

### `struct fb_fix_screeninfo` — 68 bytes

| Field | Offset | Bytes |
| --- | ---: | ---: |
| `id` | 0 | 16 |
| `smem_start` | 16 | 4 |
| `smem_len` | 20 | 4 |
| `type` | 24 | 4 |
| `type_aux` | 28 | 4 |
| `visual` | 32 | 4 |
| `xpanstep` | 36 | 2 |
| `ypanstep` | 38 | 2 |
| `ywrapstep` | 40 | 2 |
| `line_length` | 44 | 4 |
| `mmio_start` | 48 | 4 |
| `mmio_len` | 52 | 4 |
| `accel` | 56 | 4 |
| `reserved` | 60 | 6 |

### `struct fb_var_screeninfo` — 160 bytes

| Field | Offset | Bytes |
| --- | ---: | ---: |
| `xres` | 0 | 4 |
| `yres` | 4 | 4 |
| `xres_virtual` | 8 | 4 |
| `yres_virtual` | 12 | 4 |
| `xoffset` | 16 | 4 |
| `yoffset` | 20 | 4 |
| `bits_per_pixel` | 24 | 4 |
| `grayscale` | 28 | 4 |
| `red` | 32 | 12 |
| `green` | 44 | 12 |
| `blue` | 56 | 12 |
| `transp` | 68 | 12 |
| `nonstd` | 80 | 4 |
| `activate` | 84 | 4 |
| `height` | 88 | 4 |
| `width` | 92 | 4 |
| `accel_flags` | 96 | 4 |
| `pixclock` | 100 | 4 |
| `left_margin` | 104 | 4 |
| `right_margin` | 108 | 4 |
| `upper_margin` | 112 | 4 |
| `lower_margin` | 116 | 4 |
| `hsync_len` | 120 | 4 |
| `vsync_len` | 124 | 4 |
| `sync` | 128 | 4 |
| `vmode` | 132 | 4 |
| `reserved` | 136 | 24 |

### `struct fb_cmap` — 24 bytes

| Field | Offset | Bytes |
| --- | ---: | ---: |
| `start` | 0 | 4 |
| `len` | 4 | 4 |
| `red` | 8 | 4 |
| `green` | 12 | 4 |
| `blue` | 16 | 4 |
| `transp` | 20 | 4 |

### `struct sg_scsi_id` — 32 bytes

| Field | Offset | Bytes |
| --- | ---: | ---: |
| `host_no` | 0 | 4 |
| `channel` | 4 | 4 |
| `scsi_id` | 8 | 4 |
| `lun` | 12 | 4 |
| `scsi_type` | 16 | 4 |
| `h_cmd_per_lun` | 20 | 2 |
| `d_queue_depth` | 22 | 2 |
| `unused` | 24 | 8 |

### `struct sg_io_hdr` — 64 bytes

| Field | Offset | Bytes |
| --- | ---: | ---: |
| `interface_id` | 0 | 4 |
| `dxfer_direction` | 4 | 4 |
| `cmd_len` | 8 | 1 |
| `mx_sb_len` | 9 | 1 |
| `iovec_count` | 10 | 2 |
| `dxfer_len` | 12 | 4 |
| `dxferp` | 16 | 4 |
| `cmdp` | 20 | 4 |
| `sbp` | 24 | 4 |
| `timeout` | 28 | 4 |
| `flags` | 32 | 4 |
| `pack_id` | 36 | 4 |
| `usr_ptr` | 40 | 4 |
| `status` | 44 | 1 |
| `masked_status` | 45 | 1 |
| `msg_status` | 46 | 1 |
| `sb_len_wr` | 47 | 1 |
| `host_status` | 48 | 2 |
| `driver_status` | 50 | 2 |
| `resid` | 52 | 4 |
| `duration` | 56 | 4 |
| `info` | 60 | 4 |

### `struct rtc_time` — 36 bytes

| Field | Offset | Bytes |
| --- | ---: | ---: |
| `tm_sec` | 0 | 4 |
| `tm_min` | 4 | 4 |
| `tm_hour` | 8 | 4 |
| `tm_mday` | 12 | 4 |
| `tm_mon` | 16 | 4 |
| `tm_year` | 20 | 4 |
| `tm_wday` | 24 | 4 |
| `tm_yday` | 28 | 4 |
| `tm_isdst` | 32 | 4 |

### `struct sigcontext` — 88 bytes

| Field | Offset | Bytes |
| --- | ---: | ---: |
| `gs` | 0 | 2 |
| `fs` | 4 | 2 |
| `es` | 8 | 2 |
| `ds` | 12 | 2 |
| `edi` | 16 | 4 |
| `esi` | 20 | 4 |
| `ebp` | 24 | 4 |
| `esp` | 28 | 4 |
| `ebx` | 32 | 4 |
| `edx` | 36 | 4 |
| `ecx` | 40 | 4 |
| `eax` | 44 | 4 |
| `trapno` | 48 | 4 |
| `err` | 52 | 4 |
| `eip` | 56 | 4 |
| `cs` | 60 | 2 |
| `eflags` | 64 | 4 |
| `esp_at_signal` | 68 | 4 |
| `ss` | 72 | 2 |
| `fpstate` | 76 | 4 |
| `oldmask` | 80 | 4 |
| `cr2` | 84 | 4 |

## Later Linux 7.x execution evidence

The static specification above is complemented by
modern VM measurements, performed with the unchanged runtime
under Linux 7.2.7/IA32. In experiment 028, uncompressed serial lines 67152–67155
record PID 60 opening `/dev/irq31` with flags `0x8002`, failing with `-ENXIO`,
then issuing `UAE_GET_RANGE` (`0xc004690c`) on fd -1 with a four-byte signed
selector -1, failing with `-EBADF`. It subsequently reports the line-1038
`direct_access.c` abort and receives SIGABRT. This confirms the original binary
calls the historical range-count interface at this startup stage; no emulation
of that interface was installed in run 028. The EBADF result describes the invalid
fd on modern Linux, not historical GET_RANGE error semantics.

Selected IA32 signal/context, mmap and process-layout tests also pass in that
VM. They are independent test programs; they do not establish complete runtime
or guest-device compatibility. Historical IRQ/timer/FPF observations remain
the reference for the custom services. See the
complete descendant trace.

The later first range module passes native64 and IA32
wire/copy-fault/lifetime tests. Run 040's original runtime successfully reads
count 1 and PFNs 0x10000..0x13fff, then maps its code cache and other scratch
regions through native /dev/mem. After initial identity views and a second PID
scan, it successfully installs the SIGSEGV action and requests code-cache RWX.
Uncompressed lines 134019–134020 record UAE_SET_FPF with the 12-byte payload
`{0xb8202900, 0xb7f54004, 1}`, returning -ENOSYS; the runtime reports the
line-1096 abort and SIGABRT. This confirms FPF registration is required before
further startup here and its watched address is supplied dynamically. No FPF
redirect occurs in that run. The later experimental FPF shim
implements selected ioctl/redirect behavior separately: open i386 tests observe
four redirects, but blocked-SIGSEGV mask/action preservation fails. Original
runtime run 047 passes registration through the shim then aborts on a zero-length
reset mapping; it contains no actual redirect. Full modern FPF conformance is
unachieved. See the
next-boundary transcript.

## Reproducing static verification

Dependencies: Python 3, GCC with i386 object generation, GNU binutils (`readelf`,
`objdump`, `strings`), `isoinfo`, `unrar`, and e2fsprogs `debugfs`. The probe needs
no 32-bit libc or kernel build. With the supplied folder and initial archaeology
material present:

```sh
python3 scripts/extract_runtime_media.py
python3 scripts/probe_abi_layout.py
python3 scripts/inspect_runtime.py
```

These verify pinned extracted bytes, compile an i386 metadata object and record
ELF metadata, device identities, instruction/address windows and external calls.
No mounted filesystems or binary execution are used. Full disassembly is not
retained; evidence excerpts concern external interface behavior. Static call
windows and nearest symbol attribution are aids, not control-flow proof.
The checksum-damaged ISO big initrd remains separately recorded. Historical
build/boot checks and modern implementation remain outside this phase.
Checks and inspection failures are recorded in
VALIDATION.md.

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

## Legacy SCSI host-list read interface

| Element | Evidence and scope |
| --- | --- |
| Interface/direction | Runtime opens `/proc/scsi/sg/host_strs` read-only, kernel/filesystem supplies text via reads. Confirmed original replay 178; native SG public test 180 still returns ENOENT. |
| Arguments/data | Ordinary pathname/fd/buffer read interface. Historical `drivers/scsi/sg.c::sg_proc_hoststrs_info` emits info/name lines indexed by host; empty host list emits zero bytes. No custom ioctl structure is established here. |
| Lifetime/topology | Historical callback reads native host inventory. New candidate checks zero actual hosts before publication and before exec in a closed diskless QEMU profile. Hotplug/nonzero host formatting remains unsupported. |
| Memory/error behavior | Caller uses libc FILE buffers in its native 32-bit address space. Static `add_disks` passes fopen64 result to fgets without a NULL check. Missing path followed by memchr fault is a strong causal inference; actual failing FILE argument is not captured. |
| Modern candidate | Default-off private-mount userspace view provides a zero-byte regular file and preserves native scsi/device_info inodes. Public 188 verifies both process widths, EOF/fd flags/namespace/fork/teardown; 186 rejects a real host0, and FPF regression 190 passes. Replay 192 opens/reads EOF, continues original image reads and records no native-text SIGSEGV before its VM deadline. No full guest boot or general storage support is established. |
| Semantic limits | Regular-file filesystem identity/seek/errors are not a general reproduction of historical procfs. Public EROFS is candidate behavior, not a proven historical write error. No SG transport or other SG proc endpoints are implemented. |

Historical/static/live evidence,
candidate contract, sources and tests.

## Native framebuffer activation and visible output

The original runtime uses standard FBIOGET_FSCREENINFO/FBIOGET_VSCREENINFO
and FBIOPAN_DISPLAY (0x4606), in addition to the old acceleration commands.
The pan request passes a fb_var_screeninfo buffer on the actual framebuffer
fd. Public 210 independently queries the native current mode, pans using
that structure and maps/paints/restores all 1024000 pixels; QMP confirms exact
RGB scanout. The existing syscall is sufficient for that closed native-driver
profile without extra activation kernel code or a console-owner process.

Replay 195 confirms visible native runtime reset text at 1280x800. An optional
VT-owner frontend uses standard KDGETMODE/KDSETMODE/VT_GETSTATE separately
from the emulator ABI; public tests verify normal-child cleanup, private-fd
closure, exit propagation and activation rejection. Replay 208 shows identical
later reset pixels and no Workbench before the same VM deadline. That frontend
is not established as an emulator requirement. General console coexistence,
palette/mode/cursor semantics and full guest startup remain unverified.
Exact native/runtime evidence and limits.

## Live disk-worker creation contract, 2026-10-06

Optional raw diagnostics in replay 234 confirm IA32 syscall 120 at
0xb8151dda, flags 0xb00, and PTRACE_EVENT_CLONE creating a distinct worker
task before the supervisor's existing rejection. This corroborates the
static clone consumer at add_disks:0xb812aa68. Flags request shared MM/FS/
signal dispositions and copied descriptor tables, with exit signal zero,
without CLONE_THREAD/CLONE_VFORK. The observed child-stack pointer is an
allocation, not a required constant address. Worker body, successful parent
return and application cleanup remain unobserved. FPF global owner remains
task-specific even when MM/actions are shared; do not copy registration
ownership to the worker. No custom clone syscall/kernel patch is indicated.
Raw evidence, native references, confidence and next lifecycle tests.

Public 236/238 and adapter variants 241/245 confirm the measured clone's
shared-MM/private-FD lifetimes and retained parent FPF ownership. Default-off
supervisor support now accepts this exact profile; replay 254 creates six
workers with successful parent clone returns. No worker FPF ownership is
transferred. The 150-second capture renders a Workbench-screen title/background,
without proving input or completed startup. Later map_x86_mem_fn requests
the full framebuffer aperture again; the translator returns EBUSY and the
runtime reports direct_access.c line 3347 before SIGABRT. Existing disassembly
at 0xb812dba7/0xb812dbb1/0xb812dbd1 specifies mmap(prot 3, flags 0x11), -1
test and that line literal. The overlapping VMA's actual backing at failure
is unknown; repeated-mapping compatibility needs a live snapshot and public
references before changing the guard. Contract, confidence and exact evidence.


## Verified repeated framebuffer mapping, 2026-10-06

261 resolves the backing question left open by 254: the full occupied
0x60000000,0x603e8000) mapping is rw-s /dev/fb0, native offset zero,
matching the cached native framebuffer character-node identity. The runtime
requests old mmap(prot 3, flags 0x11) over that exact extent. Historical
MAP_FIXED replaces existing mappings; the public native reference confirms
this behavior with the modern framebuffer. Exact same-backing remapping now
passes positive/negative/shared-worker tests and returns 0x60000000 in
270/274. No proprietary binary or graphics-driver patch is needed for this
measured behavior. Different extents/backing/protections and concurrent
replacement remain outside this narrowly tested userspace profile.
[Arguments, node statistics, native return and scope.

274 then renders the guest cdrom.device-unit-0 requester with no CD attached.
This is observable progress, not proof of the legacy optical-device ABI or
completed startup. Storage/media investigation.

## Native optical/SG reference, 2026-10-06

The supplied ISO is now read through native ata_piix/sr/SG in separate
public Linux 7.2.7 VMs. Two actual hosts exist; host 1 carries optical type 5
at channel/target/lun 0, exposed as sr0/sg0. The legacy host_strs file remains
absent. Native SG_GET_SCSI_ID returns unused[0]=0, and UAE_GET_IDENT returns
ENOTTY. The specific add_disks query at 0xb812a660..0xb812a68d selects type 5
at offset 16, not the removable extension at offset 24; other consumer use
of that extension remains unknown.

Native64 SG write/read succeeds with 88-byte packets; historical-width IA32
submission with count 64 returns EINVAL. Exact native GPL code requires 88
before header conversion, while its read path already accepts 64 for compat.
Public count/guard variants 280/284 confirm 88-byte submission with a genuine
64-byte header and native 64-byte completion, correct pointers/data and
no access beyond a protected header. This establishes a narrow adapter
candidate, not implemented original-runtime CD support or general SG queue
equivalence. Native references, disassembly and required scope.

The opt-in register-count adapter now passes public 302: original-count
IA32 submissions/completions return 64, protected packets and nested pointers
survive, native errors remain, and native64 retains its own packet width
under the same supervisor. Native SG additionally rejects inherited-fd
writes after fork (EPERM), confirmed untraced with matching UID 0. Fresh
child-owned opens work; parent handles remain valid. This is a modern
credential-lifetime difference, not an instruction patch or an obsolete
controller requirement. Its necessity for the runtime's measured workers
remains unknown until an optical replay. Counts, lifetime evidence and limits.

## Direct original SG session observations, 2026-10-07

Original runtime replay 335 opens /dev/sga with flags 0x8002 and submits one
64-byte header at 0x009efc04, opcode byte 0x1a, cmd_len 10 and dxfer_len 128.
The count adapter preserves visible return 64; native read returns a 64-byte
completion with zero status/host/driver/resid. Payload contents and guest
optical reads are not established. IDLUN and GET_SCSI_ID return 0; ioctl 0x322
with argument 1 returns ENOTTY. Do not infer additional command bytes from
the single inspected opcode.

One exact clone-0xb00 worker submits 32 six-byte-command headers at 0xba25f1c8:
31 opcode-0 no-data requests and one opcode-0x12 request with a 36-byte transfer.
Every write receives native EPERM. KCMP_FILE and KCMP_VM prove the same native
open-file description and MM; KCMP_FILES proves copied descriptor tables.
Recorded UID/GID/capability values match. No worker read, wait or close is
observed within the bounded replay; later usage is unknown. PIDs, pointers
and retry counts are observed instances, not ABI constants.

The native driver's exact compiled check uses objective real_cred, while
override_creds changes subjective cred. A compatibility session must preserve
its queue without weakening that native check. Public inherited/reopened-fd
and IA32 wait controls validate the observer. Full argument/evidence table,
native operand proof and limitations.

## Complete original SG argument observations, 2026-10-07

Read-only modern replay 365 resolves previously opcode-only packets. The parent
sends `1a080500800014b80001`, cmd_len 10, FROM_DEV, 128 bytes, timeout 1,000 ms,
zero sense pointer/capacity, no vectors and usr_ptr zero. Native completion has
zero status/host/driver/resid. Four trailing command bytes are observed; their
purpose/stability is unknown and no canonical six-byte rewrite is specified.

The exact-profile worker sends `000000000000` (55 measured no-data requests) and
`120000002400` (one 36-byte INQUIRY), cmd_len 6, timeout 3,600,000 ms, sense
capacity 128, no vectors and usr_ptr zero. These 56 writes still receive EPERM.
The containing command and INQUIRY-output VMAs are shared guest-backed memory;
the sense destination is ordinary anonymous Linux memory in their shared MM.
No worker completion/signal/wait contract follows from rejected submissions.

Public broker run 372 validates those command/header profiles for ordinary
buffers along with queue/error/lifetime references. Its version-4 private IPC
is an implementation experiment, not a historical ABI addition. Actual
guest-backed command/data copies and device frontend remain required.
Per-field arguments, line evidence, confidence and limits,
public native/reference results.

## Public guest-buffer copy mechanism, 2026-10-07

Independent tests through 387 now verify native SG with guest-backed command/
output buffers and a private bounded userspace copy helper. Under an explicit
never-override VM policy, existing proc/mem access supports writable reserved
guest mappings and rejects tested protected aliases/anonymous pages. Both
IA32/native header widths, command reads, 128-byte sense and data copies pass;
same-PID exec cannot redirect an old handle to a new MM. Default-policy controls
demonstrate anonymous RO permission override and are intentionally refused by
the helper. No historical Amithlon ioctl or binary interface is added by this
internal mechanism or VM parameter.

Native protected FROM_DEV references accept submission, fail EFAULT at read,
and consume the completion, consistent with prior ordinary-buffer references.
The helper itself maps failed/short copies to EFAULT; the future frontend must
preserve native queue/fault timing rather than infer it from successful copying.
These fixtures use self-opened reference sessions to isolate memory semantics.
They do not solve original inherited SG credentials by reopening each worker.
The owner broker and copier are not yet integrated; concurrent calls, signal/
blocking semantics, permission changes and original guest CD access remain open.
Role bounds, exact evidence, policy and lifetime coverage.

## Joined public storage transport, 2026-10-07

Run 397 joins the native owner and guest copier for two live exact-profile
IA32 workers and a native64 caller. It validates queued INQUIRY/READ10/MODE
error, complete headers, guest-backed data, anonymous sense, duplicate pack_id,
opaque cookies, reverse selection, protected-output completion consumption and
checked command-read failure. It preserves native error payloads as returned;
the queued error prefix is zero in native and owner references, unlike the
earlier serialized prefix five. Do not specify a universal stale-data pattern.

Raw proc/mem reads can access the tested NONE PFN alias even under never write
policy. The revised private helper checks readable mappings, with a stationary
exec/VMA-state requirement; this is not an atomic native user-copy replacement
against uncooperative mapping changes. Paired disabled forwarding and copy/MM/
selected-FPF regressions pass through 402. These private packet/control formats
are implementation experiments, not Amithlon ABI additions. Native SG drivers
and original binaries remain unchanged. Actual device/ioctl/dup/close/wait/
signal/owner-death behavior and unchanged-runtime integration remain open.
Field preservation, native controls, failures and current scope.

## New experimental SG endpoint, 2026-10-07

A caller-context frontend now implements the independently evidenced SG header
and native-owner behavior in public tests on Linux 7.2.7. Its frontend/backend
misc devices, ACK/DONE/session wire and statistics ioctl are newly designed
internal interfaces, not recovered historical Amithlon ABI. Read/write uses
64-byte IA32 and 88-byte native64 headers, preserves submitted pointers/cookies,
and consumes completions before output copying. The actual original runtime
still uses the previous observed SG path and is not connected to this endpoint.

Public shared-MM workers, fork/exec rejection, file references, RO/NONE faults,
stale responses and empty-queue backend-close wakeup pass; signal interruption,
pending cancellation, broader ioctls and actual original parent/TUR module
requests remain unresolved. Use the earlier original packet evidence to decide
integration rather than infer undocumented ABI from the new private wire.
Module contract, evidence and scope.

## Exact module packet/signal reference and remaining identity ABI, 2026-10-07

Public module tests now reproduce the exact original parent MODE bytes/null
sense/1,000-ms timeout and worker TUR/INQUIRY with 128-byte sense/3,600,000-ms
arguments. These are preserved arguments, not decoded meaning for undocumented
extra bytes or timeout-accuracy results. Empty-read SIGUSR1/EINTR/SA_RESTART
matches native SG for both widths; pending last-close/reopen and owner SIGKILL
are tested modern lifecycle behavior, not a complete historical signal ABI.

Original run 365 confirms successful SCSI_IOCTL_GET_IDLUN (0x5382) and
SG_GET_SCSI_ID (0x2276); current frontend identity queries remain ENOTTY. Its
0x322 query returns ENOTTY and is HDIO_SET_UNMASKINTR by original/modern headers.
Native identity data/session setup must precede first data submission. No
proprietary bytes/source changes or original frontend integration are claimed.
Exact source/line references and remaining semantics.

## Late worker optical requests, 2026-10-07

Confirmed unchanged-runtime external calls in run 479: the shared-MM/copied-fd
worker submits four READ TOC forms and one-sector READ(10) requests at LBAs
16 and 0. All use the 64-byte IA32 header, direction -3, command length 10,
sense capacity 128, timeout 3600000 ms and zero flags/iovec/pack ID/user cookie.
CDB/data can be reserved PFN mappings while sense is ordinary anonymous memory.
The existing compatibility allowlist rejected these shapes with EOPNOTSUPP;
that is a prototype limit, not a historical ABI requirement.

Exact bytes, argument addresses and verified serial entry/exit line pairs.
Native run 487 measures repeatable success for all six, bounded TOC metadata and
exact supplied-ISO sectors. Public runs 503/504 validate the optional implementation
and parameter-only rejection control at both widths. These public successes do
not prove original AmigaOS CD mounting or modern boot. Error/short-transfer
behavior for these commands remains unknown, since the observed native replies
all have zero status/host/driver/residual/sense-written. Duration equivalence
between distinct requests is not required by the tests.

Run 491 adds read-only worker-state evidence: the wrapper waits for its emulator
child; six actual workers are in IA32 IPC SEMOP and the optical worker is sleeping
at the final sampled deadline. SEMOP pointers/operation values are not inspected,
and no protocol inference is drawn from those wait locations alone.
Tree bounds, source and observation limits.

Original extension replay 506 confirms two worker TOC commands with 64-byte
successful writes/reads and zero status/host/driver/residual. It does not issue
READ(10) during the 600-second observation, so public exact-ISO sector tests
must not be reported as original AmigaOS CD reads. The altered request sequence
requires completed-buffer observation before assigning a cause. The same public
ELF32 reference now measures matching full TOC payloads/completion fields on
2.4.12-ac1 and 7.2.7, and exact ISO READ sectors on both. Native modern submit
count 64 fails with EINVAL and retry count 88 succeeds, retaining a logical
64-byte header and read. This reference executes neither emulator nor FPF/count
supervisor; it does not prove the original runtime's copy-back buffers match.
Identical reference and scope.

Completed original TOCs in run 513 have matching 12/20-byte short records and
zero completion fields, but allocation bytes through offset 35 retain inquiry
text instead of fresh-reference zeros. Inquiry-seeded native runs 022/516 now
reproduce every original observed allocation byte and completion field on both
kernels. Request-history-dependent tails are a measured native behavior for
these sequences, not a justification to invent tail or residual semantics.
Complete captures and limits.
Verified serial locations and remaining boundary.

Native INQUIRY seed references differ at response offsets 2/3 (historical
`00 21`, modern `05 32`), while vendor/product/revision and subsequent entire
TOC allocations agree. Runtime dependency on those fields is unknown; do not
assert general INQUIRY response equivalence or rewrite them as established ABI.
Exact data, driver-path limits and proposed comparison.


## Native early signal-state evidence versus historical ABI, 2026-10-07

The read-only diagnostic now binds through the existing supervisor after
successful historical SET_FPF and clears on disable, replace, owner exit or
exec. Its misc ioctls and fixed u64 event wire are new diagnostic interfaces;
the proprietary runtime does not call them. Historical registration/redirect
behavior and proprietary payloads remain unchanged.
Public/default-off controls and integration.

The original first 64 native watched faults in run 563 have blocked set zero,
handler `0xb80f4e50`, raw flags `0x16000000`, action mask zero and successful
metadata status. Later debugger mask queries are also zero. Each captured IP
pairs exactly with an existing FPF redirect. The historical registration's
nonzero gate and the native SIGSEGV handler address are distinct fields and
must not be conflated. Earlier proc SigCgt sets alone did not expose this
handler address or these flags. Prefix coverage cannot establish later state
or eliminate the known public blocked-signal preservation failure.

## Native SysV IPC: observed original wait subset (2026-10-07)

Run 587 supplies 12 stable sampled i386 IPC SEMOP calls: syscall 117, call 1,
semids 0–5, one operation, index 0, operation -1 and flags zero. Direction is
userspace argument bytes into the kernel; successful ordinary decrement consumes
a token, or blocks pending the value condition. Six-byte wire is unsigned-short
index, signed-short operation, signed-short flags, little-endian x86. The sixth
IPC operand is ignored for SEMOP and is nonzero in the original records.
Modern IA32 Linux supplies this interface natively. Public identical ELF32
references confirm value/wait-count behavior against original 2.4.12-ac1;
native64 observers can query the same IA32-created sets within the same IPC
namespace. No Amithlon-specific kernel semaphore modification is evidenced.

Original sampled buffers are readable Linux process VAs close to the reported
worker SP; these are not fixed or physical addresses. Pointer/call/buffer
checks and scalar queries are separate observations. Kernel entry-time copies,
intermediate changes, complete producer graph, signal/SEM_UNDO/race behavior and
runtime GETPID dependency remain unknown. Historical GETPID/SETVAL quirks are
measured separately and do not justify emulation without runtime dependence.
Wire, exact coordinates, errors, original samples and limitations,
historical/native scalar reference.

## Observed IPC creation and producer subset (2026-10-07)

Final run 595 retains seven i386 SEMGET calls, IPC selector 2: key zero
(IPC_PRIVATE), one semaphore, flags 0777; actual returns are IDs 0 through 6.
The original main task submits +1 SEMOP operations to index zero, flag zero;
250 retained posts and 250 matching worker decrements on set 4 return zero.
Four initial index-zero decrement calls on other sets remain open. Entry-time
six-byte user reads supplement the prior pending samples, but shared-MM races
before the kernel's later copy remain possible. The current trace retains no
SEMCTL; **1363 omitted entries at the last counter and the final counter tail
are unknown**, so no whole-run GETPID absence is claimed.

These are standard Linux userspace-to-kernel SysV IPC interfaces, provided by
IA32 compatibility on the installed x86-64 kernel. Set/PID values and buffer
addresses are runtime coordinates, not fixed ABI constants. Successful posts
and consumers demonstrate native functionality; no extra kernel semaphore
ABI is justified. Original error, signal-interruption, removal/undo lifetime
and command dependencies beyond the observed prefix remain unestablished.
Wire, raw arguments/returns, static wrapper evidence, tests and coverage.

## Observed storage producers and blocked-mask checkpoint (2026-10-08)

Run 602 adds verified external caller evidence: retained +1 operations on set
4 originate at two `amithlon_hardbeginio_fn` call sites; set 5 posts originate
at `amithlon_scsibeginio_fn`; negative waits originate at `workfun`. These
labels come from the supplied static sidecar, confirmed by the live wrapper,
candidate return word and direct E8 target. They describe observed boundaries,
not a reconstructed queue structure. The counter prefix has 1832 SEMOP and
seven SEMGET entries with zero SEMCTL; later counter tail remains unknown.
No kernel semaphore emulation is indicated.

At 480 seconds, original main task 68 has proc blocked mask
`0xfffffffffffbfeff`, including SIGSEGV. This revises any assumption that the
original runtime never blocks SIGSEGV during startup. All 336 retained native
fault events remain unblocked; proc and fault reads are separate and do not
prove a blocked watched fault. Aggregate native counters covering unretained
faults are the next gate. The known public ptrace blocked-state preservation
failure remains unresolved; this observation is not a fix or full fault ABI
conformance result.
Exact source coordinates, failed assertion and limits.

## Aggregate native mask evidence (2026-10-08)

The separately versioned 56-byte `AFO_AGGREGATE_STATS_1` query is a private
observer interface, not a proprietary-runtime dependency. Its existing BIND,
event and 32-byte STATS wires are unchanged. Run 618 measures 29,696 watched
faults across 58 closed bindings, all with SIGSEGV unblocked, including 29,176
omitted detailed payloads. A separate proc checkpoint again blocks SIGSEGV;
no blocked watched fault is established. Final open-binding masks/counts remain
unknown. Public native32/64 masked omitted faults validate the observation and
reproduce the existing ptrace mask/handler loss. Full historical early-fault
semantics remain required independently of their unproven role in this stall.
Exact wire, lifetime, evidence and limits.

## Eight-sector observation1049,2026-10-10

The unchanged original runtime's frontend write carries header64, direction
FROM_DEV-3, CDB length10, data16384, timeout3600000 and flags0. Exact CDB
`28000000cfab00000800` selects unsigned LBA53163/count8. It receives EOPNOTSUPP
before owner/native forwarding. This is a private compatibility policy/capacity
refusal; the runtime's original interface is unchanged. Native1051 returns exact
16384 data with write88/read64-or88 in both widths, normal completion fields and
guards. Out-of-media count8 replies return driver8/sense18/info1/residual0, with
all16384 error data matching the immediately preceding valid transfer despite
zeroed input. No universal zero-fill rule follows.
Measured request,
native complete-byte reference.
The framed write is our new private ABI, not a proprietary-runtime interface.
Its240-byte prefix/version7, error precedence and queue lifetime now pass
strict builds and owned gate1054. Original-runtime1056 records successful
8-sector53163 and6-sector53171 reads.
Specification.


## Persistent placement is a launcher mechanism, 2026-10-10

The confirmed runtime interface remains ordinary IA32 write4 to a regular
`/newdisk/uaefiles/diskfile_haage` inode. Native reference1080–1082 now places
that image on ext4/virtio-blk and binds the same pathname; full bytes and file
identity pass. Its explicit IA32 fsync118, parent-directory fsync and clean
unmount belong to owned test code, not discovered proprietary runtime calls.
The native reference files survive a fresh read-only VM. No compatibility
ioctl, storage device ABI or proprietary flush requirement is inferred from
this result. Original open creation flags, flushing and Amiga cache lifetime
remain unknown. Evidence,
owned calls,
pathname mount/stat checks.

## Observed persistent regular-file writes, 2026-10-10

Runtime1087 records seven IA32 write4 calls, measuredFD54/PID87, count/result1024,
on inode13/device254:0, effectiveflags0x8002. Before/after pathname identity samples
match the bound9MiB regular image. Offsets match1077 and cover all four changed
FFS blocks; independent inspection finds exactly the owned64-byte marker and
unchanged prior entries. Descriptor/task/inode/device numbers remain per-run.
No native SG block-write command or new proprietary ioctl is inferred.

Native64 fsync74/FIFREEZE belongs to the owned checkpoint monitor. Native1084
first verifies FIFREEZE/FITHAW and read/thaw-write behavior. These are Linux
launcher operations, not discovered emulator calls. Fresh1089 displays64 marker
bytes but duplicates the fallback marker. Fresh1092 preserves the marker-free
fallback and reads the exact marker without guest recreation; the expected-block
comparison file is owned verification data, not a runtime ABI.
Measured calls and limits,
source control.

## Statistics clock interface, 2026-10-10

Confirmed static interface: `newcpu_showstate_fn` calls the supplied dictionary's
`time` symbol at 0xb814f070 with NULL. The wrapper issues IA32 syscall 13 and
returns Linux seconds. The routine compares that result with `oldtime.0` plus
one, logging the difference when unequal. A static VSync-handler counter resets
to 50 before calling through `newcpu_showstate_HOOK`; live hook dispatch/rate is
unobserved. This is userspace clock sampling, not a special IRQ31 ABI or a direct
timer-expiration measurement. Bad-pointer behavior is not exercised by this
NULL call. Modern 1087/1092 each contain five notices with difference two;
historical 013/051 serial logs are empty, preventing that comparison.
Addresses, bounded disassembly and next test.

The modern IA32 dispatch is confirmed by the installed generated syscall table
as 13 -> sys_time32 -> __ia32_sys_time32. The similarly named __ia32_sys_time
wrapper is not that table entry; its initial use as a diagnostic target captures
zero records in owned 1121. Corrected owned 1123 passes 81 paired calls, including
NULL, guarded four-byte output and EFAULT without changing syscall semantics.
First-exec runtime selection 1126 captures the waiting launcher only; this is a
coverage failure. A separate private explicit-child control passes owned 1129,
then observes 198 successful NULL calls from emulator child 72 in runtime 1133.
All results equal entry Linux realtime seconds. Six steps of two seconds occur
between calls separated by 1.16–1.25 monotonic seconds. These ordinary Linux
clock reads need no new Amithlon-specific clock ABI based on this evidence.
Private root_pid/attach_pid controls are owned instrumentation, not discovered
runtime interfaces. Amiga date/time behavior, individual notice attribution and
guest timer/VBlank accuracy remain unverified.
Dispatch, failures and ownership,
paired runtime measurements.

## Complete public timing-fixture observation,2026-10-10

Replay1163 runs the unchanged public native helper with the scoped userspace
execution adapter and exports all356 owned result bytes. The DOS-only gndump
utility adds no new runtime/kernel interface. CRC32 and exact screenshot glyphs
validate all absolute timestamps, elapsed values and status fields. Applying
the documented epoch convention gives date-scale consistency; sampled endpoint
differences of1.366674–1.429133 seconds remain nonsimultaneous observations,
not a prescribed ABI correction. No time-setting semantics or timezone policy
are inferred. Complete evidence.

## Paired full public native-clock reference,2026-10-10

Original2.4.12-ac1 replay064 now completes the identical modern1162 disk and
public helpers after an explicit gzip framing/length control. Full356-byte
records and all six statuses/elapsed calculations validate on both kernels.
After the documented epoch conversion, historical sampled endpoint residuals
are-0.036999 to-0.029341 seconds; modern1163 residuals are+1.366674 to+1.429133.
These are nonsimultaneous reads in different CPU/memory/boot profiles. They
establish observable differences without specifying a correction, timezone
policy or kernel cause. No new proprietary interface or source is reconstructed.
Paired records and limits.
