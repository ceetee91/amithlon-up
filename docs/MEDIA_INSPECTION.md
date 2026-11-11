# User-supplied AmigaOS XL media inspection

Date: 2026-10-05. Result: **keep the folder**. It contains the runtime,
initrds and boot configuration missing from the initial source inventory.
This inspection did not boot the system, execute bundled programs, reconstruct
proprietary source, or begin a modern implementation.

Follow-up [Phase 3 investigation](AMITHLON_ABI.md) confirms the same runtime and
companion symbol listing in all three usable initrds and verifies the ISO's
bundled source archive against our downloaded original source. It documents
external interfaces using static inspection without executing the runtime.

The subsequent [guest/runtime investigation](AMIGA_RUNTIME_CONTRACT.md)
also examines the guest boot payloads, public mixed-mode headers/examples,
paired 68k/i386 drivers and nested AmithlonUpdate131 readmes/objects. The
AmigaXL source archive is for the separate UAE-based product, and does not
establish source for the Amithlon-specific runtime bridge.

## Confirmed useful contents

| Original material | Evidence and use |
| --- | --- |
| `AmigaOS XL/AmigaOS XL.iso` | Bootable ISO9660/Rock Ridge/Joliet disc, volume `AmigaOS XL`, data preparer Haage & Partner. Contains `/isolinux/` boot files and `/AMIthlon/Extras/` native helper/test sources. |
| ISO `/isolinux/smallird.gz` | Gzip integrity passes; decompresses to a 2,355,200-byte ext2 image. Root contains `/linuxrc` and `/linuxrc.symbols`. |
| Initrd `/linuxrc` | 1,431,128-byte ELF32 Intel i386 executable, statically linked and stripped. No PT_INTERP segment. Entry `0xb80480f0`; load addresses `0xb8048000` and `0xb8189e60`. This identifies a concrete 32-bit process-layout requirement to investigate. |
| Initrd `/linuxrc.symbols` | Companion address/name listing. Includes `init_m68k`, `m68k_go_fn`, `compemu_reset`, `emulib_install` and related emulator symbols, supporting identification of linuxrc as the Amithlon runtime. Use as binary/interface metadata, not source reconstruction. |
| ISO `/isolinux/emubox.gz` | Linux bzImage, version **2.4.12-ac1**, build #365 dated 2001-10-17. The `.gz` name does not make it a gzip stream or an emulator executable. This supplies an original kernel/runtime pairing; Kernel 4 compatibility still needs examination. |
| ISO `/isolinux/isolinux.cfg`, `amithlon`, `small`, `debug`, `debug2` | Actual boot configuration. Specifies `init=/linuxrc`, `root=/dev/ram0`, initrd choice, `leavepages`, framebuffer mode and console level. ISO also contains `isolinux.bin` and `loadlin.exe`. |
| ISO `/AMIthlon/Extras/Testprogs-Sources/` | Source for native integration examples including PCI scanning, configuration, logging, timing, input and mixed 68k/x86 execution. Valuable independent interface/caller evidence. |
| `AmigaOS XL/AmithlonSys.rar` | Contains both initrds with passing gzip integrity, a `kern310` kernel and GRUB configuration. Preserve as an additional historical variant. |
| `AmigaOS XL/BootPartition.rar` | Amiga-side helper executables, patch objects, startup sequence and PCI module lists. Useful for runtime/device ownership and initialization investigation. |
| `AmigaOS XL/Update/`, `Kernel/`, `Driver/`, `emubox/` | Update archives, later kernels/driver packs and additional historical source/baseline archives. Not all inner archives have been analyzed yet. |

## Integrity issue

The ISO's `/isolinux/bigird.gz` **fails gzip CRC verification**. Independent
extraction with isoinfo and xorriso produces identical bytes, so this is not an
isoinfo-only extraction error. The ISO's small initrd passes verification.

`AmithlonSys.rar` supplies a different `bigird.gz` of the same compressed size
that **passes** gzip verification and expands to 12,288,000 bytes. Its small
initrd also passes but differs from the ISO's small initrd. These variants must
be recorded separately; passing gzip integrity does not establish identical
runtime content or matching release provenance. No original archive was repaired.

See ISO manifest,
supplemental initrd checks,
ISO metadata,
initrd directory,
ELF header, and
ELF segments.

## Extraction and scope

Selected inspection copies are in `sources/imported/amigaos-xl-iso/boot/` and
`sources/imported/amigaos-xl-supplemental/`. The supplied folder is unchanged.
Large media and extracted historical binaries are excluded from Git; hashes and
inspection reports are retained. The raw Rock Ridge path listing contains
historical non-UTF-8 names; it is retained as bytes. An initial UTF-8 text decode
failed and was replaced with byte-preserving acquisition.

The next investigation can proceed with static Phase 3 ABI analysis of the
recovered runtime, using the original 2.4.12-ac1 kernel and later kernel interfaces
as separate comparison targets. Inspect the supplemental initrd variants and
native test sources before assuming any particular binary/kernel combination.
