/* SPDX-License-Identifier: GPL-2.0-only */
/* Linux's own clock and the time zone: for /init, which sets them up, and
 * for /session, which follows the zone through a change of summer time.
 * The Amiga's clock is the supervisor's business (supervisor/clock.h).
 *
 * Linux's clock is kept on UTC. The kernel sets it at boot from the PC's
 * clock chip and takes that to be UTC, which it is on a machine that only
 * ever ran Linux, or whose clock was set by the firmware's setup to UTC.
 * Windows keeps the chip on local time. On such a machine
 * amithlon.rtc=local says so, and the kernel's reading is moved here by
 * what the zone is ahead of UTC at the time the clock shows. Nothing ever
 * writes to the clock chip.
 *
 * The kernel is then told how far local time is from UTC (the old
 * "timezone" of settimeofday(), a plain number of minutes). One thing in
 * the system uses it: the FAT file system of the boot medium, which has
 * no zone and whose file times other systems read as local time
 * (fat_tz_offset() in fs/fat/misc.c looks at the number each time it
 * converts one). So log.txt and the Amiga's disk files carry the time on
 * the wall. The number is a plain offset; /session gives the kernel the
 * new one when summer time begins or ends.
 */
#ifndef AMITHLON_LOCAL_CLOCK_H
#define AMITHLON_LOCAL_CLOCK_H

#include "timezone.h"

static struct zone local_zone;
static int local_zone_given;
static long local_offset;               /* what the kernel was last told, in seconds */
static char local_zone_text[80];

/* Tells the kernel the zone's offset as it is now. Returns it. */
static inline long local_clock_tell(void)
{
    long now[2] = {0, 0}, time[2];
    int zone[2];

    (void)sys(__NR_clock_gettime, 0 /* CLOCK_REALTIME */, now);
    local_offset = zone_offset(&local_zone, now[0]);
    zone[0] = (int)(-local_offset / 60);        /* minutes west of Greenwich */
    zone[1] = 0;
    /* With the time given too, although it does not change: the first
     * call that names a zone and no time makes the kernel move its clock
     * by the zone, which is its own, older way of dealing with a clock
     * chip on local time (do_sys_settimeofday64() in kernel/time/time.c).
     */
    time[0] = now[0];
    time[1] = now[1] / 1000;
    (void)sys(__NR_settimeofday, time, zone);
    return local_offset;
}

/* For /init, before anything is mounted: reads amithlon.timezone= and
 * amithlon.rtc=, corrects the clock if the chip is on local time, and
 * tells the kernel the offset.
 */
static inline void local_clock_start(void)
{
    char chip[8] = "";

    (void)boot_option_value("amithlon.timezone", local_zone_text, sizeof(local_zone_text));
    local_zone_given = local_zone_text[0] && zone_parse(local_zone_text, &local_zone);
    if (!local_zone_given)
        return;
    (void)boot_option_value("amithlon.rtc", chip, sizeof(chip));
    if (text_equal(chip, "local")) {
        long now[2] = {0, 0};

        (void)sys(__NR_clock_gettime, 0 /* CLOCK_REALTIME */, now);
        now[0] -= zone_offset_of_local(&local_zone, now[0]);
        (void)sys(__NR_clock_settime, 0 /* CLOCK_REALTIME */, now);
    }
    (void)local_clock_tell();
}

/* "2026-10-13 17:54" */
static inline void local_clock_text(long seconds, char *out, unsigned int size)
{
    struct civil_time civil;

    zone_civil(seconds, &civil);
    (void)format(out, size, "%ld-%d%d-%d%d %d%d:%d%d", civil.year, civil.month / 10, civil.month % 10,
                 civil.day / 10, civil.day % 10, civil.hour / 10, civil.hour % 10, civil.minute / 10,
                 civil.minute % 10);
}

/* For /init, once the log is open: says what was done, with the time, so
 * that a wrong clock can be seen in the log.
 */
static inline void local_clock_report(void)
{
    char chip[8] = "", utc[24], local[24];
    long now[2] = {0, 0};

    (void)boot_option_value("amithlon.rtc", chip, sizeof(chip));
    (void)sys(__NR_clock_gettime, 0 /* CLOCK_REALTIME */, now);
    local_clock_text(now[0], utc, sizeof(utc));
    if (!local_zone_given) {
        print("init: the clock: it is %s UTC, and %s: the Amiga will show UTC\n", utc,
              local_zone_text[0] ? "amithlon.timezone= is not understood" : "no time zone is given "
              "(amithlon.timezone=)");
        return;
    }
    local_clock_text(now[0] + local_offset, local, sizeof(local));
    print("init: the clock: it is %s UTC, which in the zone %s is %s (%s)\n", utc, local_zone_text, local,
          local_zone.has_summer && local_offset == local_zone.summer ? local_zone.summer_name
                                                                     : local_zone.standard_name);
    if (text_equal(chip, "local"))
        print("init: the clock: the PC's clock chip was read as local time (amithlon.rtc=local)\n");
    else
        print("init: the clock: the PC's clock chip was read as UTC. If the time above is wrong by what "
              "the zone is off UTC, the chip keeps local time: amithlon.rtc=local\n");
}

/* For /session, now and then: has summer time begun or ended? Then the
 * kernel is told the new offset. Returns 1 if so.
 */
static inline int local_clock_follow(void)
{
    long now[2] = {0, 0}, before = local_offset;

    if (!local_zone_given)
        return 0;
    (void)sys(__NR_clock_gettime, 0 /* CLOCK_REALTIME */, now);
    if (zone_offset(&local_zone, now[0]) == before)
        return 0;
    return local_clock_tell() != before;
}

/* For a program other than /init: reads the zone that /init has acted on. */
static inline void local_clock_join(void)
{
    long now[2] = {0, 0};

    (void)boot_option_value("amithlon.timezone", local_zone_text, sizeof(local_zone_text));
    local_zone_given = local_zone_text[0] && zone_parse(local_zone_text, &local_zone);
    if (!local_zone_given)
        return;
    (void)sys(__NR_clock_gettime, 0 /* CLOCK_REALTIME */, now);
    local_offset = zone_offset(&local_zone, now[0]);
}

#endif
