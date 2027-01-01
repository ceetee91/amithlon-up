/* SPDX-License-Identifier: GPL-2.0-only */
/* The presenter: a child process of the supervisor that shows the
 * emulator's video memory on the real screen.
 *
 * It owns the graphics device through KMS (/dri-card0), gives it a 32-bit
 * surface and about 30 times a second converts what has changed of the
 * emulator's 8, 16 or 32-bit pixels into it. What the surface is depends on
 * the device:
 *
 *   - QEMU's graphics card (the bochs driver) takes any resolution. The
 *     surface has exactly the size of the screen mode the emulator has set,
 *     so a change of resolution on the Amiga side is a real change of video
 *     mode.
 *   - Every other device is kept in its preferred mode, which is the
 *     monitor's own resolution: the picture the firmware left (simpledrm,
 *     one mode, the monitor's) and a graphics chip's own driver (amdgpu,
 *     i915, which have the panel's list of modes and mark its native
 *     one). The Amiga's picture is drawn into it, enlarged and centred,
 *     with black around what it does not cover. A real change of video mode for each
 *     Amiga screen would make the monitor go dark for a moment every time,
 *     and the chip's scaler would enlarge the picture its own way instead
 *     of as amithlon.scale says. The supervisor refuses Amiga modes that
 *     would not fit (display->limit_width), so AmigaOS only offers those
 *     that do, and it adds the screen's own resolution to the modes the
 *     emulator offers (framebuffer.h), which is shown as it is.
 *
 * The output is a connected monitor: a laptop's own panel (eDP, LVDS, DSI)
 * if it is connected, otherwise the first other connected one; and of the
 * device's display controllers ("CRTCs") the one that already drives it,
 * or the first that can.
 *
 * How much a smaller picture is enlarged is the boot option amithlon.scale:
 *
 *   fit      (default) until it reaches the screen's edge in one direction,
 *            pixels kept square: 640x480 becomes 1600x1200 on a screen of
 *            1920x1200
 *   integer  by the largest whole factor that fits: 1280x960 there, with
 *            every Amiga pixel the same size and nothing smoothed
 *   stretch  to the whole screen, whatever that does to the shapes
 *
 * A factor that is not a whole number cannot give every Amiga pixel the
 * same number of screen pixels. Repeating some more often than others
 * ("nearest neighbour") makes the strokes of letters uneven; smoothing
 * everything ("bilinear") blurs it all. Here a screen pixel gets the
 * average of the part of the Amiga's picture it covers: one colour where
 * it lies inside an Amiga pixel, a mix of two where it lies across an
 * edge. Pixels stay sharp and all of the same weight, with edges one
 * screen pixel soft, and a whole factor gives exactly what "integer" does.
 *
 * Section 3.4 of docs/ARCHITECTURE.md has the background.
 */
#define PRESENTER_CARD "/dri-card0"
#define PRESENTER_PERIOD_NS 30000000
#define PRESENTER_MAX_MODES 96

/* The largest screen mode the emulator may set. In 32 bits it takes 35 MB
 * of the video memory (framebuffer.h). */
#define DISPLAY_MAX_WIDTH 3840U
#define DISPLAY_MAX_HEIGHT 2400U

/* amithlon.scale: how a picture smaller than the screen is enlarged. */
enum scale { SCALE_FIT, SCALE_INTEGER, SCALE_STRETCH };

/* struct palette, screen_mode and display_shared: amithlon_display_abi.h. */

static struct display_shared *display;
static long presenter_pid = -1;
static long renderer_pid = -1;  /* the 3D renderer beside the CPU presenter, if there is one */

/* The GPU presenter, if the image has it (mkgl.py, mkinitramfs.py --gl). */
#define GL_LOADER "/gl/lib/ld-linux-x86-64.so.2"
#define GL_PROGRAM "/gl/amithlon-gl"

/* The video memory: what the emulator maps as its framebuffer. */
static const volatile __u8 *video_memory;
static __u32 video_memory_bytes;

/* 1 if the video memory is amithlon_fb's (/dev/amithlon_fb, made by
 * /coreinit; framebuffer_start() decides): the module knows which pages were
 * written, does the emulator's drawing commands and is told the mode
 * (mode_publish()). The presenter then only compares the rows on written
 * pages (changed_rows()). */
static int video_memory_tracked;
static int video_memory_fd = -1;    /* the descriptor of /dev/amithlon_fb then */
static long display_fd = -1;        /* the memfd of the shared page */

/* --- what amithlon_fb says was written ------------------------------------ */

#define TRACKED_PAGE_BITS 65536U    /* 256 MiB, amithlon_fb's largest vram_mb */
static __u64 tracked_pages[TRACKED_PAGE_BITS / 64];
static struct amithlon_fb_changes tracked_changes;

/* Marks in candidate[] the visible rows that lie on pages written since the
 * last frame. Returns 1 with candidate[] filled, 0 if every row is to be
 * compared (no module, or it could not say). */
static __u64 monotonic_ns(void);

static int changed_rows(const struct screen_mode *mode, __u8 *candidate, __u32 rows)
{
    __u64 size = mode->bpp / 8, row_bytes = (__u64)mode->xres_virtual * size;
    __u64 origin = ((__u64)mode->yoffset * mode->xres_virtual + mode->xoffset) * size;
    __u64 kept = (__u64)mode->xres * size;

    static __u64 next_report;
    int failed;

    if (!video_memory_tracked)
        return 0;
    /* Once a minute: what amithlon_fb did for the emulator. */
    if (monotonic_ns() >= next_report) {
        struct amithlon_fb_stats stats;

        if (next_report && !sys(__NR_ioctl, video_memory_fd, AMITHLON_FB_GET_STATS, &stats))
            print("display: amithlon_fb: fill %lu/%lu, copy %lu/%lu, template %lu/%lu, "
                  "pointer %lu+%lu/%lu+%lu (done/refused); %lu write faults\n",
                  (unsigned long)stats.done[0], (unsigned long)stats.refused[0],
                  (unsigned long)stats.done[1], (unsigned long)stats.refused[1],
                  (unsigned long)stats.done[2], (unsigned long)stats.refused[2],
                  (unsigned long)stats.done[3], (unsigned long)stats.done[4],
                  (unsigned long)stats.refused[3], (unsigned long)stats.refused[4],
                  (unsigned long)stats.write_faults);
        next_report = monotonic_ns() + 60000000000ULL;
    }
    tracked_changes.pages = (__u64)(unsigned long)tracked_pages;
    tracked_changes.page_bits = TRACKED_PAGE_BITS;
    /* Not while the 3D renderer, a process of its own beside this presenter,
     * writes a picture: what it copies after the pages were collected would
     * not be reported again (render3d_serve.c). */
    (void)sys(__NR_flock, display_fd, LOCK_EX);
    failed = sys(__NR_ioctl, video_memory_fd, AMITHLON_FB_GET_CHANGES, &tracked_changes) != 0;
    (void)sys(__NR_flock, display_fd, LOCK_UN);
    if (failed)
        return 0;
    for (__u32 y = 0; y < rows; ++y) {
        __u64 first = (origin + y * row_bytes) >> 12, last = (origin + y * row_bytes + kept - 1) >> 12;
        __u8 any = 0;

        for (__u64 page = first; page <= last && page < TRACKED_PAGE_BITS && !any; ++page)
            any = (__u8)((tracked_pages[page / 64] >> (page % 64)) & 1);
        candidate[y] = any;
    }
    return 1;
}

static int display_pause(void)
{
    long time[2] = {0, PRESENTER_PERIOD_NS};

    return sys(__NR_nanosleep, time, 0) == 0 ? 0 : -1;
}

static __u64 monotonic_ns(void)
{
    long time[2] = {0, 0};

    (void)sys(__NR_clock_gettime, 1 /* CLOCK_MONOTONIC */, time);
    return (__u64)time[0] * 1000000000ULL + (__u64)time[1];
}

static int display_lock(void)
{
    for (unsigned int i = 0; i < 10000; ++i) {
        if (!__atomic_exchange_n(&display->lock, 1, __ATOMIC_ACQUIRE))
            return 0;
        if (sys(__NR_sched_yield))
            return -1;
    }
    return -1;
}

static void display_unlock(void)
{
    __atomic_store_n(&display->lock, 0, __ATOMIC_RELEASE);
}

/* A surface the device is showing: a "dumb buffer" of the KMS interface. */
struct scanout {
    __u32 width, height, pitch, handle, fb;
    __u64 bytes;
    long view;                  /* where it is mapped here; -1 if it is not */
};

/* What the surface shows at the moment: the mode and palette of the last
 * frame, and a copy of the rows of video memory as they were drawn, by
 * which the next frame finds out what has changed.
 */
struct shown {
    int valid;
    struct screen_mode mode;
    struct palette palette;
    __u8 *rows;
};

static int same_bytes(const void *a, const void *b, unsigned long bytes)
{
    const __u64 *wide_a = a, *wide_b = b;
    const __u8 *narrow_a, *narrow_b;

    /* 64 bytes at a time without a branch inside, which the compiler turns
     * into a few wide instructions: a screen of 3840x2160 in 32 bits is 33 MB
     * to compare, thirty times a second. */
    for (; bytes >= 64; bytes -= 64, wide_a += 8, wide_b += 8) {
        __u64 different = 0;

        for (unsigned int i = 0; i < 8; ++i)
            different |= wide_a[i] ^ wide_b[i];
        if (different)
            return 0;
    }
    for (; bytes >= 8; bytes -= 8)
        if (*wide_a++ != *wide_b++)
            return 0;
    narrow_a = (const __u8 *)wide_a;
    narrow_b = (const __u8 *)wide_b;
    while (bytes--)
        if (*narrow_a++ != *narrow_b++)
            return 0;
    return 1;
}

/* Converts one row of Amiga pixels into native XRGB8888. */
static void convert_row(const __u32 *colours, const __u8 *line, __u32 size, __u32 format, __u32 *out,
                        __u32 columns)
{
    if (size == 1) {
        for (__u32 x = 0; x < columns; ++x)
            out[x] = colours[line[x]];
    } else if (size == 2) {
        const __u16 *in = (const __u16 *)line;

        for (__u32 x = 0; x < columns; ++x) {
            __u32 pixel = in[x];
            __u32 red, green, blue;

            if (format == AMITHLON_FORMAT_R5G6B5 || format == AMITHLON_FORMAT_R5G5B5)
                pixel = (pixel >> 8 | pixel << 8) & 0xffff;    /* big-endian */
            red = pixel >> 11;
            green = (pixel >> 5) & 63;
            blue = pixel & 31;
            if (format == AMITHLON_FORMAT_R5G5B5PC || format == AMITHLON_FORMAT_R5G5B5) {  /* green to 6 bits */
                red = (pixel >> 10) & 31;
                green = (pixel >> 5) & 31;
                green = green << 1 | green >> 4;
            }

            /* Widen 5 and 6 bits to 8 by repeating the top bits. */
            out[x] = (red << 3 | red >> 2) << 16 | (green << 2 | green >> 4) << 8 |
                     (blue << 3 | blue >> 2);
        }
    } else if (format == AMITHLON_FORMAT_A8R8G8B8) {
        const __u32 *in = (const __u32 *)line;

        for (__u32 x = 0; x < columns; ++x)    /* A, R, G, B in memory */
            out[x] = __builtin_bswap32(in[x]);
    } else {
        const __u32 *in = (const __u32 *)line;

        for (__u32 x = 0; x < columns; ++x)
            out[x] = in[x];
    }
}

/* Where the Amiga's picture is on the surface, and which Amiga pixels each
 * pixel of that rectangle shows: "from" is the first one, and "share" is how
 * much of the next one is mixed in, in 256ths; zero where the screen pixel
 * lies inside one Amiga pixel. The same for rows.
 */
struct layout {
    __u32 columns, rows;        /* of the Amiga's picture, as far as it is shown */
    __u32 left, top, width, height;
    int exact;                  /* one screen pixel for each Amiga pixel */
    __u32 widest, tallest;      /* the largest surface the tables are made for */
    __u16 *column_from, *column_share, *row_from, *row_share;
    /* Work space: one row of Amiga pixels as colours, two rows as wide as
     * the rectangle with the numbers of the Amiga rows they hold, and which
     * Amiga rows have changed in this frame. */
    __u32 *colours, *wide[2], held[2];
    __u8 *changed;
};

/* Gets the tables and the work space for surfaces up to this size. */
static int layout_start(struct layout *layout, __u32 widest, __u32 tallest)
{
    unsigned long sizes[8] = {
        (unsigned long)widest * 2, (unsigned long)widest * 2,
        (unsigned long)tallest * 2, (unsigned long)tallest * 2,
        ((unsigned long)DISPLAY_MAX_WIDTH + 1) * 4, (unsigned long)widest * 4,
        (unsigned long)widest * 4, DISPLAY_MAX_HEIGHT + 1,
    };
    unsigned long total = 0, used = 0;
    long memory;
    void *parts[8];

    for (unsigned int i = 0; i < 8; ++i) {
        sizes[i] = (sizes[i] + 63) & ~63UL;
        total += sizes[i];
    }
    memory = sys(__NR_mmap, 0, total, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if ((unsigned long)memory >= (unsigned long)-4095)
        return -1;
    for (unsigned int i = 0; i < 8; ++i) {
        parts[i] = (void *)((unsigned long)memory + used);
        used += sizes[i];
    }
    layout->widest = widest;
    layout->tallest = tallest;
    layout->column_from = parts[0];
    layout->column_share = parts[1];
    layout->row_from = parts[2];
    layout->row_share = parts[3];
    layout->colours = parts[4];
    layout->wide[0] = parts[5];
    layout->wide[1] = parts[6];
    layout->changed = parts[7];
    return 0;
}

/* Fills in "from" and "share" for one direction: "target" screen pixels
 * that show "source" Amiga pixels, target >= source. Screen pixel d covers
 * the Amiga's picture from d * source / target to (d + 1) * source / target,
 * which is at most one Amiga pixel wide, so it touches two at most.
 */
static void layout_axis(__u16 *from, __u16 *share, __u32 source, __u32 target)
{
    for (__u32 d = 0; d < target; ++d) {
        __u32 first = d * source / target;
        __u32 end = (d + 1) * source, edge = (first + 1) * target;

        from[d] = (__u16)first;
        share[d] = (__u16)(end > edge ? (end - edge) * 256 / source : 0);
    }
}

/* Places a picture of columns x rows on the surface, which is not smaller. */
static void layout_set(struct layout *layout, enum scale scale, __u32 columns, __u32 rows,
                       const struct scanout *scanout)
{
    __u32 width = scanout->width, height = scanout->height;

    if (scale == SCALE_INTEGER) {
        __u32 factor = width / columns < height / rows ? width / columns : height / rows;

        width = columns * factor;
        height = rows * factor;
    } else if (scale == SCALE_FIT) {
        /* The direction in which the screen's edge is reached first. */
        if ((__u64)width * rows <= (__u64)height * columns)
            height = (__u32)(((__u64)rows * width + columns / 2) / columns);
        else
            width = (__u32)(((__u64)columns * height + rows / 2) / rows);
    }
    layout->columns = columns;
    layout->rows = rows;
    layout->width = width;
    layout->height = height;
    layout->left = (scanout->width - width) / 2;
    layout->top = (scanout->height - height) / 2;
    layout->exact = width == columns && height == rows;
    layout_axis(layout->column_from, layout->column_share, columns, width);
    layout_axis(layout->row_from, layout->row_share, rows, height);
}

/* Mixes "share" 256ths of colour b into colour a. */
static inline __u32 mix(__u32 a, __u32 b, __u32 share)
{
    __u32 keep = 256 - share;

    return ((((a & 0xff00ffU) * keep + (b & 0xff00ffU) * share) >> 8) & 0xff00ffU) |
           ((((a & 0x00ff00U) * keep + (b & 0x00ff00U) * share) >> 8) & 0x00ff00U);
}

/* One row of the Amiga's picture, as wide as its rectangle on the surface.
 * Two such rows are kept, because a screen row can lie across two Amiga
 * rows; "other" is the Amiga row that must stay.
 */
static const __u32 *wide_row(struct layout *layout, const struct shown *shown, const __u32 *palette,
                             __u32 size, __u32 row, __u32 other)
{
    unsigned int slot;
    __u32 *out, *in = layout->colours;

    if (layout->held[0] == row)
        return layout->wide[0];
    if (layout->held[1] == row)
        return layout->wide[1];
    slot = layout->held[0] == other;
    out = layout->wide[slot];
    convert_row(palette, shown->rows + (unsigned long)row * layout->columns * size, size, shown->mode.format, in,
                layout->columns);
    /* The last pixel once more: the next pixel is read even where nothing
     * of it is mixed in. */
    in[layout->columns] = in[layout->columns - 1];
    for (__u32 x = 0; x < layout->width; ++x) {
        __u32 from = layout->column_from[x];

        out[x] = mix(in[from], in[from + 1], layout->column_share[x]);
    }
    layout->held[slot] = row;
    return out;
}

/* Brings the surface up to date with the visible part of the video memory.
 * The picture is enlarged and centred if the surface is larger than the
 * Amiga's screen, and clipped if it is smaller. Only what shows rows that
 * have changed since the last frame is drawn. Returns -1 if the mode does
 * not describe a picture inside video memory, 0 if nothing changed, and 1
 * with the changed part of the surface in "damage" otherwise.
 */
static int draw_frame(const struct palette *palette, const struct screen_mode *mode,
                      struct shown *shown, const struct scanout *scanout, struct layout *layout,
                      enum scale scale, struct drm_clip_rect *damage)
{
    static __u8 candidate[DISPLAY_MAX_HEIGHT + 1];
    int some_rows;
    __u32 *surface = (__u32 *)scanout->view;
    __u32 size = mode->bpp / 8, stride = scanout->pitch / 4;
    __u32 columns = mode->xres < scanout->width ? mode->xres : scanout->width;
    __u32 rows = mode->yres < scanout->height ? mode->yres : scanout->height;
    __u64 row_bytes = (__u64)mode->xres_virtual * size;
    __u64 origin = ((__u64)mode->yoffset * mode->xres_virtual + mode->xoffset) * size;
    __u32 first, last = 0, colours[256];
    unsigned long kept = (unsigned long)columns * size;
    int all, any = 0;

    if ((scanout->pitch & 3) || stride < scanout->width ||
        scanout->width > layout->widest || scanout->height > layout->tallest ||
        (mode->bpp != 8 && mode->bpp != 16 && mode->bpp != 32) ||
        columns > DISPLAY_MAX_WIDTH || rows > DISPLAY_MAX_HEIGHT)
        return -1;
    if (!columns || !rows || origin + (rows - 1) * row_bytes + (__u64)columns * size > video_memory_bytes)
        return -1;

    /* Everything is drawn again after a change of resolution or depth,
     * and in a palette mode after a change of the palette. Moving the
     * start of the picture is left to the comparison of the rows. */
    all = !shown->valid || shown->mode.xres != mode->xres || shown->mode.yres != mode->yres ||
          shown->mode.bpp != mode->bpp ||
          (size == 1 && !same_bytes(&shown->palette, palette, sizeof(*palette)));
    if (!shown->valid || shown->mode.xres != mode->xres || shown->mode.yres != mode->yres) {
        /* The picture has another place on the surface now. */
        layout_set(layout, scale, columns, rows, scanout);
        for (__u32 y = 0; y < scanout->height; ++y)
            memset(surface + (unsigned long)y * stride, 0, (unsigned long)scanout->width * 4);
    }
    if (size == 1)
        for (unsigned int i = 0; i < 256; ++i)
            colours[i] = (__u32)(palette->rgb[i][0] >> 8) << 16 |
                         (__u32)(palette->rgb[i][1] >> 8) << 8 |
                         (__u32)(palette->rgb[i][2] >> 8);

    /* Which rows have changed? Their copies are taken at the same time and
     * the picture is drawn from the copies, so that a copy is what was
     * drawn even if the emulator is writing to that row just now. With
     * amithlon_fb only the rows on written pages are compared; a move of
     * the start of the picture writes nothing, so then every row is. The
     * pages are asked for every frame, so that none stays marked. */
    some_rows = changed_rows(mode, candidate, rows) && shown->valid &&
                shown->mode.xoffset == mode->xoffset && shown->mode.yoffset == mode->yoffset &&
                shown->mode.xres_virtual == mode->xres_virtual;
    for (__u32 y = 0; y < rows; ++y) {
        const __u8 *source = (const __u8 *)video_memory + origin + y * row_bytes;
        __u8 *copy = shown->rows + (unsigned long)y * kept;

        layout->changed[y] = all || ((!some_rows || candidate[y]) && !same_bytes(copy, source, kept));
        if (!layout->changed[y])
            continue;
        memcpy(copy, source, kept);
        any = 1;
    }
    /* One more, so that "the row after this one" can always be asked about. */
    layout->changed[rows] = 0;
    shown->valid = 1;
    shown->mode = *mode;
    shown->palette = *palette;
    if (!any)
        return 0;

    first = layout->height;
    layout->held[0] = layout->held[1] = 0xffffffffU;
    for (__u32 y = 0; y < layout->height; ++y) {
        __u32 from = layout->row_from[y], share = layout->row_share[y];
        __u32 *out = surface + (unsigned long)(layout->top + y) * stride + layout->left;

        if (!layout->changed[from] && !(share && layout->changed[from + 1]))
            continue;
        if (layout->exact) {
            convert_row(colours, shown->rows + (unsigned long)from * kept, size, shown->mode.format, out, columns);
        } else if (!share) {
            memcpy(out, wide_row(layout, shown, colours, size, from, from),
                   (unsigned long)layout->width * 4);
        } else {
            const __u32 *upper = wide_row(layout, shown, colours, size, from, from + 1);
            const __u32 *lower = wide_row(layout, shown, colours, size, from + 1, from);

            for (__u32 x = 0; x < layout->width; ++x)
                out[x] = mix(upper[x], lower[x], share);
        }
        if (first > y)
            first = y;
        last = y;
    }
    if (all) {
        /* Tell the device about the black around the picture as well. */
        damage->x1 = damage->y1 = 0;
        damage->x2 = (__u16)scanout->width;
        damage->y2 = (__u16)scanout->height;
    } else {
        damage->x1 = (__u16)layout->left;
        damage->x2 = (__u16)(layout->left + layout->width);
        damage->y1 = (__u16)(layout->top + first);
        damage->y2 = (__u16)(layout->top + last + 1);
    }
    return 1;
}

static long card_ioctl(long card, unsigned long command, void *argument)
{
    long result;

    do
        result = sys(__NR_ioctl, card, command, argument);
    while (result == -EINTR || result == -EAGAIN);
    return result;
}

static void scanout_free(long card, struct scanout *scanout)
{
    struct drm_mode_destroy_dumb destroy = {scanout->handle};

    if (scanout->view > 0)
        (void)sys(__NR_munmap, scanout->view, scanout->bytes);
    if (scanout->fb)
        (void)card_ioctl(card, DRM_IOCTL_MODE_RMFB, &scanout->fb);
    if (scanout->handle)
        (void)card_ioctl(card, DRM_IOCTL_MODE_DESTROY_DUMB, &destroy);
    scanout->width = scanout->height = scanout->fb = scanout->handle = 0;
    scanout->view = -1;
}

/* A video mode of width x height for a device that takes any size and
 * ignores the timings; they are only made plausible enough for the kernel
 * to accept.
 */
static void invent_mode(struct drm_mode_modeinfo *mode, __u32 width, __u32 height)
{
    static const char mode_name[] = "amithlon";

    memset(mode, 0, sizeof(*mode));
    mode->hdisplay = (__u16)width;
    mode->hsync_start = (__u16)(width + 16);
    mode->hsync_end = (__u16)(width + 48);
    mode->htotal = (__u16)(width + 96);
    mode->vdisplay = (__u16)height;
    mode->vsync_start = (__u16)(height + 3);
    mode->vsync_end = (__u16)(height + 6);
    mode->vtotal = (__u16)(height + 30);
    mode->clock = (width + 96) * (height + 30) * 60 / 1000;
    mode->vrefresh = 60;
    mode->type = DRM_MODE_TYPE_USERDEF;
    for (unsigned int i = 0; i < sizeof(mode_name); ++i)
        mode->name[i] = mode_name[i];
}

/* Switches the device to this video mode with a new surface of its size,
 * and frees the old one.
 */
static int scanout_set(long card, __u32 crtc, __u32 connector, struct scanout *scanout,
                       const struct drm_mode_modeinfo *mode)
{
    struct drm_mode_create_dumb create = {0};
    struct drm_mode_fb_cmd fb = {0};
    struct drm_mode_map_dumb map = {0};
    struct drm_mode_crtc set = {0};
    struct scanout next = {0};

    next.view = -1;
    create.width = mode->hdisplay;
    create.height = mode->vdisplay;
    create.bpp = 32;
    if (card_ioctl(card, DRM_IOCTL_MODE_CREATE_DUMB, &create))
        return -1;
    next.width = mode->hdisplay;
    next.height = mode->vdisplay;
    next.pitch = create.pitch;
    next.handle = create.handle;
    next.bytes = create.size;

    fb.width = mode->hdisplay;
    fb.height = mode->vdisplay;
    fb.pitch = create.pitch;
    fb.bpp = 32;
    fb.depth = 24;
    fb.handle = create.handle;
    if (card_ioctl(card, DRM_IOCTL_MODE_ADDFB, &fb))
        goto fail;
    next.fb = fb.fb_id;

    map.handle = create.handle;
    if (card_ioctl(card, DRM_IOCTL_MODE_MAP_DUMB, &map))
        goto fail;
    next.view = sys(__NR_mmap, 0, next.bytes, PROT_READ | PROT_WRITE, MAP_SHARED, card, map.offset);
    if ((unsigned long)next.view >= (unsigned long)-4095) {
        next.view = -1;
        goto fail;
    }

    set.crtc_id = crtc;
    set.fb_id = next.fb;
    set.set_connectors_ptr = (__u64)(unsigned long)&connector;
    set.count_connectors = 1;
    set.mode_valid = 1;
    set.mode = *mode;
    if (card_ioctl(card, DRM_IOCTL_MODE_SETCRTC, &set))
        goto fail;

    scanout_free(card, scanout);
    *scanout = next;
    return 0;
fail:
    scanout_free(card, &next);
    return -1;
}

/* The output the picture goes to and the video modes it has. */
struct output {
    __u32 crtc, connector;
    int any_size;               /* QEMU's card: every resolution is a mode */
    __u32 count;
    struct drm_mode_modeinfo modes[PRESENTER_MAX_MODES];
    const struct drm_mode_modeinfo *preferred;
    char driver[32];            /* for the log: the device's driver */
    const char *kind;           /* and the kind of connector */
    char monitor[96];           /* and what the monitor's EDID says, or why there is none */
};

/* What the monitor says about itself in its EDID, for the log: its maker's
 * three letters, its name and the mode it asks for (the first detailed
 * timing). A monitor that sends nothing leaves the driver to guess its modes,
 * which is worth knowing when the picture is wrong. */
static void output_describe(long card, __u32 property_count, const __u32 *properties, const __u64 *values,
                            char *out, unsigned int size)
{
    for (__u32 p = 0; p < property_count; ++p) {
        struct drm_mode_get_property property = {0};
        struct drm_mode_get_blob blob = {0};
        __u8 edid[256];
        char name[14] = "", maker[4] = "";
        unsigned int length = 0;

        property.prop_id = properties[p];
        if (card_ioctl(card, DRM_IOCTL_MODE_GETPROPERTY, &property) || !text_equal(property.name, "EDID"))
            continue;
        if (!values[p]) {
            format(out, size, "it sent no EDID, so the driver guessed its modes");
            return;
        }
        blob.blob_id = (__u32)values[p];
        blob.length = sizeof(edid);
        blob.data = (__u64)(unsigned long)edid;
        if (card_ioctl(card, DRM_IOCTL_MODE_GETPROPBLOB, &blob) || blob.length < 128) {
            format(out, size, "an EDID that could not be read");
            return;
        }
        /* The descriptors at 54, 72, 90 and 108: a detailed timing, or with
         * three zero bytes a text, 0xfc being the name. */
        for (unsigned int d = 72; d <= 108; d += 18) {
            if (edid[d] || edid[d + 1] || edid[d + 2] || edid[d + 3] != 0xfc)
                continue;
            for (unsigned int c = 0; c < 13 && edid[d + 5 + c] != '\n' && edid[d + 5 + c] >= ' ' &&
                                     edid[d + 5 + c] < 127; ++c)
                name[length++] = (char)edid[d + 5 + c];
            name[length] = 0;
        }
        maker[0] = (char)('@' + (edid[8] >> 2 & 31));
        maker[1] = (char)('@' + ((edid[8] & 3) << 3 | edid[9] >> 5));
        maker[2] = (char)('@' + (edid[9] & 31));
        format(out, size, "%s %s, asking for %ux%u", maker, length ? name : "(no name)",
               edid[56] | (edid[58] & 0xf0) << 4, edid[59] | (edid[61] & 0xf0) << 4);
        return;
    }
    format(out, size, "no EDID property on this connector");
}

/* The kinds of connector, by their number in drm_mode.h, as the log names
 * them. 7, 14 and 16 are a laptop's own panel. */
static const char *const connector_kinds[] = {
    "unknown", "VGA", "DVI-I", "DVI-D", "DVI-A", "Composite", "S-Video", "LVDS", "Component", "DIN",
    "DisplayPort", "HDMI-A", "HDMI-B", "TV", "eDP", "Virtual", "DSI", "DPI", "Writeback", "SPI", "USB"};

static int connector_internal(__u32 type)
{
    return type == DRM_MODE_CONNECTOR_LVDS || type == DRM_MODE_CONNECTOR_eDP || type == DRM_MODE_CONNECTOR_DSI;
}

/* The display controller for a connector: the one that drives it now (the
 * kernel's text console on it, or the firmware's picture), otherwise the
 * first one an encoder of the connector can be fed by. 0 if neither is
 * known. */
static __u32 output_crtc(long card, const __u32 *crtcs, __u32 count_crtcs, __u32 current,
                         const __u32 *encoders, __u32 count_encoders)
{
    struct drm_mode_get_encoder encoder = {0};

    encoder.encoder_id = current;
    if (current && !card_ioctl(card, DRM_IOCTL_MODE_GETENCODER, &encoder) && encoder.crtc_id)
        return encoder.crtc_id;
    for (__u32 e = 0; e < count_encoders; ++e) {
        memset(&encoder, 0, sizeof(encoder));
        encoder.encoder_id = encoders[e];
        if (card_ioctl(card, DRM_IOCTL_MODE_GETENCODER, &encoder))
            continue;
        for (__u32 c = 0; c < count_crtcs && c < 32; ++c)
            if (encoder.possible_crtcs & (1U << c))
                return crtcs[c];
    }
    return 0;
}

/* Finds the output: a connector with something connected that has video
 * modes, a laptop's own panel first; failing that, any connector with
 * modes. Returns 0 on success.
 */
static int output_find(long card, struct output *output)
{
    __u32 crtcs[8], connectors[16];
    struct drm_mode_card_res resources = {0};
    struct drm_version version = {0};

    resources.crtc_id_ptr = (__u64)(unsigned long)crtcs;
    resources.count_crtcs = 8;
    resources.connector_id_ptr = (__u64)(unsigned long)connectors;
    resources.count_connectors = 16;
    if (card_ioctl(card, DRM_IOCTL_MODE_GETRESOURCES, &resources) ||
        !resources.count_crtcs || resources.count_crtcs > 8 ||
        !resources.count_connectors || resources.count_connectors > 16)
        return -1;
    version.name = output->driver;
    version.name_len = sizeof(output->driver) - 1;
    (void)card_ioctl(card, DRM_IOCTL_VERSION, &version);
    output->any_size = text_equal(output->driver, "bochs-drm");
    output->crtc = crtcs[0];
    output->kind = connector_kinds[0];

    /* 2: connected, a laptop's panel; 1: connected; 0: anything with modes. */
    for (int pass = 2; pass >= 0; --pass) {
        for (__u32 i = 0; i < resources.count_connectors; ++i) {
            struct drm_mode_get_connector get = {0};
            __u32 encoders[8], crtc, properties[32], asked;
            __u64 values[32];

            /* The first call makes the driver look at the monitor and says
             * how many modes there are, the second one fetches them. */
            get.connector_id = connectors[i];
            if (card_ioctl(card, DRM_IOCTL_MODE_GETCONNECTOR, &get) || !get.count_modes ||
                (pass >= 1 && get.connection != 1) || (pass == 2 && !connector_internal(get.connector_type)))
                continue;
            if (get.count_modes > PRESENTER_MAX_MODES)
                get.count_modes = PRESENTER_MAX_MODES;
            if (get.count_encoders > 8)
                get.count_encoders = 8;
            /* Too many properties: no EDID for the log, rather than no output. */
            asked = get.count_props <= 32 ? get.count_props : 0;
            get.count_props = asked;
            get.modes_ptr = (__u64)(unsigned long)output->modes;
            get.encoders_ptr = (__u64)(unsigned long)encoders;
            get.props_ptr = (__u64)(unsigned long)properties;
            get.prop_values_ptr = (__u64)(unsigned long)values;
            if (card_ioctl(card, DRM_IOCTL_MODE_GETCONNECTOR, &get) || !get.count_modes ||
                get.count_modes > PRESENTER_MAX_MODES || get.count_encoders > 8)
                continue;
            output_describe(card, get.count_props == asked ? asked : 0, properties, values, output->monitor,
                            sizeof(output->monitor));
            output->connector = connectors[i];
            output->kind = get.connector_type < sizeof(connector_kinds) / sizeof(connector_kinds[0])
                               ? connector_kinds[get.connector_type] : connector_kinds[0];
            crtc = output_crtc(card, crtcs, resources.count_crtcs, get.encoder_id, encoders, get.count_encoders);
            if (crtc)
                output->crtc = crtc;
            output->count = get.count_modes;
            output->preferred = &output->modes[0];
            for (__u32 m = 0; m < output->count; ++m) {
                if (output->modes[m].type & DRM_MODE_TYPE_PREFERRED) {
                    output->preferred = &output->modes[m];
                    break;
                }
            }
            return 0;
        }
    }
    if (!output->any_size)
        return -1;
    /* A virtual card needs no list. */
    output->connector = connectors[0];
    output->count = 0;
    output->preferred = 0;
    return 0;
}

/* The video mode in which to show an Amiga screen of this size: a mode of
 * exactly that size on QEMU's card, otherwise always the preferred one
 * (see the top of this file). */
static void output_choose(const struct output *output, __u32 width, __u32 height,
                          struct drm_mode_modeinfo *mode)
{
    if (output->any_size)
        invent_mode(mode, width, height);
    else
        *mode = *output->preferred;
}

/* --- pictures of the screen ---------------------------------------------------
 *
 * The Print Screen key reaches /hotkeys (userspace/hotkeys.c), which sends
 * this process PICTURE_SIGNAL. The signal is blocked here and only looked
 * for between two frames, so a press never interrupts a frame. Then two
 * pictures are taken, for telling where a fault in the picture comes from:
 *
 *   NNN-amiga.png   the visible part of the emulator's video memory, in the
 *                   Amiga's own resolution: what the Amiga has drawn. Read
 *                   straight from video memory, not from the copy that
 *                   draw_frame() keeps, so that neither the comparison of
 *                   rows nor the enlargement has a part in it
 *   NNN-screen.png  the surface this process has drawn and the device
 *                   shows, at the monitor's resolution, as it is
 *
 * A fault that is in both was drawn by the Amiga; one that is only in the
 * second, by the presenter; one in neither comes from after it (the
 * driver's copy to the real screen, or the firmware).
 *
 * The mode and the palette are read under display_lock() and the pixels
 * copied without it, like a frame; then the mode and palette are read
 * again, and if they changed in between, the copy is taken again (up to
 * three times), so that the colours belong to the pixels. Only the copies
 * are taken here, which costs a few milliseconds; a child process, of low
 * priority, makes the PNG files and writes them (picture.h), so that
 * neither the picture on the screen nor the emulator waits for the
 * medium. One picture at a time: a press while the last one is still
 * being written is left out, and says so.
 */
#define PICTURE_SIGNAL SIGUSR1

static long picture_pid = -1;

typedef __u64 __attribute__((may_alias, aligned(1))) unaligned_u64;

static void picture_copy(__u8 *to, const __u8 *from, unsigned long bytes)
{
    for (; bytes >= 8; bytes -= 8, to += 8, from += 8)
        *(unaligned_u64 *)to = *(const unaligned_u64 *)from;
    while (bytes--)
        *to++ = *from++;
}

static void *picture_memory(unsigned long bytes)
{
    long memory = sys(__NR_mmap, 0, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

    return (unsigned long)memory >= (unsigned long)-4095 ? 0 : (void *)memory;
}

/* Does the mode describe a picture inside video memory? */
static int picture_mode_valid(const struct screen_mode *mode)
{
    __u64 size = mode->bpp / 8, row_bytes = (__u64)mode->xres_virtual * size;
    __u64 origin = ((__u64)mode->yoffset * mode->xres_virtual + mode->xoffset) * size;

    return (mode->bpp == 8 || mode->bpp == 16 || mode->bpp == 32) && mode->xres && mode->yres &&
           mode->xres <= DISPLAY_MAX_WIDTH && mode->yres <= DISPLAY_MAX_HEIGHT && mode->xres <= mode->xres_virtual &&
           origin + (mode->yres - 1) * row_bytes + mode->xres * size <= video_memory_bytes;
}

/* One file of a picture, and a description of it for the log. */
static void picture_file(char *text, unsigned int size, const char *directory, const char *number,
                         const char *kind, const struct picture_pixels *pixels, __u8 *work, const char *what)
{
    char name[32];
    __u64 bytes;
    long result;

    (void)format(name, sizeof(name), "%s-%s.png", number, kind);
    result = picture_save(directory, name, pixels, work, &bytes);
    if (result)
        (void)format(text, size, "%s, %s, not written (error %ld%s)", name, what, -result,
                     picture_failure(result));
    else
        (void)format(text, size, "%s, %s, %lu kB", name, what, (unsigned long)((bytes + 1023) / 1024));
}

/* The child that writes the two files. Does not return. */
__attribute__((noreturn))
static void picture_child(long card, const struct picture_pixels *amiga, const struct screen_mode *mode,
                          const struct picture_pixels *screen, int settled, __u64 began, __u64 stood)
{
    const char *where, *directory = picture_directory(&where);
    char number[24], first[160], second[160], line[512], still[24] = "less than 1";
    unsigned long widest = screen->width > amiga->width ? screen->width : amiga->width;
    unsigned int length;
    __u8 *work;

    (void)sys(__NR_close, card);
    (void)sys(__NR_prctl, PR_SET_NAME, "picture");
    (void)sys(__NR_setpriority, 0 /* PRIO_PROCESS */, 0, 10);
    work = picture_memory(widest * 6 + 8 + PICTURE_CHUNK + 4);
    if (!directory || !work) {
        print("display: no picture of the screen: %s\n",
              !work ? "no memory to make it in" : "there is no boot medium to keep it on");
        (void)sys(__NR_exit, 1);
    }
    (void)sys(__NR_mkdir, directory, 0755);
    picture_digits(number, sizeof(number), picture_number(directory));
    if (amiga->rows) {
        char what[64];

        (void)format(what, sizeof(what), "the Amiga's %ux%u in %u bits", amiga->width, amiga->height, mode->bpp);
        picture_file(first, sizeof(first), directory, number, "amiga", amiga, work, what);
    } else {
        (void)format(first, sizeof(first), "none of the Amiga's screen: its mode %ux%u in %u bits is not inside "
                     "video memory", mode->xres, mode->yres, mode->bpp);
    }
    {
        char what[64];

        (void)format(what, sizeof(what), "the screen's %ux%u", screen->width, screen->height);
        picture_file(second, sizeof(second), directory, number, "screen", screen, work, what);
    }
    /* print() takes 255 characters at most; this line can be longer. */
    if (stood >= 1000000)
        (void)format(still, sizeof(still), "%lu", (unsigned long)(stood / 1000000));
    length = format(line, sizeof(line), "display: picture %s in %s: %s; %s; %lu ms, the picture stood still %s ms%s\n",
                    number, where, first, second, (unsigned long)((monotonic_ns() - began) / 1000000), still,
                    settled ? "" : "; the Amiga kept changing its screen mode or colours while it was copied");
    (void)sys(__NR_write, 1, line, length);
    (void)sys(__NR_exit, 0);
    __builtin_unreachable();
}

/* Print Screen was pressed: copies both pictures and leaves the files to
 * a child process. */
static void picture_take(long card, const struct scanout *scanout)
{
    __u64 began = monotonic_ns();
    struct picture_pixels amiga = {0}, screen = {0};
    struct palette palette;
    struct screen_mode mode;
    unsigned long amiga_bytes = 0, screen_bytes;
    __u32 colours[256];
    __u8 *amiga_copy = 0, *screen_copy;
    int settled = 0;
    long pid;

    if (picture_pid > 0) {
        print("display: Print Screen while the last picture is still being written; this press is left out\n");
        return;
    }
    for (unsigned int attempt = 0; attempt < 3 && !settled; ++attempt) {
        unsigned long size, bytes;

        if (display_lock()) {
            if (amiga_copy)
                (void)sys(__NR_munmap, amiga_copy, amiga_bytes);
            return;
        }
        palette = display->palette;
        mode = display->mode;
        display_unlock();
        if (!picture_mode_valid(&mode)) {
            if (amiga_copy)
                (void)sys(__NR_munmap, amiga_copy, amiga_bytes);
            amiga_copy = 0;
            settled = 1;
            break;
        }
        size = mode.bpp / 8;
        bytes = (unsigned long)mode.xres * mode.yres * size;
        if (bytes != amiga_bytes) {
            if (amiga_copy)
                (void)sys(__NR_munmap, amiga_copy, amiga_bytes);
            amiga_bytes = bytes;
            amiga_copy = picture_memory(bytes);
            if (!amiga_copy) {
                print("display: no memory for a picture of the screen\n");
                return;
            }
        }
        for (__u32 y = 0; y < mode.yres; ++y)
            picture_copy(amiga_copy + (unsigned long)y * mode.xres * size,
                         (const __u8 *)video_memory +
                             ((unsigned long)(mode.yoffset + y) * mode.xres_virtual + mode.xoffset) * size,
                         mode.xres * size);
        if (display_lock())
            break;
        settled = same_bytes(&mode, &display->mode, sizeof(mode)) &&
                  (size != 1 || same_bytes(&palette, &display->palette, sizeof(palette)));
        display_unlock();
    }
    if (amiga_copy) {
        for (unsigned int i = 0; i < 256; ++i)
            colours[i] = (__u32)(palette.rgb[i][0] >> 8) << 16 | (__u32)(palette.rgb[i][1] >> 8) << 8 |
                         (__u32)(palette.rgb[i][2] >> 8);
        amiga.rows = amiga_copy;
        amiga.width = mode.xres;
        amiga.height = mode.yres;
        amiga.stride = mode.xres * (mode.bpp / 8);
        amiga.bpp = mode.bpp;
        amiga.colours = colours;
    }

    /* The surface, as this process last drew it. */
    screen_bytes = (unsigned long)scanout->width * 4 * scanout->height;
    screen_copy = picture_memory(screen_bytes);
    if (!screen_copy) {
        print("display: no memory for a picture of the screen\n");
        if (amiga_copy)
            (void)sys(__NR_munmap, amiga_copy, amiga_bytes);
        return;
    }
    for (__u32 y = 0; y < scanout->height; ++y)
        picture_copy(screen_copy + (unsigned long)y * scanout->width * 4,
                     (const __u8 *)scanout->view + (unsigned long)y * scanout->pitch, (unsigned long)scanout->width * 4);
    screen.rows = screen_copy;
    screen.width = scanout->width;
    screen.height = scanout->height;
    screen.stride = scanout->width * 4;
    screen.bpp = 32;

    /* The child has the copies as they are now; here they are let go. */
    pid = sys(__NR_fork);
    if (pid == 0)
        picture_child(card, &amiga, &mode, &screen, settled, began, monotonic_ns() - began);
    if (pid < 0)
        print("display: no process to write the picture of the screen (error %ld)\n", -pid);
    else
        picture_pid = pid;
    if (amiga_copy)
        (void)sys(__NR_munmap, amiga_copy, amiga_bytes);
    (void)sys(__NR_munmap, screen_copy, screen_bytes);
}

/* Has the writing child finished? */
static void picture_reap(void)
{
    int status;

    if (picture_pid > 0 && sys(__NR_wait4, picture_pid, &status, WNOHANG, 0) != 0)
        picture_pid = -1;
}

/* The presenter process. Returns its exit status. */
/* The mouse pointer as a KMS cursor, when the emulator hands it to
 * amithlon_fb (AMITHLON_FB_SET_POINTER). The image is enlarged as the
 * picture is, and two buffers take turns so that the one being shown is
 * never written. */
struct pointer {
    int on;                     /* the device has a cursor and the module was told */
    __u32 size;                 /* of the cursor buffers, square */
    __u32 handle[2], next;
    long view[2];
    __u32 serial;
    int shown, have_image;
    __s32 at_x, at_y;
    __u32 scale_width, scale_columns;    /* what the image was enlarged for */
    struct amithlon_fb_cursor state;
    __u32 image[1024];          /* the image the buffers were last drawn from */
};

static void pointer_free(long card, struct pointer *pointer)
{
    for (int i = 0; i < 2; ++i) {
        if (pointer->view[i] > 0)
            (void)sys(__NR_munmap, pointer->view[i], (unsigned long)pointer->size * pointer->size * 4);
        if (pointer->handle[i]) {
            struct drm_mode_destroy_dumb destroy = {.handle = pointer->handle[i]};

            (void)card_ioctl(card, DRM_IOCTL_MODE_DESTROY_DUMB, &destroy);
        }
        pointer->view[i] = -1;
        pointer->handle[i] = 0;
    }
}

/* Has the device a cursor? Makes the buffers, shows an empty cursor once and
 * hides it. Then tells amithlon_fb to take the pointer, unless
 * amithlon.cursor=0. */
static void pointer_start(long card, __u32 crtc, struct pointer *pointer)
{
    struct drm_get_cap cap = {.capability = DRM_CAP_CURSOR_WIDTH};
    struct drm_mode_cursor set = {0};
    char option[8] = "";
    __u32 shown = 1;

    pointer->view[0] = pointer->view[1] = -1;
    if (!video_memory_tracked)
        return;
    if (boot_option_value("amithlon.cursor", option, sizeof(option)) && text_equal(option, "0")) {
        print("display: amithlon.cursor=0: the emulator draws the mouse pointer itself\n");
        return;
    }
    pointer->size = 64;
    if (!card_ioctl(card, DRM_IOCTL_GET_CAP, &cap) && cap.value >= 64 && cap.value <= 256)
        pointer->size = (__u32)cap.value;
    for (int i = 0; i < 2; ++i) {
        struct drm_mode_create_dumb create = {.width = pointer->size, .height = pointer->size, .bpp = 32};
        struct drm_mode_map_dumb map = {0};

        if (card_ioctl(card, DRM_IOCTL_MODE_CREATE_DUMB, &create) || create.pitch != pointer->size * 4)
            goto none;
        pointer->handle[i] = create.handle;
        map.handle = create.handle;
        if (card_ioctl(card, DRM_IOCTL_MODE_MAP_DUMB, &map))
            goto none;
        pointer->view[i] = sys(__NR_mmap, 0, (unsigned long)pointer->size * pointer->size * 4,
                               PROT_READ | PROT_WRITE, MAP_SHARED, card, map.offset);
        if ((unsigned long)pointer->view[i] >= (unsigned long)-4095) {
            pointer->view[i] = -1;
            goto none;
        }
        memset((void *)pointer->view[i], 0, (unsigned long)pointer->size * pointer->size * 4);
    }
    set.flags = DRM_MODE_CURSOR_BO;
    set.crtc_id = crtc;
    set.width = set.height = pointer->size;
    set.handle = pointer->handle[0];
    if (card_ioctl(card, DRM_IOCTL_MODE_CURSOR, &set))
        goto none;
    set.handle = 0;
    (void)card_ioctl(card, DRM_IOCTL_MODE_CURSOR, &set);
    if (sys(__NR_ioctl, video_memory_fd, AMITHLON_FB_SET_POINTER, &shown))
        goto none;
    pointer->on = 1;
    print("display: the mouse pointer is the graphics card's cursor (%ux%u; amithlon.cursor=0 leaves it "
          "to the emulator)\n", pointer->size, pointer->size);
    return;
none:
    print("display: the graphics device has no cursor that can be used: the emulator draws the mouse "
          "pointer itself\n");
    pointer_free(card, pointer);
}

/* Brings the cursor up to date with what the emulator last said. */
static void pointer_update(long card, __u32 crtc, struct pointer *pointer, const struct layout *layout,
                           const struct shown *shown)
{
    struct drm_mode_cursor set = {0};
    int new_image;
    __u32 drawn;
    __s32 x, y;

    if (!pointer->on || !shown->valid || !layout->columns || !layout->rows)
        return;
    if (sys(__NR_ioctl, video_memory_fd, AMITHLON_FB_GET_CURSOR, &pointer->state))
        return;
    set.crtc_id = crtc;
    if (!pointer->state.visible) {
        if (pointer->shown) {
            set.flags = DRM_MODE_CURSOR_BO;
            (void)card_ioctl(card, DRM_IOCTL_MODE_CURSOR, &set);
            pointer->shown = 0;
        }
        pointer->serial = pointer->state.serial;
        return;
    }

    /* The image, enlarged as the picture is (nearest pixel), as far as the
     * buffer holds it. */
    drawn = (__u32)(32ULL * layout->width / layout->columns);
    if (drawn > pointer->size)
        drawn = pointer->size;
    if (!drawn)
        drawn = 1;
    new_image = !pointer->have_image ||
                !same_bytes(pointer->image, pointer->state.image, sizeof(pointer->image)) ||
                pointer->scale_width != layout->width || pointer->scale_columns != layout->columns;
    if (new_image) {
        __u32 *out = (__u32 *)pointer->view[pointer->next];

        for (__u32 row = 0; row < pointer->size; ++row)
            for (__u32 column = 0; column < pointer->size; ++column)
                out[row * pointer->size + column] =
                    row < drawn && column < drawn
                        ? pointer->state.image[(row * 32 / drawn) * 32 + column * 32 / drawn] : 0;
        memcpy(pointer->image, pointer->state.image, sizeof(pointer->image));
        pointer->have_image = 1;
        pointer->scale_width = layout->width;
        pointer->scale_columns = layout->columns;
    }

    x = (__s32)layout->left + (__s32)((__s64)pointer->state.x * layout->width / layout->columns);
    y = (__s32)layout->top + (__s32)((__s64)pointer->state.y * layout->height / layout->rows);
    if (new_image || !pointer->shown) {
        set.flags = DRM_MODE_CURSOR_BO;
        set.width = set.height = pointer->size;
        set.handle = pointer->handle[pointer->next];
        (void)card_ioctl(card, DRM_IOCTL_MODE_CURSOR, &set);
        pointer->next ^= 1;
        pointer->shown = 1;
        pointer->at_x = pointer->at_y = -100000;
    }
    if (x != pointer->at_x || y != pointer->at_y) {
        set.flags = DRM_MODE_CURSOR_MOVE;
        set.x = x;
        set.y = y;
        (void)card_ioctl(card, DRM_IOCTL_MODE_CURSOR, &set);
        pointer->at_x = x;
        pointer->at_y = y;
    }
    pointer->serial = pointer->state.serial;
}

/* The pause between frames. With the pointer it waits for amithlon_fb to
 * say that the pointer has changed and moves the cursor at once. */
static int pointer_pause(long card, __u32 crtc, struct pointer *pointer, const struct layout *layout,
                         const struct shown *shown)
{
    __u64 until;

    if (!pointer->on)
        return display_pause();
    until = monotonic_ns() + PRESENTER_PERIOD_NS;
    for (;;) {
        __u64 now = monotonic_ns();
        long left[2];
        struct pollfd wait = {.fd = (int)video_memory_fd, .events = POLLPRI};
        long ready;

        if (now >= until)
            return 0;
        left[0] = (long)((until - now) / 1000000000ULL);
        left[1] = (long)((until - now) % 1000000000ULL);
        ready = sys(__NR_ppoll, &wait, 1, left, 0, 0);
        if (ready < 0 && ready != -EINTR)
            return -1;
        if (ready > 0 && (wait.revents & POLLPRI))
            pointer_update(card, crtc, pointer, layout, shown);
    }
}

static int presenter_main(long parent)
{
    long card = -1, tty, rows;
    int result = 1, timed = boot_option("amithlon.display_cost");
    __u32 refused_width = 0, refused_height = 0, frames = 0;
    __u32 widest = DISPLAY_MAX_WIDTH, tallest = DISPLAY_MAX_HEIGHT;
    __u64 cost = 0, worst = 0, drawn = 0, since = 0;
    static struct output output;
    static struct pointer pointer;
    struct scanout scanout = {0};
    static struct shown shown;
    static struct layout layout;
    struct palette palette;
    struct screen_mode mode;
    enum scale scale = SCALE_FIT;
    char option[16] = "";

    scanout.view = -1;
    if (boot_option_value("amithlon.scale", option, sizeof(option))) {
        if (text_equal(option, "integer"))
            scale = SCALE_INTEGER;
        else if (text_equal(option, "stretch"))
            scale = SCALE_STRETCH;
        else if (!text_equal(option, "fit"))
            print("display: amithlon.scale=%s is not known (fit, integer, stretch); using fit\n", option);
    }
    /* Die with the supervisor. */
    if (sys(__NR_prctl, PR_SET_PDEATHSIG, SIGKILL) || sys(__NR_getppid) != parent)
        goto finish;
    rows = sys(__NR_mmap, 0, video_memory_bytes, PROT_READ | PROT_WRITE,
               MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if ((unsigned long)rows >= (unsigned long)-4095)
        goto finish;
    shown.rows = (__u8 *)rows;
    /* Keep the kernel's text console from drawing; harmless if it fails. */
    tty = sys(__NR_open, "/dev/tty1", O_RDWR);
    if (tty >= 0)
        (void)sys(__NR_ioctl, tty, KDSETMODE, KD_GRAPHICS);
    card = sys(__NR_open, PRESENTER_CARD, O_RDWR);
    if (card < 0) {
        print("display: cannot open the graphics device " PRESENTER_CARD "\n");
        goto finish;
    }
    if (output_find(card, &output)) {
        print("display: the graphics device has no usable output\n");
        goto finish;
    }
    if (!output.any_size) {
        display->limit_width = output.preferred->hdisplay;
        display->limit_height = output.preferred->vdisplay;
        print("display: the screen is %ux%u (%s, %s, %u video modes); Amiga screens up to that size, "
              "smaller ones %s\n",
              display->limit_width, display->limit_height, output.driver, output.kind, output.count,
              scale == SCALE_INTEGER ? "enlarged by a whole factor and centred (amithlon.scale=integer)" :
              scale == SCALE_STRETCH ? "stretched over all of it (amithlon.scale=stretch)" :
              "enlarged to its height or width (amithlon.scale=fit)");
        /* What the monitor said, and every mode, for a picture that is wrong. */
        {
            char list[400];
            unsigned int used = 0;
            __u32 m;

            for (m = 0; m < output.count && used + 40 < sizeof(list); ++m)
                used += format(list + used, sizeof(list) - used, "%s%ux%u@%u%s", m ? ", " : "",
                               output.modes[m].hdisplay, output.modes[m].vdisplay, output.modes[m].vrefresh,
                               output.modes[m].type & DRM_MODE_TYPE_PREFERRED ? " (preferred)" : "");
            if (m < output.count)
                format(list + used, sizeof(list) - used, ", ...");
            print("display: the monitor: %s\n", output.monitor[0] ? output.monitor : "unknown");
            print("display: its modes: %s\n", list);
        }
    }
    /* The surface is the Amiga's size on QEMU's card, and otherwise one of
     * the device's video modes. */
    for (__u32 m = 0; m < output.count; ++m) {
        if (output.modes[m].hdisplay > widest)
            widest = output.modes[m].hdisplay;
        if (output.modes[m].vdisplay > tallest)
            tallest = output.modes[m].vdisplay;
    }
    if (layout_start(&layout, widest, tallest))
        goto finish;
    pointer_start(card, output.crtc, &pointer);

    while (!__atomic_load_n(&display->stop, __ATOMIC_ACQUIRE)) {
        struct drm_mode_modeinfo wanted;
        struct drm_clip_rect damage;
        __u64 began = 0;

        if (display_lock())
            goto finish;
        palette = display->palette;
        mode = display->mode;
        display_unlock();

        /* A new resolution: switch the device, unless it refused this one before. */
        output_choose(&output, mode.xres, mode.yres, &wanted);
        if ((wanted.hdisplay != scanout.width || wanted.vdisplay != scanout.height) &&
            (wanted.hdisplay != refused_width || wanted.vdisplay != refused_height)) {
            if (scanout_set(card, output.crtc, output.connector, &scanout, &wanted)) {
                print("display: the graphics device refused %ux%u\n", wanted.hdisplay, wanted.vdisplay);
                refused_width = wanted.hdisplay;
                refused_height = wanted.vdisplay;
            } else {
                print("display: graphics card switched to %ux%u (Amiga screen has %ux%u, %u bits)\n",
                      wanted.hdisplay, wanted.vdisplay, mode.xres, mode.yres, mode.bpp);
                shown.valid = 0;
            }
        }
        /* Without any surface there is nothing to show; give up at start. */
        if (scanout.view < 0)
            goto finish;

        /* About once a second: is the surface still what the device shows?
         * The kernel's text console can take the screen back (seen on the
         * firmware's device after an Amiga reset). Then take it again. */
        if (++frames % 32 == 0) {
            struct drm_mode_crtc now = {0};

            now.crtc_id = output.crtc;
            if (!card_ioctl(card, DRM_IOCTL_MODE_GETCRTC, &now) && now.fb_id != scanout.fb) {
                struct drm_mode_crtc set = {0};
                __u32 connector = output.connector;

                set.crtc_id = output.crtc;
                set.fb_id = scanout.fb;
                set.set_connectors_ptr = (__u64)(unsigned long)&connector;
                set.count_connectors = 1;
                set.mode_valid = 1;
                set.mode = wanted;
                print("display: the screen was showing something else (surface %u, not %u); %s\n",
                      now.fb_id, scanout.fb,
                      card_ioctl(card, DRM_IOCTL_MODE_SETCRTC, &set) ? "could not take it back" : "taken back");
                shown.valid = 0;
            }
        }

        if (timed)
            began = monotonic_ns();
        if (draw_frame(&palette, &mode, &shown, &scanout, &layout, scale, &damage) > 0) {
            /* The driver keeps its own copy of the surface: tell it what to refresh. */
            struct drm_mode_fb_dirty_cmd dirty = {0};

            dirty.fb_id = scanout.fb;
            dirty.num_clips = 1;
            dirty.clips_ptr = (__u64)(unsigned long)&damage;
            (void)card_ioctl(card, DRM_IOCTL_MODE_DIRTYFB, &dirty);
            ++drawn;
        }
        if (timed) {
            /* amithlon.display_cost: every ten seconds, what looking for
             * changes, drawing them and handing them to the driver took. */
            __u64 now = monotonic_ns(), took = now - began;

            cost += took;
            if (took > worst)
                worst = took;
            if (!since)
                since = began;
            if (now - since >= 10000000000ULL) {
                print("display: %ux%u in %u bits on %ux%u: %lu ms of work in the last %lu ms, "
                      "the longest frame %lu us, %lu frames with changes\n",
                      mode.xres, mode.yres, mode.bpp, scanout.width, scanout.height,
                      (unsigned long)(cost / 1000000), (unsigned long)((now - since) / 1000000),
                      (unsigned long)(worst / 1000), (unsigned long)drawn);
                cost = worst = drawn = 0;
                since = now;
            }
        }
        __atomic_store_n(&display->ready, 1, __ATOMIC_RELEASE);
        picture_reap();
        if (signal_wait(SIGNAL_BIT(PICTURE_SIGNAL), 0, 0) == PICTURE_SIGNAL)
            picture_take(card, &scanout);
        /* After a frame, the cursor follows the picture's new place. */
        pointer_update(card, output.crtc, &pointer, &layout, &shown);
        if (pointer_pause(card, output.crtc, &pointer, &layout, &shown))
            goto finish;
    }
    result = 0;
finish:
    if (card >= 0) {
        pointer_free(card, &pointer);
        scanout_free(card, &scanout);
        (void)sys(__NR_close, card);
    }
    if (result)
        __atomic_store_n(&display->ready, 2, __ATOMIC_RELEASE);
    return result;
}

/* Starts the presenter and waits for its first frame. The shared page must
 * hold the initial palette and mode. Returns 0 on success.
 */
/* Makes "from" also descriptor "to", kept open across execve. dup2 of a
 * descriptor onto itself changes nothing, close-on-exec included. */
static int fd_as(long from, long to)
{
    if (from == to)
        return sys(__NR_fcntl, to, F_SETFD, 0) ? -1 : 0;
    return sys(__NR_dup2, from, to) == to ? 0 : -1;
}

/* In the presenter's process: becomes the GPU presenter; in the renderer's
 * (alone): the 3D renderer without a screen, on Mesa's software renderer.
 * Returns only if that cannot be started. */
static void presenter_exec_gl(int alone)
{
    const char *const argv[] = {GL_LOADER, "--library-path", "/gl/lib", GL_PROGRAM,
                                alone ? "--3d-only" : PRESENTER_CARD, 0};
    const char *const environment[] = {
        "LD_LIBRARY_PATH=/gl/lib", "LIBGL_DRIVERS_PATH=/gl/lib/dri", "GBM_BACKENDS_PATH=/gl/lib/gbm",
        "__EGL_VENDOR_LIBRARY_FILENAMES=/gl/share/50_mesa.json", "MESA_SHADER_CACHE_DISABLE=true",
        "HOME=/tmp", alone ? "LIBGL_ALWAYS_SOFTWARE=1" : 0, 0};

    if (fd_as(display_fd, AMITHLON_DISPLAY_FD) || fd_as(video_memory_fd, AMITHLON_CONTROL_FD))
        return;
    (void)sys(__NR_execve, GL_LOADER, argv, environment);
}

/* Starts the 3D renderer as a process of its own, beside the CPU presenter:
 * the GPU presenter would have had it. It is not waited for, as Mesa takes a
 * while; until it serves /dev/amithlon_3d the Amiga's libraries say that
 * there is no 3D driver. */
static void renderer_start(void)
{
    char option[8] = "";

    if (boot_option_value("amithlon.3d", option, sizeof(option)) && text_equal(option, "0"))
        return;
    renderer_pid = sys(__NR_fork);
    if (renderer_pid)
        return;
    (void)sys(__NR_prctl, PR_SET_NAME, "render3d");
    (void)sys(__NR_prctl, PR_SET_PDEATHSIG, SIGKILL);
    presenter_exec_gl(1);
    print("display: %s cannot be started: no 3D\n", GL_PROGRAM);
    (void)sys(__NR_exit, 1);
    __builtin_unreachable();
}

/* Starts the presenter and waits for its first frame: the GPU presenter if
 * the image has it and the video memory is amithlon_fb's (unless
 * amithlon.presenter=cpu), and the supervisor's own if not or if that
 * gives up. With its own, the 3D renderer is started on the side. */
static int presenter_start(void)
{
    long parent = sys(__NR_getpid);
    int status = 0, gl = 0, renderer = 0;
    char option[8] = "";
    struct stat info;

    if (video_memory_tracked && sys(__NR_stat, GL_PROGRAM, &info) == 0) {
        renderer = 1;
        gl = !(boot_option_value("amithlon.presenter", option, sizeof(option)) && text_equal(option, "cpu"));
        if (!gl)
            print("display: amithlon.presenter=cpu: the supervisor draws the screen itself\n");
    }
again:
    __atomic_store_n(&display->ready, 0, __ATOMIC_RELEASE);
    display->limit_width = display->limit_height = 0;
    presenter_pid = sys(__NR_fork);
    if (presenter_pid < 0)
        return -1;
    if (!presenter_pid) {
        /* Before it has the name by which /hotkeys finds it: the signal
         * for a picture waits until the loop looks for it. */
        signals_block(SIGNAL_BIT(PICTURE_SIGNAL));
        /* Its own name, for /session's account of processor time. */
        (void)sys(__NR_prctl, PR_SET_NAME, "display");
        (void)sys(__NR_prctl, PR_SET_PDEATHSIG, SIGKILL);
        if (gl) {
            presenter_exec_gl(0);
            print("display: %s cannot be started\n", GL_PROGRAM);
            (void)sys(__NR_exit, 1);
        }
        (void)sys(__NR_exit, presenter_main(parent));
        __builtin_unreachable();
    }
    /* Mesa takes a while to start: up to a minute for it. */
    for (unsigned int i = 0; i < (gl ? 2000u : 200u); ++i) {
        __u32 ready = __atomic_load_n(&display->ready, __ATOMIC_ACQUIRE);

        if (ready == 1) {
            if (renderer && !gl)
                renderer_start();
            return 0;
        }
        if (ready == 2 || display_pause())
            break;
        /* The GPU presenter ended without a word. */
        if (gl && sys(__NR_wait4, presenter_pid, &status, WNOHANG, 0) == presenter_pid)
            goto fall_back;
    }
    (void)sys(__NR_kill, presenter_pid, SIGKILL);
    (void)sys(__NR_wait4, presenter_pid, &status, 0, 0);
fall_back:
    if (gl) {
        gl = 0;
        goto again;
    }
    return -1;
}

/* Asks the presenter to finish and waits for it, so that it gives the
 * graphics card back in order. */
static void presenter_stop(void)
{
    int status = 0;
    long waited = 0;

    __atomic_store_n(&display->stop, 1, __ATOMIC_RELEASE);
    for (unsigned int i = 0; i < 200; ++i) {
        waited = sys(__NR_wait4, presenter_pid, &status, WNOHANG, 0);
        if (waited == presenter_pid || waited < 0)
            break;
        if (display_pause())
            break;
    }
    if (waited != presenter_pid) {
        (void)sys(__NR_kill, presenter_pid, SIGKILL);
        (void)sys(__NR_wait4, presenter_pid, &status, 0, 0);
    }
}
