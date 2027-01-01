#!/usr/bin/env bash
# Build wpa_supplicant, the program that joins a wireless network, from
# pinned upstream source, as one static program for the initramfs.
#
#   build.sh            download, verify and build
#   build.sh clean      remove what was built, keep the downloads
#
# A wireless card whose driver leaves the 802.11 protocol to the host (all
# of the ones in kernel-build/amithlon.config) needs a program beside the
# kernel for the key exchange of WPA2 and WPA3. That is wpa_supplicant, the
# one every Linux distribution uses. It is security code that others keep
# correct, so it is taken as it is and not written again in the style of
# userspace/; what it needs to be built is taken the same way:
#
#   wpa_supplicant, hostapd   BSD-3-Clause   https://w1.fi/
#   libnl                     LGPL-2.1       netlink messages to the kernel's
#                                            wireless layer (nl80211)
#   OpenSSL (libcrypto only)  Apache-2.0     the elliptic-curve arithmetic of
#                                            WPA3 (SAE), which wpa_supplicant's
#                                            own small crypto code lacks
#   musl                      MIT            the C library the three are built
#                                            and linked against
#
# hostapd, an access point, is built for the tests only (regress.py,
# "wifi"): mkinitramfs.py --wifi-rig puts it into the test image and
# nowhere else.
#
# Everything happens under work/ beside this script (git-ignored): the
# tarballs in work/dl, the sources and objects in work/src, the results in
# work/out/wpa_supplicant and work/out/hostapd, with work/out/VERSIONS
# saying what they were built from. Nothing is installed and no root is
# needed. JOBS sets the number of parallel compile jobs (default: all
# CPUs).
#
# On a machine that is not x86-64, CROSS names the tools to build with, as
# in CROSS=x86_64-linux-gnu- (Debian: gcc-x86-64-linux-gnu, which brings the
# kernel's headers in /usr/x86_64-linux-gnu/include).
#
# The C library. The initramfs has no shared libraries, so the programs
# are static, and a static program carries the code of its C library in
# it. That library is musl, built here from pinned source, for any x86-64
# processor (-march=x86-64), like the rest. Until 2026-10-15 it was the
# build host's own static glibc (libc.a). On CachyOS that is compiled for
# processors of 2013 and later (x86-64-v3), and its start-up code, which
# runs before main and asks the processor nothing, has AVX2 instructions:
# wpa_supplicant died of the first one at once on a Dell Precision M4600
# (Sandy Bridge, 2011). With musl the programs no longer depend on what
# the host's C library is or was compiled for. OpenSSL's own code for
# newer processors stays: it asks the processor first.
#
# Needs: gcc, make, perl (OpenSSL's configuration), pkg-config, curl, tar,
# and the kernel's headers for programs (/usr/include/linux, asm and
# asm-generic: linux-api-headers, linux-libc-dev or kernel-headers,
# depending on the distribution), which libnl and wpa_supplicant include
# and musl does not have; they are copied beside musl's own.
set -euo pipefail

# name version sha256 url
# OpenSSL and libnl publish the SHA-256 beside the tarball; these are those.
# w1.fi publishes none: the two below are of the files it served on
# 2026-10-13. musl publishes a signature instead: its SHA-256 is of the
# file served on 2026-10-15, whose signature by musl's key (fingerprint
# 8364 8929 0BB6 B70F 99FF DA05 56BC DB59 3020 450F) was checked then.
SOURCES='
musl           1.2.6  d585fd3b613c66151fc3249e8ed44f77020cb5e6c1e635a616d3f9f82460512a https://musl.libc.org/releases/musl-1.2.6.tar.gz
wpa_supplicant 2.12   08e23937e16d0155e55cab2b51f51fbe10d80a1aa91c4e15442645059b737ef6 https://w1.fi/releases/wpa_supplicant-2.12.tar.gz
hostapd        2.12   f43502561c28ba47ab77e18e1a973d07361c68cc8b14178e619bd5796b70eabd https://w1.fi/releases/hostapd-2.12.tar.gz
libnl          3.12.0 fc51ca7196f1a3f5fdf6ffd3864b50f4f9c02333be28be4eeca057e103c0dd18 https://github.com/thom311/libnl/releases/download/libnl3_12_0/libnl-3.12.0.tar.gz
openssl        3.5.9  603f5602e2eef00d77fbd429d34dcd5822bb301757a1bc9cdb24c670f1eb859a https://github.com/openssl/openssl/releases/download/openssl-3.5.9/openssl-3.5.9.tar.gz
'

HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
WORK=$HERE/work
SRC=$WORK/src
OUT=$WORK/out
PREFIX=$WORK/prefix
MUSL=$PREFIX/musl
# musl's own wrapper: gcc, with musl's headers and library in place of the
# host's.
CC=$MUSL/bin/musl-gcc
JOBS=${JOBS:-$(nproc)}
CROSS=${CROSS:-}
HEADERS=/usr/include
[ -z "$CROSS" ] || HEADERS=/usr/${CROSS%-}/include

say() { printf '== %s\n' "$*"; }
die() { printf 'build.sh: %s\n' "$*" >&2; exit 1; }

# The same program from the same source, whoever builds it and where: no
# build date (OpenSSL records one), no path of this directory in the code.
export SOURCE_DATE_EPOCH=1767225600     # 2026-01-01 00:00:00 UTC
export LC_ALL=C TZ=UTC
# -march=x86-64: any x86-64 processor, whatever this gcc's default.
OPTIMISE="-Os -march=x86-64 -mtune=generic -ffunction-sections -fdata-sections -ffile-prefix-map=$WORK=."

version_of() { awk -v name="$1" '$1 == name { print $2 }' <<<"$SOURCES"; }

fetch_all() {
    local name version sum url file
    mkdir -p "$WORK/dl"
    while read -r name version sum url; do
        [ -n "$name" ] || continue
        file=$WORK/dl/${url##*/}
        if [ ! -f "$file" ]; then
            say "downloading $url"
            curl --fail --location --silent --show-error -o "$file.part" "$url"
            mv "$file.part" "$file"
        fi
        echo "$sum  $file" | sha256sum --check --quiet - ||
            die "$file does not have the pinned checksum; delete it and try again"
    done <<<"$SOURCES"
    say 'the five tarballs match their pinned SHA-256'
}

unpack() {  # NAME: unpacks into work/src/NAME-VERSION, once
    local directory=$SRC/$1-$(version_of "$1")
    [ -f "$directory/.unpacked" ] && return
    say "unpacking $1"
    rm -rf "$directory"
    mkdir -p "$SRC"
    tar -C "$SRC" -xf "$WORK/dl/$1-$(version_of "$1").tar.gz"
    touch "$directory/.unpacked"
}

# libc.a, its headers and musl-gcc, under work/prefix/musl. Static only.
# The kernel's headers for programs are copied in beside musl's, because
# musl-gcc keeps the host's /usr/include out.
build_musl() {
    local directory=$SRC/musl-$(version_of musl) headers
    [ -x "$CC" ] && return
    unpack musl
    say 'building musl'
    (cd "$directory" &&
        ./configure --prefix="$MUSL" --disable-shared ${CROSS:+--target=x86_64 CROSS_COMPILE=$CROSS} CFLAGS="$OPTIMISE" &&
        make -j"$JOBS" &&
        make install) >"$WORK/musl.log" 2>&1 ||
        die "musl did not build; see $WORK/musl.log"
    for headers in linux asm asm-generic; do
        [ -d "$HEADERS/$headers" ] ||
            die "$HEADERS/$headers is missing: the kernel's headers for programs are not installed"
        cp -rL "$HEADERS/$headers" "$MUSL/include/"
    done
}

# libcrypto.a and its headers. Left out: what is a program, a test or a
# manual, loadable modules of any kind (a static program can load none), the
# TLS library (wpa_supplicant uses TLS for WPA-Enterprise only, which is not
# built), and compression. "no-module" also builds the old ciphers in, so
# that the RC4 of a WPA network of before 2006 is there if one is met.
build_openssl() {
    local directory=$SRC/openssl-$(version_of openssl)
    [ -f "$PREFIX/lib/libcrypto.a" ] && return
    unpack openssl
    say 'building OpenSSL (libcrypto.a)'
    (cd "$directory" &&
        ./Configure linux-x86_64 --prefix="$PREFIX" --libdir=lib --openssldir=/nonexistent \
            no-shared no-module no-engine no-dso no-tests no-apps no-docs no-comp no-async \
            no-autoload-config no-ui-console no-ssl3 no-dtls no-quic no-sock no-srp no-cmp no-ct \
            no-ocsp no-ts no-srtp no-http no-thread-pool no-default-thread-pool \
            no-ml-kem no-ml-dsa no-slh-dsa no-aria no-camellia no-seed no-sm2 no-sm3 no-sm4 \
            no-idea no-bf no-cast no-rc2 no-rc5 no-whirlpool no-mdc2 no-blake2 no-scrypt \
            no-argon2 no-siphash no-chacha no-poly1305 no-ocb no-ec2m no-cms no-rmd160 \
            CC="$CC" AR="${CROSS}ar" RANLIB="${CROSS}ranlib" CFLAGS="$OPTIMISE" &&
        make -j"$JOBS" build_generated &&
        make -j"$JOBS" libcrypto.a) >"$WORK/openssl.log" 2>&1 ||
        die "OpenSSL did not build; see $WORK/openssl.log"
    mkdir -p "$PREFIX/lib" "$PREFIX/include"
    cp "$directory/libcrypto.a" "$PREFIX/lib/"
    rm -rf "$PREFIX/include/openssl"
    cp -r "$directory/include/openssl" "$PREFIX/include/openssl"
}

# LDFLAGS=-static for the test programs of the configuration, which it
# runs: musl is built without its shared library and its loader.
build_libnl() {
    local directory=$SRC/libnl-$(version_of libnl)
    [ -f "$PREFIX/lib/libnl-genl-3.a" ] && return
    unpack libnl
    say 'building libnl'
    (cd "$directory" &&
        ./configure --prefix="$PREFIX" --libdir="$PREFIX/lib" \
            --disable-shared --enable-static --disable-cli --disable-debug ${CROSS:+--host=${CROSS%-}} \
            CC="$CC" CFLAGS="$OPTIMISE" LDFLAGS=-static &&
        make -j"$JOBS" &&
        make install) >"$WORK/libnl.log" 2>&1 ||
        die "libnl did not build; see $WORK/libnl.log"
}

# What a home network takes and nothing else: WPA2 and WPA3 with a
# passphrase (and an open network), through nl80211. No WPA-Enterprise (no
# EAP method is built, though the state machine that carries them is, which
# is the arrangement upstream builds and tests), no WPS, no Wi-Fi Direct, no
# access point mode. Random numbers are read from /dev/urandom, which is
# why the initramfs has that device (mkinitramfs.py); wpa_supplicant's own
# pool of randomness, for systems whose kernel has too little at the
# start, is left out. The control interface is the Unix socket that
# netinit asks for the state of the connection.
config_supplicant() {
    cat <<'EOF'
CONFIG_DRIVER_NL80211=y
CONFIG_LIBNL32=y
CONFIG_TLS=openssl
CONFIG_IEEE8021X_EAPOL=y
CONFIG_SAE=y
CONFIG_CTRL_IFACE=y
CONFIG_BACKEND=file
CONFIG_NO_CONFIG_WRITE=y
CONFIG_NO_CONFIG_BLOBS=y
CONFIG_NO_RANDOM_POOL=y
CONFIG_IEEE80211AC=y
CONFIG_IEEE80211AX=y
EOF
}

# The access point of the tests: WPA2 and WPA3 with a passphrase, on a
# bridge.
config_hostapd() {
    cat <<'EOF'
CONFIG_DRIVER_NL80211=y
CONFIG_LIBNL32=y
CONFIG_TLS=openssl
CONFIG_SAE=y
CONFIG_IEEE80211N=y
CONFIG_NO_RANDOM_POOL=y
CONFIG_NO_RADIUS=y
CONFIG_NO_ACCOUNTING=y
CONFIG_NO_VLAN=y
CONFIG_NO_CTRL_IFACE=y
CONFIG_NO_DUMP_STATE=y
EOF
}

build_hostap() {  # NAME: wpa_supplicant or hostapd
    local directory=$SRC/$1-$(version_of "$1")
    [ -f "$OUT/$1" ] && return
    unpack "$1"
    say "building $1"
    "config_${1/wpa_/}" >"$directory/$1/.config"
    # --static: libnl's own list of what a static program needs beside it.
    (cd "$directory/$1" &&
        make -j"$JOBS" "$1" CC="$CC" AR="${CROSS}ar" RANLIB="${CROSS}ranlib" \
            PKG_CONFIG='pkg-config --static' PKG_CONFIG_PATH="$PREFIX/lib/pkgconfig" \
            EXTRA_CFLAGS="$OPTIMISE -I$PREFIX/include" \
            LDFLAGS="-static -no-pie -Wl,--gc-sections -Wl,--build-id=none -L$PREFIX/lib" \
            >"$WORK/$1.log" 2>&1) || die "$1 did not build; see $WORK/$1.log"
    mkdir -p "$OUT"
    "${CROSS}strip" -o "$OUT/$1.tmp" "$directory/$1/$1"
    mv "$OUT/$1.tmp" "$OUT/$1"
}

versions() {
    local name version sum url
    {
        echo '# What wifi-build/build.sh built work/out/ from: name, version, SHA-256 of the tarball.'
        while read -r name version sum url; do
            [ -n "$name" ] && echo "$name $version $sum"
        done <<<"$SOURCES"
        echo "# linked statically with $("${CROSS}gcc" --version | head -1) and the C library musl $(version_of musl)"
    } >"$OUT/VERSIONS.tmp"
    mv "$OUT/VERSIONS.tmp" "$OUT/VERSIONS"
}

# The terms of what wpa_supplicant is made of, which have to go with it when
# it is given away (docs/PREBUILT.md).
licenses() {
    local name file
    for file in wpa_supplicant/COPYING wpa_supplicant/README libnl/COPYING openssl/LICENSE.txt musl/COPYRIGHT; do
        name=${file%%/*}
        printf '\n==== %s %s: %s ====\n\n' "$name" "$(version_of "$name")" "${file#*/}"
        cat "$SRC/$name-$(version_of "$name")/${file#*/}"
    done >"$OUT/LICENSES.tmp"
    mv "$OUT/LICENSES.tmp" "$OUT/LICENSES"
}

case ${1:-build} in
clean)
    rm -rf "$SRC" "$OUT" "$PREFIX" "$WORK/LIBC"
    ;;
build)
    # What was built against another C library (glibc, until 2026-10-15)
    # is built again from the start; the downloads are kept.
    if [ "$(cat "$WORK/LIBC" 2>/dev/null)" != "musl $(version_of musl)" ]; then
        [ -d "$SRC" ] && say "work/ was built against another C library: building again from the start"
        rm -rf "$SRC" "$OUT" "$PREFIX"
        mkdir -p "$WORK"
        echo "musl $(version_of musl)" >"$WORK/LIBC.tmp"
        mv "$WORK/LIBC.tmp" "$WORK/LIBC"
    fi
    fetch_all
    build_musl
    build_openssl
    build_libnl
    build_hostap wpa_supplicant
    build_hostap hostapd
    versions
    licenses
    say "built $(ls -l "$OUT/wpa_supplicant" "$OUT/hostapd" | awk '{ printf "%s (%d bytes) ", $NF, $5 }')"
    ;;
*) die "unknown command: $1" ;;
esac
