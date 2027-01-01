# Builds everything that runs in the modern Amithlon guest except the
# proprietary payload: the kernel, the userspace programs, the kernel
# modules and the initramfs that carries them.
#
#   make kernel     the guest kernel, from upstream source (kernel-build/)
#   make wifi       wpa_supplicant, for wireless network cards, from upstream
#                   source (wifi-build/). Optional: without it the image is
#                   built without wireless network
#   make            userspace programs and kernel modules
#   make initramfs  build/initramfs.cpio.gz (needs payload/, see README.md)
#   make kit        build/amithlon-kit-DATE.tar.gz, without the payload, for
#                   others to make a stick with their own CD (mkkit.py);
#                   KIT_OPTIONS="--check CD.iso" also tries it
#   make rig        build/initramfs-wifirig.cpio.gz: the same with a wireless
#                   network made of software in it, for the "wifi" tests of
#                   regress.py
#   make clean      removes build/, not the kernel or wpa_supplicant
#
# WIFI_DRIVERS=mt7921,iwlwifi limits the wireless card drivers in the image
# to those families (mkinitramfs.py --help lists them; default: all).
# GPU_DRIVERS=amdgpu, =radeon, =i915, =gma500_gfx, =nouveau or =virtio_gpu keeps only that
# graphics chip driver, =none leaves them all out (default: all five;
# virtio_gpu is QEMU's card with a cursor plane, for testing).
# FIRMWARE=DIR is where the regulatory database of wireless cards is taken
# from (default /usr/lib/firmware).
#
# KERNEL chooses the kernel the guest runs, and with it the tree the modules
# are built against and the stock modules come from:
#
#   KERNEL=own   the pinned upstream kernel that "make kernel" builds
#   KERNEL=host  the kernel this machine is running (needs its build tree
#                and uncompressed vmlinux under /usr/lib/modules)
#
# "make initramfs" records the kernel image beside the initramfs, where
# boot.py reads it, so the kernel that boots is the one the initramfs was
# built for.
#
# python3 regress.py then boots the image and tests it.

KERNEL ?= own
O      := build
WIFI_DRIVERS ?= all
GPU_DRIVERS  ?= amdgpu,radeon,i915,gma500_gfx,nouveau,virtio_gpu
FIRMWARE     ?= /usr/lib/firmware

ifeq ($(KERNEL),own)
KBUILD ?= $(abspath kernel-build/work/out)
KMODS  ?= $(KBUILD)
KIMAGE ?= $(KBUILD)/arch/x86/boot/bzImage
else ifeq ($(KERNEL),host)
KVER   ?= $(shell uname -r)
KBUILD ?= /usr/lib/modules/$(KVER)/build
KMODS  ?= /usr/lib/modules/$(KVER)/kernel
KIMAGE ?= $(KBUILD)/vmlinux
else
$(error KERNEL must be "own" or "host", not "$(KERNEL)")
endif

# Every program is freestanding and static: the initramfs has no libc.
# userspace/sys.h is what they use instead.
CFLAGS := -std=gnu11 -nostdlib -static -no-pie -ffreestanding -fno-pie \
          -fno-builtin -fno-stack-protector -Wl,--build-id=none -O2 \
          -Wall -Wextra -Wconversion -Wshadow -Wstrict-prototypes -Werror \
          -Iinclude -Iuserspace
# TARGET_CC: compiler for the x86-64 programs (x86_64-linux-gnu-gcc when cross-building).
TARGET_CC ?= gcc -m64
KARCH     ?= x86_64
CC     := $(TARGET_CC) $(CFLAGS)

# The boot chain, in the order the programs start each other, then the three
# processes that /session starts, and the installer, which /init starts in
# place of the rest (amithlon.install). mkinitramfs.py has the same list.
PROGRAMS := init pciinit soundinit netinit cdinit coreinit session cdbridge supervisor hotkeys installer originals
MODULES  := amithlon_compat amithlon_input_irq amithlon_ps2 amithlon_sg_front amithlon_pci amithlon_fb
# In the test image of "make rig" only.
RIG_PROGRAMS := wifirig

HEADERS := $(wildcard include/*.h userspace/*.h userspace/supervisor/*.h userspace/originals/*.h)

.PHONY: all programs modules initramfs kit rig clean kernel wifi gl ppc FORCE
all: programs modules
programs: $(PROGRAMS:%=$(O)/%) $(RIG_PROGRAMS:%=$(O)/%)
modules: $(MODULES:%=$(O)/%.ko)

$(O):
	mkdir -p $@

# --- programs: one source file each -------------------------------------------

SOURCE_init       := userspace/diskinit.c
SOURCE_pciinit    := userspace/pci_init.c
SOURCE_soundinit  := userspace/sound_init.c
SOURCE_netinit    := userspace/netinit.c
SOURCE_cdinit     := userspace/cd_init.c
SOURCE_coreinit   := userspace/core_init.c
SOURCE_session    := userspace/session.c
SOURCE_cdbridge   := userspace/cd_bridge.c
SOURCE_supervisor := userspace/supervisor/main.c
SOURCE_hotkeys    := userspace/hotkeys.c
SOURCE_installer  := userspace/installer.c
SOURCE_originals  := userspace/originals.c
SOURCE_wifirig    := userspace/wifi_rig.c

.SECONDEXPANSION:
$(PROGRAMS:%=$(O)/%) $(RIG_PROGRAMS:%=$(O)/%): $(O)/%: $$(SOURCE_$$*) $(HEADERS) | $(O)
	$(CC) -o $@ $<

# --- kernel modules -----------------------------------------------------------

# JOBS=n limits the kernel build to n parallel jobs.
kernel:
	kernel-build/build.sh

# JOBS=n likewise.
wifi:
	wifi-build/build.sh

# Rewritten only when another kernel is chosen. Modules are built again
# then, and when the chosen kernel's configuration or symbols change.
$(O)/kernel: FORCE | $(O)
	@test -f $(KBUILD)/Module.symvers || { echo 'No kernel build tree at $(KBUILD):' \
	    'run "make kernel" first, or use KERNEL=host.' >&2; exit 1; }
	@test '$(KERNEL)' = host || ! grep '^CONFIG_' kernel-build/amithlon.config | grep -vxFf $(KBUILD)/.config >&2 || \
	    { echo 'The kernel at $(KBUILD) was built without these lines of kernel-build/amithlon.config:' \
	    'run "make kernel" again.' >&2; exit 1; }
	@echo '$(KIMAGE)' | cmp -s - $@ || { echo '$(KIMAGE)' > $@.tmp && mv $@.tmp $@; }

$(O)/%.ko: kernel/%/*.c $(wildcard kernel/*/*.h include/*.h) $(O)/kernel \
           $(KBUILD)/Module.symvers $(KBUILD)/include/generated/autoconf.h
	rm -rf $(O)/kmod-$* && mkdir -p $(O)/kmod-$*/kernel
	cp -r kernel/$* $(O)/kmod-$*/kernel/ && cp -r include $(O)/kmod-$*/
	$(MAKE) -C $(KBUILD) M=$(abspath $(O)/kmod-$*/kernel/$*) ARCH=$(KARCH) LLVM=1 W=1 \
	    KCFLAGS="-Werror" modules
	cp $(O)/kmod-$*/kernel/$*/$*.ko $@

# --- GPU presenter (optional) -------------------------------------------------
# "make gl" builds /gl/amithlon-gl against Mesa (GBM, EGL, GLES 3) and gathers
# it with its libraries in build/gl (mkgl.py); "make GL=1 initramfs" puts
# that into the image. It is not in it by default: with Mesa and LLVM the
# image is 84 MB instead of 13 (about 300 MB once unpacked), more than
# boot.py's default of 512 MB of memory holds (boot.py --memory 1536). GL_CC is a compiler for x86-64 with glibc, with the
# Mesa and libdrm development files for x86-64 (multiarch :amd64 packages
# when cross-building; mkgl.py names them).
GL_CC ?= gcc
# GL_TEST=1: a build for tests, which takes variables for Mesa from the boot
# option amithlon.test_mesa (amithlon_gl.c). Not for a release.
GL_FLAGS := $(if $(GL_TEST),-DAMITHLON_TEST_MESA)
gl: $(O)/gl/amithlon-gl
GL_SOURCES := userspace/gl/amithlon_gl.c userspace/gl/render3d.c userspace/gl/render3d_serve.c \
              userspace/gl/glstream.c userspace/gl/gl_decode.auto.c
$(O)/amithlon-gl: $(GL_SOURCES) userspace/gl/render3d.h userspace/gl/picture_gl.h \
		userspace/supervisor/picture.h userspace/supervisor/picture_take.h include/amithlon_fb_abi.h include/amithlon_display_abi.h \
		include/amithlon_3d_ring.h include/amithlon_warp3d.h | $(O)
	$(GL_CC) -std=gnu11 -O2 -Wall -Wextra -Werror $(GL_FLAGS) -Iinclude -I/usr/include/libdrm -o $@ $(GL_SOURCES) \
	    -lgbm -lEGL -lGLESv2 -ldrm -lpthread -lm
$(O)/gl/amithlon-gl: $(O)/amithlon-gl mkgl.py
	python3 mkgl.py --binary $< -o $(O)/gl

# --- PowerPC (optional) -------------------------------------------------------
# "make ppc" builds /amithlon-ppc, the PPC CPU for powerpc.library
# (userspace/ppc, amiga/ppc), static against glibc: it has threads.
# "make PPC=1 initramfs" puts it into the image. PPC_CC is a compiler for
# x86-64 with a static glibc.
PPC_CC ?= $(GL_CC)
PPC_SOURCES := userspace/ppc/ppc_daemon.c userspace/ppc/ppc_warpos.c userspace/ppc/ppc_powerup.c userspace/ppc/ppc_w3dppc.c userspace/ppc/ppc_cpu.c userspace/ppc/ppc_jit.c
ppc: $(O)/amithlon-ppc
$(O)/amithlon-ppc: $(PPC_SOURCES) userspace/ppc/ppc_daemon.h userspace/ppc/ppc_cpu.h include/amithlon_ppc.h | $(O)
	$(PPC_CC) -static -std=gnu11 -O2 -Wall -Wextra -Werror -Wno-unused-parameter -o $@ $(PPC_SOURCES) \
	    -lpthread -lm

# --- image ----------------------------------------------------------------------

initramfs: $(O)/initramfs.cpio.gz
$(O)/initramfs.cpio.gz: programs modules mkinitramfs.py payload.sha256 $(if $(GL),$(O)/gl/amithlon-gl) \
                        $(if $(PPC),$(O)/amithlon-ppc)
	python3 mkinitramfs.py --build $(O) --payload payload --kmods $(KMODS) \
	    --wifi-drivers $(WIFI_DRIVERS) --gpu-drivers $(GPU_DRIVERS) --firmware $(FIRMWARE) \
	    $(if $(GL),--gl $(O)/gl) $(if $(PPC),--ppc $(O)/amithlon-ppc) -o $@
	cp $(O)/kernel $@.kernel

# The kit for others to make a stick with their own CD (mkkit.py): the
# initramfs without the payload, and the one with it to check against.
kit: $(O)/initramfs-open.cpio.gz $(O)/initramfs.cpio.gz
	python3 mkkit.py --build $(O) $(KIT_OPTIONS)
$(O)/initramfs-open.cpio.gz: programs modules mkinitramfs.py $(if $(GL),$(O)/gl/amithlon-gl) \
                             $(if $(PPC),$(O)/amithlon-ppc)
	python3 mkinitramfs.py --build $(O) --no-payload --kmods $(KMODS) \
	    --wifi-drivers $(WIFI_DRIVERS) --gpu-drivers $(GPU_DRIVERS) --firmware $(FIRMWARE) \
	    $(if $(GL),--gl $(O)/gl) $(if $(PPC),--ppc $(O)/amithlon-ppc) -o $@
	cp $(O)/kernel $@.kernel

# A stick with nothing of Amithlon or AmigaOS on it, to be given away
# (mkusb.py --prebuilt): the initramfs without the payload, the setup's
# recipe (mksetupcd.py --recipe, which needs the CD and the update here, to
# record what /originals is to make of them), and the stick image.
# PREBUILT_OPTIONS go to mkusb.py. What is given away is the image
# compressed, amithlon-prebuilt.img.xz (most of the image is empty space),
# with its SHA-256 in amithlon-prebuilt.img.xz.sha256; balenaEtcher,
# Raspberry Pi Imager, GNOME Disks and Rufus write it to a stick as it is.
prebuilt: $(O)/initramfs-open.cpio.gz
	python3 mksetupcd.py --ahi none --build $(O) --recipe $(O)/setup-recipe $(SETUP_OPTIONS)
	python3 mkusb.py --prebuilt --initrd $(O)/initramfs-open.cpio.gz --setup-recipe $(O)/setup-recipe \
	    -o $(O)/amithlon-prebuilt.img $(PREBUILT_OPTIONS)
	xz -T0 -6 -k -f $(O)/amithlon-prebuilt.img
	cd $(O) && sha256sum amithlon-prebuilt.img.xz > amithlon-prebuilt.img.xz.sha256
	@ls -l $(O)/amithlon-prebuilt.img.xz

rig: $(O)/initramfs-wifirig.cpio.gz
$(O)/initramfs-wifirig.cpio.gz: programs modules mkinitramfs.py payload.sha256
	python3 mkinitramfs.py --build $(O) --payload payload --kmods $(KMODS) \
	    --wifi-drivers $(WIFI_DRIVERS) --gpu-drivers $(GPU_DRIVERS) --firmware $(FIRMWARE) --wifi-rig -o $@
	cp $(O)/kernel $@.kernel

clean:
	rm -rf $(O)
