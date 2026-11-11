/* SPDX-License-Identifier: GPL-2.0-only */
/* Local time without a C library and without a time zone database.
 *
 * Linux keeps time in UTC and so does the clock chip of a PC, unless
 * Windows set it. AmigaOS keeps local time and knows no zones: it shows
 * what it is given. The initramfs has no zone files, but it does not need
 * them. A zone's current rule fits in one line, the "POSIX TZ string",
 * which is also the last line of every file of the zone database:
 *
 *     CET-1CEST,M3.5.0,M10.5.0/3      Madrid, Berlin, Paris
 *     EST5EDT,M3.2.0,M11.1.0          New York
 *     <+0530>-5:30                    India: no summer time
 *
 * That is: the name of standard time and how far it is behind UTC (so a
 * zone east of Greenwich has a minus sign), then, if the zone has summer
 * time, its name, optionally how far that is behind UTC (an hour less than
 * standard time unless it says otherwise), and the two moments of the year
 * at which summer time begins and ends. "M3.5.0" is the last (5) Sunday
 * (0) of March (3); "/3" is the hour on the clock at which it happens, two
 * o'clock unless given. "J60" is the 60th day of the year not counting a
 * 29 February, a plain "59" the day counted from zero with it.
 *
 * mkusb.py and boot.py take the line from the zone database of the machine
 * that builds, and put it on the kernel command line as
 * amithlon.timezone=. Three places read it there: /init (diskinit.c),
 * which also tells the kernel the offset for the file times of the boot
 * medium; the supervisor (supervisor/clock.h), which gives the emulator
 * local time; and /session, which notices when the offset changes.
 *
 * A line describes the rule in force now, not history: for a date before
 * a country last changed its rules it can be an hour off. That does not
 * matter to a clock that shows the present.
 *
 * This file uses nothing of sys.h, so that a test can build it with a C
 * library and compare it with the zone database (regress.py, "clock").
 */
#ifndef AMITHLON_TIMEZONE_H
#define AMITHLON_TIMEZONE_H

/* One of the two moments of a year. */
struct zone_change {
    char kind;                  /* 'M' month.week.day, 'J' day 1..365 without 29 February, 'N' day 0..365 */
    int month, week, day;
    long time;                  /* seconds after midnight on the clock, may be negative or beyond a day */
};

struct zone {
    long standard, summer;      /* seconds ahead of UTC */
    int has_summer;
    struct zone_change begin, end;
    char standard_name[12], summer_name[12];
};

struct civil_time {
    long year;
    int month, day, hour, minute, second;
    int weekday;                /* 0 is Sunday */
};

/* Days from 1 January 1970 to a date of the Gregorian calendar. */
static inline long zone_days(long year, int month, int day)
{
    long era, year_of_era, day_of_year, day_of_era;

    year -= month <= 2;
    era = (year >= 0 ? year : year - 399) / 400;
    year_of_era = year - era * 400;
    day_of_year = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    day_of_era = year_of_era * 365 + year_of_era / 4 - year_of_era / 100 + day_of_year;
    return era * 146097 + day_of_era - 719468;
}

/* The date and time of day of a count of seconds since 1970. */
static inline void zone_civil(long seconds, struct civil_time *civil)
{
    long days = seconds / 86400, rest = seconds % 86400, era, day_of_era, year_of_era, day_of_year, shifted;

    if (rest < 0) {
        rest += 86400;
        --days;
    }
    civil->hour = (int)(rest / 3600);
    civil->minute = (int)(rest / 60 % 60);
    civil->second = (int)(rest % 60);
    civil->weekday = (int)(((days + 4) % 7 + 7) % 7);
    days += 719468;
    era = (days >= 0 ? days : days - 146096) / 146097;
    day_of_era = days - era * 146097;
    year_of_era = (day_of_era - day_of_era / 1460 + day_of_era / 36524 - day_of_era / 146096) / 365;
    day_of_year = day_of_era - (365 * year_of_era + year_of_era / 4 - year_of_era / 100);
    shifted = (5 * day_of_year + 2) / 153;
    civil->day = (int)(day_of_year - (153 * shifted + 2) / 5 + 1);
    civil->month = (int)(shifted < 10 ? shifted + 3 : shifted - 9);
    civil->year = year_of_era + era * 400 + (civil->month <= 2);
}

static inline int zone_leap(long year)
{
    return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
}

/* A name: letters, or anything between angle brackets. Returns the text
 * after it, or null.
 */
static inline const char *zone_parse_name(const char *text, char *name, unsigned int size)
{
    unsigned int used = 0;

    if (*text == '<') {
        for (++text; *text && *text != '>'; ++text)
            if (used + 1 < size)
                name[used++] = *text;
        if (*text++ != '>')
            return 0;
    } else {
        for (; (*text >= 'A' && *text <= 'Z') || (*text >= 'a' && *text <= 'z'); ++text)
            if (used + 1 < size)
                name[used++] = *text;
    }
    name[used] = 0;
    return used >= 3 ? text : 0;
}

/* [+-]hh[:mm[:ss]] as seconds. Returns the text after it, or null. */
static inline const char *zone_parse_time(const char *text, long *seconds)
{
    long value = 0, unit = 3600;
    int negative = *text == '-';

    if (*text == '-' || *text == '+')
        ++text;
    if (*text < '0' || *text > '9')
        return 0;
    for (;;) {
        long number = 0;

        if (*text < '0' || *text > '9')
            return 0;
        for (; *text >= '0' && *text <= '9'; ++text)
            if (number < 1000)
                number = number * 10 + (*text - '0');
        value += number * unit;
        if (*text != ':' || unit == 1)
            break;
        unit /= 60;
        ++text;
    }
    *seconds = negative ? -value : value;
    return text;
}

static inline const char *zone_parse_number(const char *text, int *number, int lowest, int highest)
{
    int value = 0;

    if (*text < '0' || *text > '9')
        return 0;
    for (; *text >= '0' && *text <= '9'; ++text)
        if (value < 1000)
            value = value * 10 + (*text - '0');
    *number = value;
    return value >= lowest && value <= highest ? text : 0;
}

static inline const char *zone_parse_change(const char *text, struct zone_change *change)
{
    change->time = 2 * 3600;
    change->month = change->week = 0;
    if (*text == 'M') {
        change->kind = 'M';
        text = zone_parse_number(text + 1, &change->month, 1, 12);
        if (!text || *text != '.')
            return 0;
        text = zone_parse_number(text + 1, &change->week, 1, 5);
        if (!text || *text != '.')
            return 0;
        text = zone_parse_number(text + 1, &change->day, 0, 6);
    } else if (*text == 'J') {
        change->kind = 'J';
        text = zone_parse_number(text + 1, &change->day, 1, 365);
    } else {
        change->kind = 'N';
        text = zone_parse_number(text, &change->day, 0, 365);
    }
    if (text && *text == '/')
        text = zone_parse_time(text + 1, &change->time);
    return text;
}

/* Reads a POSIX TZ string. Returns 1 if it is one. */
static inline int zone_parse(const char *text, struct zone *zone)
{
    long behind;

    zone->has_summer = 0;
    text = zone_parse_name(text, zone->standard_name, sizeof(zone->standard_name));
    if (!text || !(text = zone_parse_time(text, &behind)))
        return 0;
    zone->standard = zone->summer = -behind;
    if (!*text)
        return 1;
    text = zone_parse_name(text, zone->summer_name, sizeof(zone->summer_name));
    if (!text)
        return 0;
    zone->has_summer = 1;
    zone->summer = zone->standard + 3600;
    if (*text && *text != ',') {
        if (!(text = zone_parse_time(text, &behind)))
            return 0;
        zone->summer = -behind;
    }
    if (!*text) {
        /* No dates given: those of the United States, as C libraries do. */
        zone->begin = (struct zone_change){'M', 3, 2, 0, 2 * 3600};
        zone->end = (struct zone_change){'M', 11, 1, 0, 2 * 3600};
        return 1;
    }
    if (*text != ',' || !(text = zone_parse_change(text + 1, &zone->begin)) || *text != ',' ||
        !(text = zone_parse_change(text + 1, &zone->end)))
        return 0;
    return !*text;
}

/* The moment of a change in a year, as seconds since 1970 on the clock
 * that is being changed.
 */
static inline long zone_change_at(const struct zone_change *change, long year)
{
    static const int month_days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    long days;

    if (change->kind == 'M') {
        long first = zone_days(year, change->month, 1);
        int weekday = (int)(((first + 4) % 7 + 7) % 7);
        int length = month_days[change->month - 1] + (change->month == 2 && zone_leap(year));
        int day = 1 + (change->day - weekday + 7) % 7 + (change->week - 1) * 7;

        if (day > length)
            day -= 7;
        days = first + day - 1;
    } else if (change->kind == 'J') {
        days = zone_days(year, 1, 1) + change->day - 1 + (zone_leap(year) && change->day >= 60);
    } else {
        days = zone_days(year, 1, 1) + change->day;
    }
    return days * 86400 + change->time;
}

/* How far the zone's clock is ahead of UTC at this moment, in seconds. */
static inline long zone_offset(const struct zone *zone, long utc)
{
    struct civil_time civil;
    long begin, end;

    if (!zone->has_summer)
        return zone->standard;
    zone_civil(utc + zone->standard, &civil);
    /* Summer time begins on the standard clock and ends on the summer one. */
    begin = zone_change_at(&zone->begin, civil.year) - zone->standard;
    end = zone_change_at(&zone->end, civil.year) - zone->summer;
    if (begin < end ? (utc >= begin && utc < end) : !(utc >= end && utc < begin))
        return zone->summer;
    return zone->standard;
}

/* The same question asked the other way round: the clock of the zone shows
 * "local"; how far is it ahead of UTC? In the hour that a clock set back
 * shows twice, the answer is the earlier of the two; the hour that a clock
 * set forward skips is read as if the clock had not been changed yet.
 */
static inline long zone_offset_of_local(const struct zone *zone, long local)
{
    long offset = zone_offset(zone, local - zone->standard);

    if (zone->has_summer && zone_offset(zone, local - zone->summer) == zone->summer)
        offset = zone->summer;
    return offset;
}

#endif
