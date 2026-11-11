# Historical build status and toolchain evidence

Completion references, 2026-10-08: derivative boots 027/028 run exact modern-built ELF32 RT/legacy signal-63 fixtures on the original 2.4.12-ac1 kernel. Original kernel, loader and initrd members are preserved. This is userspace ABI validation, not a historical source rebuild. See completion evidence.

Date: 2026-10-05. **An isolated 2.4.37.9 source build has been attempted;
no rebuilt kernel has been produced yet.** A working boot using the original supplied kernel is recorded
in [HISTORICAL_BOOT.md](HISTORICAL_BOOT.md).

## Confirmed toolchain information

The booted kernel's log identifies Linux **2.4.12-ac1**, build #365, built with
**GCC 2.95.3 19991030 (prerelease)** on 2001-10-17. This identifies that artifact's
compiler, not a proven sole compiler requirement or the Kernel 4 toolchain.
Exact original binutils versions and compiler build options remain unknown.
Kernel log.

Source inventories include the recovered Amithlon 2.4.12-ac1 tree, later
2.4.19-pre4 releases and the main 2.4.37.9 Kernel 4 delta. Their configurations
and compiler requirements must be evaluated separately. A successful original
CD boot does not validate a newly built Kernel 4/runtime pairing.

## Preserved compiler experiments

During guest state inspection, a freestanding i386 **metadata object** was
attempted against the unchanged K0 headers; no kernel or executable was linked.
Its source requests task_struct field offsets and size.
Probe source.

1. GCC 16.2.1 with `-m32 -ffreestanding -fno-pic -fno-pie -nostdinc` and the
   historical include directory failed because stdarg.h was absent from the
   deliberately restricted include path.
   First compiler output.
2. Adding GCC's internal include directory resolved that missing header, then
   exposed an incomplete tss_struct array declaration, packed-field warnings,
   and an inline declaration warning. The attempt
   failed; no offsets from that object were used. No historical header was edited.
   Exact command,
   full output,
   installed tool versions.

The runtime state decoder uses explicitly documented public struct prefixes
and live consistency checks instead; this is not successful modern compilation
of the old headers or suppression of the reported warnings.

## First full build attempt: installed toolchain

Run from the repository root:

```sh
python3 scripts/build_historical_kernel.py 001-installed-toolchain
```

The build runner copies all 12,774
source entries to `sources/imported/historical-builds/<name>/linux`, verifies
the copy, records tool versions, then attempts `oldconfig`, `dep` and `bzImage`
with `ARCH=i386`, `CC='gcc -m32'`, `HOSTCC=gcc`, `AS='as --32'` and
`LD='ld -m elf_i386'`. Each stage is bounded, uses one build job and reads no
interactive answers. It never installs a kernel or modules. Unique attempt
names preserve earlier results. Configuration/dependency generation modifies
only the copy; the imported source has matching fingerprints before/after.
Attempt manifest.

| Stage | Result | Evidence |
| --- | --- | --- |
| `oldconfig` | Exit 0; generated i386 header/symlink/configuration. | Full log |
| `dep` | Exit 0. This establishes dependency generation, not compilability. | Full log |
| `bzImage` | Exit 2 at `init/main.o`; GCC 16.2.1 is rejected by the historical compiler guard. | Full log |

The guard is in Kernel 4 `include/linux/compiler.h:45-50`: GCC >=4.2 is
unsupported because of reported runtime miscompilation. We did not remove
the guard, fake a GCC version, or suppress its errors. GNU make 4.4.1 got
through these configuration/dependency stages; binutils 2.47 has not been
validated for linking a historical kernel.

`oldconfig` changed the generated comments and two CMPCI port spellings:
`CONFIG_SOUND_CMPCI_FMIO` ends with `0x388` instead of a duplicate `388`, and
`CONFIG_SOUND_CMPCI_MPUIO` becomes `0x330` instead of `330`. Those are not
assumed semantically identical: decimal/hex interpretation must be resolved
before claiming original configuration reproduction. Both configurations and
the exact diff
are preserved. This issue did not cause the observed compilation stop.

## Historical toolchain acquisition

Kernel 4 `Documentation/Changes:94-99` says GCC 3.3/3.4 and selected 4.0/4.1
architectures work, while 4.2+ is unsupported.
`Documentation/using-newer-gcc.txt:54-82,104-174` recommends GCC **3.3.6** or
**3.4.6**, describes a C-only compiler build, and passes the resulting `CC`
to the kernel build. This is stronger Kernel 4 guidance than treating the
original CD's 2.95.3 banner as a requirement for every release.

The next candidate is a verified GCC 3.4.6 i386 compiler, with its compiler
bootstrap environment recorded separately. The recovered instructions name
`gcc-core-3.4.6.tar.bz2` from the GNU GCC archive. Candidate HTTPS endpoint:
[GNU GCC 3.4.6 archive](https://ftp.gnu.org/gnu/gcc/gcc-3.4.6/).
No archive bytes, hash or signature have been verified locally. In this
session a bounded curl probe failed with `Could not resolve host: ftp.gnu.org`;
that is an environment limitation, not an upstream archive integrity failure.
Acquisition record.

Once a supported compiler is available, use a new attempt name, for example:

```sh
python3 scripts/build_historical_kernel.py 002-gcc346 \
  --cc '/path/to/i686-linux-gnu-gcc' --timeout 600
```

This command is a documented next attempt, not an executed successful build.
The current binutils remain an explicit separate compatibility question.

## Remaining reproducible-build work

1. Acquire and verify an appropriate historical i386 compiler/binutils toolchain,
   recording source URLs, hashes and build dependencies. Preserve its environment
   in a container or VM; a build container need not run the historical kernel.
2. Copy each selected historical source tree into a separate build workspace.
   Preserve the imported source and recorded configuration without in-place fixes.
3. Attempt the original build commands, recording complete stdout/stderr,
   command lines, environment, tool versions and resulting hashes.
4. Document any required changes as separate patches with reasons; do not silently
   update declarations or forward-port drivers merely to satisfy a modern compiler.
5. Prioritize reproducing the requested **2.4.37.9 Amithlon kernel**, while using
   the original CD's 2.4.12-ac1 boot as the behavior baseline. Investigate exact
   source/artifact pairing rather than assuming either build is byte-identical.

No historical toolchain or build container has been validated yet. A container
can isolate build dependencies; it cannot substitute for QEMU when executing
the Amithlon kernel. Historical source rebuild and Kernel 4/runtime boot
comparison remain incomplete.

## Acquisition recheck, 2026-10-07

The recovered Kernel 4 instructions still select GCC 3.4.6 as the next
candidate. The [official GCC release page](https://gcc.gnu.org/gcc-3.4/)
is reachable through web retrieval and confirms this release exists. That
is not an archive download or signature validation. The GNU archive listing
fetch times out, and a bounded local curl header probe again fails DNS
resolution before transferring bytes.
Exact second acquisition record.
The prior failed acquisition and build remain unchanged; no new compiler or
rebuilt historical kernel is claimed.

## Native optical baseline without a kernel rebuild

The same public ELF32 reference now runs on the original precompiled 2.4.12-ac1
and modern 7.2.7 with matching six-shape native optical responses. The historical
ISO/initrd are copied; the original kernel and all original initrd entries are
preserved. Only the public probe and default init selection are added. This
is a behavioral reference, not a successful historical source/toolchain build.
Construction, reproduction, preserved failed attempts and scope.

The subsequent inquiry-seeded reference also preserves the original kernel
and every original initrd entry, and matches the original observed complete
TOC buffers. The corrected probe's unseeded output is byte-identical to the
first reference; the failed diagnostic-line byte-control attempt remains
retained. This still does not reproduce the 2.4.37.9 source build.

## Public cross-kernel I/O reference, 2026-10-08

The exact modern-tested 13,944-byte ELF32 fixture also passes on the original
precompiled 2.4.12-ac1 kernel: own regular file/pipes, seek above 5 GiB, vectors,
actual error behavior and canaries. Original media, loader, runtime and all
original initrd entries remain unchanged in the isolated derivative. This is
an ABI reference boot, not a historical source rebuild or original-runtime
startup test. Procedure and evidence.

The new read-only GPL syscall tracer is calibrated on the same fixture: all
26 selected syscall-number/return pairs match modern observation in order.
A bounded original-runtime sample captures successful seeks and full reads,
but ends during startup with one read unreturned; it does not replace the
untraced Workbench baseline or complete the historical source rebuild.


## Acquisition recheck,2026-10-10

The official [GCC3.4.6 archive listing](https://gcc.gnu.org/pub/gcc/releases/gcc-3.4.6/)
now returns a directory listing through web retrieval. It lists the recommended
`gcc-core-3.4.6.tar.bz2` and a `sha512.sum` file. This confirms discoverability;
it does not establish downloaded bytes, a trusted checksum or signature.
The web checksum-file retrieval returns an internal inaccessible-URL error.
A bounded local curl HEAD probe of the alternative official gcc.gnu.org URL
again fails DNS (return6) before transferring bytes. No archive, compiler,
container or historical rebuilt kernel is claimed.
Exact recheck and retained failure.

Keep GCC3.4.6 as the source-documented next compiler candidate. Acquisition
requires archive bytes and verified provenance before attempting a new isolated
build. The original>=4.2 compiler guard and prior failed build remain preserved;
no version spoofing or source workaround is justified by this network failure.

## Local compiler inventory,2026-10-10

The subsequent read-only inventory finds no suitable compiler in accessible
entries of Downloads, local binaries/libraries, the checked Intel directory,
package cache and /tmp. rg reports inaccessible entries in the package-cache
and /tmp searches; no exhaustive machine-wide absence is claimed. Installed
GCC16 and Clang22 do not satisfy the historical compiler guard. The /usr/src
linux-cachyos link points to installed build headers, not a full fault-source tree.
Web retrieval still cannot read the two official checksum URLs; no archive was
downloaded or verified and no historical kernel build is claimed.
Exact inventory/scope and previous acquisition hash.

## Additional toolchain access check,2026-10-10

A further scoped search of /opt,/usr/local and the home directory's .cache found no usable
GCC3.3/3.4 toolchain. The search was incomplete because /opt/containerd denied
access; it is not proof of global absence. A read-only Docker image inventory
also failed with permission denied at /var/run/docker.sock. No daemon privilege
change or source/compiler guard workaround was attempted. The official GCC3.4.6
listing is reachable through web retrieval, but archive/checksum bytes remain
unretrieved and unverified. The historical source build remains incomplete.
Exact additional access record.
This limitation does not prevent further original-runtime behavior comparison
using the verified original precompiled2.4.12-ac1 kernel.
