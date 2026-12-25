/* SPDX-License-Identifier: GPL-2.0-only */
/* Looking into a traced task: its memory, its open files and its mappings. */

/* The emulator is a 32-bit program; these are i386 system call numbers. */
#define I386_FORK 2
#define I386_WRITE 4
#define I386_CLOSE 6
#define I386_IOCTL 54
#define I386_REBOOT 88
#define I386_OLD_MMAP 90
#define I386_CLONE 120
#define I386_VFORK 190
#define I386_MMAP2 192
#define I386_CLONE3 435

/* A 32-bit process on a 32-bit kernel had 3 GB of address space. */
#define USER_LIMIT 0xc0000000UL

/* Device numbers as stat() reports them, for small major and minor numbers. */
#define DEVICE(major, minor) ((unsigned long)(((major) << 8) | (minor)))
#define DEVICE_MEM DEVICE(1, 1)
/* /dev/fb0: 29,0 as upstream made it, or amithlon_fb's device when
 * /coreinit loaded that module (framebuffer_start() looks). */
static unsigned long device_fb0 = DEVICE(29, 0);
#define DEVICE_FB0 device_fb0

static long ptrace(unsigned long request, long pid, unsigned long address, void *data)
{
    return sys(__NR_ptrace, request, pid, address, data);
}

/* Reads from a task's memory. Returns 0, or -EFAULT if not all of it could
 * be read.
 *
 * Amiga memory is mapped from /dev/mem and /dev/amithlon_ram. Such mappings
 * have no page structures behind them and process_vm_readv refuses them;
 * /proc/<pid>/mem can read them, so it is tried second.
 */
static long tracee_read(long pid, unsigned long address, void *buffer, unsigned long bytes)
{
    struct iovec local = {buffer, bytes};
    struct iovec remote = {(void *)address, bytes};
    char path[40];
    long fd, result;

    result = sys(__NR_process_vm_readv, pid, &local, 1, &remote, 1, 0);
    if (result == (long)bytes)
        return 0;
    if (result != -EFAULT)
        return -EFAULT;
    (void)format(path, sizeof(path), "/proc/%ld/mem", pid);
    fd = sys(__NR_open, path, O_RDONLY);
    if (fd < 0)
        return -EFAULT;
    do
        result = sys(__NR_pread64, fd, buffer, bytes, address);
    while (result == -EINTR);
    (void)sys(__NR_close, fd);
    return result == (long)bytes ? 0 : -EFAULT;
}

/* Writes into a task's memory. Returns 0 or -EFAULT. */
static long tracee_write(long pid, unsigned long address, const void *buffer, unsigned long bytes)
{
    struct iovec local = {(void *)buffer, bytes};
    struct iovec remote = {(void *)address, bytes};
    char path[40];
    long fd, result;

    result = sys(__NR_process_vm_writev, pid, &local, 1, &remote, 1, 0);
    if (result == (long)bytes)
        return 0;
    if (result != -EFAULT)
        return -EFAULT;
    /* Amiga memory, as in tracee_read: the variables of an x86 driver that
     * AmigaOS has loaded are there. */
    (void)format(path, sizeof(path), "/proc/%ld/mem", pid);
    fd = sys(__NR_open, path, O_WRONLY);
    if (fd < 0)
        return -EFAULT;
    do
        result = sys(__NR_pwrite64, fd, buffer, bytes, address);
    while (result == -EINTR);
    (void)sys(__NR_close, fd);
    return result == (long)bytes ? 0 : -EFAULT;
}

/* Is this descriptor of the task an open character device with this number?
 * Looked up through /proc, so it describes the file that is really open and
 * not a name the task used.
 */
static int fd_is_device(long pid, int fd, unsigned long device)
{
    char path[48];
    struct stat info;

    if (fd < 0)
        return 0;
    (void)format(path, sizeof(path), "/proc/%ld/fd/%d", pid, fd);
    return sys(__NR_stat, path, &info) == 0 &&
           (info.st_mode & S_IFMT) == S_IFCHR && info.st_rdev == device;
}

/* How the task opened this descriptor: O_RDONLY, O_WRONLY or O_RDWR.
 * Returns -EBADF for a descriptor that cannot be mapped at all (O_PATH) and
 * -EIO if it cannot be found out.
 */
static int fd_access_mode(long pid, int fd)
{
    char path[48], text[256];
    long file, size;

    (void)format(path, sizeof(path), "/proc/%ld/fdinfo/%d", pid, fd);
    file = sys(__NR_open, path, O_RDONLY);
    if (file < 0)
        return -EIO;
    size = sys(__NR_read, file, text, sizeof(text) - 1);
    (void)sys(__NR_close, file);
    if (size <= 0)
        return -EIO;
    text[size] = 0;
    /* The line wanted is "flags:\t0100002", an octal number. */
    for (const char *line = text; *line; ++line) {
        const char *p = line, *label = "flags:";
        unsigned long flags = 0;

        while (*label && *p == *label) {
            ++p;
            ++label;
        }
        if (!*label) {
            while (*p == ' ' || *p == '\t')
                ++p;
            if (*p < '0' || *p > '7')
                return -EIO;
            while (*p >= '0' && *p <= '7')
                flags = flags << 3 | (unsigned long)(*p++ - '0');
            return (flags & O_PATH) ? -EBADF : (int)(flags & O_ACCMODE);
        }
        while (*line && *line != '\n')
            ++line;
        if (!*line)
            break;
    }
    return -EIO;
}

/* One line of /proc/<pid>/maps. */
struct mapping {
    unsigned long start, end, offset;
    char permissions[4];        /* "rw-s" and the like */
};

struct maps {
    long fd;
    char buffer[4096];
    long used, next;
};

static int maps_open(struct maps *maps, long pid)
{
    char path[40];

    (void)format(path, sizeof(path), "/proc/%ld/maps", pid);
    maps->fd = sys(__NR_open, path, O_RDONLY);
    maps->used = maps->next = 0;
    return maps->fd < 0 ? -1 : 0;
}

static void maps_close(struct maps *maps)
{
    (void)sys(__NR_close, maps->fd);
}

/* The next character, 0 at the end of the file, -1 on a read error. */
static int maps_character(struct maps *maps)
{
    if (maps->next == maps->used) {
        do
            maps->used = sys(__NR_read, maps->fd, maps->buffer, sizeof(maps->buffer));
        while (maps->used == -EINTR);
        maps->next = 0;
        if (maps->used <= 0) {
            int result = maps->used < 0 ? -1 : 0;

            maps->used = 0;
            return result;
        }
    }
    return (unsigned char)maps->buffer[maps->next++];
}

static int parse_hex(const char **text, unsigned long *value)
{
    const char *p = *text;

    *value = 0;
    for (;; ++p) {
        if (*p >= '0' && *p <= '9')
            *value = *value << 4 | (unsigned long)(*p - '0');
        else if (*p >= 'a' && *p <= 'f')
            *value = *value << 4 | (unsigned long)(*p - 'a' + 10);
        else
            break;
    }
    if (p == *text)
        return 0;
    *text = p;
    return 1;
}

/* Returns 1 with the next mapping, 0 at the end, -1 if the file could not
 * be read or understood.
 */
static int maps_next(struct maps *maps, struct mapping *mapping)
{
    /* A line is "start-end perms offset device inode path"; only its
     * beginning is kept. */
    char line[80];
    const char *p = line;
    unsigned int length = 0;
    int c;

    while ((c = maps_character(maps)) > 0 && c != '\n')
        if (length < sizeof(line) - 1)
            line[length++] = (char)c;
    if (c < 0)
        return -1;
    if (c == 0 && !length)
        return 0;
    line[length] = 0;
    if (!parse_hex(&p, &mapping->start) || *p++ != '-' ||
        !parse_hex(&p, &mapping->end) || *p++ != ' ')
        return -1;
    for (unsigned int i = 0; i < 4; ++i) {
        if (!*p)
            return -1;
        mapping->permissions[i] = *p++;
    }
    if (*p++ != ' ' || !parse_hex(&p, &mapping->offset))
        return -1;
    return 1;
}

/* What file is behind a mapping of the task. Returns 0 on success. */
static int mapping_file(long pid, const struct mapping *mapping, struct stat *info)
{
    char path[80];

    (void)format(path, sizeof(path), "/proc/%ld/map_files/%lx-%lx", pid, mapping->start, mapping->end);
    return sys(__NR_stat, path, info) == 0 ? 0 : -1;
}
