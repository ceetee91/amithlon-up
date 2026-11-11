/* SPDX-License-Identifier: GPL-2.0-only */
/* One CPU for the emulator.
 *
 * The emulator was written for a kernel that used a single CPU. On a
 * machine with several, the emulator and every thread it creates are
 * confined to one of them, and Linux uses the others for everything else:
 * the presenter, the CD-ROM bridge, this supervisor and the kernel's own
 * work. There are two reasons.
 *
 *   - Its threads (disk workers, the sound and network helpers) share its
 *     memory. Code compiled for one CPU may change shared data with a
 *     single instruction that has no lock prefix; that cannot be torn
 *     between threads on one CPU and can on two. On one CPU the threads
 *     interleave exactly as they did in 2001.
 *   - Its timer deadlines are values of the time-stamp counter that it
 *     reads itself. On one CPU that is always the same counter, also on a
 *     machine whose CPUs' counters do not agree (amithlon_compat then
 *     accepts the timer only from a task confined like this).
 *
 * The CPU is number 0 unless the kernel command line says amithlon_cpu=N.
 * amithlon_cpu=any leaves the emulator unconfined, for experiments.
 */
#define AFFINITY_OPTION "amithlon_cpu="
#define AFFINITY_ANY (-1L)

static unsigned long affinity_available[16];    /* the CPUs this process may use: 1024 bits */
static long affinity_count;                     /* how many of them */
static long affinity_cpu = AFFINITY_ANY;        /* the one chosen for the emulator */

/* The value of amithlon_cpu= on the kernel command line: a CPU number,
 * AFFINITY_ANY for "any", or 0 if the option is absent or not a number.
 */
static long affinity_option(void)
{
    char text[4096];
    long fd = sys(__NR_open, "/proc/cmdline", O_RDONLY);
    long length = fd < 0 ? 0 : sys(__NR_read, fd, text, sizeof(text) - 1);
    const char *option = AFFINITY_OPTION;
    long value = 0;

    if (fd >= 0)
        (void)sys(__NR_close, fd);
    if (length <= 0)
        return 0;
    text[length] = 0;
    for (const char *word = text; *word; ++word) {
        const char *at = word, *expected = option;

        while (*expected && *at == *expected) {
            ++at;
            ++expected;
        }
        if (!*expected && (word == text || word[-1] == ' ')) {
            if (at[0] == 'a' && at[1] == 'n' && at[2] == 'y')
                return AFFINITY_ANY;
            if (*at < '0' || *at > '9')
                return 0;
            while (*at >= '0' && *at <= '9' && value < 100000)
                value = value * 10 + (*at++ - '0');
            return value;
        }
    }
    return 0;
}

/* Chooses the emulator's CPU. Called once, before the emulator is started. */
static void affinity_choose(void)
{
    long bytes = sys(__NR_sched_getaffinity, 0, sizeof(affinity_available), affinity_available);
    long wanted = affinity_option();

    for (long cpu = 0; cpu < bytes * 8; ++cpu)
        if (affinity_available[cpu / 64] >> (cpu % 64) & 1)
            ++affinity_count;
    if (affinity_count < 2)
        return;                 /* one CPU: nothing to choose, nothing to say */
    if (wanted == AFFINITY_ANY) {
        print("supervisor: %ld CPUs; the emulator is NOT confined to one (" AFFINITY_OPTION "any)\n",
              affinity_count);
        return;
    }
    if (wanted >= bytes * 8 || !(affinity_available[wanted / 64] >> (wanted % 64) & 1)) {
        print("supervisor: there is no CPU %ld; using CPU 0 for the emulator\n", wanted);
        wanted = 0;
    }
    affinity_cpu = wanted;
    print("supervisor: %ld CPUs; the emulator and its threads run on CPU %ld, Linux uses the others too\n",
          affinity_count, affinity_cpu);
}

/* Confines the calling process, which is about to become the emulator, and
 * with it every task it will create. Returns 0 on success.
 */
static int affinity_apply(void)
{
    unsigned long only[16] = {0};

    if (affinity_cpu == AFFINITY_ANY)
        return 0;
    only[affinity_cpu / 64] = 1UL << (affinity_cpu % 64);
    return sys(__NR_sched_setaffinity, 0, sizeof(only), only) == 0 ? 0 : -1;
}
