# Amithlon source archaeology

Investigation date: 2026-10-05. Scope: Phases 1 and 2. At the end of those
phases, no historical build,
boot attempt, emulator execution, kernel behavior edit, or modern implementation
has been performed.

Subsequent user-supplied media now provides the missing runtime and boot files;
see [media inspection](MEDIA_INSPECTION.md). The inventory below records the
initial Internet acquisition and comparison, before that media was supplied.
The subsequent [Phase 3 ABI investigation](AMITHLON_ABI.md) verifies that the
ISO's original source archive matches our downloaded source and documents actual
runtime dependencies separately from the later Kernel 4 interface superset.
Later work has established a historical boot/reference baseline and a Linux
7.2.7 comparison VM. New compatibility code is isolated in modern/kernel,
modern/userspace, modern/include and modern/tests. The first IRQ31 range module
and its exact tested scope are documented in
MODERN_CAPABILITIES; historical imported sources remain
unchanged. These later additions are not part of the historical patch delta.

## Findings and evidence rules

The workspace was empty at the start: no files, source trees, Git repository,
configs, or binaries. The material below was acquired from the Internet during
this investigation. The principal comparison is **pristine Linux 2.4.37.9 versus
the published Kernel 4 source release**.

Confirmed: the published patch applies with `--fuzz=0`, and its reconstructed
tree has the same file paths and contents as the downloaded Kernel 4 source
tree. There are **129 changed paths: 67 additions and 62 modifications; 370
unified-diff hunks; 34,174 added and 2,234 deleted lines**. This is the distribution
delta, not a count of essential emulator integration. See
validation logs,
application log,
empty reconstruction residual,
and complete regenerated diff.
Independent diff validation also confirms
identical per-file hunk and line counts between published and regenerated diffs.

“Confirmed” means directly observable in the acquired material; “strong inference”
means supported by callers, comments, or recurrence across releases; “hypothesis”
means plausible but unverified; “unknown” means evidence is missing. A kernel
interface being present does **not** establish that a particular emulator binary
uses it. No emulator source or emulator executable has been recovered here.

## Acquisition and provenance

The pristine release came from [kernel.org's Linux 2.4 archive](https://www.kernel.org/pub/linux/kernel/v2.4/).
The primary patch and release binaries came from the
[Amithlon SourceForge project, maintained under `milanca`](https://sourceforge.net/projects/amithlon/files/Archive/).
The project's archive README identifies the patch's intended base as 2.4.37.9.
The full source releases came from the
[snkbitten kernel-source archive](https://amithlon.snkbitten.com/files/source/).
Saved directory listings are in `evidence/*-index.html`; they record the actual
links found rather than guessed filenames.

Acquisition manifest records exact URLs, downloaded
sizes, retrieval times and SHA-256 digests for all 13 downloads. The digests are
reproducibility identifiers; upstream signatures were not authenticated. Mirror
timestamps are not original publication dates. SourceForge lists the principal
patch in June 2010; the mirror lists later copy dates. Source comments identify
Bernd Meyer in `drivers/mtd/mtduae.c:1-18`, Dmitry Fedorov in
`drivers/char/irq.c:1-10`, and Gary Colville's framebuffer conversions in
`drivers/video/{radeonfb.c,riva/fbdev.c}`. Kernel 4's
`fs/proc/proc_misc.c:225` identifies Milan M. and June 2010. These are attribution
clues, not a reconstructed chain of authorship for every hunk.

## Source inventory

Paths are workspace-relative. Downloaded archives remain in `sources/downloads/`;
historical extraction directories have been preserved without build or cleanup.
The reconstruction is a separate copy of pristine source with the published patch
applied solely for comparison.

| Material / path | Version from top-level Makefile | Regular files | Status / significance |
| --- | --- | ---: | --- |
| `sources/pristine/linux-2.4.37.9/` | 2.4.37.9 | 12,707 | Pristine upstream baseline, downloaded `.tar.xz`. |
| `sources/imported/kernel4-release/linux-2.4.37.9-amithlon/` | 2.4.37.9 | 12,774 | Published patched tree, `.tar.bz2`; principal analysis target. |
| `sources/amithlon/linux-2.4.37.9-from-patch/` | 2.4.37.9 | 12,774 | Reconstructed tree; validated against the published tree. |
| `sources/imported/kernel300src/300src/` | 2.4.19-pre4 | 11,450 | Kernel **3.00**, not Linux 3.x. Archive includes generated build files. |
| `sources/imported/new_kernel_src/new_kernel_src/` | 2.4.19-pre4 | 11,377 | Updated historical kernel source; downloaded from `source/new_emubox/`. |
| `sources/imported/linux_src/linux-2.4.12ac1-amithlon/` | 2.4.12-ac1 | 11,676 | Earlier kernel source; downloaded from `source/emubox/`. Includes `arch/um` from its upstream ancestry. |
| `sources/amithlon/amithlon-2.4.37.9.diff` | Against 2.4.37.9 | 1 patch | Published primary patch, retained in Git. |
| `sources/imported/amithlon-300-patch/gary.patch` | Claimed left tree `linux-2.4.19-pre4` | 1 patch | 1,147 diff records, heavily contaminated with generated files, duplicate `include/asm` copies and deleted embedded upstream patches. |

Machine-readable tree inventory records versions,
top-level entries and counts. `2.4.12-ac1` is confirmed by Makefile fields;
its original upstream `-ac1` baseline has not been independently validated.
Likewise, a trusted pristine 2.4.19-pre4 baseline was not acquired. The secondary
patch's left side includes 2016 timestamps and filesystem changes: its label alone
does not make it a clean upstream comparison. Its raw counts (+128,610/-976,490)
must not be interpreted as the Amithlon ABI's size. Two deleted embedded patches
alone account for 968,287 deleted lines; see
secondary patch index.

Not present in the initial acquisition: a Linux 7.x source tree, the proprietary emulator executable/source,
`smallird.gz`, `bigird.gz`, the actual `/linuxrc` boot program, ROM images,
`loadlin.exe`, LILO/GRUB/ISOLINUX configs from a boot installation, or a historical
toolchain. Kernel 3.10 was mentioned by the installation guide but its source was
not acquired. The remote `source/emubox/` listing also offers upstream
`linux-2.4.12.tar.bz2`, `linux-2.4.18.tar.bz2`, and `patch-2.4.19-pre4.bz2`; these
were discovered but not downloaded. No claim is made that every historical
release has been recovered.

## Configurations, scripts, documentation and binaries

Each acquired Amithlon tree includes `.config` and `.config.old`; the older three
also have `.menuconfig.log`. Kernel 4 contains generated
`include/linux/autoconf.h`. Kernel 4's `.config` selects i386/Pentium III,
uniprocessor, no highmem, ELF loading, TSC timing, initrd, framebuffer drivers,
modules without modversions or automatic kmod loading, and packet sockets without
INET or UNIX sockets. It disables `CONFIG_MKBD`, `CONFIG_MTD`, `CONFIG_INPUT` and
USB. Thus presence of the optional keyboard/MTD code is not proof that it ran in
this configuration. The config contains an unset then set `CONFIG_X86_TSC` entry;
the generated header does too. Preserve this evidence before regenerating configs.
Evidence: `.config:16-18,29,64-74,98-100,120,150,168-174,545-551,625,748-794,895`.

All trees carry the usual kernel Makefiles, `Rules.make`, configuration scripts
and upstream `Documentation/`. Kernel 4's `cb` and `ci` are historical shell
snippets, not portable build recipes. `cb` invokes an absent external emulator
checkout's `./makehaage`, copies a kernel to a floppy as `emubox.gz`, and invokes
LILO; `ci` also writes a floppy. Neither was run. The absolute paths demonstrate
that this source release is not a complete emulator build environment.

Retrieved documentation:

| Document | Local evidence | Meaning / limitation |
| --- | --- | --- |
| SourceForge archive README | `sources/downloads/sourceforge-archive-README.txt` | Separates kernel variants and Linux-side driver packs; warns packs need corresponding releases. |
| [Kernel starter guide](https://amithlon.snkbitten.com/files/install/help-files/AmithlonKernel.pdf) | `evidence/AmithlonKernel.txt` and original PDF | Reports a CentOS 3 i386 / GCC 3.2.3 build environment; practical historical report, not an exhaustive compiler compatibility proof. |
| [Installation guide, part 1](https://amithlon.snkbitten.com/files/install/help-files/AmithlonInstallGuide2016-Pt1.pdf) | `evidence/AmithlonInstallGuide2016-Pt1.txt` and original PDF | Describes CD boot files and command lines using `/linuxrc`, initrd, `leavepages`, and framebuffer settings. No actual boot config acquired. |

`sources/imported/kernel4/kernel4` is a **Linux x86 bzImage**, identified by `file`
as 2.4.37.9, built 2010-06-17 with `milan@milan-desktop` in its version string.
It is not an ELF emulator executable. The guides and `cb:7` also identify
`emubox.gz` as a kernel filename; do not infer emulator ELF class from that name.

`sources/imported/Drivers4/Drivers4/` contains 122 Linux driver objects, an Amiga
`C/pcilist` executable, driver-loading configuration and associated Amiga support
files. `Drivers4-patch/Drivers4-patch/` includes `net/crc32.o` and a replacement
`S/pci_modules`. Linux objects inspected are ELF32 i386 relocatables. Older source
trees also contain an ELF32 dynamically linked `scripts/lxdialog/lxdialog` and
eight accompanying `.o` files each; these are configuration-tool leftovers.
Binary inventory records classifications of ELF files
and selected other binaries. No downloaded executable was executed.

The inspected `r8169.o` records **GCC 2.95.3** in `.comment` and
`kernel_version=2.4.37.9` in `.modinfo`: see
compiler evidence and
module evidence. This does not prove that the
downloaded bzImage used the same compiler, nor that these driver packs match this
particular June 2010 image; the archive README explicitly distinguishes variants.

## Build dependencies visible in source

Upstream `Documentation/Changes:51-55,72-137` lists GCC 2.95.3, GNU make 3.77,
binutils 2.9.1.0.25 as historical minimums, recommends GCC 2.95.x, and discusses
later supported compilers up to GCC 4.1 on some architectures. It expressly does
not support GCC 4.2 onward. i386 boot uses GNU assembler; menuconfig needs host
ncurses, xconfig needs Tcl/Tk, and module installation historically uses modutils.
These are source-declared requirements, not a reproduced build result. Python 3,
GNU patch/diff and archive tools are our archaeology dependencies, not kernel
build dependencies.

The current host reports GCC 16.2.1, binutils 2.47 and make 4.4.1. No build was
attempted in this phase. Phase 6 must establish an isolated i386 toolchain and
retain original errors; the old MTD file and config syntax defects identified in
`KERNEL_DELTA.md` must not be silently fixed in the preserved trees.

## Delta size and changed subsystems

The following counts include data, comments, generated headers and editor backups.
They are exact counts of signed unified-diff lines, not semantic line counts.

| Subsystem/path group | Files | Added | Deleted |
| --- | ---: | ---: | ---: |
| `arch/i386` | 6 | 177 | 14 |
| `cb` | 1 | 10 | 0 |
| `ci` | 1 | 4 | 0 |
| `.config` | 1 | 923 | 0 |
| `.config.old` | 1 | 883 | 0 |
| `drivers/char` | 10 | 2,741 | 9 |
| `drivers/mtd` | 2 | 150 | 1 |
| `drivers/net` | 11 | 1,070 | 11 |
| `drivers/pci` | 1 | 211 | 5 |
| `drivers/scsi` | 3 | 10 | 5 |
| `drivers/sound` | 2 | 3,547 | 2 |
| `drivers/video` | 26 | 2,875 | 796 |
| `fs` | 1 | 9 | 1 |
| `fs/proc` | 3 | 715 | 2 |
| `include/asm-i386` | 2 | 2 | 2 |
| `include/linux` | 52 | 20,312 | 1,383 |
| `include/net` | 1 | 6 | 0 |
| `include/video` | 1 | 481 | 0 |
| `init` | 1 | 1 | 0 |
| `kernel` | 2 | 29 | 3 |
| `mm` | 1 | 18 | 0 |

Three logo headers alone account for +14,423/-1,380; two editor backups for +4,236;
configs/generated autoconf for +2,858; ALSA headers for +3,065; generated radio
soundmodem tables for +1,059; Fedorov support headers for +1,628. Removing only
logos, backups and generated config artifacts leaves +12,657/-854 across 121
paths, still including hardware support and library/header imports.

A deliberately named **core candidate cohort**, not a minimum port estimate,
contains 17 files and +2,870/-18: `setup.c`, `i8259.c`, `time.c`, `fault.c`,
`mm/init.c`, `irq.c`, `irq.h`, `amithlon_pci.h`, `pci.c`, the changed i386
`processor.h`/`irq.h`, `bootmem.h`, `timex.h`, `uae.h`, `pci.h`, `sched.c` and
`mm/bootmem.c`. Driver `irq.c` alone contributes 2,111 lines including inherited
generic IRQ code and a long revision history. Framebuffer ABI support is outside
this cohort and must still be investigated. No defensible exact count of
**essential emubox-dependent** code exists until the consumer is inspected.

The complete per-file list below and per-hunk CSV
make the comparison auditable. All 129 paths are classified in
[KERNEL_DELTA.md](KERNEL_DELTA.md); its appendix maps files to behavioral records.

| Changed file | State | Added | Deleted | Hunks |
| --- | --- | ---: | ---: | ---: |
| `arch/i386/kernel/dmi_scan.c` | changed | 17 | 3 | 3 |
| `arch/i386/kernel/i8259.c` | changed | 1 | 1 | 1 |
| `arch/i386/kernel/setup.c` | changed | 57 | 5 | 7 |
| `arch/i386/kernel/time.c` | changed | 91 | 2 | 4 |
| `arch/i386/mm/fault.c` | changed | 3 | 2 | 2 |
| `arch/i386/mm/init.c` | changed | 8 | 1 | 2 |
| `cb` | added | 10 | 0 | 1 |
| `ci` | added | 4 | 0 | 1 |
| `.config` | added | 923 | 0 | 1 |
| `.config.old` | added | 883 | 0 | 1 |
| `drivers/char/amithlon_pci.h` | added | 62 | 0 | 1 |
| `drivers/char/Config.in` | changed | 1 | 1 | 1 |
| `drivers/char/irq.c` | added | 2,111 | 0 | 1 |
| `drivers/char/irq.h` | added | 282 | 0 | 1 |
| `drivers/char/keyboard.c` | changed | 2 | 2 | 1 |
| `drivers/char/magic_kbd.c` | added | 264 | 0 | 1 |
| `drivers/char/Makefile` | changed | 4 | 1 | 2 |
| `drivers/char/mem.c` | changed | 1 | 0 | 1 |
| `drivers/char/misc.c` | changed | 4 | 0 | 2 |
| `drivers/char/pc_keyb.c` | changed | 10 | 5 | 3 |
| `drivers/mtd/Config.in` | changed | 2 | 1 | 1 |
| `drivers/mtd/mtduae.c` | added | 148 | 0 | 1 |
| `drivers/net/8139too.c` | changed | 2 | 2 | 1 |
| `drivers/net/hamradio/soundmodem/sm_tbl_afsk1200.h` | added | 72 | 0 | 1 |
| `drivers/net/hamradio/soundmodem/sm_tbl_afsk2400_7.h` | added | 72 | 0 | 1 |
| `drivers/net/hamradio/soundmodem/sm_tbl_afsk2400_8.h` | added | 72 | 0 | 1 |
| `drivers/net/hamradio/soundmodem/sm_tbl_afsk2666.h` | added | 75 | 0 | 1 |
| `drivers/net/hamradio/soundmodem/sm_tbl_fsk9600.h` | added | 302 | 0 | 1 |
| `drivers/net/hamradio/soundmodem/sm_tbl_hapn4800.h` | added | 93 | 0 | 1 |
| `drivers/net/hamradio/soundmodem/sm_tbl_psk4800.h` | added | 373 | 0 | 1 |
| `drivers/net/natsemi.c` | changed | 4 | 4 | 4 |
| `drivers/net/setup.c` | changed | 1 | 1 | 1 |
| `drivers/net/winbond-840.c` | changed | 4 | 4 | 4 |
| `drivers/pci/pci.c` | changed | 211 | 5 | 10 |
| `drivers/scsi/ide-scsi.c` | changed | 7 | 2 | 2 |
| `drivers/scsi/scsi.c` | changed | 1 | 1 | 1 |
| `drivers/scsi/sg.c` | changed | 2 | 2 | 2 |
| `drivers/sound/i810_audio.c` | changed | 2 | 2 | 1 |
| `drivers/sound/i810_audio.c~` | added | 3,545 | 0 | 1 |
| `drivers/video/amithlon.h` | added | 84 | 0 | 1 |
| `drivers/video/aty/atyfb_base.c` | changed | 2 | 0 | 1 |
| `drivers/video/aty128fb.c` | changed | 25 | 26 | 13 |
| `drivers/video/aty128.h` | changed | 1 | 1 | 1 |
| `drivers/video/clgenfb.c` | changed | 2 | 2 | 1 |
| `drivers/video/Config.in` | changed | 0 | 1 | 1 |
| `drivers/video/cyber2000fb.c` | changed | 2 | 2 | 1 |
| `drivers/video/fbcon.c` | changed | 160 | 23 | 11 |
| `drivers/video/fbcon-cfb32.c` | changed | 28 | 2 | 2 |
| `drivers/video/fbmem.c` | changed | 10 | 2 | 2 |
| `drivers/video/matrox/matroxfb_accel.c` | changed | 152 | 2 | 2 |
| `drivers/video/matrox/matroxfb_base.c` | changed | 105 | 2 | 6 |
| `drivers/video/radeonfb.c` | changed | 396 | 296 | 54 |
| `drivers/video/radeon.h` | changed | 1 | 1 | 1 |
| `drivers/video/riva/accel.c` | changed | 208 | 26 | 7 |
| `drivers/video/riva/fbdev.c` | changed | 788 | 196 | 35 |
| `drivers/video/riva/Makefile` | changed | 1 | 1 | 1 |
| `drivers/video/riva/nv4ref.h` | changed | 1 | 1 | 1 |
| `drivers/video/riva/nv_setup.c` | added | 213 | 0 | 1 |
| `drivers/video/riva/nv_type.h` | added | 58 | 0 | 1 |
| `drivers/video/riva/rivafb.h` | changed | 6 | 0 | 1 |
| `drivers/video/riva/riva_hw.c` | changed | 458 | 164 | 30 |
| `drivers/video/riva/riva_hw.h` | changed | 47 | 16 | 13 |
| `drivers/video/riva/riva_tbl.h` | changed | 35 | 13 | 16 |
| `drivers/video/tdfxfb.c` | changed | 80 | 9 | 11 |
| `drivers/video/vesafb.c` | changed | 12 | 10 | 4 |
| `fs/Config.in` | changed | 9 | 1 | 1 |
| `fs/proc/kmsg.c` | changed | 4 | 1 | 1 |
| `fs/proc/proc_misc.c` | changed | 20 | 1 | 4 |
| `fs/proc/proc_misc.c~` | added | 691 | 0 | 1 |
| `include/asm-i386/irq.h` | changed | 1 | 1 | 1 |
| `include/asm-i386/processor.h` | changed | 1 | 1 | 1 |
| `include/linux/ainstr_fm.h` | added | 132 | 0 | 1 |
| `include/linux/ainstr_gf1.h` | added | 227 | 0 | 1 |
| `include/linux/ainstr_iw.h` | added | 375 | 0 | 1 |
| `include/linux/ainstr_simple.h` | added | 158 | 0 | 1 |
| `include/linux/asequencer.h` | added | 1,017 | 0 | 1 |
| `include/linux/asoundef.h` | added | 227 | 0 | 1 |
| `include/linux/asound.h` | added | 832 | 0 | 1 |
| `include/linux/asoundid.h` | added | 97 | 0 | 1 |
| `include/linux/autoconf.h` | added | 1,052 | 0 | 1 |
| `include/linux/biglogo2.h` | added | 4,521 | 0 | 1 |
| `include/linux/biglogo.h` | added | 8,489 | 0 | 1 |
| `include/linux/bootmem.h` | changed | 1 | 0 | 1 |
| `include/linux/compat/atomic.h` | added | 24 | 0 | 1 |
| `include/linux/compat/bitops.h` | added | 28 | 0 | 1 |
| `include/linux/compat/dma.h` | added | 38 | 0 | 1 |
| `include/linux/compat/errno.h` | added | 50 | 0 | 1 |
| `include/linux/compat/file.h` | added | 70 | 0 | 1 |
| `include/linux/compat/fs.h` | added | 98 | 0 | 1 |
| `include/linux/compat/hardirq.h` | added | 28 | 0 | 1 |
| `include/linux/compat/init.h` | added | 36 | 0 | 1 |
| `include/linux/compat/interrupt.h` | added | 22 | 0 | 1 |
| `include/linux/compat/io.h` | added | 34 | 0 | 1 |
| `include/linux/compat/Makefile` | added | 11 | 0 | 1 |
| `include/linux/compat/module.h` | added | 84 | 0 | 1 |
| `include/linux/compat/null.h` | added | 20 | 0 | 1 |
| `include/linux/compat/poll.h` | added | 26 | 0 | 1 |
| `include/linux/compat/processor.h` | added | 26 | 0 | 1 |
| `include/linux/compat/proc_fs.h` | added | 32 | 0 | 1 |
| `include/linux/compat/.release` | added | 45 | 0 | 1 |
| `include/linux/compat/sched.h` | added | 84 | 0 | 1 |
| `include/linux/compat/sched.imp` | added | 65 | 0 | 1 |
| `include/linux/compat/smp_lock.h` | added | 30 | 0 | 1 |
| `include/linux/compat/spinlock.h` | added | 95 | 0 | 1 |
| `include/linux/compat/system.h` | added | 40 | 0 | 1 |
| `include/linux/compat/tqueue.h` | added | 31 | 0 | 1 |
| `include/linux/compat/uaccess.h` | added | 173 | 0 | 1 |
| `include/linux/compat/uaccess.imp` | added | 100 | 0 | 1 |
| `include/linux/compat/version.h` | added | 38 | 0 | 1 |
| `include/linux/compat/wait.h` | added | 40 | 0 | 1 |
| `include/linux/df/assert.h` | added | 85 | 0 | 1 |
| `include/linux/df/pr.h` | added | 73 | 0 | 1 |
| `include/linux/df/save_flags_and_cli.h` | added | 24 | 0 | 1 |
| `include/linux/df/strdup.h` | added | 30 | 0 | 1 |
| `include/linux/df/strdup.imp` | added | 48 | 0 | 1 |
| `include/linux/keyboard.h` | changed | 12 | 0 | 1 |
| `include/linux/linux_logo.h` | changed | 1,413 | 1,380 | 1 |
| `include/linux/miscdevice.h` | changed | 1 | 0 | 1 |
| `include/linux/pci.h` | changed | 1 | 0 | 1 |
| `include/linux/pci_ids.h` | changed | 116 | 2 | 6 |
| `include/linux/pc_keyb.h` | changed | 1 | 1 | 1 |
| `include/linux/timex.h` | changed | 6 | 0 | 1 |
| `include/linux/uae.h` | added | 6 | 0 | 1 |
| `include/net/slhc.h` | added | 6 | 0 | 1 |
| `include/video/vga.h` | added | 481 | 0 | 1 |
| `init/main.c` | changed | 1 | 0 | 1 |
| `kernel/printk.c` | changed | 19 | 3 | 6 |
| `kernel/sched.c` | changed | 10 | 0 | 2 |
| `mm/bootmem.c` | changed | 18 | 0 | 2 |

## Cross-release checks and unresolved questions

`irq.c`, `irq.h`, `amithlon_pci.h` and `drivers/video/amithlon.h` are individually
byte-identical across updated 2.4.19-pre4, Kernel 3.00 and Kernel 4. The earlier
2.4.12-ac1 release has shorter IRQ and framebuffer headers. The fast fault hook,
high mmap base and PCI relocation are present in all four historical trees.
These facts support treating the interface family as deliberate; they do not
identify which emulator release uses which operations.

Open questions:

1. Where is the actual emulator ELF and its initrd boot environment, and which
   versions match the recovered kernels? Its bitness/linkage remains unknown.
2. Does it map Amiga RAM and PCI BARs at identical physical/virtual addresses,
   or use translations? No special `mmap` method is added to the IRQ driver.
3. What faulting instruction format embeds the target at saved EIP+6? How often
   does this path execute, and can normal signal delivery match its semantics?
4. Which optional graphics, SCSI identification, keyboard and log operations are
   actually used? Are fallback paths available?
5. How does boot initialize input with `CONFIG_MKBD` disabled and the normal
   keyboard initialization call removed? The absent runtime may matter here.
6. How are device ownership, DMA, low-memory BIOS/vm86 use and timer deadlines
   coordinated by the consumer? The kernel exposes unsafe global state and raw
   pointers; source behavior alone cannot establish a safe modern equivalent.
7. Are Kernel 3.00's non-core changes upstream/backports or independent Amithlon
   requirements? Its diff baseline and embedded artifacts need normalization
   before using its raw delta as evidence.

Recommended next investigation: recover a matching emulator/initrd from a known
distribution, inventory its executable and boot files without running it, then
perform Phase 3's ELF/interface inspection against the recovered kernel headers.
Prioritize RAM range discovery, the fast-fault protocol, IRQ 31 timer delivery,
PCI addressing and framebuffer calls. Architecture selection must wait for this
consumer evidence.

## Reproducing this comparison

`scripts/fetch_sources.py` downloads and verifies the pinned archives in the
manifest. `scripts/prepare_sources.py` extracts missing trees, reconstructs the
primary patched tree with GNU patch and records a complete GNU diff. Then:

```sh
python3 scripts/fetch_sources.py
python3 scripts/prepare_sources.py
python3 scripts/analyze_delta.py
```

The last command indexes all 370 hunks, checks that all changed files have
classification records, and compares tree contents including symlink targets.
It does not compare timestamps, ownership or permission bits. Large downloaded
archives/trees are excluded from Git; the manifest, primary patch, comparison,
scripts and evidence reports preserve reproducibility.

### Later recovered startup inputs

The verified supplied bigird contains `/tmp/direct_access` (inode 1616,
729 bytes) and `/tmp/cmdline` (inode 1617, 7 bytes). These were omitted from
early modern initramfs experiments, then recovered directly and confirmed via
original xcat in historical run 019. BOOT_CONFIG records
bytes/hashes, loader records, negative input experiment and modern correction.
This is a boot-environment finding, not another kernel patch delta.


## Modern-source acquisition checkpoint, 2026-10-07

The installed 7.2.7-1-cachyos vmlinux/header/config/symbol-version reference
remains available; the full corresponding kernel source remains absent.
The official 7.2.7-1 packaging recipe and source-release candidate are now
identified, but a bounded local recipe download fails DNS. No archive or
verified signature is present and no installed-binary rebuild equivalence
is established. This does not affect the separately validated external
modules or substitute for a full source tree before core-fault changes.
Primary-source provenance and exact failed acquisition.

New modern diagnostics are isolated under `modern/kernel/fault_observe` and
`modern/userspace/fpf_entry_observe.h`, with public tests/build scripts and
retained source snapshots. They are read-only evidence tools, not additional
historical kernel deltas or a complete replacement of the historical FPF hook.
Public observer,
original prefix and failures.
