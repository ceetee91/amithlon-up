/* SPDX-License-Identifier: GPL-2.0-only */
/* The emulator's framebuffer device.
 *
 * The emulator drives the screen through /dev/fb0 the way Linux 2.4 offered
 * it: it asks where the card's video memory is, maps that physical address
 * from /dev/mem (or maps /dev/fb0 itself), and sets screen modes, the
 * palette and the start of the picture with ioctls. A modern graphics
 * driver offers none of this. The /dev/fb0 node in the initramfs has no
 * driver behind it at all; the supervisor answers every request itself:
 *
 *   - the "video memory" is 64 MB of ordinary shared memory, which the
 *     emulator gets whenever it asks to map the framebuffer;
 *   - mode, palette and picture start are recorded on a page shared with
 *     the presenter (presenter.h), which puts the picture on the screen;
 *   - the resolution of the real screen is put into the emulator's table
 *     of screen modes, which only has those of 2001 (extra_modes below).
 *
 * Section 3.4 of docs/ARCHITECTURE.md describes how the emulator uses the
 * device.
 */

/* Where the emulator is told the video memory is. Nothing is at this
 * physical address; a mapping of it from /dev/mem is recognised and gets
 * the shared memory instead. It lies in the range the emulator sets aside
 * for PCI devices.
 *
 * 64 MB, because a screen of 2560x1600 in 32 bits does not fit into 16 MB
 * and one of 3840x2160 takes 33 MB. Only the pages the Amiga writes to are
 * ever there: this is the size of a file in memory, not an allocation. */
#define VIDEO_MEMORY_ADDRESS 0x60000000U
#define VIDEO_MEMORY_BYTES 0x04000000U
/* It lies inside the range the emulator maps for PCI cards; amithlon_pci
 * must not put a card's memory under it. */
_Static_assert(VIDEO_MEMORY_ADDRESS + VIDEO_MEMORY_BYTES <= AMITHLON_PCI_CARDS_START,
               "video memory overlaps the PCI cards");

/* The shared memory, open here and inherited by the emulator under these
 * descriptor numbers, which the emulator never reaches by itself. */
#define VIDEO_MEMORY_RDWR_FD 1021
#define VIDEO_MEMORY_READ_FD 1020

/* The mode the emulator currently has. It starts as what the CD's boot
 * line gave the original: 640x480 in 256 colours, with the timings the VESA
 * driver reported. */
static struct fb_var_screeninfo current_mode = {
    .xres = 640, .yres = 480, .xres_virtual = 640,
    .yres_virtual = VIDEO_MEMORY_BYTES / 640,
    .bits_per_pixel = 8,
    .red = {0, 6, 0}, .green = {0, 6, 0}, .blue = {0, 6, 0},
    .height = 0xffffffffU, .width = 0xffffffffU,
    .pixclock = 32552,
    .left_margin = 80, .right_margin = 32, .upper_margin = 16, .lower_margin = 4,
    .hsync_len = 80, .vsync_len = 4,
};
_Static_assert(sizeof(struct fb_var_screeninfo) == 160, "same layout for i386 and x86-64");

/* The pixel format of the current mode if it has 16 or 32 bits
 * (AMITHLON_FORMAT_*). The emulator asks for 16 bits per pixel for 15-bit
 * screens as well, and for 32 for both orders of 32-bit pixels; Picasso96 passes the format to the board's SetPanning in
 * D7, and the emulator sets the mode from there, so D7 of its 68k
 * registers says which it is while it asks. It is kept when D7 holds
 * something else (the mode set from SetGC, before SetPanning). */
#define EMULATOR_D7 0xb824209cUL
static __u32 current_format = AMITHLON_FORMAT_R5G6B5PC, current_format32 = AMITHLON_FORMAT_B8G8R8A8;
/* how many more pans to print (amithlon.debug_pans=N) */
static unsigned int debug_pans;

static void format_note(long pid, __u32 depth)
{
    __u32 d7;

    if ((depth != 16 && depth != 32) || tracee_read(pid, EMULATOR_D7, &d7, sizeof(d7)))
        return;
    if (depth == 16 && (d7 == AMITHLON_FORMAT_R5G6B5PC || d7 == AMITHLON_FORMAT_R5G5B5PC ||
                        d7 == AMITHLON_FORMAT_R5G6B5 || d7 == AMITHLON_FORMAT_R5G5B5))
        current_format = d7;
    if (depth == 32 && (d7 == AMITHLON_FORMAT_A8R8G8B8 || d7 == AMITHLON_FORMAT_B8G8R8A8))
        current_format32 = d7;
}

/* What mode_publish tells: 0 for the usual format of the depth. */
static __u32 format_of(__u32 depth)
{
    if (depth == 16)
        return current_format;
    if (depth == 32 && current_format32 == AMITHLON_FORMAT_A8R8G8B8)
        return AMITHLON_FORMAT_A8R8G8B8;
    return AMITHLON_FORMAT_USUAL;
}

static const char *format_name(__u32 depth)
{
    if (depth == 32)
        return current_format32 == AMITHLON_FORMAT_A8R8G8B8 ? " (ARGB, big-endian)" : "";
    if (depth != 16)
        return "";
    switch (current_format) {
    case AMITHLON_FORMAT_R5G5B5PC:
        return " (15 used)";
    case AMITHLON_FORMAT_R5G6B5:
        return " (big-endian)";
    case AMITHLON_FORMAT_R5G5B5:
        return " (15 used, big-endian)";
    default:
        return "";
    }
}

/* struct fb_fix_screeninfo as a 32-bit program sees it. */
struct fb_fix_screeninfo32 {
    char id[16];
    __u32 smem_start, smem_len, type, type_aux, visual;
    __u16 xpanstep, ypanstep, ywrapstep;
    __u32 line_length, mmio_start, mmio_len, accel;
    __u16 capabilities, reserved[2];
};
_Static_assert(sizeof(struct fb_fix_screeninfo32) == 68, "i386 layout");

/* struct fb_cmap as a 32-bit program sees it: the last four are pointers. */
struct fb_cmap32 {
    __u32 start, len, red, green, blue, transp;
};

/* Identifies the shared memory among a task's mappings. */
static unsigned long video_memory_device, video_memory_inode;

/* --- screen modes the emulator does not know ---------------------------------
 *
 * The emulator offers AmigaOS the resolutions of a table it has in its data:
 * eleven of them, 1280x1024 the largest. It tries each one on the
 * framebuffer device when Picasso96 sets the card up (FBIOPUT_VSCREENINFO
 * with FB_ACTIVATE_TEST) and keeps those the device takes unchanged. Five
 * entries it does not even try unless its option vesa_defaults is 0: 768x576
 * and four of 320 pixels' width. Nothing else adds a mode: not the device's
 * current mode, not the emulator's options, not the kernel command line.
 * (Section 2.7 of docs/ARCHITECTURE.md; picasso_InitCard at 0xb8130c00.)
 *
 * So the resolution of the real screen, which no table of 2001 has, is
 * written over those unused entries, in the emulator's memory, before it
 * reads them: the screen's size and, where they are whole numbers of at
 * least 640x400, a half, a third and a quarter of it, which the presenter
 * shows enlarged by exactly that factor. This is the one place where the
 * supervisor changes data of the emulator. The file /linuxrc is not
 * touched, and an entry is only replaced if it holds exactly what the known
 * emulator has there.
 *
 * AmigaOS names a screen mode by a number made from the last field of the
 * entry, which is left as it is. The first of the entries is therefore the
 * same screen mode to AmigaOS on every machine, "the screen's own
 * resolution", whatever that is: a disk on which it was saved comes up at
 * the full size of another machine's screen as well.
 */
#define MODE_TABLE_ADDRESS 0xb819e710U

/* An entry of the table: resolution, the timings of struct
 * fb_var_screeninfo, whether it is tried by default, and its number. */
struct emulator_mode {
    __u32 xres, yres, pixclock, left_margin, right_margin, upper_margin, lower_margin;
    __u32 hsync_len, vsync_len, unused[2], standard, number;
};
_Static_assert(sizeof(struct emulator_mode) == 52, "the emulator's layout");

/* The entries that are free, as the emulator has them: for the screen's
 * resolution divided by 1, 2, 3 and 4. */
#define EXTRA_MODES 4
static const struct {
    __u32 entry;
    struct emulator_mode original;
} spare_modes[EXTRA_MODES] = {
    {3, {768, 576, 30000, 128, 24, 22, 1, 72, 2, {0, 0}, 0, 2}},
    {5, {320, 400, 83444, 20, 12, 32, 11, 48, 2, {0, 0}, 0, 5}},
    {6, {320, 256, 166888, 20, 12, 20, 7, 48, 2, {0, 0}, 0, 6}},
    {7, {320, 240, 166888, 20, 12, 20, 7, 48, 2, {0, 0}, 0, 7}},
};
/* What is put there; xres is 0 where the entry is left alone. A 320-wide
 * entry no fraction of the screen needs is put back with its flag "tried by
 * default" set. */
static struct emulator_mode extra_modes[EXTRA_MODES];
static int extra_modes_refused;

/* Chooses the extra modes for a screen of width x height. */
static void extra_modes_choose(__u32 width, __u32 height)
{
    static const __u32 standard[6][2] = {
        {640, 400}, {640, 480}, {800, 600}, {1024, 768}, {1152, 864}, {1280, 1024},
    };
    char text[80] = "";
    unsigned int used = 0;

    for (__u32 i = 0; i < EXTRA_MODES; ++i) {
        struct emulator_mode *mode = &extra_modes[i];
        __u32 xres = width / (i + 1), yres = height / (i + 1), total;
        int known = 0;

        for (unsigned int s = 0; s < 6; ++s)
            known |= standard[s][0] == xres && standard[s][1] == yres;
        if (known || width % (i + 1) || height % (i + 1) ||
            xres > DISPLAY_MAX_WIDTH || yres > DISPLAY_MAX_HEIGHT ||
            xres < (i ? 640U : 320U) || yres < (i ? 400U : 200U)) {
            /* An entry of 320 pixels' width that no fraction of the screen
             * takes is offered as it is: the emulator skips it by default
             * (vesa_defaults), and PPC demos of 1999 open 320x240 or
             * 320x256 CyberGraphX screens. The presenter enlarges it. */
            if (spare_modes[i].original.xres == 320) {
                *mode = spare_modes[i].original;
                mode->standard = 1;
                used += format(text + used, (unsigned int)sizeof(text) - used, "%s%ux%u", used ? ", " : "",
                               mode->xres, mode->yres);
            }
            continue;
        }
        /* Timings as a monitor of that size would have at 60 Hz. Nothing
         * uses them: AmigaOS shows the rates they give. */
        *mode = spare_modes[i].original;
        mode->xres = xres;
        mode->yres = yres;
        mode->left_margin = xres / 8;
        mode->right_margin = xres / 32;
        mode->hsync_len = xres / 16;
        mode->upper_margin = yres / 32;
        mode->lower_margin = 3;
        mode->vsync_len = 6;
        total = (xres + mode->left_margin + mode->right_margin + mode->hsync_len) *
                (yres + mode->upper_margin + mode->lower_margin + mode->vsync_len);
        mode->pixclock = (__u32)(1000000000000ULL / ((__u64)total * 60));
        mode->standard = 1;
        used += format(text + used, (unsigned int)sizeof(text) - used, "%s%ux%u", used ? ", " : "", xres, yres);
    }
    if (used)
        print("supervisor: screen modes added to the emulator's: %s\n", text);
}

/* Puts the extra modes into the table of this emulator process, if they are
 * not there yet. Called whenever the emulator asks for the current mode,
 * which it does before it reads the table.
 */
static void extra_modes_apply(long pid)
{
    for (__u32 i = 0; i < EXTRA_MODES && !extra_modes_refused; ++i) {
        unsigned long address = MODE_TABLE_ADDRESS + spare_modes[i].entry * sizeof(struct emulator_mode);
        struct emulator_mode now;

        if (!extra_modes[i].xres)
            continue;
        if (tracee_read(pid, address, &now, sizeof(now)))
            memset(&now, 0, sizeof(now));
        if (same_bytes(&now, &extra_modes[i], sizeof(now)))
            continue;
        if (!same_bytes(&now, &spare_modes[i].original, sizeof(now)) ||
            tracee_write(pid, address, &extra_modes[i], sizeof(now))) {
            print("supervisor: this emulator's table of screen modes is not the known one; "
                  "it is left alone and the screen's own resolution is not offered\n");
            extra_modes_refused = 1;
        }
    }
}

/* The emulator's table "picforms": for each number of bytes a pixel takes,
 * the Picasso96 pixel formats (RGBFF_*) its board offers, 32 bytes apart
 * (1, 2 and 4 bytes; 3 is skipped). Pixels of 2 bytes have only
 * RGBFB_R5G6B5PC, of 4 only RGBFB_B8G8R8A8. Added: RGBFB_R5G5B5PC, which gives
 * AmigaOS screens of 15 bits (MKD DeathTrial will not run without one),
 * and the big-endian RGBFB_R5G6B5 and RGBFB_R5G5B5, the Amiga's own byte
 * order, which programs of 1999 write into the screen whatever its format
 * (DeathTrial, Wipeout 2097's pictures). Of 4 bytes: RGBFB_A8R8G8B8 as
 * well, the big-endian ARGB of CyberVision cards, which some PPC programs
 * ask for by name (Universe's PowerUp demo). The emulator ORs these words
 * into BoardInfo's RGBFormats in InitCard.
 */
#define PICFORMS_2_BYTES 0xb819e998U
#define PICFORMS_4_BYTES 0xb819e9d8U
#define RGBFF_A8R8G8B8 (1u << 6)
#define RGBFF_B8G8R8A8 (1u << 9)
#define RGBFF_R5G6B5PC (1u << 4)
#define RGBFF_R5G5B5PC (1u << 5)
#define RGBFF_R5G6B5 (1u << 10)
#define RGBFF_R5G5B5 (1u << 11)
static int formats_refused;

static void formats_apply(long pid)
{
    __u32 now, wanted = RGBFF_R5G6B5PC | RGBFF_R5G5B5PC | RGBFF_R5G6B5 | RGBFF_R5G5B5;
    char option[8];

    if (formats_refused)
        return;
    /* amithlon.rgb15=be offers screens of 15 bits only in the Amiga's byte
     * order: BestModeID gives the PC's when there are both, and a program
     * that writes its own pixels may not look (MKD DeathTrial does not).
     * amithlon.rgb15=pc offers them only in the PC's. */
    if (boot_option_value("amithlon.rgb15", option, sizeof(option))) {
        if (text_equal(option, "be"))
            wanted &= ~RGBFF_R5G5B5PC;
        else if (text_equal(option, "pc"))
            wanted &= ~RGBFF_R5G5B5;
    }
    if (tracee_read(pid, PICFORMS_2_BYTES, &now, sizeof(now)))
        now = 0;
    if (now == wanted)
        return;
    if (now != RGBFF_R5G6B5PC || tracee_write(pid, PICFORMS_2_BYTES, &wanted, sizeof(wanted))) {
        print("supervisor: this emulator's pixel formats are not the known ones; no 15-bit screens\n");
        formats_refused = 1;
        return;
    }
    if (boot_option_value("amithlon.debug_pans", option, sizeof(option)))
        for (const char *c = option; *c >= '0' && *c <= '9'; ++c)
            debug_pans = debug_pans * 10 + (unsigned int)(*c - '0');
    /* amithlon.argb=0 leaves 32-bit screens in the PC's byte order only */
    wanted = RGBFF_B8G8R8A8 | RGBFF_A8R8G8B8;
    if (boot_option_value("amithlon.argb", option, sizeof(option)) && text_equal(option, "0"))
        wanted = RGBFF_B8G8R8A8;
    if (tracee_read(pid, PICFORMS_4_BYTES, &now, sizeof(now)))
        now = 0;
    if (now != wanted && (now != RGBFF_B8G8R8A8 || tracee_write(pid, PICFORMS_4_BYTES, &wanted, sizeof(wanted)))) {
        print("supervisor: this emulator's 32-bit pixel formats are not the known ones; no ARGB screens\n");
        formats_refused = 1;
    }
}

/* amithlon.mode=WIDTHxHEIGHT or amithlon.mode=none. Returns 1 with the
 * resolution if one is given and makes sense, -1 for "none", 0 otherwise.
 */
static int mode_option(__u32 *width, __u32 *height)
{
    char text[24];
    const char *digit = text;
    __u32 size[2] = {0, 0};

    if (!boot_option_value("amithlon.mode", text, sizeof(text)))
        return 0;
    if (text_equal(text, "none"))
        return -1;
    for (unsigned int i = 0; i < 2; ++i) {
        for (; *digit >= '0' && *digit <= '9' && size[i] < 100000; ++digit)
            size[i] = size[i] * 10 + (__u32)(*digit - '0');
        if (*digit != (i ? 0 : 'x'))
            size[0] = 0;
        else
            ++digit;
    }
    if (size[0] < 320 || size[0] > DISPLAY_MAX_WIDTH || size[1] < 200 || size[1] > DISPLAY_MAX_HEIGHT) {
        print("supervisor: amithlon.mode=%s is not a resolution from 320x200 to %ux%u\n",
              text, DISPLAY_MAX_WIDTH, DISPLAY_MAX_HEIGHT);
        return 0;
    }
    *width = size[0];
    *height = size[1];
    return 1;
}

static void mode_publish(void);

/* Creates the video memory and the page shared with the presenter, and
 * starts the presenter. Returns 0 on success.
 */
static int framebuffer_start(void)
{
    struct stat info;
    long fd, shared, view;
    __u32 width, height, asked_width = 0, asked_height = 0;
    int chosen;

    if (sys(__NR_stat, "/dev/fb0", &info) == 0 && (info.st_mode & S_IFMT) == S_IFCHR)
        device_fb0 = info.st_rdev;
    fd = sys(__NR_open, "/dev/amithlon_fb", O_RDWR | O_CLOEXEC);
    if (fd >= 0) {
        /* The module's video memory: 64 MiB at least (vram_mb). */
        video_memory_tracked = 1;
        video_memory_fd = VIDEO_MEMORY_RDWR_FD;
        if (sys(__NR_dup2, fd, VIDEO_MEMORY_RDWR_FD) != VIDEO_MEMORY_RDWR_FD ||
            sys(__NR_fstat, VIDEO_MEMORY_RDWR_FD, &info))
            return -1;
        print("supervisor: video memory and drawing commands from amithlon_fb\n");
    } else {
        fd = sys(__NR_memfd_create, "amithlon-video-memory", MFD_ALLOW_SEALING);
        if (fd < 0)
            return -1;
        /* Sealed so that nothing can change its size under the mappings. */
        if (sys(__NR_ftruncate, fd, VIDEO_MEMORY_BYTES) ||
            sys(__NR_fcntl, fd, F_ADD_SEALS, F_SEAL_SEAL | F_SEAL_SHRINK | F_SEAL_GROW) ||
            sys(__NR_dup2, fd, VIDEO_MEMORY_RDWR_FD) != VIDEO_MEMORY_RDWR_FD ||
            sys(__NR_fstat, VIDEO_MEMORY_RDWR_FD, &info))
            return -1;
    }
    (void)sys(__NR_close, fd);
    video_memory_device = info.st_dev;
    video_memory_inode = info.st_ino;

    /* A second, read-only descriptor for mappings of a read-only /dev/fb0. */
    fd = sys(__NR_open, "/proc/self/fd/1021", O_RDONLY);
    if (fd < 0 || sys(__NR_dup2, fd, VIDEO_MEMORY_READ_FD) != VIDEO_MEMORY_READ_FD)
        return -1;
    (void)sys(__NR_close, fd);

    view = sys(__NR_mmap, 0, VIDEO_MEMORY_BYTES, PROT_READ | PROT_WRITE, MAP_SHARED,
               VIDEO_MEMORY_RDWR_FD, 0);
    /* The page shared with the presenter: a memfd, so that the GPU
     * presenter, a program of its own, can be given it. */
    display_fd = sys(__NR_memfd_create, "amithlon-display", MFD_CLOEXEC);
    if (display_fd < 0 || sys(__NR_ftruncate, display_fd, 4096))
        return -1;
    shared = sys(__NR_mmap, 0, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, display_fd, 0);
    if ((unsigned long)view >= (unsigned long)-4095 || (unsigned long)shared >= (unsigned long)-4095)
        return -1;
    video_memory = (const volatile __u8 *)view;
    video_memory_bytes = VIDEO_MEMORY_BYTES;

    display = (struct display_shared *)shared;
    memcpy(display->palette.rgb, default_palette, sizeof(default_palette));
    display->mode.xres = current_mode.xres;
    display->mode.yres = current_mode.yres;
    display->mode.xres_virtual = current_mode.xres_virtual;
    display->mode.bpp = current_mode.bits_per_pixel;
    mode_publish();
    if (presenter_start())
        return -1;

    /* The resolutions to add to the emulator's: those of the screen, if it
     * has one resolution; amithlon.mode=WxH names another one, which is
     * also the way to get one on QEMU's card, which takes any;
     * amithlon.mode=none adds nothing. */
    width = display->limit_width;
    height = display->limit_height;
    chosen = mode_option(&asked_width, &asked_height);
    if (chosen > 0 && width && (asked_width > width || asked_height > height)) {
        print("supervisor: amithlon.mode=%ux%u is larger than the screen and is not used\n",
              asked_width, asked_height);
    } else if (chosen > 0) {
        width = asked_width;
        height = asked_height;
    }
    if (chosen >= 0 && width)
        extra_modes_choose(width, height);
    return 0;
}

/* Tells the presenter about the mode in current_mode. */
static void mode_publish(void)
{
    /* The presenter must only ever read a consistent mode. */
    if (display_lock())
        return;
    display->mode.xres = current_mode.xres;
    display->mode.yres = current_mode.yres;
    display->mode.xres_virtual = current_mode.xres_virtual;
    display->mode.bpp = current_mode.bits_per_pixel;
    display->mode.xoffset = current_mode.xoffset;
    display->mode.yoffset = current_mode.yoffset;
    display->mode.format = format_of(current_mode.bits_per_pixel);
    display_unlock();
    if (video_memory_tracked) {
        struct amithlon_fb_mode mode = {
            .xres = current_mode.xres, .yres = current_mode.yres,
            .xres_virtual = current_mode.xres_virtual, .bpp = current_mode.bits_per_pixel,
            .xoffset = current_mode.xoffset, .yoffset = current_mode.yoffset,
            .format = format_of(current_mode.bits_per_pixel),
        };

        if (sys(__NR_ioctl, VIDEO_MEMORY_RDWR_FD, AMITHLON_FB_SET_MODE, &mode))
            print("supervisor: amithlon_fb did not take the mode %ux%u in %u bits\n",
                  mode.xres, mode.yres, mode.bpp);
    }
}

/* Does the visible picture of this mode lie inside video memory?
 *
 * Picasso96 keeps several screens in video memory and shows one by moving
 * the start of the picture to it. The emulator expresses that start as
 * xoffset pixels plus yoffset rows of xres_virtual pixels, and xoffset can
 * be anywhere in a row: the pair is one linear address, not a position
 * inside a larger virtual screen.
 */
static int mode_fits(const struct fb_var_screeninfo *mode)
{
    __u64 first = (__u64)mode->yoffset * mode->xres_virtual + mode->xoffset;
    __u64 pixels = first + (__u64)(mode->yres - 1) * mode->xres_virtual + mode->xres;

    return mode->xoffset < mode->xres_virtual &&
           pixels * (mode->bits_per_pixel / 8) <= VIDEO_MEMORY_BYTES;
}

/* FBIOPUT_VSCREENINFO, answered as a framebuffer driver that can switch
 * modes would. The emulator asks for a resolution and a depth of 8, 16 or
 * 32 bits; rows are xres_virtual pixels long with no padding, which is what
 * the emulator assumes when it computes addresses. It passes yres_virtual
 * as -1 for "as much as fits", and 0 after a refusal. With FB_ACTIVATE_TEST
 * the mode is only checked, which is how the emulator builds its mode list.
 */
static long mode_set(long pid, __u32 pointer)
{
    struct fb_var_screeninfo mode;
    struct fb_bitfield none = {0, 0, 0};
    __u32 depth, rows;

    if (tracee_read(pid, pointer, &mode, sizeof(mode)))
        return -EFAULT;
    depth = mode.bits_per_pixel;
    if ((depth != 8 && depth != 16 && depth != 32) || mode.nonstd || mode.grayscale ||
        mode.xres < 320 || mode.xres > DISPLAY_MAX_WIDTH ||
        mode.yres < 200 || mode.yres > DISPLAY_MAX_HEIGHT || mode.xres_virtual > 8192)
        return -EINVAL;
    /* A screen that cannot change its resolution: nothing larger than it.
     * The emulator builds its list of modes by asking, so AmigaOS never
     * offers one that is refused here. */
    if (display->limit_width && (mode.xres > display->limit_width || mode.yres > display->limit_height))
        return -EINVAL;
    if (mode.xres_virtual < mode.xres)
        mode.xres_virtual = mode.xres;
    rows = VIDEO_MEMORY_BYTES / (mode.xres_virtual * (depth / 8));
    if (mode.yres_virtual == 0xffffffffU)
        mode.yres_virtual = rows;
    else if (mode.yres_virtual < mode.yres)
        mode.yres_virtual = mode.yres;
    if (mode.yres_virtual > rows || !mode_fits(&mode))
        return -EINVAL;

    /* Where the colours are in a pixel. */
    mode.red = mode.green = mode.blue = mode.transp = none;
    if (depth == 8) {
        mode.red.length = mode.green.length = mode.blue.length = 6;
    } else if (depth == 16) {
        mode.red.offset = 11;
        mode.red.length = 5;
        mode.green.offset = 5;
        mode.green.length = 6;
        mode.blue.length = 5;
    } else {
        mode.red.offset = 16;
        mode.green.offset = 8;
        mode.transp.offset = 24;
        mode.red.length = mode.green.length = mode.blue.length = mode.transp.length = 8;
    }
    if (tracee_write(pid, pointer, &mode, sizeof(mode)))
        return -EFAULT;
    if ((mode.activate & FB_ACTIVATE_MASK) != FB_ACTIVATE_NOW)
        return 0;
    format_note(pid, depth);
    current_mode = mode;
    mode_publish();
    print("supervisor: screen mode %ux%u, %u bits%s\n", mode.xres, mode.yres, depth, format_name(depth));
    return 0;
}

/* FBIOPAN_DISPLAY: move the start of the picture. */
static long mode_pan(long pid, __u32 pointer)
{
    struct fb_var_screeninfo asked, moved = current_mode;

    if (tracee_read(pid, pointer, &asked, sizeof(asked)))
        return -EFAULT;
    moved.xoffset = asked.xoffset;
    moved.yoffset = asked.yoffset;
    if (!mode_fits(&moved)) {
        static unsigned int refusals;

        if (refusals++ < 8)
            print("supervisor: pan to %u,%u refused: %ux%u in rows of %u, %u bits, does not fit %u MB\n",
                  asked.xoffset, asked.yoffset, moved.xres, moved.yres, moved.xres_virtual, moved.bits_per_pixel,
                  VIDEO_MEMORY_BYTES >> 20);
        return -EINVAL;
    }
    if (debug_pans && debug_pans--)
        print("supervisor: pan to %u,%u (%ux%u in rows of %u, %u bits)\n", asked.xoffset, asked.yoffset, moved.xres,
              moved.yres, moved.xres_virtual, moved.bits_per_pixel);
    {
        __u32 before = format_of(moved.bits_per_pixel);

        format_note(pid, moved.bits_per_pixel);
        if (format_of(moved.bits_per_pixel) != before)
            print("supervisor: screen mode %ux%u, %u bits%s\n", moved.xres, moved.yres, moved.bits_per_pixel,
                  format_name(moved.bits_per_pixel));
    }
    current_mode = moved;
    mode_publish();
    return 0;
}

/* FBIOGETCMAP and FBIOPUTCMAP: read or load part of the palette. */
static long palette_ioctl(long pid, __u32 command, __u32 pointer)
{
    struct fb_cmap32 request;
    __u16 values[3][256];
    __u32 addresses[3], bytes;
    long result = 0;

    if (!pointer || tracee_read(pid, pointer, &request, sizeof(request)))
        return -EFAULT;
    if (request.start > 256 || request.len > 256 - request.start)
        return -EINVAL;
    if (request.transp)
        return -EOPNOTSUPP;
    if (!request.len)
        return 0;
    bytes = request.len * 2;
    addresses[0] = request.red;
    addresses[1] = request.green;
    addresses[2] = request.blue;
    for (unsigned int c = 0; c < 3; ++c)
        if (!addresses[c])
            return -EFAULT;

    if (command == FBIOPUTCMAP) {
        for (unsigned int c = 0; c < 3; ++c)
            if (tracee_read(pid, addresses[c], values[c], bytes))
                return -EFAULT;
        if (display_lock())
            return -EIO;
        for (__u32 i = 0; i < request.len; ++i)
            for (unsigned int c = 0; c < 3; ++c)
                display->palette.rgb[request.start + i][c] = values[c][i];
        display_unlock();
        return 0;
    }

    if (display_lock())
        return -EIO;
    for (__u32 i = 0; i < request.len; ++i)
        for (unsigned int c = 0; c < 3; ++c)
            values[c][i] = display->palette.rgb[request.start + i][c];
    display_unlock();
    for (unsigned int c = 0; c < 3; ++c)
        if (tracee_write(pid, addresses[c], values[c], bytes))
            result = -EFAULT;
    return result;
}

/* Is this mapping one of the emulator's views of physical memory, mapped
 * at the address equal to the physical address? The emulator maps the whole
 * range it reserves for PCI devices that way (from /dev/mem as far as it
 * knows; memory.h makes that /dev/amithlon_ram), and the video memory is
 * then mapped on top of a part of it.
 */
static int is_physical_view(long pid, const struct mapping *mapping)
{
    struct stat info;

    return mapping->start >= 0x50000000UL && mapping->end <= 0xb0000000UL &&
           mapping->permissions[0] == 'r' && mapping->permissions[1] == 'w' &&
           mapping->permissions[2] == '-' && mapping->permissions[3] == 's' &&
           mapping->offset == mapping->start &&
           mapping_file(pid, mapping, &info) == 0 &&
           (info.st_mode & S_IFMT) == S_IFCHR &&
           (info.st_rdev == DEVICE_MEM || info.st_rdev == DEVICE_RAM);
}

/* Is this mapping the video memory, mapped writable from this offset? */
static int is_video_memory(long pid, const struct mapping *mapping, unsigned long offset)
{
    struct stat info;

    return mapping->permissions[0] == 'r' && mapping->permissions[1] == 'w' &&
           mapping->permissions[3] == 's' && mapping->offset == offset &&
           mapping_file(pid, mapping, &info) == 0 &&
           (info.st_mode & S_IFMT) == (video_memory_tracked ? S_IFCHR : S_IFREG) &&
           info.st_dev == video_memory_device && info.st_ino == video_memory_inode;
}

/* May video memory be mapped at [start, end) in this task? Only over the
 * emulator's own views of physical memory, or, if "same" is given, exactly
 * over an identical earlier mapping of the video memory, which the emulator
 * asks for when it sets the device up a second time. Returns 1 if it may,
 * 0 if something else is in the way, -1 if that cannot be found out.
 */
static int video_memory_may_map(long pid, unsigned long start, unsigned long end,
                                const struct old_mmap *same, unsigned long offset)
{
    struct maps maps;
    struct mapping mapping;
    int more, allowed = 1;

    if (maps_open(&maps, pid) < 0)
        return -1;
    while ((more = maps_next(&maps, &mapping)) > 0) {
        if (!(mapping.start < end && mapping.end > start))
            continue;
        if (is_physical_view(pid, &mapping))
            continue;
        if (same && same->protection == (PROT_READ | PROT_WRITE) &&
            same->flags == (MAP_SHARED | MAP_FIXED) && !(same->length & 4095) &&
            mapping.start == start && mapping.end == end && is_video_memory(pid, &mapping, offset))
            continue;
        allowed = 0;
        break;
    }
    maps_close(&maps);
    return more < 0 ? -1 : allowed;
}

/* FBIOGET_FSCREENINFO: where the video memory is and what the device can do. */
static long fixed_info(struct task *task, int fd, __u32 pointer)
{
    /* The name is kept as it was while this was developed: the emulator
     * has only ever been run against this one. */
    struct fb_fix_screeninfo32 fixed = {.id = "Indexed compat"};

    fixed.smem_start = VIDEO_MEMORY_ADDRESS;
    fixed.smem_len = VIDEO_MEMORY_BYTES;
    fixed.type = FB_TYPE_PACKED_PIXELS;
    fixed.visual = current_mode.bits_per_pixel == 8 ? FB_VISUAL_PSEUDOCOLOR : FB_VISUAL_TRUECOLOR;
    /* Non-zero pan steps tell the emulator that this framebuffer can change
     * mode; with zero it offers only the mode it started in. */
    fixed.xpanstep = 1;
    fixed.ypanstep = 1;
    fixed.line_length = current_mode.xres_virtual * (current_mode.bits_per_pixel / 8);

    /* The first time, the address range announced here must still be free
     * for the mapping that will follow. */
    if (!task->fb_open) {
        int usable = video_memory_may_map(task->pid, VIDEO_MEMORY_ADDRESS,
                                          (unsigned long)VIDEO_MEMORY_ADDRESS + VIDEO_MEMORY_BYTES,
                                          0, 0);

        if (usable != 1)
            return usable == 0 ? -EBUSY : -EIO;
    }
    if (tracee_write(task->pid, pointer, &fixed, sizeof(fixed)))
        return -EFAULT;
    task->fb_open = 1;
    task->fb_fd = fd;
    return 0;
}

/* An ioctl on /dev/fb0. Returns 1 if it was one and has been answered. */
static int framebuffer_ioctl(struct task *task, int fd, __u32 command, __u32 pointer)
{
    long result;

    if (!fd_is_device(task->pid, fd, DEVICE_FB0) || fd_access_mode(task->pid, fd) < 0)
        return 0;
    switch (command) {
    case FBIOGET_VSCREENINFO:
        extra_modes_apply(task->pid);
        formats_apply(task->pid);
        jit_apply(task->pid);
        result = tracee_write(task->pid, pointer, &current_mode, sizeof(current_mode));
        break;
    case FBIOGET_FSCREENINFO:
        result = fixed_info(task, fd, pointer);
        break;
    case FBIOPUT_VSCREENINFO:
        result = mode_set(task->pid, pointer);
        break;
    case FBIOPAN_DISPLAY:
        result = mode_pan(task->pid, pointer);
        break;
    case FBIOGETCMAP:
    case FBIOPUTCMAP:
        result = palette_ioctl(task->pid, command, pointer);
        break;
    default:
        return 0;
    }
    call_cancel(task, result);
    return 1;
}

/* A mapping of the framebuffer: of /dev/fb0 itself, or of /dev/mem at the
 * address announced as the video memory. The call is redirected to the
 * shared memory. Returns 1 if the call was one of these.
 */
static int framebuffer_mmap(struct task *task, const struct old_mmap *request)
{
    int through_fb = fd_is_device(task->pid, request->fd, DEVICE_FB0);
    int through_mem = !through_fb && fd_is_device(task->pid, request->fd, DEVICE_MEM) &&
                      request->offset >= VIDEO_MEMORY_ADDRESS &&
                      request->offset < VIDEO_MEMORY_ADDRESS + VIDEO_MEMORY_BYTES;
    __u32 offset;
    long error;
    int mode;

    if (!through_fb && !through_mem)
        return 0;
    offset = through_mem ? request->offset - VIDEO_MEMORY_ADDRESS : request->offset;
    mode = fd_access_mode(task->pid, request->fd);

    if (through_mem && (!task->fb_open || !fd_is_device(task->pid, task->fb_fd, DEVICE_FB0))) {
        /* Nobody was told that there is video memory at this address. */
        error = -ENXIO;
    } else {
        error = mmap_access_error(mode, request->protection);
    }
    if (!error &&
        ((offset & 4095) || !request->length || offset >= VIDEO_MEMORY_BYTES ||
         request->length > VIDEO_MEMORY_BYTES - offset ||
         (request->protection & ~(__u32)(PROT_READ | PROT_WRITE)) ||
         (request->flags != MAP_SHARED && request->flags != (MAP_SHARED | MAP_FIXED))))
        error = -EINVAL;
    if (!error && (request->flags & MAP_FIXED)) {
        if (!mmap_fixed_range_valid(request)) {
            error = -EINVAL;
        } else {
            unsigned long size = ((unsigned long)request->length + 4095) & ~4095UL;
            int usable = video_memory_may_map(task->pid, request->address,
                                              request->address + size, request, offset);

            if (usable != 1)
                error = usable == 0 ? -EBUSY : -EIO;
        }
    }
    if (error) {
        print("supervisor: refused a mapping of the framebuffer at 0x%x (error %ld)\n",
              request->address, -error);
        call_cancel(task, error);
        return 1;
    }
    call_replace(task, I386_MMAP2, request->address, request->length, request->protection,
                 request->flags, mode == O_RDONLY ? VIDEO_MEMORY_READ_FD : VIDEO_MEMORY_RDWR_FD,
                 offset >> 12);
    return 1;
}
