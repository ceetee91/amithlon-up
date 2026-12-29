/* SPDX-License-Identifier: GPL-2.0-only */
/* The kernel command line as the emulator sees it.
 *
 * The emulator reads /proc/cmdline at its start and takes the words with a
 * "=" for settings of its own. A line of more than about 500 characters
 * hangs it: AmigaOS never comes up, with a black screen and nothing in the
 * log (seen 2026-12-29: 519 characters started, 573 did not, whatever was
 * in them). An installed disk has a line as long, for it names three
 * partitions by their identifiers, and a stick can have, with a few options
 * in amithlon/options.txt.
 *
 * None of the options that make it long are for the emulator. So it gets a
 * line without them, over /proc/cmdline in a mount table of its own; every
 * other program keeps seeing the whole line.
 */
#define EMULATOR_LINE "/cmdline-emulator"
#define EMULATOR_LINE_MOST 400

/* Is this word nothing to the emulator? */
static int cmdline_ours(const char *word)
{
    static const char *const starts[] = {"amithlon", "BOOT_IMAGE=", "firmware_class.", "rdinit=", "psmouse.",
                                         "hid_apple.", "processor.", "video=efifb"};

    for (unsigned int i = 0; i < sizeof(starts) / sizeof(starts[0]); ++i) {
        const char *a = starts[i], *b = word;

        while (*a && *a == *b) {
            ++a;
            ++b;
        }
        if (!*a)
            return 1;
    }
    return 0;
}

/* In the child that is about to become the emulator. If it fails, the
 * emulator is started all the same: most lines are short enough. */
static void cmdline_prepare_emulator(void)
{
    static char line[4096], kept[EMULATOR_LINE_MOST + 2];
    long fd = sys(__NR_open, "/proc/cmdline", O_RDONLY), length, result;
    unsigned int used = 0, dropped = 0;

    if (fd < 0)
        return;
    length = sys(__NR_read, fd, line, sizeof(line) - 1);
    (void)sys(__NR_close, fd);
    if (length <= 0)
        return;
    line[length] = 0;
    for (const char *word = line; *word;) {
        unsigned int size = 0;

        while (word[size] && word[size] != ' ' && word[size] != '\n')
            ++size;
        if (size && !cmdline_ours(word)) {
            if (used + size + 1 > EMULATOR_LINE_MOST) {
                ++dropped;
            } else {
                if (used)
                    kept[used++] = ' ';
                for (unsigned int i = 0; i < size; ++i)
                    kept[used++] = word[i];
            }
        }
        word += size;
        while (*word == ' ' || *word == '\n')
            ++word;
    }
    kept[used++] = '\n';
    if (dropped)
        print("supervisor: %u options at the end of the kernel command line are too much for the emulator, which "
              "does not see them\n", dropped);
    fd = sys(__NR_open, EMULATOR_LINE, O_WRONLY | O_CREAT | O_TRUNC, 0444);
    result = fd < 0 ? fd : sys(__NR_write, fd, kept, used) == (long)used ? 0 : -EIO;
    if (fd >= 0)
        (void)sys(__NR_close, fd);
    if (!result)
        result = sys(__NR_unshare, 0x00020000 /* CLONE_NEWNS */);
    if (!result)
        result = sys(__NR_mount, 0, "/", 0, 0x4000 | 0x40000 /* MS_REC | MS_PRIVATE */, 0);
    if (!result)
        result = sys(__NR_mount, EMULATOR_LINE, "/proc/cmdline", 0, 0x1000 /* MS_BIND */, 0);
    if (result)
        print("supervisor: the emulator sees the whole kernel command line (error %ld); more than 500 characters "
              "stop it\n", -result);
}
