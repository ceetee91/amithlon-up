# Historical Amithlon boot under QEMU

Date: 2026-10-05. **The original Linux 2.4.12-ac1 kernel and original /linuxrc
runtime boot to Workbench under QEMU/KVM and, with the original nosleep option,
under QEMU/TCG.** AmigaShell accepts keyboard input
and executes `version` and `avail`. This is a historical VM baseline, not a
modern kernel compatibility implementation or a performance validation.



## TCG procedure when KVM is unavailable

The later restricted session has no `/dev/kvm` and cannot bind Unix sockets.
QEMU/TCG still runs with QMP on stdio; this is now the boot runner's default
transport. Its TMPDIR is the run directory so snapshot temporary files do not
require writable `/var/tmp`. Run 011 preserves the earlier failure to open a
temporary file there; run 012 verifies the corrected transport/environment but
stalls at timer initialization with the default runtime options.

A separate image adds the **original runtime's `nosleep`** boot option:

```sh
python3 scripts/prepare_historical_boot_iso.py \
  --directory sources/imported/qemu-boot-media-nosleep --nosleep

python3 scripts/boot_historical_qemu.py new-tcg-nosleep-run \
  --accel tcg --duration 60 --maps --kernel-memory \
  --exercise-input --exercise-shell \
  --cdrom sources/imported/qemu-boot-media-nosleep/amithlon-verified-initrd.iso
```

The named image directory already exists; use another directory to rebuild.
`--append` is not a BIOS ISO configuration override: the ISO's ISOLINUX file
supplies its command line. Use the separate image builder option as above.
The kernel, ISOLINUX, runtime and initrd bytes are identical to the verified
baseline components. Only the derivative ISO configuration adds `nosleep`
to the existing debug/VESA selection. Variant build record.

Run 013
reached Workbench, accepted mouse/keyboard input and executed `version` and
`avail`; the version output shows Kickstart 40.63 and Workbench 45.1.
The option selects busy waiting and can increase CPU consumption. It is a
working alternative, not a performance-equivalent KVM configuration.



Live ABI traces record a timer signal arriving
before the runtime's default wait and confirm active fast-fault redirects.
The historical TCG failure is now understood as a timing-sensitive path;
exact signal ordering was observed in an instrumented run, not retrospectively
measured in every earlier failed run.

## Original components versus our reconstruction

**This is a repackaged historical boot image containing original prebuilt
software. It is not a kernel or emulator rebuilt from source by us.** The ISO
container and selected boot configuration were created for the experiment.

| Component | Provenance | What we changed / established |
| --- | --- | --- |
| ISOLINUX bootloader | `/isolinux/isolinux.bin` from the supplied AmigaOS XL ISO | Original bytes are identical in the derivative ISO; no replacement bootloader was compiled. |
| Amithlon kernel | Original ISO `/isolinux/emubox.gz`, Linux 2.4.12-ac1 build #365 | Original precompiled bzImage, identical SHA-256 in the derivative. No kernel source build or kernel patch was used. |
| Emulator/runtime | `/linuxrc` inside supplemental bigird | Identical bytes to `/linuxrc` in the original ISO's verified smallird; neither modified nor compiled by us. |
| Runtime symbol list | `/linuxrc.symbols` inside supplemental bigird | Identical to the original smallird's symbol list. |
| Eight guest boot payloads, including ROM | Supplemental bigird's `/newdisk/uaefiles` | The ROM plus seven other named payloads are byte-identical to those in original smallird; unchanged historical files. |
| Linux initrd filesystem | Verified historical `bigird.gz` recovered from supplied `AmithlonSys.rar` | Substituted for the ISO's corrupt `bigird.gz`; gzip and filesystem contents were not regenerated. |
| AmigaOS boot disk | Supplemental bigird's `diskfile_haage` | Used as supplied. Its SHA-256 is recorded; equality to the boot disk inside the corrupt ISO bigird has not been established. |
| Boot configuration | Original `/isolinux/isolinux.cfg` | Baseline first/default line selects console_level=4 and video=dovesa; the separately recorded TCG variant also adds nosleep. Remaining lines match. |
| ISO filesystem/container and boot catalog | A separate derivative of the supplied ISO, produced with xorriso | Repackaged; boot layout/catalog metadata is replayed/generated. The resulting ISO is not byte-identical to the original. |
| BIOS and virtual PC | QEMU/SeaBIOS with KVM or TCG | Our selected VM environment, rather than an original physical PC or its firmware. |

The counted eight payloads are `shape.rom`, `0xf00000.bin`, `0xf10000.bin`,
`0xf11000.bin`, `0xf12000.bin`, `0xf13000.bin`, `uaehard.img` and `uaesana.img`.
"Original" here identifies bytes recovered from supplied historical media;
it does not assert that the complete mixed-source boot image is an untouched CD.

Provenance audit records
original/derivative member hashes, the exact configuration difference, gzip
results, runtime/boot-payload equality and the supplemental guest disk hash.
Recheck it without booting or changing source media:

```sh
python3 scripts/verify_boot_provenance.py
```

## Working configuration and procedure

Tested host: Linux 7.2.7-1-cachyos, x86_64, accessible `/dev/kvm`.
QEMU 11.1.1; SeaBIOS display reports Arch Linux 1.17.0-2-2.
Use `pc-i440fx-9.2`, KVM, `pentium3-v1`, one CPU, 256 MiB RAM, standard VGA,
and the original ISOLINUX bootloader. No network adapter or writable host disk
is attached. These settings are the tested baseline, not universal requirements.

The ISO's `bigird.gz` failed integrity verification. A **separate derivative
ISO** substitutes the verified supplemental initrd and selects debug/VESA
boot parameters. The original ISO, kernel, runtime and initrd are preserved.

From the repository root, prepare a fresh derivative image:

```sh
python3 scripts/prepare_historical_boot_iso.py
```

Existing output is refused. To retain an earlier image while creating another:

```sh
python3 scripts/prepare_historical_boot_iso.py \
  --directory sources/imported/qemu-boot-media-reproduced
```

Both directories already exist in this workspace from the documented runs.
Choose a new directory under `sources/imported` for another build. The script
verifies source hashes, gzip integrity and extracted output members, replays
the original El Torito boot configuration, and records its command and manifest.
This is a repeatable creation recipe, not a claim of byte-identical ISO output:
image metadata/timestamps may differ. The four boot members checked after
independent creation had identical hashes.

For a visible VM window, use the freshly created image's path:

```sh
qemu-system-i386 \
  -machine pc-i440fx-9.2 -accel kvm -cpu pentium3-v1 \
  -smp 1 -m 256 -vga std -display gtk \
  -nic none -snapshot -no-reboot \
  -drive file=sources/imported/qemu-boot-media-reproduced/amithlon-verified-initrd.iso,media=cdrom,readonly=on,format=raw \
  -boot d
```

The automated experiments used `-display none` and QMP screenshots, so the
GTK frontend itself has not been exercised. QEMU's installed help lists it.
The tested guest boot recipe, inside the ISO, is:

```text
emubox.gz init=/linuxrc console_level=4 root=/dev/ram0 initrd=bigird.gz vga=769 ramdisk_size=12010 leavepages=7400 video=dovesa
```

For a bounded capture without a GUI, choose a new run name:

```sh
python3 scripts/boot_historical_qemu.py baseline-new \
  --cdrom sources/imported/qemu-boot-media-reproduced/amithlon-verified-initrd.iso \
  --accel kvm --duration 60 --maps --exercise-input --exercise-shell
```

The script terminates QEMU after capturing the guest and its input response.
Optional `--kernel-memory` retains diagnostic guest kernel RAM outside Git.
Raw captures and metadata go to `sources/imported/qemu-runs/<name>/`.
The Shell input sequence assumes the observed 640x480 desktop and launcher
positions. Review screenshots to confirm it worked; accepted QMP events alone
do not prove guest command execution. No source or proprietary binary is edited.

## Observed milestones

| Milestone | Evidence and confidence |
| --- | --- |
| Original kernel executes | Kernel log identifies 2.4.12-ac1, build #365, GCC 2.95.3 19991030 prerelease. Confirmed. |
| Patched memory reservation and PCI relocation run | Kernel reports reserved RAM and relocated VGA framebuffer at guest P=0x50000000; IRQ driver major 60 registers. Confirmed for this VM. |
| Root filesystem mounts | Kernel log reports compressed RAM disk and root ext2 mounting. Confirmed; the old filesystem also emits its overdue-check warning. |
| Original runtime runs | Console reports direct-memory/IRQ setup; live i386 process mappings agree with its ELF addresses and recovered memory interfaces. Confirmed. |
| Guest desktop starts repeatedly | KVM runs 005, 007, 008, 009 and 010 show Workbench at the 60-second capture. Successful baseline, not a measured boot-time distribution. |
| Mouse reaches the guest | Run 007 moves the pointer from the initial corner to approximately (40,40); IRQ12 activity appears after input. Confirmed. |
| Guest commands execute | Run 010 opens AmigaShell and displays `Kickstart 40.63, Workbench 45.1`, then an `avail` memory table and a new prompt. Confirmed visually. |

Run records identify every raw capture
and hash; run 010
records the successful independently created image and exact QEMU arguments.
Decoded state records are in that run's evidence directory; kernel logs were
captured separately in run 008.
The desktop shows `CD0:Uninitialized`; general CD filesystem access was not
established even though BIOS/kernel boot from the CD worked.

## Failed experiments and diagnosis

| Runs | Change / result |
| --- | --- |
| 001–002 | Direct `-kernel/-initrd` boot with TCG: remains at BIOS "Booting from ROM". No Linux startup. |
| 003–004 | BIOS boot through derivative ISO with TCG: mounts root, starts runtime, then no desktop by 60 seconds. |
| 006 | Extended BIOS/TCG run with process diagnostics: no desktop by 120 seconds; PID8 has a saved rt_sigsuspend syscall frame. Linux jiffies and IRQ0 continue. |
| 011 | Stdio QMP selected; QEMU exits because snapshot temporary files default to read-only /var/tmp. Failure retained. |
| 012 | TMPDIR points inside the run directory; BIOS/TCG runs and captures state, but default runtime timer initialization still stalls. |
| 013 | Original nosleep option on a separate ISO: TCG reaches Workbench and executes Shell version/avail; mouse and keyboard verified. |
| 005, 007–008 | Change accelerator to KVM: Workbench appears. Mouse and memory interfaces captured. |
| 009 | Large single mouse movement fails to reach Shell launcher. Version/avail key events are accepted, but no Shell result appears; this is a failed UI test. |
| 010 | Independently generated ISO plus small separated mouse movements: Shell opens and both commands produce visible results. |

**Direct-boot failure has a concrete loader explanation.** The original bzImage
has protocol 0x0202 and executable setup code at file offset 0x22c:
`e8 00 04 00` begins its trampoline call. QMP in run 002 reads
`ff ff ff 37` at the corresponding loaded address 0x1022c; the CPU repeatedly
samples CS=0x1020/EIP=0x2c. The installed `linuxboot_dma.bin` disassembly at
ROM offsets 0x135–0x150 checks protocol <=0x0202 and writes 0x37ffffff to
offset 0x22c, overwriting this old setup instruction. Evidence:
ROM disassembly,
run 002 state,
and K0 `arch/i386/boot/setup.S:156-160`.
The upstream [DMA loader source, load_kernel](https://raw.githubusercontent.com/qemu/qemu/master/pc-bios/optionrom/linuxboot_dma.c)
contains the same operation; the local binary and live bytes establish the
installed behavior without assuming master equals this package. BIOS/ISOLINUX
avoids that loader. No kernel or emulator patch was used to bypass it.

At the end of the original runs the TCG stall's cause was unknown; IRQ0 and
jiffies still advanced. Subsequent timer/signal tracing
observed signal delivery before an unguarded runtime wait, and the original
nosleep option permits an uninstrumented TCG boot. This establishes a
timing-sensitive startup path and a usable alternative; exact event ordering
in the earlier untraced failures remains an inference.

## Live memory findings and limits

Run 008's main runtime child PID8 has **24 VMAs**, matching the mm map count;
the sorted list terminates at zero. Public K0 struct prefixes, pointer bounds,
PID patterns and user syscall-frame selectors support the decoder. Snapshots
were taken while the guest ran, not atomically. CR4 shows non-PAE paging.
Decoded state
retains raw headers and first/last page translations.

- Low views `0,0x80000)`, `[0x90000,0xa0000)`, `[0xc00000,0xd80000)` and
  `[0xf10000,0x1000000)` have equal process VA and **guest-machine PA** at both
  sampled ends. The `[0x80000,0x90000)` barrier remains unmapped.
- Additional RAM/backing ranges also have identity endpoints, including
  `[0x530000,0xbf0000)` and `[0x3130000,0xf4e0000)` in run 008. This does not
  independently identify each range's guest Exec memory attributes.
- Runtime physical/device mappings cover `[0x50000000,0xb0000000)`, with
  a boundary at 0x51000000. Present page-table entries do not prove every
  address names implemented hardware or valid RAM.
- `[0xb0000000,0xb0001000)` has neither sampled page present and no current
  read/write/execute VMA flags. This agrees with the protected fault-page
  mechanism; its exact dynamic registration/redirect still needs tracing.
- The runtime image begins at 0xb8048000; stack ends at 0xc0000000. An explicit
  executable backing VMA is observed among the high physical allocations.

These are guest physical addresses inside QEMU. They do not reveal or impose
equal host physical addresses. Guest-visible Exec memory lists and complete
page-by-page ownership still need direct measurement.

## Instrumentation and remaining work

Follow-up [guest/native reference tests use new derivative
initrds containing `SYS:Tests`. They preserve all 809 original guest files and
the original kernel/runtime/ROM bytes; their initrd hashes differ deliberately
from the desktop baseline. Runs 014/016 validate original helper file I/O,
1/2/3 arguments, 32 callbacks and 100 nested levels. The unchanged long
mixedmode benchmark in run 015 is incomplete at its bounded deadline. These
results complement the baseline without implying a rebuilt historical kernel
or execution on a modern kernel.

`summarize_historical_boot.py` curates logs, state and screenshots; raw RAM,
ISO derivatives, ROMs and runtime bytes stay ignored. GPL kernel export table
pairs identify printk/jiffies; the printk append helper identifies the 16 KiB
log buffer and index. Decoding evidence
and narrow disassembly excerpts document this method. Signal frames are only
decoded for consistent i386 user selectors and runtime text addresses.
Serial files were empty; no serial-console support is claimed for this image.

Subsequent live traces confirm initial control ioctls, timer signal ordering
and five active FPF redirects. Next, execute the recovered
public guest/native helper tests and investigate error,
ownership and lifetime cases. No storage write, audio/network compatibility,
long-run stability, DMA correctness or throughput claim has been tested.
Historical source reproduction remains unfinished; the isolated build
attempt is documented in [HISTORICAL_BUILD.md](HISTORICAL_BUILD.md).
