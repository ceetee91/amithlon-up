// SPDX-License-Identifier: GPL-2.0-only
/* A test program for timezone.h, built with the host's C library and run
 * on the host by regress.py ("clock"). It is not part of the initramfs.
 *
 * Standard input has lines of "ZONE SECONDS": a POSIX TZ string and a
 * moment in seconds since 1970 (UTC). For each, a line goes to standard
 * output with the zone's offset at that moment, the date and time its
 * clock shows, and the offset found back from that clock reading
 * (zone_offset_of_local); or "invalid" if the string is not understood.
 */
#include <stdio.h>
#include "timezone.h"

int main(void)
{
    char text[128];
    long moment;

    while (scanf("%127s %ld", text, &moment) == 2) {
        struct zone zone;
        struct civil_time civil;
        long offset;

        if (!zone_parse(text, &zone)) {
            puts("invalid");
            continue;
        }
        offset = zone_offset(&zone, moment);
        zone_civil(moment + offset, &civil);
        printf("%ld %04ld-%02d-%02d %02d:%02d:%02d %d %ld\n", offset, civil.year, civil.month, civil.day,
               civil.hour, civil.minute, civil.second, civil.weekday, zone_offset_of_local(&zone, moment + offset));
    }
    return 0;
}
