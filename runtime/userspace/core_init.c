// SPDX-License-Identifier: GPL-2.0-only
/* Init stage /coreinit: the kernel side of what the emulator itself needs.
 *
 * The display. The supervisor's presenter draws through a KMS device, which
 * it opens as /dri-card0. Which driver is behind it depends on the machine:
 *
 *   - Started by UEFI firmware, the kernel already has one: simpledrm, on
 *     the picture the firmware left on the screen. It works with every
 *     graphics card and cannot change the resolution.
 *   - QEMU started with -kernel has no such picture. Its graphics card
 *     needs its own driver, bochs, which is loaded here. That driver can
 *     switch to any resolution.
 *   - The graphics chip that the firmware's picture is on gets its own
 *     driver, if it is an AMD chip (amdgpu; radeon for those before 2012,
 *     which amdgpu does not know), an Intel chip (i915; the
 *     Atoms' GMA 500, 600 and 3600 gma500) or an NVIDIA chip (nouveau), and
 *     that driver takes the screen over from simpledrm. It knows the
 *     panel's modes and is what sets the brightness of a laptop's panel
 *     that the chip drives (kernel-build/amithlon.config). "The chip the
 *     picture is on" is the PCI display controller whose boot_vga is 1:
 *     the kernel's choice, which goes by where the firmware's picture is in
 *     memory first (drivers/pci/vgaarb.c). If there is only one display
 *     controller and it has no boot_vga (not VGA-compatible), that one. So
 *     on a laptop with two chips the driver of the one that has the panel
 *     is loaded, and never one for the other chip, which would have no
 *     monitor or only the outside socket.
 *     The driver is loaded with the modules it needs, in the order
 *     mkinitramfs.py wrote into /gpu/amdgpu, /gpu/radeon, /gpu/i915, /gpu/gma500_gfx or
 *     /gpu/nouveau.
 *     amdgpu only if its firmware directory is on the boot medium (or in
 *     /lib/firmware): without its files the chip cannot start, and by then
 *     the driver has already removed the firmware's picture, which would
 *     leave no screen at all. The same for nouveau and nvidia/: the RTX 40
 *     and 50 series cannot start without NVIDIA's firmware for the chip's
 *     own processor (GSP), and nouveau, too, removes the picture first
 *     (nouveau_drm_probe()). i915 needs no firmware for a picture (only for
 *     the power saving states of the display, from Skylake on: the log says
 *     whether the stick has it).
 *     amdgpu is given dcdebugmask=0x410, which switches off "panel self
 *     refresh" and "panel replay": with either, a laptop's panel keeps
 *     showing the last picture it was sent until the driver sends it a new
 *     one, and the presenter draws into the screen's memory and then says
 *     what changed with DRM_IOCTL_MODE_DIRTYFB, which amdgpu does not take
 *     from programs (amdgpu_dirtyfb() in the kernel). i915 takes it
 *     (intel_user_framebuffer_dirty(): panel self refresh and frame buffer
 *     compression are told the picture changed), so it keeps its defaults.
 *     Options amdgpu.NAME=VALUE, i915.NAME=VALUE or nouveau.NAME=VALUE on
 *     the kernel command line are passed on to the driver, after ours, as
 *     modprobe would.
 *     If the driver shows no card for that chip within GPU_WAIT_MS,
 *     whatever card there is is used; if its card has no monitor connected
 *     and the firmware's picture is still there, that is used.
 *
 *   Once i915 has the screen, an Intel HD Audio controller that became no
 *   sound card because its only codec is the one for HDMI/DP is given to
 *   its driver again, and /soundinit chooses once more
 *   (sound_after_graphics()). Once nouveau has the screen and a monitor
 *   on the NVIDIA card's HDMI/DP takes sound, /soundinit chooses once more
 *   too (sound_after_nouveau()).
 *
 *   amithlon.display=bochs loads bochs even if the firmware's picture is
 *   there (it then takes the card over), amithlon.display=amdgpu, =radeon, =i915,
 *   =gma500 or =nouveau loads that driver even without such a chip, with
 *   its picture or not, or its firmware, and amithlon.display=firmware
 *   loads none of them.
 *
 * Then two modules (and applesmc, which is started before the graphics
 * driver):
 *
 *   amithlon_input_irq  /dev/irq1 and /dev/irq12: keyboard and mouse
 *                       interrupts, delivered to the emulator as signals.
 *                       With amithlon.input=bridge on the kernel command
 *                       line, amithlon_ps2 instead: the same two devices,
 *                       fed from Linux's own keyboards and mice (USB too).
 *                       If the option is given more than once the last one
 *                       counts, so that a menu entry can append its own.
 *                       With amithlon_ps2 goes hid-multitouch, the driver
 *                       that makes a laptop's touchpad report its fingers,
 *                       which amithlon_ps2 turns into mouse movement, taps
 *                       and scrolling. amithlon.touchpad=mouse leaves that
 *                       driver out: the touchpad then stays the plain
 *                       mouse it starts as. amithlon.touchpad_speed=N
 *                       (percent) and amithlon.touchpad_taps=off are
 *                       passed on to amithlon_ps2.
 *   applesmc            the System Management Controller of Intel Macs
 *                       (keyboard light), unless Apple's T2 chip is there;
 *                       not needed to start, and loaded by a process of
 *                       its own before the graphics driver (apple_smc()).
 *   amithlon_compat     /dev/irq31 (memory ranges, timer, fast page fault)
 *                       and /dev/amithlon_ram. amithlon.memory= and
 *                       amithlon.pool= (MiB) are passed on to it; see
 *                       include/memory_map.h. So are amithlon.tsc_shift=N
 *                       and amithlon.tsc_trap=supervisor, which force the
 *                       remedy for a time-stamp counter that is too fast
 *                       for the emulator (kernel/amithlon_compat/tsc.c),
 *                       and amithlon.tsc_sites, which makes it count the
 *                       emulator's reads of the counter by address.
 *
 * Then /dev is made read-only, so that the emulator finds exactly the
 * device nodes that were prepared for it and cannot add any, and /session
 * is started. If a module cannot be loaded the machine is powered off:
 * without any one of them the emulator cannot run.
 */
#include "sys.h"
#include <linux/fcntl.h>
#include <linux/mount.h>

#define S_IFCHR 0020000
#define O_DIRECTORY_READ 0200000        /* O_RDONLY | O_DIRECTORY */

/* How long a graphics driver gets, once loaded, to show a card. It probes
 * the chip while it is being loaded, so this is a margin, not a guess. */
#define GPU_WAIT_MS 15000

/* The graphics chips with a driver of their own. */
struct gpu {
    const char *name;           /* the driver, and amithlon.display= */
    const char *maker;          /* for the log */
    const char *vendor;         /* PCI vendor, as sysfs writes it */
    const char *list;           /* its modules, in the order to load them (mkinitramfs.py) */
    const char *prefix;         /* its options on the kernel command line */
    const char *parameters;     /* ours, before those */
    const char *firmware;       /* the directory of firmware it cannot start without, or 0 */
    const char *optional;       /* the firmware it can do without, for the log, or 0 */
    const char *devices;        /* only these chips of its maker (device IDs, each followed by a space; or the
                                 * name of a file with them), or 0 */
};

/* The first entry that fits a chip is its driver, so gma500 comes before
 * i915: the Atoms' PowerVR graphics of 2008 to 2012 (Poulsbo, Oaktrail,
 * Cedarview, the table of drivers/gpu/drm/gma500/psb_drv.c) are Intel
 * chips that i915 does not take. */
static const struct gpu gpus[] = {
    /* AMD's chips before amdgpu's: before amdgpu, for its list is the short
     * one. amdgpu is told to take the first two generations it knows, of
     * which it would leave some to radeon. */
    {"radeon", "AMD", "0x1002", "/gpu/radeon", "radeon.", "", "radeon", 0, "/gpu/radeon.ids"},
    {"amdgpu", "AMD", "0x1002", "/gpu/amdgpu", "amdgpu.", "dcdebugmask=0x410 si_support=1 cik_support=1",
     "amdgpu", 0, 0},
    {"gma500", "Intel", "0x8086", "/gpu/gma500_gfx", "gma500_gfx.", "", 0, 0,
     "8108 8109 4100 4101 4102 4103 4104 4105 4106 4107 4108 0be0 0be1 0be2 0be3 0be4 0be5 0be6 0be7 0be8 "
     "0be9 0bea 0beb 0bec 0bed 0bee 0bef "},
    {"i915", "Intel", "0x8086", "/gpu/i915", "i915.", "", 0, "i915", 0},
    {"nouveau", "NVIDIA", "0x10de", "/gpu/nouveau", "nouveau.", "", "nvidia", 0, 0},
    /* QEMU's virtio-gpu, which has a cursor plane: for testing. */
    {"virtio_gpu", "QEMU", "0x1af4", "/gpu/virtio_gpu", "virtio_gpu.", "", 0, 0, "1050 "},
};

/* A display controller on the PCI bus. */
struct chip {
    char slot[24];              /* its address, 0000:00:02.0 */
    char ids[16];               /* vendor:device, 8086:0126 */
    char vendor[8];             /* 0x8086 */
    int boot;                   /* boot_vga is 1: the firmware's picture is on it */
};
#define MOST_CHIPS 8

struct directory_entry {
    unsigned long inode;
    long offset;
    unsigned short length;
    unsigned char type;
    char name[];
};

__attribute__((noreturn))
static void fail(const char *what)
{
    print("coreinit: %s; powering off\n", what);
    power_off();
    (void)sys(__NR_exit, 1);
    __builtin_unreachable();
}

static unsigned long now_ms(void)
{
    long time[2] = {0, 0};

    (void)sys(__NR_clock_gettime, 1 /* CLOCK_MONOTONIC */, time);
    return (unsigned long)time[0] * 1000 + (unsigned long)time[1] / 1000000;
}

/* Reads a small file into text, terminated. Returns its length, or -1. */
static long read_small(const char *path, char *text, unsigned long size)
{
    long fd = sys(__NR_open, path, O_RDONLY), length;

    if (fd < 0)
        return -1;
    length = sys(__NR_read, fd, text, size - 1);
    (void)sys(__NR_close, fd);
    text[length > 0 ? length : 0] = 0;
    return length > 0 ? length : -1;
}

static int starts_with(const char *text, const char *start)
{
    while (*start && *text == *start) {
        ++text;
        ++start;
    }
    return !*start;
}

static int directory_there(const char *path)
{
    long fd = sys(__NR_open, path, O_DIRECTORY_READ);

    if (fd >= 0)
        (void)sys(__NR_close, fd);
    return fd >= 0;
}

/* Writes text to a file in /sys. Returns 0 or the negative error. */
static long write_sys(const char *path, const char *text)
{
    long fd = sys(__NR_open, path, O_WRONLY), result;
    unsigned long length = 0;

    if (fd < 0)
        return fd;
    while (text[length])
        ++length;
    result = sys(__NR_write, fd, text, length);
    (void)sys(__NR_close, fd);
    return result < 0 ? result : 0;
}

#define HDA_DRIVER "/sys/bus/pci/drivers/snd_hda_intel"
#define MOST_CONTROLLERS 4

/* Has /soundinit chosen a card for the Amiga? It loads the OSS emulation
 * only then. (/dev/dsp0 says nothing: the initramfs has the node from the
 * start, with or without a card behind it.) */
static int sound_chosen(void)
{
    return directory_there("/sys/module/snd_pcm_oss");
}

/* /soundinit once more, as "/soundinit late", which chooses a card and
 * returns here instead of starting /netinit. */
static void soundinit_late(void)
{
    static const char *const late[] = {"/soundinit", "late", 0};
    static const char *const environment[] = {0};
    long child = sys(__NR_fork);
    int ended = 0;

    if (child == 0) {
        (void)sys(__NR_execve, late[0], late, environment);
        (void)sys(__NR_exit, 127);
    }
    if (child > 0)
        (void)sys(__NR_wait4, child, &ended, 0, 0);
}

/* Sound through the monitor, after i915. The HDMI/DP codec of an Intel HD
 * Audio controller works only bound to i915 (the audio component), and
 * the kernel's command line has snd_hda_core.gpu_bind=0, so that the
 * analogue codecs do not wait for a graphics driver that comes after the
 * sound or not at all (kernel-build/amithlon.config). Where a controller
 * has an analogue codec it becomes a card without HDMI sound. Where the
 * HDMI codec is the only one it becomes no card at all: "No i915 binding
 * for Intel HDMI/DP codec", "Cannot probe codecs, giving up" (an Intel NUC
 * 11 with its monitor on DisplayPort, 2026-10-19). The driver keeps such a
 * controller, without a card. Now that i915 has the screen, binding is
 * switched on and each controller of the kind is given to the driver again,
 * whose HDMI codec now finds i915; then /soundinit chooses a card once more
 * ("late", which makes it return here instead of starting /netinit). Only
 * when the Amiga has no sound card yet: one chosen before is kept.
 */
static void sound_after_graphics(void)
{
    char entries[2048], path[128], value[16] = "";
    char slots[MOST_CONTROLLERS][24];
    unsigned int count = 0;
    long directory, size;

    (void)boot_option_value("amithlon.sound", value, sizeof(value));
    if (text_equal(value, "off") || sound_chosen())
        return;
    directory = sys(__NR_open, HDA_DRIVER, O_DIRECTORY_READ);
    while (directory >= 0 && (size = sys(__NR_getdents64, directory, entries, sizeof(entries))) > 0)
        for (long position = 0; position < size;) {
            const struct directory_entry *entry = (const void *)(entries + position);

            position += entry->length;
            if (entry->type != 10 /* DT_LNK */ || !starts_with(entry->name, "0000:") ||
                count == MOST_CONTROLLERS)
                continue;
            (void)format(path, sizeof(path), "/sys/bus/pci/devices/%s/sound", entry->name);
            if (!directory_there(path))
                (void)format(slots[count++], sizeof(slots[0]), "%s", entry->name);
        }
    if (directory >= 0)
        (void)sys(__NR_close, directory);
    if (!count)
        return;

    if (write_sys("/sys/module/snd_hda_core/parameters/gpu_bind", "1")) {
        print("coreinit: could not switch the sound driver's binding to i915 on\n");
        return;
    }
    for (unsigned int i = 0; i < count; ++i) {
        long result = write_sys(HDA_DRIVER "/unbind", slots[i]);

        if (!result)
            result = write_sys(HDA_DRIVER "/bind", slots[i]);
        print("coreinit: the HD Audio controller %s has no sound card, as when its only codec is the "
              "one for HDMI/DP, which needs i915: %s\n", slots[i],
              result ? "it could not be given to its driver again" : "given to its driver again, now that "
              "i915 is there");
    }
    soundinit_late();
}

/* Sound through the monitor, after nouveau. The HDMI/DP codec of an NVIDIA
 * card is a sound card from the start, but its outputs say "nothing
 * connected" until the graphics driver has set a mode with sound on the
 * monitor and told the codec what the monitor takes (the ELD, through the
 * audio component: nv50_audio_enable() in the kernel). The firmware's
 * picture carries no sound. So /soundinit chose before nouveau without
 * these outputs (a tester's ASRock Z590 with an RTX 3060 Ti, 2026-10-19).
 * nouveau sets a mode as it starts (its console), and then the codec
 * learns of the monitor; this waits for that, and if a monitor that takes
 * sound is there, the OSS emulation is unloaded (nothing has opened it yet)
 * and /soundinit chooses once more. Not when amithlon.sound names a card
 * or another kind of output: that choice stays.
 */
#define ELD_WAIT_MS 2000

static int text_has(const char *text, const char *part)
{
    for (; *text; ++text)
        if (starts_with(text, part))
            return 1;
    return 0;
}

static int nvidia_monitor(unsigned int card)
{
    char entries[1024], path[64], text[512];
    long directory, size;
    int found = 0;

    (void)format(path, sizeof(path), "/proc/asound/card%u", card);
    directory = sys(__NR_open, path, O_DIRECTORY_READ);
    while (directory >= 0 && !found && (size = sys(__NR_getdents64, directory, entries, sizeof(entries))) > 0)
        for (long position = 0; position < size && !found;) {
            const struct directory_entry *entry = (const void *)(entries + position);

            position += entry->length;
            (void)format(path, sizeof(path), "/proc/asound/card%u/%s", card, entry->name);
            found = starts_with(entry->name, "eld#") && read_small(path, text, sizeof(text)) > 0 &&
                    text_has(text, "monitor_present\t\t1") && text_has(text, "eld_valid\t\t1");
        }
    if (directory >= 0)
        (void)sys(__NR_close, directory);
    return found;
}

static void sound_after_nouveau(void)
{
    char path[64], text[16], value[16] = "";
    unsigned long start = now_ms();
    int card = -1, monitor = 0;

    (void)boot_option_value("amithlon.sound", value, sizeof(value));
    if (value[0] && !text_equal(value, "hdmi"))
        return;
    for (unsigned int number = 0; number < 32 && card < 0; ++number) {
        (void)format(path, sizeof(path), "/sys/class/sound/card%u/device/vendor", number);
        if (read_small(path, text, sizeof(text)) > 0 && starts_with(text, "0x10de"))
            card = (int)number;
    }
    if (card < 0) {
        print("coreinit: nouveau has the screen; the NVIDIA card has no sound card for HDMI/DP\n");
        return;
    }
    while (!(monitor = nvidia_monitor((unsigned int)card)) && now_ms() - start < ELD_WAIT_MS)
        sleep_ms(50);
    if (!monitor) {
        print("coreinit: nouveau has the screen; no monitor on its HDMI/DP that takes sound "
              "(sound card %d, waited %lu ms): the sound card chosen stays\n", card, now_ms() - start);
        return;
    }
    print("coreinit: nouveau has the screen and a monitor on its HDMI/DP takes sound (sound card %d, after "
          "%lu ms): choosing a sound card once more\n", card, now_ms() - start);
    /* O_NONBLOCK: fail rather than wait if something has them open. */
    if (sound_chosen() &&
        (sys(__NR_delete_module, "snd_pcm_oss", 04000) || sys(__NR_delete_module, "snd_mixer_oss", 04000))) {
        print("coreinit: but the OSS emulation could not be unloaded: the sound card chosen stays\n");
        return;
    }
    soundinit_late();
}

/* The node of a misc device: its numbers from /sys/class/misc/NAME/dev. */
static int misc_node(const char *name, const char *path, unsigned int mode)
{
    char file[64], text[16];
    unsigned long major = 0, minor = 0;
    const char *digit = text;

    (void)format(file, sizeof(file), "/sys/class/misc/%s/dev", name);
    if (read_small(file, text, sizeof(text)) < 0)
        return -1;
    for (; *digit >= '0' && *digit <= '9'; ++digit) major = major * 10 + (unsigned long)(*digit - '0');
    if (*digit++ != ':')
        return -1;
    for (; *digit >= '0' && *digit <= '9'; ++digit) minor = minor * 10 + (unsigned long)(*digit - '0');
    (void)sys(__NR_unlink, path);
    return sys(__NR_mknod, path, S_IFCHR | mode,
               (minor & 0xff) | (major << 8) | ((minor & ~0xffUL) << 12)) ? -1 : 0;
}

/* amithlon_fb: video memory whose written pages are known, and the
 * emulator's drawing commands (docs/W2_FB_DESIGN.md of the gfx-accel work).
 * Optional: without it, or with amithlon.accel=none, /dev/fb0 stays the
 * node without a driver that the supervisor answers for, as before.
 * amithlon.accel=off loads it but refuses the drawing commands;
 * amithlon.cursor=1 lets it take the mouse pointer; amithlon.vram=N MiB. */
static void accelerated_framebuffer(void)
{
    char value[16], parameters[96];
    unsigned int used = 0;
    long result;

    if (boot_option_value("amithlon.accel", value, sizeof(value)) && text_equal(value, "none")) {
        print("coreinit: amithlon.accel=none: no amithlon_fb\n");
        return;
    }
    parameters[0] = 0;
    if (boot_option_value("amithlon.accel", value, sizeof(value)) && text_equal(value, "off"))
        used += format(parameters + used, (unsigned int)sizeof(parameters) - used, "accel=0 ");
    if (boot_option_value("amithlon.cursor", value, sizeof(value)) && text_equal(value, "1"))
        used += format(parameters + used, (unsigned int)sizeof(parameters) - used, "cursor=1 ");
    if (boot_option_value("amithlon.vram", value, sizeof(value)) && value[0])
        used += format(parameters + used, (unsigned int)sizeof(parameters) - used, "vram_mb=%s ", value);
    result = load_module("/amithlon_fb.ko", parameters);
    if (result) {
        print("coreinit: amithlon_fb not loaded (error %ld); the framebuffer is the supervisor's alone\n", -result);
        return;
    }
    if (misc_node("amithlon_fb", "/dev/amithlon_fb", 0600) || misc_node("amithlon_fb0", "/dev/fb0", 0666)) {
        print("coreinit: amithlon_fb loaded, but its device nodes could not be made\n");
        (void)sys(__NR_unlink, "/dev/amithlon_fb");
        return;
    }
    /* The 3D doorbell, for the Warp3D code in the emulator; without it
     * there is simply no 3D. */
    if (misc_node("amithlon_3d", "/dev/amithlon_3d", 0666))
        print("coreinit: /dev/amithlon_3d could not be made: no 3D\n");
    print("coreinit: amithlon_fb loaded%s%s\n", parameters[0] ? ", " : "", parameters);
}

static void load(const char *path, const char *parameters)
{
    long result = load_module(path, parameters);

    if (result) {
        print("coreinit: could not load %s (error %ld)\n", path, -result);
        fail("a module the emulator needs is missing");
    }
}

/* Is the line that text starts with (up to a newline or the end) "word"? */
static int line_equal(const char *text, const char *word)
{
    while (*word && *text == *word) {
        ++text;
        ++word;
    }
    return !*word && (!*text || *text == '\n');
}

/* Finds "NAME=" at the start of a line of text: what follows it, or 0. */
static const char *uevent_value(const char *text, const char *name)
{
    unsigned int length = 0;

    while (name[length])
        ++length;
    for (const char *at = text; *at; ++at)
        if ((at == text || at[-1] == '\n') && starts_with(at, name) && at[length] == '=')
            return at + length + 1;
    return 0;
}

/* Looks for a KMS device, of the driver "wanted" if that is not null and
 * of the PCI device "slot" if that is not null, and makes /dri-card0 its
 * node. Returns 1 if there is one, and gives the name of its driver and
 * the number of the card.
 */
static int find_card(char *driver, unsigned long size, const char *wanted, const char *slot, unsigned int *card)
{
    for (unsigned int number = 0; number < 8; ++number) {
        char path[80], text[512], name_text[32];
        unsigned long major = 0, minor = 0, used = 0;
        const char *digit = text, *name;

        (void)format(path, sizeof(path), "/sys/class/drm/card%u/dev", number);
        if (read_small(path, text, sizeof(text)) < 0)
            continue;
        for (; *digit >= '0' && *digit <= '9'; ++digit) major = major * 10 + (unsigned long)(*digit - '0');
        if (*digit++ != ':')
            continue;
        for (; *digit >= '0' && *digit <= '9'; ++digit) minor = minor * 10 + (unsigned long)(*digit - '0');

        /* The driver's name: DRIVER= in the device's uevent; its PCI
         * address PCI_SLOT_NAME=. */
        (void)format(path, sizeof(path), "/sys/class/drm/card%u/device/uevent", number);
        if (read_small(path, text, sizeof(text)) < 0)
            text[0] = 0;
        name = uevent_value(text, "DRIVER");
        for (name = name ? name : "unknown"; *name && *name != '\n' && used + 1 < sizeof(name_text); ++name)
            name_text[used++] = *name;
        name_text[used] = 0;
        if (wanted && !text_equal(name_text, wanted))
            continue;
        if (slot) {
            const char *here = uevent_value(text, "PCI_SLOT_NAME");

            if (!here || !line_equal(here, slot))
                continue;
        }

        (void)sys(__NR_unlink, "/dri-card0");
        if (sys(__NR_mknod, "/dri-card0", S_IFCHR | 0600, (major << 8) | minor))
            continue;
        (void)format(driver, (unsigned int)size, "%s", name_text);
        if (card)
            *card = number;
        return 1;
    }
    return 0;
}

/* The display controllers on the PCI bus (class 0x03xxxx), at most
 * MOST_CHIPS: their addresses, numbers and whether the firmware's picture
 * is on them. Returns how many there are. */
static unsigned int display_chips(struct chip *chips)
{
    char entries[2048], path[160], text[32], device[32];
    long directory = sys(__NR_open, "/sys/bus/pci/devices", O_DIRECTORY_READ), size;
    unsigned int count = 0;

    while (directory >= 0 && count < MOST_CHIPS &&
           (size = sys(__NR_getdents64, directory, entries, sizeof(entries))) > 0)
        for (long position = 0; position < size && count < MOST_CHIPS;) {
            const struct directory_entry *entry = (const void *)(entries + position);
            struct chip *chip = &chips[count];

            position += entry->length;
            if (entry->name[0] == '.')
                continue;
            (void)format(path, sizeof(path), "/sys/bus/pci/devices/%s/class", entry->name);
            if (read_small(path, text, sizeof(text)) < 0 || !starts_with(text, "0x03"))
                continue;
            (void)format(path, sizeof(path), "/sys/bus/pci/devices/%s/vendor", entry->name);
            if (read_small(path, text, sizeof(text)) < 6)
                continue;
            text[6] = 0;
            (void)format(chip->vendor, sizeof(chip->vendor), "%s", text);
            (void)format(path, sizeof(path), "/sys/bus/pci/devices/%s/device", entry->name);
            if (read_small(path, device, sizeof(device)) < 6)
                device[2] = 0;
            device[6] = 0;
            (void)format(chip->slot, sizeof(chip->slot), "%s", entry->name);
            (void)format(chip->ids, sizeof(chip->ids), "%s:%s", text + 2, device + 2);
            /* Only a VGA-compatible controller (class 0x0300) has it. */
            (void)format(path, sizeof(path), "/sys/bus/pci/devices/%s/boot_vga", entry->name);
            chip->boot = read_small(path, text, sizeof(text)) > 0 && text[0] == '1';
            ++count;
        }
    if (directory >= 0)
        (void)sys(__NR_close, directory);
    return count;
}

/* Is Apple's T2 chip on the PCI bus (its bridge, 106b:1801)? Macs of 2018
 * to 2020 have it. */
static int apple_t2(void)
{
    char entries[2048], path[160], text[32];
    long directory = sys(__NR_open, "/sys/bus/pci/devices", O_DIRECTORY_READ), size;
    int found = 0;

    while (directory >= 0 && !found && (size = sys(__NR_getdents64, directory, entries, sizeof(entries))) > 0)
        for (long position = 0; position < size && !found;) {
            const struct directory_entry *entry = (const void *)(entries + position);

            position += entry->length;
            if (entry->name[0] == '.')
                continue;
            (void)format(path, sizeof(path), "/sys/bus/pci/devices/%s/vendor", entry->name);
            if (read_small(path, text, sizeof(text)) < 0 || !line_equal(text, "0x106b"))
                continue;
            (void)format(path, sizeof(path), "/sys/bus/pci/devices/%s/device", entry->name);
            found = read_small(path, text, sizeof(text)) > 0 && line_equal(text, "0x1801");
        }
    if (directory >= 0)
        (void)sys(__NR_close, directory);
    return found;
}

/* applesmc, the System Management Controller of Intel Macs: the keyboard
 * light, for /hotkeys. Not on a Mac with the T2 chip, whose controller is
 * behind the T2 and does not answer at the old I/O ports: there the driver
 * waits for a time-out on every key and holds everything up for nearly two
 * minutes before it gives up (a MacBook Pro of 2019, 2026-10-15). On any
 * machine that is not a Mac the driver gives up at once by itself.
 *
 * Loaded by a process of its own, so that a controller that answers badly
 * in some other way cannot hold the start up either (QEMU's, which knows
 * only a few keys, held it for 28 s). It is started before the graphics
 * driver, which takes a second or more; on a Mac whose controller answers
 * the driver is ready in a fifth of a second, long before /hotkeys looks
 * for the keyboard light. The process is collected by /session, which as
 * process 1 collects every orphan. */
static void apple_smc(void)
{
    unsigned long start;
    long result;

    if (apple_t2()) {
        print("coreinit: a Mac with Apple's T2 chip: applesmc is not loaded (the controller is behind the T2 "
              "and does not answer); no keyboard light\n");
        return;
    }
    if (sys(__NR_fork) != 0)
        return;
    start = now_ms();
    result = load_module("/applesmc.ko", "");
    if (!result)
        print("coreinit: applesmc loaded in %lu ms: the Mac's System Management Controller (keyboard light)\n",
              now_ms() - start);
    else if (result != -19 /* ENODEV: not a Mac */)
        print("coreinit: applesmc gave up after %lu ms (error %ld); no keyboard light from it\n",
              now_ms() - start, -result);
    (void)sys(__NR_exit, 0);
}

/* Is a driver's firmware directory there: in the directory that
 * firmware_class.path= names (the boot medium's amithlon/firmware), or in
 * /lib/firmware? */
static int gpu_firmware(const char *name)
{
    char directory[128] = "", path[160];

    if (boot_option_value("firmware_class.path", directory, sizeof(directory)) && directory[0]) {
        (void)format(path, sizeof(path), "%s/%s", directory, name);
        if (directory_there(path))
            return 1;
    }
    (void)format(path, sizeof(path), "/lib/firmware/%s", name);
    return directory_there(path);
}

/* Has card N a monitor connected: is the status of one of its connectors,
 * /sys/class/drm/cardN-NAME/status, "connected"? */
static int card_monitor(unsigned int number)
{
    char entries[2048], path[160], prefix[16], text[32];
    long directory = sys(__NR_open, "/sys/class/drm", O_DIRECTORY_READ), size;
    int found = 0;

    (void)format(prefix, sizeof(prefix), "card%u-", number);
    while (directory >= 0 && !found && (size = sys(__NR_getdents64, directory, entries, sizeof(entries))) > 0)
        for (long position = 0; position < size && !found;) {
            const struct directory_entry *entry = (const void *)(entries + position);

            position += entry->length;
            if (!starts_with(entry->name, prefix))
                continue;
            (void)format(path, sizeof(path), "/sys/class/drm/%s/status", entry->name);
            found = read_small(path, text, sizeof(text)) > 0 && text_equal(text, "connected\n");
        }
    if (directory >= 0)
        (void)sys(__NR_close, directory);
    return found;
}

/* Is "chip" one for this driver: of its maker and, if the driver has a
 * list of devices, in it? */
static int gpu_fits(const struct gpu *gpu, const struct chip *chip)
{
    static char file[8192];
    const char *device = chip->ids, *listed = gpu->devices;

    if (!text_equal(chip->vendor, gpu->vendor))
        return 0;
    if (!listed)
        return 1;
    if (*listed == '/') {
        if (read_small(listed, file, sizeof(file)) <= 0)
            return 0;
        listed = file;
    }
    while (*device && *device != ':')
        ++device;
    if (*device)
        ++device;
    for (; *listed; listed += 5) {
        unsigned int same = 0;

        while (same < 4 && listed[same] == device[same])
            ++same;
        if (same == 4 && !device[4])
            return 1;
    }
    return 0;
}

/* A driver's parameters: ours, then every DRIVER.NAME=VALUE of the kernel
 * command line without its prefix. */
static void gpu_parameters(const struct gpu *gpu, char *out, unsigned int size)
{
    char line[2048];
    unsigned int used = format(out, size, "%s", gpu->parameters), prefix = 0;
    long length = read_small("/proc/cmdline", line, sizeof(line));

    while (gpu->prefix[prefix])
        ++prefix;

    for (long at = 0; at < length;) {
        long start = at, end;

        while (at < length && line[at] != ' ' && line[at] != '\n')
            ++at;
        end = at;
        while (at < length && (line[at] == ' ' || line[at] == '\n'))
            ++at;
        line[end] = 0;
        if (end - start > (long)prefix && starts_with(line + start, gpu->prefix) &&
            used + (unsigned int)(end - start) + 2 < size)
            used += format(out + used, size - used, used ? " %s" : "%s", line + start + prefix);
    }
}

/* Loads a graphics driver and its modules and waits for the card of
 * "chip". Returns 1 if the driver has the screen, with /dri-card0 made and
 * "driver" set. "chip" is 0 if there is no chip for it. */
static int gpu_start(const struct gpu *gpu, const struct chip *chip, char *driver, unsigned long driver_size)
{
    char text[2048], parameters[512];
    char *line = text;
    unsigned long began = now_ms(), loaded;
    unsigned int modules = 0, card = 0;
    int found;

    if (read_small(gpu->list, text, sizeof(text)) < 0) {
        print("coreinit: this image has no %s (%s is missing); the screen stays the firmware's\n", gpu->name,
              gpu->list);
        return 0;
    }
    gpu_parameters(gpu, parameters, sizeof(parameters));
    while (*line) {
        char *end = line;
        long result;

        while (*end && *end != '\n')
            ++end;
        if (*end)
            *end++ = 0;
        if (line[0] == '/') {
            /* The driver itself is the last line; the helpers take nothing. */
            result = load_module(line, *end ? "" : parameters);
            if (result && result != -EEXIST) {
                print("coreinit: could not load %s (error %ld); the screen stays the firmware's\n", line, -result);
                return 0;
            }
            ++modules;
        }
        line = end;
    }
    loaded = now_ms();
    if (!chip) {
        print("coreinit: %s loaded (%u modules, %lu ms), but there is no %s graphics chip for it\n", gpu->name,
              modules, loaded - began, gpu->maker);
        return 0;
    }
    /* The card of that chip: a driver takes every chip of its maker, and
     * of two the other one may come first. */
    /* virtio-gpu's card belongs to the PCI function, whose driver is virtio-pci. */
    while (!(found = find_card(driver, driver_size, text_equal(gpu->name, "virtio_gpu") ? "virtio-pci" : gpu->name,
                               chip->slot, &card)) &&
           now_ms() - loaded < GPU_WAIT_MS)
        sleep_ms(100);
    if (!found) {
        print("coreinit: %s has shown no screen for %s %lu ms after it was loaded; the kernel's lines with "
              "\"%s\" say why\n", gpu->name, chip->slot, now_ms() - loaded, gpu->name);
        return 0;
    }
    /* No monitor on it (a desktop's monitor on another card, or a chip
     * forced with amithlon.display=): the screen stays with the firmware's
     * picture, if that is still there. */
    if (!card_monitor(card) && find_card(driver, driver_size, "simple-framebuffer", 0, 0)) {
        print("coreinit: %s found no monitor on its chip; the screen stays the firmware's\n", gpu->name);
        return 0;
    }
    print("coreinit: %s has the screen, card%u, %lu ms after the start of loading (%u modules; "
          "parameters %s)\n", gpu->name, card, now_ms() - began, modules, parameters[0] ? parameters : "none");
    return 1;
}

int main(void)
{
    char display[16] = "", driver[32] = "", value[24] = "", parameters[160];
    struct chip chips[MOST_CHIPS];
    const struct chip *boot = 0, *chip = 0;
    const struct gpu *gpu = 0;
    unsigned int used = 0, count;
    int card, bridge, forced = 0, own = 0;

    (void)boot_option_value("amithlon.input", value, sizeof(value));
    bridge = text_equal(value, "bridge");

    card = find_card(driver, sizeof(driver), 0, 0, 0);
    (void)boot_option_value("amithlon.display", display, sizeof(display));

    apple_smc();

    /* The graphics chips, and the one the firmware's picture is on. */
    count = display_chips(chips);
    for (unsigned int i = 0; i < count && !boot; ++i)
        if (chips[i].boot)
            boot = &chips[i];
    if (!boot && count == 1)
        boot = &chips[0];
    for (unsigned int i = 0; i < count; ++i)
        print("coreinit: graphics chip %s at %s, %s\n", chips[i].ids, chips[i].slot,
              chips[i].boot ? "the one the firmware's picture is on (boot_vga 1)" :
              &chips[i] == boot ? "the only one (it has no boot_vga)" : "not the one the firmware's picture is on");

    /* Its own driver, if there is one here, unless told otherwise; or the
     * one amithlon.display= names, for that chip or any of its maker. */
    for (unsigned int g = 0; g < sizeof(gpus) / sizeof(gpus[0]); ++g)
        if (text_equal(display, gpus[g].name))
            gpu = &gpus[g];
    forced = gpu != 0;
    for (unsigned int g = 0; g < sizeof(gpus) / sizeof(gpus[0]) && !gpu && boot; ++g)
        if (gpu_fits(&gpus[g], boot) && !text_equal(display, "firmware") && !text_equal(display, "bochs"))
            gpu = &gpus[g];
    if (gpu && boot && gpu_fits(gpu, boot))
        chip = boot;
    for (unsigned int i = 0; i < count && gpu && !chip; ++i)
        if (gpu_fits(gpu, &chips[i]))
            chip = &chips[i];

    if (gpu) {
        if (chip)
            print("coreinit: %s graphics chip %s: loading its driver, %s%s\n", gpu->maker, chip->ids, gpu->name,
                  forced ? " (amithlon.display)" : "");
        if (chip && gpu->optional)
            print("coreinit: %s's firmware for the power saving states of the display (%s/) is %s\n", gpu->name,
                  gpu->optional, gpu_firmware(gpu->optional) ? "on the boot medium" :
                  "not on the boot medium: it shows a picture without it");
        if (chip && !forced && gpu->firmware && !gpu_firmware(gpu->firmware)) {
            print("coreinit: but %s's firmware is not on the boot medium (amithlon/firmware/%s): "
                  "%s is not loaded, the screen stays the firmware's\n", gpu->name, gpu->firmware, gpu->name);
        } else if (gpu_start(gpu, chip, driver, sizeof(driver))) {
            card = own = 1;
        } else {
            /* The firmware's device, unless the driver removed it before
             * it gave up; then whatever else there is. */
            card = find_card(driver, sizeof(driver), "simple-framebuffer", 0, 0) ||
                   find_card(driver, sizeof(driver), 0, 0, 0);
            own = -1;
            if (card)
                print("coreinit: using %s instead\n", driver);
        }
    }

    if (text_equal(display, "bochs") || (!card && !text_equal(display, "firmware"))) {
        /* The card starts in the resolution the emulator starts in. */
        load("/bochs.ko", "defx=640 defy=480");
        /* It takes the place of the firmware's device, if there was one. */
        card = 0;
        for (unsigned int i = 0; i < 20 && !card; ++i) {
            card = find_card(driver, sizeof(driver), 0, 0, 0) && !text_equal(driver, "simple-framebuffer");
            if (!card)
                sleep_ms(100);
        }
    }
    if (!card && own < 0 && chip) {
        print("coreinit: %s took the firmware's picture over and then gave up\n", gpu->name);
        fail("there is no graphics device; start with the menu entry \"without the graphics card's own "
             "driver\" (amithlon.display=firmware)");
    }
    if (!card)
        fail("there is no graphics device: neither a picture from the firmware nor QEMU's card");
    if (own == 1 && text_equal(gpu->name, "i915"))
        sound_after_graphics();
    if (own == 1 && text_equal(gpu->name, "nouveau"))
        sound_after_nouveau();

    if (bridge) {
        parameters[0] = 0;
        /* As a number, so that a slip of the pen there cannot keep the
         * module from loading. */
        if (boot_option_number("amithlon.touchpad_speed", 0))
            used += format(parameters + used, (unsigned int)sizeof(parameters) - used, "touch_speed=%lu ",
                           boot_option_number("amithlon.touchpad_speed", 0));
        if (boot_option_value("amithlon.touchpad_taps", value, sizeof(value)) && text_equal(value, "off"))
            used += format(parameters + used, (unsigned int)sizeof(parameters) - used, "touch_taps=0");
        load("/amithlon_ps2.ko", parameters);
        /* Not needed to start: a touchpad without it is a mouse. */
        value[0] = 0;
        (void)boot_option_value("amithlon.touchpad", value, sizeof(value));
        if (text_equal(value, "mouse"))
            print("coreinit: amithlon.touchpad=mouse: a touchpad is left as the plain mouse it starts as\n");
        else if (load_module("/hid-multitouch.ko", ""))
            print("coreinit: could not load the touchpad driver hid-multitouch; a touchpad stays a plain mouse\n");
    } else {
        load("/amithlon_input_irq.ko", "");
    }

    parameters[0] = 0;
    used = 0;
    if (boot_option_value("amithlon.memory", value, sizeof(value)) && value[0])
        used += format(parameters + used, (unsigned int)sizeof(parameters) - used, "memory=%s ", value);
    if (boot_option_value("amithlon.pool", value, sizeof(value)) && value[0])
        used += format(parameters + used, (unsigned int)sizeof(parameters) - used, "pool_mb=%s ", value);
    if (boot_option_value("amithlon.tsc_shift", value, sizeof(value)) && value[0])
        used += format(parameters + used, (unsigned int)sizeof(parameters) - used, "tsc_shift=%s ", value);
    if (boot_option_value("amithlon.tsc_trap", value, sizeof(value)) && text_equal(value, "supervisor"))
        used += format(parameters + used, (unsigned int)sizeof(parameters) - used, "tsc_user=1 ");
    if (boot_option("amithlon.tsc_sites"))
        used += format(parameters + used, (unsigned int)sizeof(parameters) - used, "tsc_sites=1");
    load("/amithlon_compat.ko", parameters);
    accelerated_framebuffer();

    /* The emulator takes the rate of the time-stamp counter from the last
     * "cpu MHz" line of /proc/cpuinfo. It gets the module's version of that
     * file, with one processor and the rate the kernel measured for the
     * counter (or of the slower counter the emulator is shown, if the real
     * one is too fast for it), in place of the kernel's, which has a block
     * per CPU and gives each core's momentary frequency. */
    if (sys(__NR_mount, "/proc/amithlon_cpuinfo", "/proc/cpuinfo", 0, MS_BIND, 0))
        fail("could not put the emulator's /proc/cpuinfo in place");

    /* A directory can only be made read-only as a mount of its own. */
    if (sys(__NR_mount, "/dev", "/dev", 0, MS_BIND, 0) ||
        sys(__NR_mount, 0, "/dev", 0, MS_BIND | MS_REMOUNT | MS_RDONLY | MS_NOSUID, 0))
        fail("could not make /dev read-only");

    print("coreinit: graphics driver %s and Amithlon kernel interface loaded%s\n", driver,
          bridge ? "; input through the Linux input layer" : "");
    (void)execute("/session");
    fail("could not start /session");
}
