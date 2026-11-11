# Executing the historical runtime on x86-64 Linux

Date: 2026-10-05. During this configuration investigation no supplied executable
was launched, no host setting was changed, and no compatibility implementation
was written. Later [QEMU/KVM experiments](HISTORICAL_BOOT.md) executed the
runtime under its historical guest kernel. Subsequent modern VM tests
execute the unchanged runtime under an x86-64 Linux 7.2.7 **guest** kernel:
symbol loading, memory setup and child UAE-JIT startup are observed. The guest
OS does not boot; execution directly against the host remains untested.

## Answer and scope

**Yes: x86-64 Linux supports running i386 ELF32 programs when
CONFIG_IA32_EMULATION is enabled.** This supplies a 32-bit userspace execution
environment and compatible system calls under a 64-bit kernel. The executable
remains a 32-bit process; it is not converted to ELF64 or loaded as kernel code.
The x86 CPU executes its i386 instructions in compatibility mode. The kernel's
configuration name does not mean it emulates the Amiga's 68k CPU.

Upstream v7.0 retains this feature, selects the ELF loader and old compatible
signal-action support, and provides an option to disable IA32 by default.
This is evidence for a pinned 7.x reference, not a statement that every
distribution enables it. [x86 Kconfig, IA32_EMULATION and
IA32_EMULATION_DEFAULT_DISABLED](https://raw.githubusercontent.com/torvalds/linux/v7.0/arch/x86/Kconfig).
The compatible loader checks the i386 ELF machine type.
[x86 elf.h, compat_elf_check_arch](https://raw.githubusercontent.com/torvalds/linux/v7.0/arch/x86/include/asm/elf.h).

Our runtime is static ELF32/i386 ET_EXEC and has no PT_INTERP or PT_DYNAMIC.
Therefore it does not require a 32-bit dynamic linker or shared libc to load.
Its companion symbol file, boot payloads and device interfaces are separate
dependencies; static linking does not supply them. Evidence:
ELF header,
program headers, and
[runtime contract](AMITHLON_ABI.md), including `main`'s symbol-file checks and
the statically linked `int 0x80` syscall wrappers.

## Current workspace host

The read-only configuration snapshot
records the running release **7.2.7-1-cachyos**, machine **x86_64**, and:

| Observation | Meaning and limitation |
| --- | --- |
| CONFIG_IA32_EMULATION=y; CONFIG_COMPAT=y | The running kernel configuration includes i386 compatibility. |
| IA32_EMULATION_DEFAULT_DISABLED is not set; no ia32_emulation= boot argument | The inspected configuration and boot arguments do not disable it. No live executable probe was run. |
| CONFIG_BINFMT_ELF=y | ELF execution support is present. |
| /proc/config.gz and installed build/.config have identical uncompressed SHA-256 | The two configuration sources agree. |
| Installed UTS_RELEASE matches the running release | Matching kernel headers/build metadata are available under /lib/modules/7.2.7-1-cachyos/build. This does not establish a complete upstream source checkout or a successful build. |
| mmap_min_addr=65536 | Address-zero mappings need specific policy/privilege handling; this observation is not a failed mmap experiment. |
| CONFIG_STRICT_DEVMEM=y; CONFIG_IO_STRICT_DEVMEM=y | Host physical-memory/device access is restricted; these options do not recreate historical reserved RAM. |

This snapshot establishes configuration support, not successful execution of
Amithlon, conformance of its signal frames, or a guest AmigaOS boot.

The later modern VM supplies empirical evidence beyond this initial snapshot:
fixed-address i386 loading, int 0x80, old mmap, executable RW memory,
privileged page-zero mapping and selected legacy/realtime signal-context/return
checks pass. ADDR_LIMIT_3GB before exec places stack/anonymous mappings below
0xc0000000. The unchanged runtime reaches early UAE-JIT startup after narrowly
reserved VM RAM mappings. A first range-only module now passes native64/IA32
tests and allows the unchanged runtime to map code-cache/scratch and initial
identity regions. A separate experimental FPF backend passes selected context
and redirect tests but fails blocked-signal mask/action preservation. Correcting
omitted original startup configuration enables ROM/bootstrap reads, then IRQ31
signal-32 registration returns ENOSYS. IRQ/timer, full FPF and device services
are still missing. See
MODERN_VM for measured limits, retained failed tests and logs.

## Why this is insufficient for Amithlon

| Layer | Evidence | Current conclusion |
| --- | --- | --- |
| i386 instructions and standard ELF loading | Runtime ELF metadata; modern loader/Kconfig and VM trace | Unchanged runtime executes early startup under Linux 7.2.7. Full guest OS boot unproven. |
| Standard i386 system calls and legacy signals | Static syscall wrappers; primitive VM tests | Selected legacy/realtime IP/AX/CS and returns pass. Runtime-specific contexts, FPU and complete handler behavior remain unvalidated. |
| Custom IRQ, timer, PCI and fast-page-fault interfaces | AMITHLON_ABI.md: /dev/irq31, IRQ_REQUEST, UAE_SET_TIMER, PCI operations and UAE_SET_FPF; KERNEL_DELTA.md | Generic IA32 support does not implement the historical Amithlon extensions. |
| Identity guest RAM, low mappings and physical-offset namespace | MEMORY_MODEL.md: map_x86_mem, amithlon_addmem and reserved-PFN pools | Requires a deliberately reproduced environment. A 32-bit process alone does not establish these mappings. |
| Guest drivers and old native helper modules | AMIGA_RUNTIME_CONTRACT.md: register bridge, MMIO callbacks, imported runtime internals and device transports | Requires compatible runtime interfaces and host services beyond loading the main ELF. |

Thus **keeping the existing 68k emulator/JIT binary is a credible investigation
path**, but an unmodified runtime boot on a stock modern kernel is not proven.
There is no evidence that recompiling the runtime as 64-bit is required merely
to execute its i386 instructions. There is also no evidence yet that a module
alone can reproduce all of its kernel-dependent behavior.

The historical boot/reference tests and initial modern experiments now provide
that comparison baseline. Next test IRQ31 events/timers; full FPF semantics
favor a narrow supported core hook after the ptrace experiment's blocked-signal
failure. BOOT_CONFIG explains the corrected startup inputs.
Historical
source-build reproduction, modern timer/devices and full guest boot remain.
See capabilities and exact failure. Execution directly
on the host remains untested.
