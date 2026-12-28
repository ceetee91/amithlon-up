/* SPDX-License-Identifier: GPL-2.0-only */
/* The disks of the machine that /init has handed to the emulator
 * (diskinit.c, "disks of the machine, for the Amiga"): /dev/hda to
 * /dev/hdh. Two of the emulator's system calls are changed for them.
 *
 * It asks every disk it opens for its SCSI address (SCSI_IOCTL_GET_IDLUN),
 * and a modern kernel answers for every disk on SATA or USB, and for each
 * of its partitions alike. The emulator would then number the disk by that
 * address: two partitions of one disk would be the same unit to AmigaOS,
 * and a disk's unit would depend on the socket it is plugged into. So a
 * block device is made to answer as an IDE disk of 2001 did, with "no such
 * request", and the emulator numbers it by its name: hda is unit 0 of
 * amithlon.device, hdb unit 1, and so on. (The CD-ROM drive is asked the
 * same and answers: it is a character device, and is left alone.)
 *
 * It opens every disk for reading and writing, and takes a disk it cannot
 * open that way for absent. A disk that /init has marked "ro" in
 * /amiga-disks is read-only in the kernel, which refuses such an open; the
 * emulator's open is changed to one for reading. Its writes then fail,
 * which AmigaOS sees as a write error.
 */
#define I386_OPEN 5
#define SCSI_IOCTL_GET_IDLUN 0x5382

static unsigned int disks_read_only;    /* bit n: /dev/hd, then the letter 'a' + n */

/* Reads /amiga-disks: lines of "hda ro sdb1" or "hdb rw nvme0n1". */
static void disks_start(void)
{
    char text[512];
    long fd = sys(__NR_open, "/amiga-disks", O_RDONLY), length;

    if (fd < 0)
        return;
    length = sys(__NR_read, fd, text, sizeof(text) - 1);
    (void)sys(__NR_close, fd);
    if (length < 0)
        length = 0;
    text[length] = 0;
    for (const char *line = text; *line;) {
        if (line[0] == 'h' && line[1] == 'd' && line[2] >= 'a' && line[2] <= 'h' &&
            line[3] == ' ' && line[4] == 'r' && line[5] == 'o')
            disks_read_only |= 1U << (line[2] - 'a');
        while (*line && *line != '\n') ++line;
        if (*line) ++line;
    }
    if (disks_read_only)
        print("supervisor: disks that the Amiga may only read are opened for reading in the emulator's name\n");
}

/* The two calls, for the kernel to stop the emulator at. Filters of their
 * own, as in ps2.h: the kernel runs every installed filter and a stop wins
 * over "allow". The one for open() is only installed when there is a disk
 * to read only: the emulator opens files all the time.
 */
static const struct sock_filter disks_filter_address[] = {
    BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, arch)),
    BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, AUDIT_ARCH_I386, 0, 4),
    BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr)),
    BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, I386_IOCTL, 0, 2),
    BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, args[1])),
    BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SCSI_IOCTL_GET_IDLUN, 1, 0),
    BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
    BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_TRACE),
};

static const struct sock_filter disks_filter_open[] = {
    BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, arch)),
    BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, AUDIT_ARCH_I386, 0, 2),
    BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr)),
    BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, I386_OPEN, 1, 0),
    BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
    BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_TRACE),
};

/* Called in the child that is about to become the emulator, after the
 * first filter is installed. Returns 0 on success.
 */
static long disks_prepare_emulator(void)
{
    struct sock_fprog address = {
        .len = sizeof(disks_filter_address) / sizeof(disks_filter_address[0]),
        .filter = (struct sock_filter *)disks_filter_address,
    };
    struct sock_fprog open = {
        .len = sizeof(disks_filter_open) / sizeof(disks_filter_open[0]),
        .filter = (struct sock_filter *)disks_filter_open,
    };
    long result = sys(__NR_prctl, PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &address);

    if (!result && (disks_read_only || boot_option("amithlon.sound_trace")))
        result = sys(__NR_prctl, PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &open);
    return result;
}

/* A task is about to open a file. */
static void disks_open_entry(struct task *task, const __u64 *arguments)
{
    char path[9];

    if (((unsigned int)arguments[1] & O_ACCMODE) == O_RDONLY ||
        tracee_read(task->pid, (__u32)arguments[0], path, sizeof(path)) ||
        path[0] != '/' || path[1] != 'd' || path[2] != 'e' || path[3] != 'v' || path[4] != '/' ||
        path[5] != 'h' || path[6] != 'd' || path[7] < 'a' || path[7] > 'h' || path[8] ||
        !(disks_read_only & 1U << (path[7] - 'a')))
        return;
    call_replace(task, I386_OPEN, (__u32)arguments[0], ((__u32)arguments[1] & ~(__u32)O_ACCMODE) | O_RDONLY,
                 (__u32)arguments[2], (__u32)arguments[3], (__u32)arguments[4], (__u32)arguments[5]);
}

/* A task is about to make an ioctl. Returns 1 if the request was dealt
 * with here.
 */
static int disks_ioctl(struct task *task, int fd, __u32 request)
{
    char path[48];
    struct stat info;

    if (request != SCSI_IOCTL_GET_IDLUN)
        return 0;
    (void)format(path, sizeof(path), "/proc/%ld/fd/%d", task->pid, fd);
    if (fd >= 0 && sys(__NR_stat, path, &info) == 0 && (info.st_mode & S_IFMT) == S_IFBLK)
        call_cancel(task, -ENOTTY);
    return 1;
}
