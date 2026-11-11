#!/usr/bin/env bash
# Build the Amithlon guest kernel from pinned upstream source.
#
#   build.sh            download, verify, configure and build
#   build.sh signature  also check kernel.org's PGP signature of the tarball
#   build.sh config     stop after writing work/out/.config
#
# Everything happens under work/ beside this script (git-ignored): the
# tarball in work/dl, the source in work/linux-VERSION and the build output
# in work/out. Nothing is installed and no root is needed. JOBS sets the
# number of parallel compile jobs (default: all CPUs).
#
# Needs: clang, lld and the LLVM binutils (the build uses LLVM=1, like the
# project's own modules), make, flex, bison, perl, python3, libelf, curl,
# xz. bc is used if present; see bc-timeconst.py for what replaces it.
set -euo pipefail

VERSION=7.2.7
# From https://cdn.kernel.org/pub/linux/kernel/v7.x/sha256sums.asc
SHA256=4ac34c47db2540ffb2713943f8d891ff1702e0ba6934525a493b7d1cad43145a
URL=https://cdn.kernel.org/pub/linux/kernel/v${VERSION%%.*}.x
# Greg Kroah-Hartman, who signs the stable releases.
SIGNER=647F28654894E3BD457199BE38DBBDC86092693E
SIGNER_ADDRESS=gregkh@kernel.org

HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
WORK=$HERE/work
TARBALL=$WORK/dl/linux-$VERSION.tar.xz
SRC=$WORK/linux-$VERSION
OUT=$WORK/out
FRAGMENT=$HERE/amithlon.config
JOBS=${JOBS:-$(nproc)}

say() { printf '== %s\n' "$*"; }
die() { printf 'build.sh: %s\n' "$*" >&2; exit 1; }

fetch() {  # URL FILE
    [ -f "$2" ] && return
    say "downloading $1"
    curl --fail --location --silent --show-error -o "$2.part" "$1"
    mv "$2.part" "$2"
}

check_tarball() {
    mkdir -p "$WORK/dl"
    fetch "$URL/linux-$VERSION.tar.xz" "$TARBALL"
    echo "$SHA256  $TARBALL" | sha256sum --check --quiet - ||
        die "$TARBALL does not have the pinned checksum; delete it and try again"
    say "linux-$VERSION.tar.xz matches the pinned SHA-256"
}

# The signature is over the uncompressed tar. The signer's key is fetched
# from kernel.org's key directory into a keyring of our own and accepted
# only if it has the fingerprint pinned above.
check_signature() {
    local status
    command -v gpg >/dev/null || die 'gpg is needed to check the signature'
    fetch "$URL/linux-$VERSION.tar.sign" "$WORK/dl/linux-$VERSION.tar.sign"
    export GNUPGHOME=$WORK/gnupg
    mkdir -p -m 700 "$GNUPGHOME"
    gpg --quiet --list-keys "$SIGNER" >/dev/null 2>&1 ||
        gpg --quiet --auto-key-locate clear,wkd --locate-external-keys "$SIGNER_ADDRESS" >/dev/null
    status=$(xz -dc "$TARBALL" |
        gpg --batch --status-fd 1 --verify "$WORK/dl/linux-$VERSION.tar.sign" - 2>/dev/null) || true
    grep -q "^\[GNUPG:\] VALIDSIG $SIGNER " <<<"$status" ||
        die "no valid signature by $SIGNER on linux-$VERSION.tar"
    say "linux-$VERSION.tar carries a valid signature by $SIGNER ($SIGNER_ADDRESS)"
}

unpack() {
    [ -f "$SRC/.unpacked" ] && return
    say "unpacking into $SRC"
    rm -rf "$SRC"
    tar -C "$WORK" -xf "$TARBALL"
    touch "$SRC/.unpacked"
}

# The host's bc if there is one, otherwise the stand-in for the two things
# the build uses it for.
tools() {
    rm -rf "$WORK/tools" && mkdir -p "$WORK/tools"
    command -v bc >/dev/null || {
        say 'no bc on this host: using bc-timeconst.py for timeconst.h and the OID registry'
        printf '#!/bin/sh\nexec python3 %q "$@"\n' "$HERE/bc-timeconst.py" >"$WORK/tools/bc"
        chmod +x "$WORK/tools/bc"
    }
    PATH=$WORK/tools:$PATH
}

# A fixed identity, date and build number instead of the builder's, so that
# two builds with the same compiler give the same kernel.
kmake() {
    make -C "$SRC" O="$OUT" LLVM=1 ARCH=x86_64 \
        KBUILD_BUILD_USER=amithlon KBUILD_BUILD_HOST=amithlon KBUILD_BUILD_VERSION=1 \
        KBUILD_BUILD_TIMESTAMP='Thu Jan  1 00:00:00 UTC 2026' "$@"
}

configure() {
    local line missing=0
    mkdir -p "$OUT"
    say "configuring: allnoconfig + $(basename "$FRAGMENT")"
    kmake KCONFIG_ALLCONFIG="$FRAGMENT" allnoconfig >/dev/null
    while IFS= read -r line; do
        case $line in CONFIG_*) ;; *) continue ;; esac
        grep -qxF -- "$line" "$OUT/.config" || { echo "  not honoured: $line" >&2; missing=1; }
    done <"$FRAGMENT"
    [ $missing = 0 ] || die "the kernel did not accept every line of $FRAGMENT"
}

build() {
    say "building with $JOBS jobs"
    kmake -j"$JOBS" bzImage vmlinux modules
    say "built $(cat "$OUT/include/config/kernel.release")"
    ls -l "$OUT/vmlinux" "$OUT/arch/x86/boot/bzImage"
}

check_tarball
case ${1:-build} in
signature) check_signature ;;
config) unpack; tools; configure ;;
build) unpack; tools; configure; build ;;
*) die "unknown command: $1" ;;
esac
