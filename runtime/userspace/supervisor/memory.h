/* SPDX-License-Identifier: GPL-2.0-only */
/* The emulator's mappings of physical memory through /dev/mem.
 *
 * The emulator builds the Amiga's memory by mapping physical ranges from
 * /dev/mem with the old i386 mmap call, each at the address equal to its
 * physical address, and it maps one large window in which it expects the
 * memory of PCI cards. A modern /dev/mem maps no RAM that Linux uses, and
 * on a real machine the addresses the emulator has in mind are not free
 * memory at all. The calls that need it are therefore redirected to
 * /dev/amithlon_ram, the device of amithlon_compat whose file offsets are
 * the same "physical addresses" (kernel/amithlon_compat/memory.c):
 *
 *   - the window for PCI cards, always;
 *   - the low bank, 0x100000 to 0xbf0000, always;
 *   - every other piece of Amiga memory, if the memory was allocated from
 *     Linux when the module was loaded. If it was reserved on the kernel
 *     command line instead, /dev/mem can map those pieces and the calls go
 *     through untouched.
 *
 * include/memory_map.h describes the two layouts.
 */

/* The arguments of the i386 "old mmap" call, which takes a pointer to them. */
struct old_mmap {
    __u32 address, length, protection, flags;
    __s32 fd;
    __u32 offset;
};

#define DEVICE_RAM DEVICE(60, 32)

/* /dev/amithlon_ram, opened here and inherited by the emulator under these
 * descriptor numbers, which the emulator never reaches by itself. */
#define RAM_RDWR_FD 1023
#define RAM_READ_FD 1022

/* Where the Amiga's memory is; asked of the module at start. */
static struct amithlon_ram_layout ram_layout;

static int ram_open(void)
{
    static const int flags[2] = {O_RDWR, O_RDONLY};
    static const int numbers[2] = {RAM_RDWR_FD, RAM_READ_FD};

    for (unsigned int i = 0; i < 2; ++i) {
        long fd = sys(__NR_open, "/dev/amithlon_ram", flags[i]);

        if (fd < 0)
            return -1;
        if (sys(__NR_dup2, fd, numbers[i]) != numbers[i])
            return -1;
        if (fd != numbers[i])
            (void)sys(__NR_close, fd);
    }
    if (sys(__NR_ioctl, RAM_RDWR_FD, AMITHLON_RAM_GET_LAYOUT, &ram_layout))
        return -1;
    if (ram_layout.allocated)
        print("supervisor: Amiga memory is allocated from Linux; fast memory pool at 0x%x..0x%x\n",
              ram_layout.pool_start, ram_layout.pool_end);
    return 0;
}

/* The supervisor itself does not need them once the emulator has its copies. */
static void ram_close(void)
{
    (void)sys(__NR_close, RAM_RDWR_FD);
    (void)sys(__NR_close, RAM_READ_FD);
}

/* What mmap would say about mapping a file opened in this mode with this
 * protection: 0, or the error. */
static long mmap_access_error(int mode, __u32 protection)
{
    if (mode < 0)
        return mode;
    if (mode == O_WRONLY || ((protection & PROT_WRITE) && mode != O_RDWR))
        return -EACCES;
    return 0;
}

/* Is the address range of a MAP_FIXED request inside the 3 GB a 32-bit
 * process had? */
static int mmap_fixed_range_valid(const struct old_mmap *request)
{
    unsigned long size = ((unsigned long)request->length + 4095) & ~4095UL;

    return !(request->address & 4095) && request->address < USER_LIMIT &&
           size <= USER_LIMIT - request->address;
}

/* Is this mapping a part of the Amiga's memory as the emulator maps it:
 * shared, from /dev/amithlon_ram, at the address equal to its offset? */
static int is_ram_mapping(long pid, const struct mapping *mapping)
{
    struct stat info;

    return mapping->permissions[3] == 's' && mapping->offset == mapping->start &&
           mapping_file(pid, mapping, &info) == 0 &&
           (info.st_mode & S_IFMT) == S_IFCHR && info.st_rdev == DEVICE_RAM;
}

/* May the low bank be mapped with MAP_FIXED at [start, end) in this task?
 * If nothing is there, and also if what is there is the Amiga's memory
 * itself at its own address: an Amiga reset does not end the emulator, the
 * restarted ROM adds the Amiga's memory again, and the emulator maps the
 * bank a second time on top of the first. The kernel replaces a mapping in
 * that case, and so does the redirected call. (Refusing it made the
 * emulator abort in the middle of every Amiga reset. Its parent process
 * then started a new one, which looked like a successful reset but was a
 * cold start: anything meant to survive a reset, such as the ROM update
 * that SetPatch loads and resets into, was lost.) Returns 1 if it may, 0 if
 * something else is in the way, -1 if that cannot be found out.
 */
static int low_bank_may_map(long pid, unsigned long start, unsigned long end, int identity)
{
    struct maps maps;
    struct mapping mapping;
    int more, allowed = 1;

    if (maps_open(&maps, pid) < 0)
        return -1;
    while ((more = maps_next(&maps, &mapping)) > 0) {
        if (!(mapping.start < end && mapping.end > start))
            continue;
        if (identity && is_ram_mapping(pid, &mapping))
            continue;
        allowed = 0;
        break;
    }
    maps_close(&maps);
    return more < 0 ? -1 : allowed;
}

static int inside(const struct old_mmap *request, __u32 start, __u32 end)
{
    return request->offset >= start && request->offset < end &&
           request->length <= end - request->offset;
}

/* Is this a mapping of the pool, which holds Amiga fast memory, as the
 * emulator makes it? AmigaOS loads x86 helper code into the pool (the
 * ".elf" halves of Amithlon's drivers) and the emulator calls that code
 * directly. The emulator maps the pool readable and writable only, and its
 * own startup code has switched off the old "readable implies executable"
 * behaviour: harmless on the kernel of 2001, which could not enforce it.
 * Such a mapping is made executable as well.
 */
static int is_pool_mapping(const struct old_mmap *request, int mode)
{
    return request->protection == (PROT_READ | PROT_WRITE) &&
           request->flags == (MAP_SHARED | MAP_FIXED) &&
           request->address == request->offset &&
           !(request->address & 4095) && !(request->length & 4095) && request->length &&
           inside(request, ram_layout.pool_start, ram_layout.pool_end) && mode == O_RDWR;
}

/* A mapping of /dev/mem. Returns 1 if the call was changed or answered
 * here, 0 if it is left as it is.
 */
static int memory_mmap(struct task *task, const struct old_mmap *request)
{
    int low_bank, window, pool, mode, redirect;
    __u32 protection = request->protection;
    long error;

    if (!fd_is_device(task->pid, request->fd, DEVICE_MEM))
        return 0;
    mode = fd_access_mode(task->pid, request->fd);
    low_bank = request->offset >= AMITHLON_LOW_BANK_START && request->offset < AMITHLON_LOW_BANK_END;
    window = request->offset >= AMITHLON_PCI_WINDOW_START && request->offset < AMITHLON_PCI_WINDOW_END;
    pool = is_pool_mapping(request, mode);
    redirect = low_bank || window ||
               (ram_layout.allocated && (request->offset < AMITHLON_FIXED_END ||
                                         inside(request, ram_layout.pool_start, ram_layout.pool_end)));
    if (pool) {
        print("supervisor: Amiga memory 0x%x..0x%x mapped executable\n",
              request->address, request->address + request->length);
        protection |= PROT_EXEC;
    }
    if (!redirect) {
        if (pool)
            call_replace(task, I386_MMAP2, request->address, request->length, protection,
                         request->flags, (unsigned long)request->fd, request->offset >> 12);
        return pool;
    }

    error = mmap_access_error(mode, request->protection);
    if (!error &&
        ((request->offset & 4095) || !request->length ||
         (request->protection & ~(__u32)(PROT_READ | PROT_WRITE | PROT_EXEC)) ||
         (request->flags != MAP_SHARED && request->flags != (MAP_SHARED | MAP_FIXED)) ||
         (low_bank && request->length > AMITHLON_LOW_BANK_END - request->offset) ||
         (window && request->length > AMITHLON_PCI_WINDOW_END - request->offset)))
        error = -EINVAL;
    if (!error && (request->flags & MAP_FIXED) && !mmap_fixed_range_valid(request))
        error = -EINVAL;
    if (!error && low_bank && (request->flags & MAP_FIXED)) {
        unsigned long size = ((unsigned long)request->length + 4095) & ~4095UL;
        int usable = low_bank_may_map(task->pid, request->address, request->address + size,
                                      request->address == request->offset);

        if (usable != 1)
            error = usable == 0 ? -EBUSY : -EIO;
    }
    if (error) {
        print("supervisor: refused a mapping of physical memory at 0x%x (error %ld)\n",
              request->offset, -error);
        call_cancel(task, error);
        return 1;
    }
    if (low_bank)
        print("supervisor: low memory 0x%x..0x%x mapped through /dev/amithlon_ram\n",
              request->offset, request->offset + request->length);
    else if (window)
        print("supervisor: the window for PCI cards, 0x%x..0x%x, mapped through /dev/amithlon_ram\n",
              request->offset, request->offset + request->length);
    call_replace(task, I386_MMAP2, request->address, request->length, protection,
                 request->flags, mode == O_RDONLY ? RAM_READ_FD : RAM_RDWR_FD,
                 request->offset >> 12);
    return 1;
}
