/* SPDX-License-Identifier: GPL-2.0-only */
/* The Amiga's calendar clock.
 *
 * How the Amiga gets the time of day (read in the emulator's disassembly
 * and in the ROM module the emulator puts at 0xf10000, and seen in the log
 * when the Amiga's clock is set):
 *
 *   - That ROM module is Amithlon's battclock.resource, the part of AmigaOS
 *     that stands for the battery-backed clock chip of an Amiga. To read
 *     the clock it reads the long word at 0xdff1a4, to set it, it writes
 *     the long word there; both are seconds since 1978, as AmigaOS counts.
 *   - The emulator answers a read with time(0) of Linux, less the eight
 *     years between 1970 and 1978: Linux's clock as it stands, no zone, no
 *     /dev/rtc, no clock chip ports. On a write it calls settimeofday()
 *     with the Amiga's value, and then copies Linux's time, as local time,
 *     to the PC's clock chip through /dev/rtc.
 *   - AmigaOS reads its battery clock when it starts, at every Amiga
 *     reset too, and from then on counts by itself with the emulator's
 *     timer. It writes it when the user saves the time: "SetClock SAVE",
 *     or the Time preferences. "SetClock RESET" writes a zero.
 *
 * The original therefore ran Linux on local time, as DOS and Windows keep
 * a PC's clock. This system keeps Linux on UTC, and the supervisor stands
 * between the emulator and those two system calls:
 *
 *   time()          is answered here: Linux's time moved to the zone of
 *                   amithlon.timezone= (timezone.h), with summer time as
 *                   the zone's rule has it at that moment.
 *   settimeofday()  is not made. What the Amiga asked for is kept as a
 *                   difference to the PC's clock, and every later answer
 *                   to time() has it: the Amiga keeps the time it was set
 *                   to through its resets, until the PC is switched off.
 *                   Linux's clock and the PC's clock chip are not touched:
 *                   another operating system may own that chip, and here
 *                   the file times of the boot medium hang on the first.
 *                   (The emulator's attempt on /dev/rtc that follows finds
 *                   no such device, says "Could not access /dev/rtc" and
 *                   is content.) A zero, which is "SetClock RESET", drops
 *                   the difference.
 *
 * Summer time. Because AmigaOS only reads the clock when it starts, an
 * Amiga that is running when the clocks change is not moved: it goes on
 * counting and is an hour off until it is reset or started again, when it
 * reads the new time. That is how an Amiga with a battery clock behaves as
 * well, and a clock that jumps under running programs would be worse.
 *
 * Stopping the emulator at every time() is affordable because it calls it
 * so rarely: besides the battery clock only for a statistics line and for a
 * check at its start (read), about once a second in all (counted: 10
 * calls half a minute after the start, 100 after a minute and a half). The
 * supervisor says in the log when the count reaches 10, 100, 1000 and so
 * on.
 */
#include "timezone.h"

#define I386_TIME 13
#define I386_SETTIMEOFDAY 79

/* Between 1970, where Linux begins to count, and 1978, where AmigaOS does. */
#define AMIGA_EPOCH 252460800L

static struct zone clock_zone;
static int clock_zone_given;
static long clock_adjustment;           /* seconds the Amiga's clock was set ahead of the PC's */
static unsigned long clock_asked;       /* how often the emulator has called time() */

/* Called once, before the emulator is started. */
static void clock_start(void)
{
    char text[80] = "";
    long time[2] = {0, 0}, offset, minutes;

    (void)boot_option_value("amithlon.timezone", text, sizeof(text));
    clock_zone_given = text[0] && zone_parse(text, &clock_zone);
    if (text[0] && !clock_zone_given)
        print("supervisor: amithlon.timezone=%s is not understood (it takes a line like "
              "CET-1CEST,M3.5.0,M10.5.0/3)\n", text);
    if (!clock_zone_given) {
        print("supervisor: no time zone is given: the Amiga's clock shows the PC's as it is, which is UTC "
              "(amithlon.timezone=)\n");
        return;
    }
    (void)sys(__NR_clock_gettime, 0 /* CLOCK_REALTIME */, time);
    offset = zone_offset(&clock_zone, time[0]);
    minutes = (offset < 0 ? -offset : offset) / 60;
    print("supervisor: the Amiga's clock shows the time of zone %s, now %ld:%ld%ld %s UTC (%s)\n", text,
          minutes / 60, minutes % 60 / 10, minutes % 10, offset < 0 ? "behind" : "ahead of",
          clock_zone.has_summer && offset == clock_zone.summer ? clock_zone.summer_name
                                                               : clock_zone.standard_name);
}

/* What the Amiga's clock is to show now, in Linux's seconds. */
static long clock_now(void)
{
    long time[2] = {0, 0};

    (void)sys(__NR_clock_gettime, 0 /* CLOCK_REALTIME */, time);
    return time[0] + (clock_zone_given ? zone_offset(&clock_zone, time[0]) : 0);
}

/* A task is about to call time() or settimeofday(). */
static void clock_call_entry(struct task *task, unsigned long number, const __u64 *arguments)
{
    __s32 wanted[2], now;

    if (number == I386_TIME) {
        now = (__s32)(clock_now() + clock_adjustment);
        /* time() also stores its answer where the argument points. */
        if ((__u32)arguments[0])
            (void)tracee_write(task->pid, (__u32)arguments[0], &now, sizeof(now));
        call_cancel(task, now);
        /* Said at the 10th, 100th, 1000th... call. */
        ++clock_asked;
        for (unsigned long step = 10; step <= clock_asked; step *= 10)
            if (step == clock_asked)
                print("supervisor: the emulator has asked for the time of day %lu times\n", clock_asked);
        return;
    }
    /* settimeofday(): a null time only sets the kernel's zone, which the
     * emulator has no business with either. */
    call_cancel(task, 0);
    if (!(__u32)arguments[0] || tracee_read(task->pid, (__u32)arguments[0], wanted, sizeof(wanted)))
        return;
    if (wanted[0] == AMIGA_EPOCH) {
        clock_adjustment = 0;
        print("supervisor: the Amiga reset its battery clock: its clock is the PC's again\n");
        return;
    }
    clock_adjustment = wanted[0] - clock_now();
    print("supervisor: the Amiga set its clock, %ld seconds %s the PC's; it keeps that until the PC is "
          "switched off. The PC's own clock is not changed\n",
          clock_adjustment < 0 ? -clock_adjustment : clock_adjustment,
          clock_adjustment < 0 ? "behind" : "ahead of");
}
