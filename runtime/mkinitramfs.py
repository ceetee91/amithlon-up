#!/usr/bin/env python3
"""Assemble the initramfs that boots Amithlon on a modern kernel.

The archive is written directly in cpio "newc" format so that device nodes
can be created without root. Three kinds of content go in:

  * our own programs and modules, from the build directory;
  * stock kernel modules of the kernel the guest will run (display, CD-ROM,
    sound and network drivers), from its build tree or its installed modules;
  * the original, proprietary Amithlon payload (emulator, ROMs, disk image),
    which is never stored in git and is checked against payload.sha256.
    With --no-payload it is left out: that image can be given to others
    (mkkit.py), and mkusb.py adds the payload of whoever builds a stick
    from it as a second archive behind it (payload_archive());
  * for wireless network cards: wpa_supplicant as wifi-build/build.sh built
    it, the drivers of those cards with a table that says which card needs
    which (/wifi/drivers, read by /netinit), and the regulatory database
    from the build host. None of these is in git either. What was taken,
    with checksums, is written to OUTPUT.wifi, which also lists the
    firmware files the drivers may ask for: mkusb.py puts those on the
    stick. Without wpa_supplicant the image is built without any of it.
  * for AMD, Intel and NVIDIA graphics chips: Linux's drivers amdgpu, radeon, i915,
    gma500_gfx (the Atoms' GMA 500, 600 and 3600) and nouveau and the
    modules they need, in /gpu/, with /gpu/amdgpu, /gpu/radeon, /gpu/i915,
    /gpu/gma500_gfx and /gpu/nouveau listing them in the order /coreinit
    loads them. Their firmware is wanted on the
    stick as well, and OUTPUT.gpu says so in the form of OUTPUT.wifi.
  * nothing for the wired network cards, whose drivers are built into the
    kernel; but the firmware files those drivers name are listed in
    OUTPUT.net, in the same form, for the stick.
"""
import argparse
import gzip
import hashlib
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))

DIR, FILE, CHR = 0o040000, 0o100000, 0o020000

# Our programs. The first seven run in this order, each one setting something
# up and starting the next; /session then starts the last three.
PROGRAMS = ['init', 'pciinit', 'soundinit', 'netinit', 'cdinit', 'coreinit', 'session',
            'cdbridge', 'supervisor', 'hotkeys', 'installer', 'originals']
MODULES = ['amithlon_compat', 'amithlon_input_irq', 'amithlon_ps2', 'amithlon_sg_front', 'amithlon_pci',
           'amithlon_fb']

# Stock modules, stored under the names the init programs load them by.
STOCK_MODULES = {
    'bochs.ko': 'drivers/gpu/drm/tiny/bochs.ko',
    # Touchpads that report fingers: loaded by coreinit with amithlon_ps2,
    # unless amithlon.touchpad=mouse leaves the touchpad a plain mouse.
    'hid-multitouch.ko': 'drivers/hid/hid-multitouch.ko',
    # The System Management Controller of Intel Macs (keyboard light):
    # loaded by coreinit, except on a Mac with the T2 chip.
    'applesmc.ko': 'drivers/hwmon/applesmc.ko',
    # CD-ROM: the drivers cdinit loads. (bochs.ko is loaded by coreinit.)
    'cd-cdrom.ko': 'drivers/cdrom/cdrom.ko',
    'cd-sr_mod.ko': 'drivers/scsi/sr_mod.ko',
    'cd-sg.ko': 'drivers/scsi/sg.ko',
    'cd-ata_piix.ko': 'drivers/ata/ata_piix.ko',
    # Sound: ALSA's OSS emulation, which soundinit loads once it has chosen
    # a card. The sound core and the card drivers are built into the kernel.
    'sound-snd-mixer-oss.ko': 'sound/core/oss/snd-mixer-oss.ko',
    'sound-snd-pcm-oss.ko': 'sound/core/oss/snd-pcm-oss.ko',
    # Network drivers that netinit tries, each after what it depends on.
    'net-e1000.ko': 'drivers/net/ethernet/intel/e1000/e1000.ko',
    'net-8139too.ko': 'drivers/net/ethernet/realtek/8139too.ko',
    'net-8390.ko': 'drivers/net/ethernet/8390/8390.ko',
    'net-ne2k-pci.ko': 'drivers/net/ethernet/8390/ne2k-pci.ko',
    'net-failover.ko': 'net/core/failover.ko',
    'net-net_failover.ko': 'drivers/net/net_failover.ko',
    'net-virtio_net.ko': 'drivers/net/virtio_net.ko',
    # A CD-ROM drive made of an image file on the boot medium (cdinit): the
    # USB mass-storage gadget on a USB controller that is only software.
    'gadget-configfs.ko': 'fs/configfs/configfs.ko',
    'gadget-libcomposite.ko': 'drivers/usb/gadget/libcomposite.ko',
    'gadget-usb_f_mass_storage.ko': 'drivers/usb/gadget/function/usb_f_mass_storage.ko',
    'gadget-dummy_hcd.ko': 'drivers/usb/gadget/udc/dummy_hcd.ko',
    'gadget-g_mass_storage.ko': 'drivers/usb/gadget/legacy/g_mass_storage.ko',
}

# Wireless cards (kernel-build/amithlon.config has the same list and says
# what each is). For each family the modules that have the cards' PCI
# numbers, and after "+" modules that nothing names as a dependency and
# that must be loaded all the same: Intel's driver picks one of three
# halves when it has read the card's firmware and would ask a modprobe
# program for it, and Qualcomm's talks to its card through a socket family
# that is a module. What each of these depends on is read from the modules
# themselves.
WIFI_DRIVERS = {
    'mt7921': ['mt7921e'],
    'mt7925': ['mt7925e'],
    'iwlwifi': ['iwlwifi + iwlmvm iwlmld iwldvm'],
    'rtw88': ['rtw88_8822be', 'rtw88_8822ce', 'rtw88_8723de', 'rtw88_8821ce'],
    'rtw89': ['rtw89_8851be', 'rtw89_8852ae', 'rtw89_8852be', 'rtw89_8852bte', 'rtw89_8852ce',
              'rtw89_8922ae'],
    'ath9k': ['ath9k'],
    'ath10k': ['ath10k_pci'],
    'ath11k': ['ath11k_pci + qrtr qrtr_mhi'],
}
# The software radios and the bridge of the test image (--wifi-rig). With
# what they depend on they are listed in /wifi/rig, in the order in which
# userspace/wifi_rig.c is to load them.
RIG_MODULES = ['bridge', 'mac80211_hwsim']

# Graphics chips with a driver of their own (kernel-build/amithlon.config
# says why there is one): the module, and what /coreinit is to find in the
# directory gpu/ of the image. What it depends on is read from the module.
GPU_DRIVERS = ['amdgpu', 'radeon', 'i915', 'gma500_gfx', 'nouveau', 'virtio_gpu']
# The firmware each may ask for. amdgpu.ko names hundreds of files in its
# module information, but which ones a chip needs the driver works out
# while it starts, from the versions of the chip's parts that the chip
# reports, and nothing makes sure that every file it can ask for that way
# is named. A file that is missing means no picture at all. So the stick
# gets the whole directory: 29 MB as Arch ships it (compressed), 38 MB on
# the stick, where the links among its files become copies; which works for every AMD chip the driver knows; mkusb.py
# --amdgpu-firmware none leaves it out.
# i915 shows a picture without any firmware. Of the files it names, the
# display's own (DMC, i915/*_dmc*.bin, one for each generation since
# Skylake) are for the power saving states of the display; without the
# right one the driver says so and keeps the display fully powered. Each is
# named exactly as the driver asks for it, so these are taken from i915.ko
# itself (DMC_FIRMWARE below): 18 files, 140 KB, in Linux 7.2.7. The rest
# (GuC, HuC, GSC: 41 names) is for the GPU's engines, for drawing and
# video, which nothing here uses.
# gma500_gfx names no firmware.
# nouveau names its files exactly too, and the stick gets those it names,
# with two kinds left out. NVIDIA's own firmware for the chip's processor
# (GSP, from Turing on) comes in two versions, 570.144 and 535.113.01, and
# the driver takes 570.144 if it is there (the lists of versions in
# drivers/gpu/drm/nouveau/nvkm/subdev/gsp/, tried in that order by
# nvkm_firmware_load()); the RTX 50 series knows no other. So only that
# one: 52 MB for every chip from GA102 on, which mkusb.py puts on the
# stick once (links.txt), and 14 MB for Turing. And nothing of the
# chips that are part of a Tegra system, never on a PCI card.
# radeon asks for few files (radeon/, 2 MB in all), and gets them all.
GPU_FIRMWARE = {'amdgpu': ['amdgpu/*'], 'radeon': ['radeon/*'], 'i915': [], 'gma500_gfx': [], 'nouveau': [], 'virtio_gpu': []}
DMC_FIRMWARE = re.compile(r'i915/[a-z0-9_]+_dmc[a-z0-9_.]*\.bin$')
NVIDIA_FIRMWARE = re.compile(r'nvidia/(?!gk20a/|gm20b/|gp10b/|ga10b/|tegra)(?!.*-535\.113\.01\.bin$)')
NAMED_FIRMWARE = {'i915': DMC_FIRMWARE, 'nouveau': NVIDIA_FIRMWARE}

# The network drivers built into the kernel whose firmware the stick gets:
# all the files they name, 29 for r8169, 9 for r8152, 4 for tg3, about
# 70 KB in all (compressed, as Arch ships them). r8169 asks for the one
# of its chip (rtl_nic/rtl8125b-2.fw for an RTL8125B) and works without
# it, but with what the file corrects in the chip's PHY left as it is;
# r8152 and tg3 likewise (amithlon.config, the network cards).
WIRED_FIRMWARE = ['r8169', 'r8152', 'tg3']

# Original payload: path in the archive -> file under the payload directory.
PAYLOAD = {
    'linuxrc': 'linuxrc',
    'linuxrc.symbols': 'linuxrc.symbols',
    'tmp/direct_access': 'direct_access',
    'tmp/cmdline': 'cmdline',
}
UAEFILES = ['shape.rom', '0xf00000.bin', '0xf10000.bin', '0xf11000.bin',
            '0xf12000.bin', '0xf13000.bin', 'uaehard.img', 'uaesana.img',
            'diskfile_haage', 'fat95', 'links']

# compat/ holds the two mount points cdinit needs (cd_init.c). medium/ is
# where /init mounts the boot medium of a real machine, and dev/pts where it
# gets the pseudo-terminal of its log from (diskinit.c).
DIRECTORIES = [('dev', 0o755), ('dev/pts', 0o755), ('proc', 0o755), ('sys', 0o755), ('tmp', 0o1777),
               ('newdisk', 0o755), ('newdisk/uaefiles', 0o755), ('medium', 0o755),
               ('compat', 0o755), ('compat/devtmpfs', 0o755), ('compat/proc-scsi-sg', 0o755)]
# wifi/ holds the wireless drivers and what netinit and wpa_supplicant write
# while they run. lib/firmware is where the kernel looks for the regulatory
# database; the cards' firmware is not there but on the boot medium.
WIFI_DIRECTORIES = [('wifi', 0o700), ('lib', 0o755), ('lib/firmware', 0o755)]

# Character devices the emulator and the init chain expect to find. /dev is
# a plain directory: what is not listed here or created by an init stage
# does not exist. fb0 has no driver behind it; the supervisor answers for
# it. amipci and the irqN nodes of PCI cards belong to amithlon_pci.
DEVICES = [('dev/console', 5, 1), ('dev/tty1', 4, 1), ('dev/mem', 1, 1),
           ('dev/zero', 1, 5), ('dev/null', 1, 3), ('dev/fb0', 29, 0),
           ('dev/amithlon_ram', 60, 32), ('dev/amipci', 60, 255),
           # The graphics card's KMS node, for the supervisor's presenter.
           # It is outside /dev so that the emulator does not come across it.
           # coreinit replaces it with the node of the card it finds.
           ('dri-card0', 226, 0),
           # The first serial port and the kernel's messages, for the log
           # writer of /init (diskinit.c); outside /dev for the same reason.
           ('log-serial', 4, 64), ('log-kmsg', 1, 11),
           # The control device of amithlon_ps2, for the supervisor; outside
           # /dev for the same reason.
           ('ps2-bridge', 60, 33),
           # Its keys for volume, brightness, keyboard light and pictures
           # of the screen, for /hotkeys (include/amithlon_ps2.h).
           ('ps2-keys', 60, 34),
           # OSS sound card 0, under the names amithlon.elf opens.
           ('dev/dsp0', 14, 3), ('dev/mixer0', 14, 0),
           # For wpa_supplicant, which opens both under these names. The
           # kill switch of wireless cards: with it, it waits for a radio
           # that is switched off; without it, it gives up. And random
           # numbers, for the keys of a connection.
           ('dev/rfkill', 10, 242), ('dev/urandom', 1, 9)]
DEVICES += [('dev/irq%d' % n, 60, n) for n in range(32)]


def newc(entries):
    out = bytearray()
    for ino, (name, mode, data, rdev) in enumerate(entries + [('TRAILER!!!', 0, b'', (0, 0))], 1):
        encoded = name.encode() + b'\0'
        nlink = 2 if mode & DIR == DIR and mode & FILE != FILE else 1
        fields = [ino if mode else 0, mode, 0, 0, nlink if mode else 1, 0, len(data),
                  0, 0, rdev[0], rdev[1], len(encoded), 0]
        out += b'070701' + ''.join('%08x' % f for f in fields).encode() + encoded
        out += b'\0' * (-len(out) % 4)
        out += data
        out += b'\0' * (-len(out) % 4)
    out += b'\0' * (-len(out) % 512)
    return bytes(out)


def read(path):
    with open(path, 'rb') as f:
        return f.read()


def stock_module(kmods, relative):
    path = os.path.join(kmods, relative)
    if os.path.exists(path):
        return read(path)
    if os.path.exists(path + '.zst'):
        return subprocess.check_output(['zstd', '-d', '-c', path + '.zst'])
    if os.path.exists(path + '.xz'):
        return subprocess.check_output(['xz', '-d', '-c', path + '.xz'])
    sys.exit('stock kernel module not found: %s' % path)


def module_index(kmods):
    """Every module of the tree: name (with _ for -) -> path."""
    found = {}
    for directory, _, files in os.walk(kmods):
        for name in files:
            match = re.match(r'(.+)\.ko(\.zst|\.xz)?$', name)
            if match:
                found[match.group(1).replace('-', '_')] = os.path.join(directory, match.group(1) + '.ko')
    return found


def module_facts(data):
    """What a module says about itself in its .modinfo section: the modules
    it depends on, the firmware files it may ask for, and the PCI vendor
    and device numbers of the cards it drives."""
    depends, firmware, cards = [], [], []
    for key, value in re.findall(rb'(?:^|\0)(depends|firmware|alias)=([^\0]*)', data):
        value = value.decode()
        if key == b'depends':
            depends += [name.replace('-', '_') for name in value.split(',') if name]
        elif key == b'firmware':
            firmware.append(value)
        else:
            match = re.match(r'pci:v0000([0-9A-F]{4})d0000([0-9A-F]{4})', value)
            if match and match.group().lower() not in cards:
                cards.append(match.group().lower())
    return depends, firmware, ['%s:%s' % (card[9:13], card[18:22]) for card in cards]


class Modules:
    """Stock modules by name, with what each depends on before it."""

    def __init__(self, kmods):
        self.kmods, self.index, self.data = kmods, module_index(kmods), {}

    def read(self, name):
        if name not in self.data:
            if name not in self.index:
                sys.exit('stock kernel module not found under %s: %s.ko' % (self.kmods, name))
            self.data[name] = stock_module(self.kmods, os.path.relpath(self.index[name], self.kmods))
        return self.data[name]

    def chain(self, name, order):
        """Appends the module to `order`, behind everything it depends on."""
        if name not in order:
            for dependency in module_facts(self.read(name))[0]:
                self.chain(dependency, order)
            order.append(name)
        return order


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def firmware_file(directory, name):
    """A file of the firmware directory, which a distribution may keep
    compressed: its contents, or None."""
    path = os.path.join(directory, name)
    if os.path.isfile(path):
        return read(path)
    if os.path.isfile(path + '.zst'):
        return subprocess.check_output(['zstd', '-d', '-c', path + '.zst'])
    if os.path.isfile(path + '.xz'):
        return subprocess.check_output(['xz', '-d', '-c', path + '.xz'])
    return None


def wireless(a, say):
    """The entries of the wireless part and the lines of OUTPUT.wifi, or
    nothing at all when there is no wpa_supplicant."""
    program = os.path.join(a.wifi, 'wpa_supplicant')
    if not os.path.exists(program):
        say('no %s ("make wifi" builds it): this image is without wireless network' % program)
        return [], ['# built without wpa_supplicant: no wireless network']
    families = sorted(WIFI_DRIVERS) if a.wifi_drivers == 'all' else [f for f in a.wifi_drivers.split(',') if f]
    unknown = [family for family in families if family not in WIFI_DRIVERS]
    if unknown:
        sys.exit('--wifi-drivers: unknown %s; there are %s' % (', '.join(unknown), ', '.join(sorted(WIFI_DRIVERS))))
    modules = Modules(a.kmods)
    entries = [(name, DIR | mode, b'', (0, 0)) for name, mode in WIFI_DIRECTORIES]
    data = read(program)
    entries.append(('wpa_supplicant', FILE | 0o755, data, (0, 0)))
    record = ['# The wireless part of %s (mkinitramfs.py).' % os.path.basename(a.output),
              '# Third-party programs and data that were copied in, with their SHA-256:',
              'program wpa_supplicant %s' % sha256(data)]
    versions = os.path.join(a.wifi, 'VERSIONS')
    if os.path.exists(versions):
        record += ['source ' + line for line in read(versions).decode().splitlines() if not line.startswith('#')]

    # The regulatory database and its signature. The kernel takes one only
    # with the other.
    database = [(name, firmware_file(a.firmware, name)) for name in ('regulatory.db', 'regulatory.db.p7s')]
    if all(content for _, content in database):
        for name, content in database:
            entries.append(('lib/firmware/' + name, FILE | 0o444, content, (0, 0)))
            record.append('data %s %s from %s' % (name, sha256(content), a.firmware))
    else:
        say('no regulatory.db and regulatory.db.p7s in %s (the wireless-regdb package): wireless '
            'cards will keep to the channels that are allowed everywhere' % a.firmware)
        record.append('# no regulatory database')

    # The table netinit reads (userspace/netinit_wifi.h has the format).
    table, stored = ['# Wireless drivers: which card, which modules, which firmware. From mkinitramfs.py.'], []
    def store(names):
        for name in names:
            if name not in stored:
                stored.append(name)
                entries.append(('wifi/%s.ko' % name, FILE | 0o444, modules.read(name), (0, 0)))

    for family in families:
        for line in WIFI_DRIVERS[family]:
            first, _, more = line.partition('+')
            order = []
            for name in more.split() + [first.strip()]:
                modules.chain(name, order)
            _, _, cards = module_facts(modules.read(first.strip()))
            # Not the regulatory database, which cfg80211 names as its
            # firmware: that is in the image already.
            firmware = [name for module in order for name in module_facts(modules.read(module))[1]
                        if not name.startswith('regulatory.db')]
            table += ['driver ' + first.strip()] + ['id ' + card for card in cards]
            table += ['module /wifi/%s.ko' % name for name in order] + ['firmware ' + name for name in firmware]
            record += ['firmware %s %s' % (family, name) for name in firmware]
            store(order)
    entries.append(('wifi/drivers', FILE | 0o444, ('\n'.join(table) + '\n').encode(), (0, 0)))
    record.insert(3, 'drivers ' + ' '.join(families))
    say('wireless: wpa_supplicant, %d driver modules for %s' % (len(stored), ', '.join(families) or 'no card'))

    if a.wifi_rig:
        entries.append(('hostapd', FILE | 0o755, read(os.path.join(a.wifi, 'hostapd')), (0, 0)))
        entries.append(('wifirig', FILE | 0o755, read(os.path.join(a.build, 'wifirig')), (0, 0)))
        order = []
        for name in RIG_MODULES:
            modules.chain(name, order)
        store(order)
        entries.append(('wifi/rig', FILE | 0o444, ''.join('/wifi/%s.ko\n' % name for name in order).encode(),
                        (0, 0)))
        record.append('# with the test rig: hostapd, software radios, a bridge. Not for a stick.')
    return entries, record


def graphics(a, say):
    """The entries of the graphics drivers and the lines of OUTPUT.gpu."""
    drivers = [] if a.gpu_drivers == 'none' else [d for d in a.gpu_drivers.split(',') if d]
    unknown = [driver for driver in drivers if driver not in GPU_DRIVERS]
    if unknown:
        sys.exit('--gpu-drivers: unknown %s; there is %s' % (', '.join(unknown), ', '.join(GPU_DRIVERS)))
    record = ['# The graphics drivers of %s (mkinitramfs.py), and the firmware they may ask for.'
              % os.path.basename(a.output)]
    modules = Modules(a.kmods)
    entries = []
    for driver in drivers:
        if driver not in modules.index:
            say('no %s.ko under %s (the kernel was built without it): the image has no %s, and every '
                'machine shows the firmware\'s picture' % (driver, a.kmods, driver))
            record.append('# no %s' % driver)
            continue
        order = modules.chain(driver, [])
        if not entries:
            entries.append(('gpu', DIR | 0o755, b'', (0, 0)))
        # Helpers that two drivers share (ttm, buddy, ...) go in once.
        for name in order:
            if 'gpu/%s.ko' % name not in [entry[0] for entry in entries]:
                entries.append(('gpu/%s.ko' % name, FILE | 0o444, modules.read(name), (0, 0)))
        # The list userspace/core_init.c reads: one module a line, in the
        # order to load them.
        table = ['# The modules of %s, in the order to load them. From mkinitramfs.py.' % driver]
        entries.append(('gpu/' + driver, FILE | 0o444,
                        ('\n'.join(table + ['/gpu/%s.ko' % name for name in order]) + '\n').encode(), (0, 0)))
        _, named, cards = module_facts(modules.read(driver))
        if driver == 'radeon':
            # Both drivers know the chips of 2012 and 2013. Those are
            # amdgpu's; /coreinit reads here which are left for radeon.
            newer = module_facts(modules.read('amdgpu'))[2] if 'amdgpu' in modules.index else []
            left = sorted(card.split(':')[1] for card in cards if card not in newer)
            entries.append(('gpu/radeon.ids', FILE | 0o444, ''.join(name + ' ' for name in left).encode(), (0, 0)))
            say('graphics: radeon has %d chips that amdgpu does not have' % len(left))
        record += ['modules %s %s' % (driver, ' '.join(order))]
        wanted = GPU_FIRMWARE[driver] + (
            [name for name in named if NAMED_FIRMWARE[driver].match(name)] if driver in NAMED_FIRMWARE else [])
        record += ['firmware %s %s' % (driver, name) for name in wanted]
        record.append('# %s.ko itself names %d firmware files' % (driver, len(named)))
        say('graphics: %s, %d modules, %.1f MB uncompressed, %d firmware names for the stick' % (
            driver, len(order), sum(len(modules.read(name)) for name in order) / 1e6, len(wanted)))
    return entries, record


def wired(a, say):
    """The lines of OUTPUT.net: the firmware files that the network drivers
    built into the kernel may ask for (WIRED_FIRMWARE), as the kernel's
    modules.builtin.modinfo names them. The cards work without them, but
    some only half: r8169 says "Unable to load firmware" and leaves the
    corrections of the chip's PHY out (seen 2026-10-19 on an RTL8125B)."""
    record = ['# The firmware of the network drivers built into the kernel (mkinitramfs.py).']
    for path in (os.path.join(a.kmods, 'modules.builtin.modinfo'),
                 os.path.join(os.path.dirname(a.kmods.rstrip('/')), 'modules.builtin.modinfo')):
        if os.path.exists(path):
            break
    else:
        say('no modules.builtin.modinfo beside %s: the stick gets no firmware for wired network cards'
            % a.kmods)
        return record + ['# no modules.builtin.modinfo']
    names = {}
    for item in read(path).split(b'\0'):
        driver, _, rest = item.decode(errors='replace').partition('.')
        if driver in WIRED_FIRMWARE and rest.startswith('firmware='):
            names.setdefault(driver, []).append(rest[len('firmware='):])
    for driver in WIRED_FIRMWARE:
        record += ['firmware %s %s' % (driver, name) for name in names.get(driver, [])]
    say('wired network: %d firmware names for the stick' % sum(len(found) for found in names.values()))
    return record


def version():
    """The line /init prints at the head of the log: the commit the image
    was built from, the release (VERSION), and a short hash of what differed from it in runtime/.
    No time of building, so that two builds of the same tree are the same
    (mkkit.py --check compares them file by file)."""
    def git(*arguments):
        return subprocess.run(['git', '-C', HERE] + list(arguments), capture_output=True,
                              check=True).stdout
    with open(os.path.join(HERE, 'VERSION')) as f:
        release = 'AmithlonUp ' + f.read().strip()
    try:
        commit = git('log', '-1', '--format=%h of %cd', '--date=format:%Y-%m-%d').decode().strip()
        changes = git('diff', 'HEAD', '--', '.')
        untracked = git('ls-files', '--others', '--exclude-standard', '--', '.').split()
    except (OSError, subprocess.CalledProcessError):
        return 'built outside a git tree (%s)\n' % release
    if not changes and not untracked:
        return 'built from commit %s (%s)\n' % (commit, release)
    digest = hashlib.sha256(changes)
    for name in sorted(untracked):
        digest.update(name + b'\0' + read(os.path.join(HERE, name.decode())))
    return 'built from commit %s, with changes not committed (%s, %s)\n' % (commit, digest.hexdigest()[:8], release)


def check_one_kernel(entries):
    """A module built for another kernel would only fail when it is loaded."""
    found = {}
    for name, _, data, _ in entries:
        if name.endswith('.ko'):
            start = data.find(b'vermagic=')
            magic = data[start:data.find(b'\0', start)].decode() if start >= 0 else 'no vermagic'
            found.setdefault(magic, []).append(name)
    if len(found) != 1:
        sys.exit('the modules are not all built for the same kernel:\n' + '\n'.join(
            '  %s: %s' % (magic, ' '.join(names)) for magic, names in sorted(found.items())))
    return next(iter(found))


def check_payload(directory, replaced):
    expected = {}
    with open(os.path.join(HERE, 'payload.sha256')) as f:
        for line in f:
            digest, name = line.split()
            expected[name] = digest
    for name, digest in sorted(expected.items()):
        path = os.path.join(directory, name)
        if not os.path.exists(path):
            sys.exit('payload file missing: %s (see README.md)' % path)
        if name in replaced:
            continue
        if hashlib.sha256(read(path)).hexdigest() != digest:
            sys.exit('payload file does not match payload.sha256: %s' % path)


def payload_entries(directory, disk=None):
    """The payload's files as entries of the archive; `disk` replaces the
    Amiga boot disk of the original."""
    entries = []
    for name, source in PAYLOAD.items():
        mode = 0o755 if name == 'linuxrc' else 0o644
        entries.append((name, FILE | mode, read(os.path.join(directory, source)), (0, 0)))
    for name in UAEFILES:
        source = os.path.join(directory, 'uaefiles', name)
        if name == 'diskfile_haage' and disk:
            source = disk
        entries.append(('newdisk/uaefiles/' + name, FILE | 0o644, read(source), (0, 0)))
    return entries


def payload_archive(directory):
    """The payload alone, as a compressed archive to put behind an
    initramfs built with --no-payload. The kernel unpacks archives that
    follow one another into the same root, each with its own trailer and
    compression (Documentation/driver-api/early-userspace/buffer-format.rst);
    the directories they go into are in the first one."""
    check_payload(directory, set())
    return gzip.compress(newc(payload_entries(directory)), compresslevel=6, mtime=0)


def gl_entries(directory):
    """The files of DIRECTORY (mkgl.py) under /gl, with their permissions."""
    entries = [('gl', DIR | 0o755, b'', (0, 0))]
    for here, directories, files in sorted(os.walk(directory)):
        relative = os.path.relpath(here, directory)
        prefix = 'gl' if relative == '.' else 'gl/' + relative
        directories.sort()
        for name in directories:
            entries.append((prefix + '/' + name, DIR | 0o755, b'', (0, 0)))
        for name in sorted(files):
            path = os.path.join(here, name)
            mode = 0o755 if os.stat(path).st_mode & 0o111 else 0o444
            entries.append((prefix + '/' + name, FILE | mode, read(path), (0, 0)))
    return entries


def main():
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument('--build', default=os.path.join(HERE, 'build'))
    p.add_argument('--payload', default=os.path.join(HERE, 'payload'))
    p.add_argument('--kmods', default='/usr/lib/modules/%s/kernel' % os.uname().release,
                   help='directory with the stock modules: a kernel build tree or '
                        '/usr/lib/modules/RELEASE/kernel')
    p.add_argument('--disk', help='Amiga boot disk image to embed instead of the original')
    p.add_argument('--wifi', default=os.path.join(HERE, 'wifi-build', 'work', 'out'),
                   help='directory with wpa_supplicant as wifi-build/build.sh built it (default '
                        '%(default)s). If there is none, the image has no wireless network')
    p.add_argument('--wifi-drivers', default='all', metavar='LIST',
                   help='the wireless card drivers to include, with commas: %s; or all (default), '
                        'which adds 2.7 MB to the image' % ', '.join(sorted(WIFI_DRIVERS)))
    p.add_argument('--gpu-drivers', default=','.join(GPU_DRIVERS), metavar='LIST',
                   help='the graphics chip drivers to include, with commas: %s (default: all), or none'
                        % ', '.join(GPU_DRIVERS))
    p.add_argument('--firmware', default='/usr/lib/firmware',
                   help='where the regulatory database is taken from (default %(default)s)')
    p.add_argument('--wifi-rig', action='store_true',
                   help='for the tests of the wireless part: add an access point (hostapd), '
                        'software radios and /wifirig. Never for a stick')
    p.add_argument('--no-payload', action='store_true',
                   help='leave the original Amithlon files out, for an image to give to others: '
                        'mkusb.py adds them when it builds a stick (OUTPUT.payload says so)')
    p.add_argument('--gl', metavar='DIR',
                   help='the GPU presenter and its libraries, as mkgl.py gathered them, as /gl')
    p.add_argument('--ppc', metavar='PROGRAM',
                   help='amithlon-ppc, the PPC CPU for powerpc.library, as /amithlon-ppc')
    p.add_argument('-o', '--output', required=True)
    a = p.parse_args()

    if not a.no_payload:
        check_payload(a.payload, {'uaefiles/diskfile_haage'} if a.disk else set())

    entries = [(name, DIR | mode, b'', (0, 0)) for name, mode in DIRECTORIES]
    entries += [(name, CHR | 0o600, b'', (major, minor)) for name, major, minor in DEVICES]
    entries += [('version', FILE | 0o444, version().encode(), (0, 0))]
    # The digests of the original files, which /originals checks what it
    # takes out of the user's CD against (a prebuilt stick, mkusb.py --prebuilt).
    entries += [('payload.sha256', FILE | 0o444, read(os.path.join(HERE, 'payload.sha256')), (0, 0))]
    entries += [(name, FILE | 0o755, read(os.path.join(a.build, name)), (0, 0)) for name in PROGRAMS]
    entries += [(name + '.ko', FILE | 0o444, read(os.path.join(a.build, name + '.ko')), (0, 0))
                for name in MODULES]
    entries += [(name, FILE | 0o444, stock_module(a.kmods, rel), (0, 0))
                for name, rel in STOCK_MODULES.items()]
    notes = []
    wifi_entries, wifi_record = wireless(a, notes.append)
    entries += wifi_entries
    gpu_entries, gpu_record = graphics(a, notes.append)
    entries += gpu_entries
    net_record = wired(a, notes.append)
    if a.ppc:
        entries += [('amithlon-ppc', FILE | 0o755, read(a.ppc), (0, 0))]
        notes.append('PowerPC: /amithlon-ppc from %s' % a.ppc)
    if a.gl:
        entries += gl_entries(a.gl)
        notes.append('GPU presenter: /gl from %s' % a.gl)
    magic = check_one_kernel(entries)
    if not a.no_payload:
        entries += payload_entries(a.payload, a.disk)

    data = gzip.compress(newc(entries), compresslevel=6, mtime=0)
    tmp = a.output + '.tmp'
    with open(tmp, 'wb') as f:
        f.write(data)
        f.flush()
        os.fsync(f.fileno())
    os.replace(tmp, a.output)
    # Read by mkusb.py: "none" means it must add the payload.
    payload_record = ['none' if a.no_payload else 'included']
    for ending, record in (('.wifi', wifi_record), ('.gpu', gpu_record), ('.net', net_record),
                           ('.payload', payload_record)):
        with open(a.output + ending + '.tmp', 'w') as f:
            f.write('\n'.join(record) + '\n')
            f.flush()
            os.fsync(f.fileno())
        os.replace(a.output + ending + '.tmp', a.output + ending)
    print('%s: %d entries, %d bytes, modules for %s' % (a.output, len(entries), len(data), magic))
    for note in notes:
        print('  ' + note)


if __name__ == '__main__':
    main()
