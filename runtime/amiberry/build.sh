#!/bin/bash
# Runs inside a container of Arch Linux, from mkamiberry.py: installs the
# build's packages, builds the patched SDL3, Amiberry against it, the
# launcher and libsegv, then collects the Amiberry root. Arch's packages are
# for generic x86-64; this machine's own may be built for a newer processor
# (x86-64-v3, with AVX), and nothing on the stick may need more than the
# oldest machine it is to start on (an Atom D2550 has no AVX). Nothing of
# the container is kept: an image of it would take 2 GB.
# /w is build/amiberry of the runtime:
#   /w/src/sdl3, /w/src/amiberry   the sources, SDL3 already patched
#   /w/in                          mkinitramfs.py, shape.rom, evdev.ko and
#                                  the files of runtime/amiberry
# Leaves /w/uaeroot.cpio.gz.
set -euo pipefail
W=/w
pacman -Syu --noconfirm --needed base-devel cmake ninja git python \
    sdl3 sdl3_image curl flac libpng mpg123 libglvnd mesa dbus wayland alsa-lib libdrm \
    systemd systemd-libs libxkbcommon nlohmann-json glib2 ${GDB:+gdb} >/dev/null
cmake -S $W/src/sdl3 -B $W/build-sdl3 -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    -DSDL_UNIX_CONSOLE_BUILD=ON -DSDL_X11=OFF -DSDL_WAYLAND=OFF -DSDL_PIPEWIRE=OFF \
    -DSDL_PULSEAUDIO=OFF -DSDL_JACK=OFF >/dev/null
cmake --build $W/build-sdl3 >/dev/null
cmake -S $W/src/amiberry -B $W/build-amiberry -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DUSE_PCEM=OFF -DUSE_FFMPEG=OFF -DUSE_VIDEOGRAB=OFF -DUSE_UAENET_PCAP=OFF -DUSE_LIBMPEG2=OFF \
    -DUSE_WEBP=OFF -DUSE_PORTMIDI=OFF -DUSE_LIBSERIALPORT=OFF -DUSE_LIBENET=OFF -DUSE_ZSTD=OFF >/dev/null
cmake --build $W/build-amiberry >/dev/null
gcc -static -O2 -Wall -o $W/launcher $W/in/launcher.c
gcc -shared -fPIC -O2 -Wall -o $W/libsegv.so $W/in/segv.c
python3 $W/in/collect.py --mkinitramfs $W/in --amiberry $W/build-amiberry \
    --sdl3 "$(readlink -f $W/build-sdl3/libSDL3.so.0)" --launcher $W/launcher --segv $W/libsegv.so \
    --kick $W/in/shape.rom --evdev $W/in/evdev.ko --args $W/in/amiberry.args --asound $W/in/asound.conf \
    ${GDB:+--gdb} -o $W/uaeroot.cpio.gz
