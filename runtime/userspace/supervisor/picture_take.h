/* SPDX-License-Identifier: GPL-2.0-only
 * Takes the pictures for the Print Screen key, in either presenter: the
 * supervisor's (presenter.h) and the GPU's (gl/amithlon_gl.c, by way of
 * gl/picture_gl.h). picture.h makes the files.
 */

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
 *                   shows, at the monitor's resolution, as it is (without
 *                   the mouse pointer if that is the card's cursor)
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

/* Print Screen was pressed: copies both pictures, the second one from
 * "surface" (32 bits), and leaves the files to a child process. */
static void picture_take(long card, const struct picture_pixels *surface)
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
        amiga.format = mode.format;
        amiga.colours = colours;
    }

    /* The surface, as this process last drew it. */
    screen_bytes = (unsigned long)surface->width * 4 * surface->height;
    screen_copy = picture_memory(screen_bytes);
    if (!screen_copy) {
        print("display: no memory for a picture of the screen\n");
        if (amiga_copy)
            (void)sys(__NR_munmap, amiga_copy, amiga_bytes);
        return;
    }
    for (__u32 y = 0; y < surface->height; ++y)
        picture_copy(screen_copy + (unsigned long)y * surface->width * 4,
                     surface->rows + (unsigned long)y * surface->stride, (unsigned long)surface->width * 4);
    screen.rows = screen_copy;
    screen.width = surface->width;
    screen.height = surface->height;
    screen.stride = surface->width * 4;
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
