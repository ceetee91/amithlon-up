// SPDX-License-Identifier: GPL-2.0-only
/* userspace/amigadisk.h on image files: prints none, unknown or system and
 * the partition's name for each file named. Files only, read only.
 *     cc -O2 -Wall -o amigadisk_test tests/amigadisk_test.c -Iuserspace
 */
#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>
#include "amigadisk.h"

static int read_file(void *context, unsigned long block, unsigned int count, void *buffer)
{
    return pread(*(int *)context, buffer, count * 512UL, (off_t)block * 512) != (ssize_t)(count * 512UL);
}

int main(int count, char **names)
{
    static const char *const words[] = {"none", "unknown", "system"};

    for (int i = 1; i < count; ++i) {
        struct stat status;
        char name[32];
        int fd = open(names[i], O_RDONLY);

        if (fd < 0 || fstat(fd, &status) || !S_ISREG(status.st_mode)) {
            fprintf(stderr, "%s: not a file\n", names[i]);
            return 1;
        }
        int result = amiga_system(read_file, &fd, (unsigned long)status.st_size / 512, name);
        printf("%s %s %s\n", names[i], words[result], name);
        close(fd);
    }
    return 0;
}
