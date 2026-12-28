/* SPDX-License-Identifier: MIT */
/* amithlon-ppc: the PowerPC of Amithlon. A Linux program next to the
 * emulator, started by the supervisor, with a PPC CPU (ppc_cpu.c) that
 * runs the PPC code of Amiga programs on the Amiga's own memory.
 *
 * The memory: every shared mapping of the emulator below 4 GiB is mapped
 * again here, from /proc/<pid>/map_files, at amiga + its address; that is
 * the Amiga's memory (Amiga addresses are the emulator's addresses), the
 * video memory included. The PPC sees exactly what the 68k sees.
 *
 * The talk (include/amithlon_ppc.h): powerpc.library's native half,
 * ppc.elf, writes messages to the FIFO /run/amithlon-ppc; we answer by
 * writing to call blocks in Amiga memory and asking ppc.elf, through the
 * signal ring and signal 63, to Signal() the 68k task that waits.
 *
 * Tasks: one thread per PPC task. A 68k task's first RunPPC makes its
 * mirror task, which then runs all its RunPPCs, nested ones too; a
 * Run68K of the mirror goes back to that 68k task, which waits in RunPPC
 * and runs it. CreateTaskPPC makes independent tasks; their 68k calls go
 * to the library's own 68k process.
 *
 *     amithlon-ppc [-v]
 */
#define _GNU_SOURCE
#include <errno.h>
#include <dirent.h>
#include <fcntl.h>
#include <setjmp.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "../../include/amithlon_fb_abi.h"
#include "../../include/amithlon_ppc.h"
#include "../../include/amithlon_powerup.h"
#include "../../include/amithlon_w3dppc.h"
#include "ppc_daemon.h"
#include "ppc_kernel.h"

#define SPACE (1ull << 32)
#define MIRROR_STACK (256u << 10)
#define MAX_MIRRORS 48
#define SLICE (1u << 20)
#define EMULATOR_SIGNAL 63

uint8_t *amiga;
uint32_t control_address, library_base, sysbase, stubs, cpu_mhz;
static pid_t emulator;
static uint32_t server_block;
static int verbose;

static pthread_mutex_t big = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t ring_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t server_free = PTHREAD_COND_INITIALIZER;
static pthread_cond_t task_gone = PTHREAD_COND_INITIALIZER;
static int server_busy;
static struct task *tasks;
static unsigned int task_count;
static uint32_t next_id = 1;
static uint64_t uses;

static __thread int holding;
static __thread struct task *self;
static __thread sigjmp_buf *thread_top;
static __thread volatile int segv_hit;
static __thread volatile uint32_t segv_address;

void say(const char *format, ...)
{
    va_list list;
    char line[512];

    va_start(list, format);
    vsnprintf(line, sizeof(line), format, list);
    va_end(list);
    fprintf(stderr, "ppc: %s", line);
}

/* --- the lock ------------------------------------------------------------------- */

void lock(void)
{
    pthread_mutex_lock(&big);
    holding = 1;
}

void unlock(void)
{
    holding = 0;
    pthread_mutex_unlock(&big);
}

static _Noreturn void quit_now(void)
{
    if (holding)
        unlock();
    siglongjmp(*thread_top, 1);
}

void wait_on(pthread_cond_t *cond)
{
    pthread_cond_wait(cond, &big);
    if (self && self->quit)
        quit_now();
}

int wait_on_until(pthread_cond_t *cond, const struct timespec *deadline)
{
    int r = pthread_cond_timedwait(cond, &big, deadline);

    if (self && self->quit)
        quit_now();
    return r;
}

struct task *current_task(void)
{
    return self;
}

struct task *first_task(void)
{
    return tasks;
}

struct task *task_of_taskppc(uint32_t taskppc)
{
    for (struct task *t = tasks; t; t = t->next)
        if (t->taskppc == taskppc)
            return t;
    return 0;
}

struct task *task_by_name(const char *name)
{
    for (struct task *t = tasks; t; t = t->next) {
        const char *own = amiga_string(rd32(t->taskppc + 10));

        if (own && !strcmp(own, name))
            return t;
    }
    return 0;
}

struct task *task_by_id(uint32_t id)
{
    for (struct task *t = tasks; t; t = t->next)
        if (t->id == id)
            return t;
    return 0;
}

/* --- the emulator's memory ---------------------------------------------------- */

/* Maps the emulator's shared mappings. "fresh": forget the old ones first
 * (a new emulator); otherwise only what is new is added. */
/* What the emulator's memory mappings give us to read, for the trace */
#define MAX_RANGES 64
static struct range {
    uint32_t start, end;        /* end: the last byte */
} ranges[MAX_RANGES];
static unsigned int range_count;

#ifdef PPC_HOST
/* tests/ppc_host: the harness is the emulator. Its 68k memory is "amiga"
 * already, from 0x1000 to ppc_host_memory_end; its Signal ring is drained
 * by ppc_host_kick's caller. */
extern uint32_t ppc_host_memory_end;
void ppc_host_kick(void);

static void kick_emulator(void)
{
    ppc_host_kick();
}

static int map_emulator(int fresh)
{
    (void)fresh;
    ranges[0].start = 0x1000;
    ranges[0].end = ppc_host_memory_end - 1;
    range_count = 1;
    return amiga ? 0 : -1;
}
#else
static void kick_emulator(void)
{
    kill(emulator, EMULATOR_SIGNAL);
}

/* PPC code of 1998 reads the Amiga's chip registers now and then, as it
 * could over the bus of a PPC card: GLSokoban reads JOY0DAT (0xdff00c).
 * Amithlon has no chipset, and the emulator has no memory there; pages of
 * idle hardware stand in, private to this process: the custom chips read
 * 0 (no mouse movement) except POTINP (0xdff016, buttons not pressed), the
 * CIAs read 0xff (their buttons are active low). What is written stays
 * there and does nothing. */
/* The byte-swapping window of the graphics cards of PPC Amigas
 * (CyberVision PPC, BVision): through it, PPC code wrote pixels of a
 * little-endian ("PC") screen in its own byte order, and programs of the
 * time count on it: MKD DeathTrial and Wipeout 2097 write big-endian
 * pixels into screens of R5G5B5PC and R5G6B5PC. Here the PPC's loads and
 * stores in video memory are swapped every 16 bits (ppc_cpu.h) while the
 * screen shown has 16-bit pixels in the PC's order; the 68k and the
 * emulator's drawing see memory as it is. amithlon.ppc_swap=0: never. */
static int swap_wanted = 1;
static uint32_t vram_start, vram_size;
static int vram_fd = -1;        /* the emulator's /dev/amithlon_fb, from map_files */
static uint32_t swap_size_now;

static void swap_update(struct ppc_cpu *cpu)
{
    static struct timespec last;
    static int told;
    struct timespec now;

    clock_gettime(CLOCK_MONOTONIC_COARSE, &now);
    if ((now.tv_sec - last.tv_sec) * 1000000000L + (now.tv_nsec - last.tv_nsec) < 20000000L)
        goto set;
    last = now;
    if (!swap_wanted || vram_fd < 0) {
        if (!told++)
            say(swap_wanted ? "no video memory among the emulator's mappings: it is never swapped for the PPC\n"
                            : "amithlon.ppc_swap=0: video memory is never swapped for the PPC\n");
    } else {
        struct amithlon_fb_mode mode;
        uint32_t size = 0;
        int got = ioctl(vram_fd, AMITHLON_FB_GET_MODE, &mode);

        if (got && errno != ENODATA && !told++)
            say("AMITHLON_FB_GET_MODE: %s\n", strerror(errno));
        if (got == 0 && mode.bpp == 16 &&
            (mode.format == AMITHLON_FORMAT_USUAL || mode.format == AMITHLON_FORMAT_R5G6B5PC ||
             mode.format == AMITHLON_FORMAT_R5G5B5PC))
            size = vram_size;
        if (size != __atomic_load_n(&swap_size_now, __ATOMIC_RELAXED)) {
            __atomic_store_n(&swap_size_now, size, __ATOMIC_RELAXED);
            say("video memory 0x%08x..0x%08x %s\n", vram_start, vram_start + vram_size - 1,
                size ? "swapped for the PPC, as by a card's window (a 16-bit PC screen)" : "as it is");
        }
    }
set:
    cpu->swap_start = vram_start;
    cpu->swap_size = __atomic_load_n(&swap_size_now, __ATOMIC_RELAXED);
}

static void chip_registers(void)
{
    static const struct {
        uint32_t start, size;
        int fill;
    } pages[] = {{0xbfd000, 0x2000, 0xff}, {0xdff000, 0x1000, 0}};

    for (unsigned int i = 0; i < sizeof(pages) / sizeof(pages[0]); ++i) {
        uint8_t *at = mmap(amiga + pages[i].start, pages[i].size, PROT_READ | PROT_WRITE,
                           MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);

        if (at == MAP_FAILED) {
            say("no stand-in for the chip registers at 0x%06x: %s\n", pages[i].start, strerror(errno));
            continue;
        }
        memset(at, pages[i].fill, pages[i].size);
        if (pages[i].start == 0xdff000)
            at[0x16] = at[0x17] = 0xff;     /* POTINP */
    }
}

static int map_emulator(int fresh)
{
    char path[64], line[512];
    FILE *maps;
    unsigned int count = 0;
    uint64_t bytes = 0;

    if (!amiga) {
        amiga = mmap(0, SPACE, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        if (amiga == MAP_FAILED) {
            amiga = 0;
            say("no room for 4 GiB of Amiga addresses\n");
            return -1;
        }
    } else if (fresh) {
        mmap(amiga, SPACE, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED, -1, 0);
    }
    snprintf(path, sizeof(path), "/proc/%d/maps", (int)emulator);
    maps = fopen(path, "r");
    if (!maps) {
        say("%s: %s\n", path, strerror(errno));
        return -1;
    }
    while (fgets(line, sizeof(line), maps)) {
        unsigned long start, end, offset;
        char perms[8], file[256] = "";
        int fd, prot;
        void *at;

        if (sscanf(line, "%lx-%lx %7s %lx %*s %*s %255[^\n]", &start, &end, perms, &offset, file) < 4)
            continue;
        if (perms[3] != 's' || end > SPACE || start >= end)
            continue;
        snprintf(path, sizeof(path), "/proc/%d/map_files/%lx-%lx", (int)emulator, start, end);
        prot = (perms[0] == 'r' ? PROT_READ : 0) | (perms[1] == 'w' ? PROT_WRITE : 0);
        fd = open(path, perms[1] == 'w' ? O_RDWR : O_RDONLY);
        if (fd < 0) {
            say("%s (%s): %s\n", path, file, strerror(errno));
            continue;
        }
        at = mmap(amiga + start, end - start, prot, MAP_SHARED | MAP_FIXED, fd, (off_t)offset);
        /* video memory: the emulator's mapping of /dev/amithlon_fb (the largest); the file
         * is kept, for AMITHLON_FB_GET_MODE */
        if (at != MAP_FAILED && strstr(file, "/dev/amithlon_fb") && end - start > vram_size) {
            vram_start = (uint32_t)start;
            vram_size = (uint32_t)(end - start);
            if (vram_fd >= 0)
                close(vram_fd);
            vram_fd = fd;
        } else {
            close(fd);
        }
        if (at == MAP_FAILED) {
            say("0x%08lx-0x%08lx (%s) cannot be mapped: %s\n", start, end, file, strerror(errno));
            continue;
        }
        if (verbose)
            say("mapped 0x%08lx-0x%08lx %s %s\n", start, end, perms, file);
        if (count < MAX_RANGES && (prot & PROT_READ)) {
            ranges[count].start = (uint32_t)start;
            ranges[count].end = (uint32_t)(end - 1);
        }
        ++count;
        bytes += end - start;
    }
    fclose(maps);
    chip_registers();
    range_count = count < MAX_RANGES ? count : MAX_RANGES;
    if (fresh)
        say("the emulator (%d): %u mappings, %llu MiB of Amiga memory\n", (int)emulator, count,
            (unsigned long long)(bytes >> 20));
    return count ? 0 : -1;
}
#endif

/* A fault in the Amiga's range: the instruction fails (ppc_run returns
 * PPC_FAULT), and the caller looks for new mappings once. */
static void segv(int number, siginfo_t *info, void *context)
{
    uint8_t *a = info->si_addr;

    (void)context;
    if (amiga && a >= amiga && a < amiga + SPACE && self) {
        segv_hit = 1;
        segv_address = (uint32_t)(a - amiga);
        if (holding) {
            holding = 0;
            pthread_mutex_unlock(&big);
        }
        ppc_fault_now();
    }
    signal(number, SIG_DFL);
}

/* --- the pool: memory for our own structures ------------------------------------ */

#define POOL_EXTENTS 4096
static struct extent {
    uint32_t start, size;
} pool_extents[POOL_EXTENTS];
static unsigned int pool_count;

static void pool_init(uint32_t start, uint32_t size)
{
    uint32_t aligned = (start + 31) & ~31u;

    pool_count = 0;
    if (size > aligned - start + 64) {
        pool_extents[0].start = aligned;
        pool_extents[0].size = (size - (aligned - start)) & ~31u;
        pool_count = 1;
    }
}

/* A 32-byte header before each block holds its size. */
uint32_t pool_alloc(uint32_t size)
{
    uint32_t need = ((size + 31) & ~31u) + 32;

    for (unsigned int i = 0; i < pool_count; ++i) {
        if (pool_extents[i].size >= need) {
            uint32_t block = pool_extents[i].start;

            pool_extents[i].start += need;
            pool_extents[i].size -= need;
            if (!pool_extents[i].size) {
                memmove(&pool_extents[i], &pool_extents[i + 1], (pool_count - i - 1) * sizeof(*pool_extents));
                --pool_count;
            }
            wr32(block, need);
            memset(amiga + block + 32, 0, need - 32);
            return block + 32;
        }
    }
    say("the pool is full (%u bytes wanted)\n", size);
    return 0;
}

void pool_free(uint32_t address)
{
    uint32_t block, size;
    unsigned int i;

    if (!address)
        return;
    block = address - 32;
    size = rd32(block);
    for (i = 0; i < pool_count && pool_extents[i].start < block; ++i)
        ;
    if (i > 0 && pool_extents[i - 1].start + pool_extents[i - 1].size == block) {
        pool_extents[i - 1].size += size;
        if (i < pool_count && block + size == pool_extents[i].start) {
            pool_extents[i - 1].size += pool_extents[i].size;
            memmove(&pool_extents[i], &pool_extents[i + 1], (pool_count - i - 1) * sizeof(*pool_extents));
            --pool_count;
        }
        return;
    }
    if (i < pool_count && block + size == pool_extents[i].start) {
        pool_extents[i].start = block;
        pool_extents[i].size += size;
        return;
    }
    if (pool_count == POOL_EXTENTS) {
        say("the pool's list is full: 0x%08x is lost\n", address);
        return;
    }
    memmove(&pool_extents[i + 1], &pool_extents[i], (pool_count - i) * sizeof(*pool_extents));
    pool_extents[i].start = block;
    pool_extents[i].size = size;
    ++pool_count;
}

/* --- the 68k ----------------------------------------------------------------------- */

void signal_68k(uint32_t task, uint32_t mask)
{
    struct amithlon_ppc_control *c;
    uint32_t head;

    if (!control_address || !task)
        return;
    c = (struct amithlon_ppc_control *)(void *)(amiga + control_address);
    pthread_mutex_lock(&ring_lock);
    head = c->ring_head;
    while (head - __atomic_load_n(&c->ring_tail, __ATOMIC_ACQUIRE) >= AMITHLON_PPC_RING) {
        kick_emulator();
        usleep(1000);
        if (!control_address) {
            pthread_mutex_unlock(&ring_lock);
            return;
        }
    }
    c->ring[head % AMITHLON_PPC_RING].task = task;
    c->ring[head % AMITHLON_PPC_RING].mask = mask;
    __atomic_store_n(&c->ring_head, head + 1, __ATOMIC_RELEASE);
    pthread_mutex_unlock(&ring_lock);
    kick_emulator();
}

/* For the watch: every process of the emulator's name, as the kernel sees
 * it: its state, the signals pending and blocked, where it sleeps and the
 * system call it is in. */
static void emulator_state(void)
{
    char path[300], name[32], line[160], comm[32] = "";
    FILE *f;
    DIR *d;
    struct dirent *e;

    snprintf(path, sizeof(path), "/proc/%d/comm", (int)emulator);
    if (!(f = fopen(path, "r")))
        return;
    if (!fgets(comm, sizeof(comm), f))
        comm[0] = 0;
    fclose(f);
    if (!(d = opendir("/proc")))
        return;
    while ((e = readdir(d))) {
        char state = '?', wchan[48] = "", call[48] = "", masks[4][24] = {"", "", "", ""};

        if (e->d_name[0] < '0' || e->d_name[0] > '9')
            continue;
        snprintf(path, sizeof(path), "/proc/%s/comm", e->d_name);
        if (!(f = fopen(path, "r")))
            continue;
        if (!fgets(name, sizeof(name), f) || strcmp(name, comm)) {
            fclose(f);
            continue;
        }
        fclose(f);
        snprintf(path, sizeof(path), "/proc/%s/status", e->d_name);
        if ((f = fopen(path, "r"))) {
            while (fgets(line, sizeof(line), f)) {
                static const char *const keys[4] = {"SigPnd:", "ShdPnd:", "SigBlk:", "SigCgt:"};

                if (!strncmp(line, "State:", 6))
                    state = line[7];
                for (int k = 0; k < 4; ++k)
                    if (!strncmp(line, keys[k], strlen(keys[k])))
                        sscanf(line + strlen(keys[k]), "%23s", masks[k]);
            }
            fclose(f);
        }
        snprintf(path, sizeof(path), "/proc/%s/wchan", e->d_name);
        if ((f = fopen(path, "r"))) {
            if (!fgets(wchan, sizeof(wchan), f))
                wchan[0] = 0;
            fclose(f);
        }
        snprintf(path, sizeof(path), "/proc/%s/syscall", e->d_name);
        if ((f = fopen(path, "r"))) {
            if (!fgets(call, sizeof(call), f))
                call[0] = 0;
            call[strcspn(call, "\n")] = 0;
            fclose(f);
        }
        say("watch: emulator process %s: %c pending %s shared %s blocked %s caught %s, in %s, call %s\n",
            e->d_name, state, masks[0], masks[1], masks[2], masks[3], wchan[0] ? wchan : "-", call);
    }
    closedir(d);
    {
        static const char *const names[] = {"timer_deadline", "events_disabled", "events_skipping",
                                            "events_delivered", "events_dropped"};
        char line[256] = "", value[32];
        uint32_t lo, hi;

        for (unsigned int k = 0; k < sizeof(names) / sizeof(names[0]); ++k) {
            char path[96];
            FILE *f;

            snprintf(path, sizeof(path), "/sys/module/amithlon_compat/parameters/%s", names[k]);
            value[0] = 0;
            if ((f = fopen(path, "r"))) {
                if (fgets(value, sizeof(value), f))
                    value[strcspn(value, "\n")] = 0;
                fclose(f);
            }
            snprintf(line + strlen(line), sizeof(line) - strlen(line), " %s %s", names[k],
                     value[0] ? value : "?");
        }
#if defined(__x86_64__) || defined(__i386__)
        __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
#else
        lo = hi = 0;    /* tests/ppc_host on another machine */
#endif
        say("watch: timer:%s; counter now %llu\n", line, (unsigned long long)hi << 32 | lo);
    }
}

/* The emulator can miss a signal 63 that comes while it is running the
 * hook (it seems to clear its flag after the hook): an entry then waits in
 * the ring for the next signal, and a 68k task that waits for it hangs.
 * This thread sends the signal again when the ring has not moved for
 * 20 ms. */
static void *ring_watch(void *unused)
{
    uint32_t last_tail = 0;
    int stuck = 0;
    unsigned int ticks = 0;

    (void)unused;
    for (;;) {
        usleep(20000);
        if (tracing && ++ticks % 1500 == 0 && __atomic_load_n(&control_address, __ATOMIC_ACQUIRE)) {
            /* every 30 s: what the 68k tasks we mirror are doing (exec's
             * struct Task: tc_State 15, tc_SigWait 22, tc_SigRecvd 26,
             * tc_SPReg 54) */
            lock();
            for (struct task *t = tasks; t; t = t->next)
                if (t->mirror) {
                    uint32_t m = t->mirror, sp = rd32(m + 54);

                    say("watch: 68k task %08x (%s) state %u wait %08x got %08x sp %08x\n", m,
                        amiga_string(rd32(m + 10)) ? amiga_string(rd32(m + 10)) : "?", rd8(m + 15), rd32(m + 22),
                        rd32(m + 26), sp);
                    for (uint32_t i = 0; sp > 0x1000 && sp < 0xfffff000u && i < 128; i += 32)
                        say("watch:   %08x %08x %08x %08x %08x %08x %08x %08x\n", rd32(sp + i), rd32(sp + i + 4),
                            rd32(sp + i + 8), rd32(sp + i + 12), rd32(sp + i + 16), rd32(sp + i + 20),
                            rd32(sp + i + 24), rd32(sp + i + 28));
                }
            {
                /* every waiting task: what it waits for, and for a process
                 * the messages waiting at its pr_MsgPort (offset 92) */
                uint32_t sysbase = rd32(__atomic_load_n(&control_address, __ATOMIC_ACQUIRE) +
                                        offsetof(struct amithlon_ppc_control, sysbase));
                uint32_t n = rd32(sysbase + 0x1a4);     /* ExecBase TaskWait */
                uint32_t me = rd32(sysbase + 0x114);    /* ThisTask */

                /* IDNestCnt 0x126, TDNestCnt 0x127: >= 0 is Disable()d,
                 * Forbid()den; then the ready tasks (TaskReady 0x196) */
                say("watch: running %08x %s, IDNestCnt %d TDNestCnt %d\n", me,
                    me && amiga_string(rd32(me + 10)) ? amiga_string(rd32(me + 10)) : "?",
                    (int8_t)rd8(sysbase + 0x126), (int8_t)rd8(sysbase + 0x127));
                for (uint32_t r = rd32(sysbase + 0x196), k = 0; r && rd32(r) && k < 64; r = rd32(r), ++k)
                    say("watch: ready: %08x %-24s pri %d sp %08x pc? %08x\n", r,
                        amiga_string(rd32(r + 10)) ? amiga_string(rd32(r + 10)) : "?", (int8_t)rd8(r + 9),
                        rd32(r + 54), rd32(rd32(r + 54)));
                for (int k = 0; n && rd32(n) && k < 64; n = rd32(n), ++k) {
                    uint32_t queued = 0;

                    if (rd8(n + 8) == 13)                /* NT_PROCESS */
                        for (uint32_t msg = rd32(n + 92 + 20); msg && rd32(msg) && queued < 99; msg = rd32(msg))
                            ++queued;
                    say("watch: waiting: %08x %-24s pri %d wait %08x got %08x queued %u\n", n,
                        amiga_string(rd32(n + 10)) ? amiga_string(rd32(n + 10)) : "?", (int8_t)rd8(n + 9),
                        rd32(n + 22), rd32(n + 26), queued);
                    if (rd8(n + 8) == 13 && rd32(n + 22) == 0x100 && !queued) {
                        /* a packet it waits for: a StandardPacket on its stack,
                         * whose dp_Link (at +20) points at its message */
                        uint32_t sp = rd32(n + 54);

                        for (uint32_t at = sp; sp > 0x1000 && at < sp + 4096; at += 2)
                            if (rd32(at) == at - 20) {
                                uint32_t msg = at - 20;

                                say("watch:   packet at %08x: reply port %08x type %d res1 %08x args %08x %08x %08x\n",
                                    msg, rd32(at + 4), (int32_t)rd32(at + 8), rd32(at + 12), rd32(at + 20),
                                    rd32(at + 24), rd32(at + 28));
                            }
                    }
                }
            }
            unlock();
            emulator_state();
        }
        uint32_t area = __atomic_load_n(&control_address, __ATOMIC_ACQUIRE);

        if (area && emulator) {
            struct amithlon_ppc_control *c = (struct amithlon_ppc_control *)(void *)(amiga + area);
            uint32_t tail = __atomic_load_n(&c->ring_tail, __ATOMIC_ACQUIRE);
            uint32_t head = __atomic_load_n(&c->ring_head, __ATOMIC_ACQUIRE);

            if (head != tail && tail == last_tail) {
                if (++stuck == 1 && tracing)
                    say("the ring waits (%u entries): signal 63 again\n", head - tail);
                kick_emulator();
            } else {
                stuck = 0;
            }
            last_tail = tail;
        }
    }
    return 0;
}

static void enqueue(struct task *t, uint32_t type, uint32_t block)
{
    if (t->queued + 2 > sizeof(t->queue) / sizeof(t->queue[0])) {
        say("task %u: too many messages\n", t->id);
        return;
    }
    t->queue[t->queued++] = type;
    t->queue[t->queued++] = block;
    pthread_cond_signal(&t->wake);
}

static void dequeue(struct task *t, uint32_t *type, uint32_t *block)
{
    *type = t->queue[0];
    *block = t->queue[1];
    t->queued -= 2;
    memmove(t->queue, t->queue + 2, t->queued * sizeof(t->queue[0]));
}

static void serve_run(struct task *t, uint32_t block);

/* Until the reply to "block" is there; RunPPCs that the 68k makes while
 * it serves us run on the way. With the lock held. */
static void serve_until_reply(struct task *t, uint32_t block)
{
    for (;;) {
        uint32_t type, which;

        while (!t->queued)
            wait_on(&t->wake);
        dequeue(t, &type, &which);
        if (type == AMITHLON_PPC_REPLY && which == block)
            return;
        if (type == AMITHLON_PPC_RUN) {
            unlock();
            serve_run(t, which);
            lock();
            continue;
        }
        say("task %u: a message %u for 0x%08x that it does not wait for\n", t->id, type, which);
    }
}

int tracing;
static int use_jit = 1;

/* For the trace: the text at a, if a points at a printable string of 2 to
 * 40 characters in memory the emulator's mappings gave us. */
static const char *text_at(uint32_t a, char *out, size_t size)
{
    char buffer[48];
    unsigned int r;
    size_t i;

    out[0] = 0;
    for (r = 0; r < range_count; ++r)
        if (a >= ranges[r].start && a <= ranges[r].end && ranges[r].end - a >= sizeof(buffer))
            break;
    if (a < 0x1000 || r == range_count)
        return out;
    memcpy(buffer, amiga + a, sizeof(buffer) - 1);
    buffer[sizeof(buffer) - 1] = 0;
    for (i = 0; buffer[i] && i < 40; ++i)
        if ((unsigned char)buffer[i] < 32 || (unsigned char)buffer[i] > 126)
            return out;
    if (i < 1 || buffer[i])
        return out;
    snprintf(out, size, " \"%s\"", buffer);
    return out;
}

/* --- the pixel format a PPC card's swapping window shows -----------------------------
 *
 * While the screen shown is 16 bits in PC byte order, PPC accesses to video
 * memory are swapped, as through the byte-swapping window of a CyberVision
 * PPC or BVision. Through such a window the PPC saw big-endian pixels, so a
 * PPC program that asks cybergraphics.library for a bitmap's pixel format
 * (LockBitMapTagList's LBMI_PIXFMT, GetCyberMapAttr's CYBRMATTR_PIXFMT) is
 * told the big-endian one when the bitmap lies in video memory: Glare reads
 * it and writes the pixels in that order, which the window then swaps
 * again otherwise. Programs that write big-endian pixels without asking
 * (MKD DeathTrial, wipEout 2097) are not affected. */
#define CGX_LOCKBITMAPTAGLIST (-168)
#define CGX_GETCYBERMAPATTR (-96)
#define CYBRMATTR_PIXFMT 0x80000004u
#define LBMI_PIXFMT 0x84001004u
#define LBMI_BASEADDRESS 0x84001007u

static uint32_t big_endian_pixfmt(uint32_t pixfmt)
{
    switch (pixfmt) {
    case 3: return 1;   /* PIXFMT_RGB15PC -> PIXFMT_RGB15 */
    case 4: return 2;   /* BGR15PC -> BGR15 */
    case 7: return 5;   /* RGB16PC -> RGB16 */
    case 8: return 6;   /* BGR16PC -> BGR16 */
    default: return pixfmt;
    }
}

#ifdef PPC_HOST
static uint32_t swap_size_now, vram_start;    /* no video memory under ppc_host: never swapped */
#endif

static int in_swapped_memory(uint32_t address)
{
    uint32_t size = __atomic_load_n(&swap_size_now, __ATOMIC_RELAXED);

    return size && address - vram_start < size;
}

/* Which of the two calls args is, if the base is cybergraphics.library. */
static int cgx_format_call(uint32_t args)
{
    int32_t offset = (int32_t)rd32(args + PPC_ARGS_OFFSET);
    const char *library;

    if ((offset != CGX_LOCKBITMAPTAGLIST && offset != CGX_GETCYBERMAPATTR) ||
        !__atomic_load_n(&swap_size_now, __ATOMIC_RELAXED))
        return 0;
    library = amiga_string(rd32(rd32(args + PPC_ARGS_CODE) + 10));
    if (!library || strcmp(library, "cybergraphics.library"))
        return 0;
    if (offset == CGX_GETCYBERMAPATTR && rd32(args + PPC_ARGS_REGS) != CYBRMATTR_PIXFMT)
        return 0;
    return offset;
}

/* After the call: the big-endian format, for a bitmap in video memory. */
static void cgx_format_fix(struct task *t, int call, uint32_t args, uint32_t bitmap, uint32_t tags)
{
    static int told;
    uint32_t base = bitmap ? rd32(bitmap + 8) : 0;   /* Planes[0]: an RTG bitmap's memory */

    if (call == CGX_GETCYBERMAPATTR) {
        uint32_t pixfmt = rd32(args + PPC_ARGS_REGS), now = big_endian_pixfmt(pixfmt);

        if (now != pixfmt && in_swapped_memory(base)) {
            wr32(args + PPC_ARGS_REGS, now);
            if (!told++)
                say("task %u: GetCyberMapAttr(PIXFMT) %u is %u through the swapping window\n", t->id, pixfmt, now);
        }
        return;
    }
    if (!rd32(args + PPC_ARGS_REGS))
        return;                 /* no lock */
    {
        uint32_t format_at = 0, tag = tags;

        for (int n = 0; tag && n < 64; ++n, tag += 8) {
            uint32_t id = rd32(tag), data = rd32(tag + 4);

            if (id == 0)        /* TAG_DONE */
                break;
            if (id == 2) {      /* TAG_MORE */
                tag = data - 8;
                continue;
            }
            if (id == 3) {      /* TAG_SKIP */
                tag += 8 * data;
                continue;
            }
            if (id == LBMI_PIXFMT)
                format_at = data;
            else if (id == LBMI_BASEADDRESS && data)
                base = rd32(data);
        }
        if (format_at && in_swapped_memory(base)) {
            uint32_t pixfmt = rd32(format_at), now = big_endian_pixfmt(pixfmt);

            if (now != pixfmt) {
                wr32(format_at, now);
                if (!told++)
                    say("task %u: LockBitMap's LBMI_PIXFMT %u is %u through the swapping window\n", t->id, pixfmt,
                        now);
            }
        }
    }
}

/* --- bitmap locks as CyberGraphX had them ----------------------------------------
 *
 * Two differences of Picasso96's LockBitMapTagList from CyberGraphX's, for
 * calls from the PPC (Universe's PowerUp demo has both):
 * - Picasso96 counts locks of a bitmap, and the bitmap stays locked until
 *   each has its UnLockBitMap; CyberGraphX did not count them. Universe
 *   locks its screen's bitmap twice and unlocks it once, and FreeBitMap
 *   then waits for ever. Here a second lock of a bitmap the PPC holds is
 *   passed on (it fills in the tags) and undone at once, and an unlock of a
 *   handle the PPC does not hold is not passed on.
 * - While any bitmap is locked, Picasso96's ScrollVPort waits, also in the
 *   task that holds the lock; with CyberGraphX it returned. Universe
 *   double-buffers with ScrollVPort with its screen's bitmap locked. Here
 *   the PPC's locks are given up over the calls that move or change what a
 *   screen shows (board_call) and taken again after; the PPC keeps using
 *   the handle it was given, and its unlock is passed on with the new one.
 */
#define CGX_UNLOCKBITMAP (-174)
#define CGX_UNLOCKBITMAPTAGLIST (-180)
static struct held_lock {
    uint32_t handle;    /* as the PPC knows it; 0: a free slot */
    uint32_t real;      /* as Picasso96 knows it now */
    uint32_t bitmap, base;
} held_locks[32];
static __thread int lock_bookkeeping_off;
static uint32_t tag_done;      /* an empty tag list in Amiga memory */

static const char *call_library(uint32_t args)
{
    return amiga_string(rd32(rd32(args + PPC_ARGS_CODE) + 10));
}

static int cgx_lock_call(uint32_t args)
{
    int32_t offset = (int32_t)rd32(args + PPC_ARGS_OFFSET);
    const char *library;

    if (lock_bookkeeping_off || (offset != CGX_LOCKBITMAPTAGLIST && offset != CGX_UNLOCKBITMAP &&
                                 offset != CGX_UNLOCKBITMAPTAGLIST))
        return 0;
    library = call_library(args);
    return library && !strcmp(library, "cybergraphics.library") ? offset : 0;
}

/* graphics.library's ScrollVPort and ChangeVPBitMap, intuition.library's
 * CloseScreen, MoveScreen, ScreenToBack, ScreenToFront, ScreenDepth and
 * ScreenPosition */
static int board_call(uint32_t args)
{
    static const int32_t graphics[] = {-588, -636}, intuition[] = {-66, -162, -246, -252, -786, -792};
    int32_t offset = (int32_t)rd32(args + PPC_ARGS_OFFSET);
    const char *library;
    int any = 0;

    for (unsigned int i = 0; i < sizeof(held_locks) / sizeof(held_locks[0]); ++i)
        any |= held_locks[i].handle != 0;
    if (lock_bookkeeping_off || !any || !(library = call_library(args)))
        return 0;
    if (!strcmp(library, "graphics.library")) {
        for (unsigned int i = 0; i < sizeof(graphics) / sizeof(graphics[0]); ++i)
            if (offset == graphics[i])
                return 1;
    } else if (!strcmp(library, "intuition.library")) {
        for (unsigned int i = 0; i < sizeof(intuition) / sizeof(intuition[0]); ++i)
            if (offset == intuition[i])
                return 1;
    }
    return 0;
}

/* The slot of the handle the PPC was given, or -1. Under lock(). */
static int held_slot(uint32_t handle)
{
    for (unsigned int i = 0; handle && i < sizeof(held_locks) / sizeof(held_locks[0]); ++i)
        if (held_locks[i].handle == handle)
            return (int)i;
    return -1;
}

/* Give up the PPC's locks (again: 0) or take them again (1), in task t. */
static void relock_all(struct task *t, int again)
{
    for (unsigned int i = 0; i < sizeof(held_locks) / sizeof(held_locks[0]); ++i) {
        uint32_t regs[15] = {0};
        struct held_lock h;

        lock();
        h = held_locks[i];
        unlock();
        if (!h.handle)
            continue;
        lock_bookkeeping_off = 1;
        if (!again) {
            regs[8] = h.real;           /* a0 */
            function_68k(t, h.base, CGX_UNLOCKBITMAP, 0, regs);
        } else {
            regs[8] = h.bitmap;         /* a0 */
            regs[9] = tag_done;         /* a1 */
            h.real = function_68k(t, h.base, CGX_LOCKBITMAPTAGLIST, 0, regs);
            if (!h.real)
                say("task %u: the bitmap %08x could not be locked again\n", t->id, h.bitmap);
            lock();
            if (held_locks[i].handle == h.handle)
                held_locks[i].real = h.real;
            if (!h.real)
                held_locks[i].handle = 0;
            unlock();
        }
        lock_bookkeeping_off = 0;
    }
}

uint32_t call_68k(struct task *t, uint32_t kind, uint32_t args, uint32_t a, uint32_t b)
{
    uint32_t block, result, before;
    int server = 0, cgx_call = kind == AMITHLON_PPC_RUN68K ? cgx_format_call(args) : 0,
        lock_call = kind == AMITHLON_PPC_RUN68K ? cgx_lock_call(args) : 0, nested_lock = 0,
        board = kind == AMITHLON_PPC_RUN68K ? board_call(args) : 0;
    uint32_t nested_real = 0,
             lock_bitmap = lock_call ? rd32(args + PPC_ARGS_REGS + 32) : 0;  /* a0, before the call changes it */
    /* LockBitMapTagList (bitmap a0, tags a1), GetCyberMapAttr (bitmap a0, attribute d0) */
    uint32_t cgx_bitmap = cgx_call ? rd32(args + PPC_ARGS_REGS + 32) : 0,
             cgx_tags = cgx_call ? rd32(args + PPC_ARGS_REGS + 36) : 0;

    if (lock_call == CGX_UNLOCKBITMAP || lock_call == CGX_UNLOCKBITMAPTAGLIST) {
        uint32_t handle = rd32(args + PPC_ARGS_REGS + 32);     /* a0 */
        int slot;

        lock();
        slot = held_slot(handle);
        if (slot >= 0) {
            wr32(args + PPC_ARGS_REGS + 32, held_locks[slot].real);
            held_locks[slot].handle = 0;
        }
        unlock();
        if (slot < 0) {
            if (tracing)
                say("task %u: UnLockBitMap(%08x): not locked by the PPC, not passed on\n", t->id, handle);
            return 0;
        }
    }

    if (board) {
        static int told;

        if (!tag_done) {
            lock();
            if (!tag_done && (tag_done = pool_alloc(8)))
                wr32(tag_done, 0);
            unlock();
        }
        if (!told++)
            say("task %u: %s LVO %d with bitmaps locked: the locks are given up over it, as CyberGraphX "
                "needed\n", t->id, call_library(args), (int32_t)rd32(args + PPC_ARGS_OFFSET));
        relock_all(t, 0);
    }

    /* graphics.library's AllocBitMap (-918) from the PPC: bits 16-23 of its
     * flags (d3) mean nothing in any graphics.library (the top byte is the
     * pixel format of BMF_SPECIALFMT). CyberGraphX ignored them; Picasso96
     * refuses the bitmap. Universe's PowerUp demo passes 0x00050017 and
     * quits when it gets no bitmap. They are cleared. */
    if (kind == AMITHLON_PPC_RUN68K && (int32_t)rd32(args + PPC_ARGS_OFFSET) == -918 &&
        (rd32(args + PPC_ARGS_REGS + 12) & 0x00ff0000u)) {
        const char *library = amiga_string(rd32(rd32(args + PPC_ARGS_CODE) + 10));
        static int told;

        if (library && !strcmp(library, "graphics.library")) {
            uint32_t flags = rd32(args + PPC_ARGS_REGS + 12);

            if (!told++)
                say("task %u: AllocBitMap with flags %08x: bits 16-23 cleared, as CyberGraphX ignored them\n",
                    t->id, flags);
            wr32(args + PPC_ARGS_REGS + 12, flags & 0xff00ffffu);
        }
    }

    if (tracing && kind == AMITHLON_PPC_RUN68K) {
        char s1[56], s2[56], s3[56];
        uint32_t d1 = rd32(args + PPC_ARGS_REGS + 4), a0 = rd32(args + PPC_ARGS_REGS + 32),
                 a1 = rd32(args + PPC_ARGS_REGS + 36);

        say("task %u: 68k 0x%08x %d d0 %08x d1 %08x%s d2 %08x d3 %08x a0 %08x%s a1 %08x%s\n", t->id,
            rd32(args + PPC_ARGS_CODE), (int32_t)rd32(args + PPC_ARGS_OFFSET), rd32(args + PPC_ARGS_REGS), d1,
            text_at(d1, s1, sizeof(s1)), rd32(args + PPC_ARGS_REGS + 8), rd32(args + PPC_ARGS_REGS + 12),
            a0, text_at(a0, s2, sizeof(s2)), a1, text_at(a1, s3, sizeof(s3)));
    }

    lock();
    if (t->block) {
        block = t->block;
    } else {
        while (server_busy)
            wait_on(&server_free);
        server_busy = 1;
        server = 1;
        block = server_block;
    }
    if (!block) {
        unlock();
        return 0;
    }
    wr32(block + offsetof(struct amithlon_ppc_call, kind), kind);
    wr32(block + offsetof(struct amithlon_ppc_call, call), args);
    wr32(block + offsetof(struct amithlon_ppc_call, a), a);
    wr32(block + offsetof(struct amithlon_ppc_call, b), b);
    wr32(block + offsetof(struct amithlon_ppc_call, result), 0);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    wr32(block + offsetof(struct amithlon_ppc_call, state), AMITHLON_PPC_CALL68K);
    before = t->waiting;
    t->waiting = block;
    unlock();
    signal_68k(rd32(block + offsetof(struct amithlon_ppc_call, task)),
               rd32(block + offsetof(struct amithlon_ppc_call, mask)));
    lock();
    serve_until_reply(t, block);
    t->waiting = before;
    result = rd32(block + offsetof(struct amithlon_ppc_call, result));
    if (cgx_call)
        cgx_format_fix(t, cgx_call, args, cgx_bitmap, cgx_tags);
    if (lock_call == CGX_LOCKBITMAPTAGLIST && rd32(args + PPC_ARGS_REGS)) {
        uint32_t handle = rd32(args + PPC_ARGS_REGS), bitmap = lock_bitmap;
        int slot = -1;

        for (unsigned int i = 0; i < sizeof(held_locks) / sizeof(held_locks[0]); ++i)
            if (held_locks[i].handle && held_locks[i].bitmap == bitmap)
                slot = (int)i;
        if (slot >= 0) {
            /* the PPC gets the handle it has; Picasso96's new one is undone below */
            nested_lock = 1;
            nested_real = handle;
            wr32(args + PPC_ARGS_REGS, held_locks[slot].handle);
            if (result == handle)
                result = held_locks[slot].handle;
        } else {
            for (unsigned int i = 0; i < sizeof(held_locks) / sizeof(held_locks[0]); ++i)
                if (!held_locks[i].handle) {
                    held_locks[i] = (struct held_lock){handle, handle, bitmap, rd32(args + PPC_ARGS_CODE)};
                    break;
                }
        }
    }
    if (tracing && kind == AMITHLON_PPC_RUN68K)
        say("task %u: 68k returns d0 %08x\n", t->id, rd32(args + PPC_ARGS_REGS));
    if (server) {
        server_busy = 0;
        pthread_cond_broadcast(&server_free);
    } else {
        wr32(block + offsetof(struct amithlon_ppc_call, state), AMITHLON_PPC_RUNNING);
    }
    unlock();
    if (nested_lock) {
        /* locked already: Picasso96 counted it, CyberGraphX did not */
        uint32_t regs[15] = {0};
        static int told;

        regs[8] = nested_real;  /* a0: the handle */
        if (!told++)
            say("task %u: LockBitMap of a bitmap the PPC has locked: undone at once (CyberGraphX did not count "
                "locks)\n", t->id);
        lock_bookkeeping_off = 1;
        function_68k(t, rd32(args + PPC_ARGS_CODE), CGX_UNLOCKBITMAP, 0, regs);
        lock_bookkeeping_off = 0;
    }
    if (board)
        relock_all(t, 1);
    return result;
}

/* --- running PPC code --------------------------------------------------------------- */

static int native(struct ppc_cpu *cpu, uint32_t number)
{
    if (number == NATIVE_RETURN)
        return STOP_RETURN;
    if (number == NATIVE_EXIT)
        return STOP_EXIT;
    if (number >= AMITHLON_POWERUP_NATIVE && number <= AMITHLON_POWERUP_UNKNOWN) {
        if (tracing) {
            struct task *t = cpu->user;
            uint32_t r3 = cpu->gpr[3], r4 = cpu->gpr[4], r5 = cpu->gpr[5];
            int r = powerup_call(cpu, number - AMITHLON_POWERUP_NATIVE);

            say("task %u: PowerUp call %u (r3 %08x r4 %08x r5 %08x) = %08x\n", t->id,
                number - AMITHLON_POWERUP_NATIVE, r3, r4, r5, cpu->gpr[3]);
            return r;
        }
        return powerup_call(cpu, number - AMITHLON_POWERUP_NATIVE);
    }
    if (number >= AMITHLON_W3DPPC_NATIVE && number < AMITHLON_W3DPPC_NATIVE + 0x1000)
        return w3dppc_call(cpu, number - AMITHLON_W3DPPC_NATIVE);
    if (tracing) {
        struct task *t = cpu->user;
        uint32_t r3 = cpu->gpr[3];
        int r = warpos_call(cpu, number);

        say("task %u: WarpOS LVO %d (r3 %08x r4 %08x r5 %08x r6 %08x) = %08x\n", t->id, -300 - 6 * (int)number, r3,
            cpu->gpr[4], cpu->gpr[5], cpu->gpr[6], cpu->gpr[3]);
        return r;
    }
    return warpos_call(cpu, number);
}

static void crash(struct task *t, enum ppc_stop why)
{
    static const char *const names[] = {"limit", "native", "sc", "an unknown instruction", "a trap",
                                         "a bad address"};
    struct ppc_cpu *c = &t->cpu;

    say("task %u (%s) stopped: %s at 0x%08x (instruction 0x%08x)", t->id,
        amiga_string(rd32(t->taskppc + 10)) ? amiga_string(rd32(t->taskppc + 10)) : "?",
        why < sizeof(names) / sizeof(names[0]) ? names[why] : "?", c->pc,
        c->pc < SPACE - 4 ? rd32(c->pc) : 0);
    if (why == PPC_FAULT && segv_hit)
        fprintf(stderr, ", address 0x%08x", segv_address);
    fprintf(stderr, "\n");
    for (int i = 0; i < 32; i += 8)
        say("r%-2d %08x %08x %08x %08x %08x %08x %08x %08x\n", i, c->gpr[i], c->gpr[i + 1], c->gpr[i + 2],
            c->gpr[i + 3], c->gpr[i + 4], c->gpr[i + 5], c->gpr[i + 6], c->gpr[i + 7]);
    say("lr %08x ctr %08x cr %08x xer %08x\n", c->lr, c->ctr, c->cr, c->xer);
    /* for ppc.library's exception hooks (PowerUp's EXCEPTION_* numbers) */
    lock();
    if (!t->crashed)
        t->crashed = malloc(sizeof(*t->crashed));
    if (t->crashed) {
        *t->crashed = *c;
        t->crash_address = why == PPC_FAULT ? segv_address : 0;
        t->crash_type = why == PPC_FAULT ? (segv_address == c->pc ? 4 : 3)     /* IACCESS, DACCESS */
                        : why == PPC_SYSCALL ? 12 : 7;                          /* SYSTEMCALL, PROGRAM */
    }
    unlock();
}

int exception_message(uint32_t mirror, uint32_t buffer)
{
    struct task *t;
    const struct ppc_cpu *c;

    for (t = first_task(); t && !(t->mirror == mirror && t->crashed); t = t->next)
        ;
    if (!t || !buffer)
        return 0;
    c = t->crashed;
    for (uint32_t i = 0; i < AMITHLON_EXCEPTION_BYTES; i += 4)
        wr32(buffer + i, 0);
    /* PowerUp's struct ExceptionMsg: the 68k compiler aligns its doubles to 2 */
    wr32(buffer + 0, 1);                        /* Version */
    wr32(buffer + 4, t->crash_type);            /* Type */
    for (int i = 0; i < 32; ++i) {
        wr32(buffer + 8 + 4 * i, c->gpr[i]);
        wr32(buffer + 136 + 8 * i, (uint32_t)(c->fpr[i] >> 32));
        wr32(buffer + 140 + 8 * i, (uint32_t)c->fpr[i]);
    }
    for (int i = 0; i < 16; ++i)
        wr32(buffer + 392 + 4 * i, c->sr[i]);
    wr32(buffer + 456, c->cr);
    wr32(buffer + 464, c->fpscr);               /* FPSCR, a double: its low word */
    wr32(buffer + 468, c->xer);
    wr32(buffer + 472, c->lr);
    wr32(buffer + 476, c->ctr);
    wr32(buffer + 480, c->pvr);
    wr32(buffer + 556, t->crash_address);       /* DAR */
    wr32(buffer + 564, c->pc);                  /* SRR0 */
    wr32(buffer + 568, c->msr);                 /* SRR1 */
    wr32(buffer + 632, c->msr);                 /* MSR (version 1) */
    free(t->crashed);
    t->crashed = 0;
    return 1;
}

/* Runs until the stop "want"; 0 then, -1 if the code crashed. */
static int run_until(struct task *t, int want)
{
    uint32_t fault_pc = 0;
    int retried = 0;

    for (;;) {
        enum ppc_stop why;

        segv_hit = 0;
#ifndef PPC_HOST
        swap_update(&t->cpu);
#endif
        why = ppc_run(&t->cpu, SLICE);
        if (t->quit)
            quit_now();
        if (why == PPC_LIMIT)
            continue;
        if (why == PPC_NATIVE && t->cpu.stop_value == want)
            return 0;
        if (why == PPC_NATIVE && t->cpu.stop_value == STOP_EXIT)
            task_exit_self();
        if (why == PPC_FAULT && segv_hit && !(retried && fault_pc == t->cpu.pc)) {
            /* Perhaps memory the emulator has mapped since. */
            retried = 1;
            fault_pc = t->cpu.pc;
            lock();
            map_emulator(0);
            unlock();
            continue;
        }
        crash(t, why);
        return -1;
    }
}

uint32_t call_ppc(struct task *t, uint32_t address, uint32_t r3, uint32_t r4, uint32_t r5, uint32_t r6)
{
    struct ppc_cpu *saved = malloc(sizeof(*saved));
    uint32_t sp, result;

    if (!saved)
        return 0;
    *saved = t->cpu;
    sp = (t->cpu.gpr[1] - 256) & ~15u;
    wr32(sp, t->cpu.gpr[1]);
    t->cpu.gpr[1] = sp;
    t->cpu.gpr[3] = r3;
    t->cpu.gpr[4] = r4;
    t->cpu.gpr[5] = r5;
    t->cpu.gpr[6] = r6;
    t->cpu.lr = stubs;
    t->cpu.pc = address;
    result = run_until(t, STOP_RETURN) ? 0 : t->cpu.gpr[3];
    t->cpu = *saved;
    free(saved);
    return result;
}

/* The register mapping of RunPPC (powerpc.library's autodoc): index in
 * PP_REGS (d0-d7, a0-a6) to PPC register. */
static const int ppc_register[15] = {3, 4, 22, 23, 24, 25, 26, 27, 5, 6, 28, 29, 2, 30, 31};
static const int ppc_register_linear[15] = {3, 4, 5, 6, 7, 8, 9, 10, -1, -1, 28, 29, 2, 30, 31};

static void serve_run(struct task *t, uint32_t block)
{
    uint32_t old_startup[4], old_port;
    int old_want_port;
    uint32_t args = rd32(block + offsetof(struct amithlon_ppc_call, args));
    uint32_t flags = rd32(args + PPC_ARGS_FLAGS);
    uint32_t code = rd32(args + PPC_ARGS_CODE), offset = rd32(args + PPC_ARGS_OFFSET);
    uint32_t stack_from = rd32(args + PPC_ARGS_STACKPTR), stack_bytes = rd32(args + PPC_ARGS_STACKSIZE);
    const int *map = flags & PPF_LINEAR ? ppc_register_linear : ppc_register;
    struct ppc_cpu *saved = 0;
    uint32_t outer_block = t->block, sp, status = PPERR_SUCCESS;

    lock();
    t->depth++;
    t->block = block;
    t->last_used = ++uses;
    unlock();
    wr32(block + offsetof(struct amithlon_ppc_call, ppc_task), t->taskppc);
    wr32(block + offsetof(struct amithlon_ppc_call, state), AMITHLON_PPC_RUNNING);

    if (t->depth > 1) {
        saved = malloc(sizeof(*saved));
        if (saved)
            *saved = t->cpu;
        sp = t->cpu.gpr[1] - 512;
    } else {
        sp = t->stack + t->stack_size;
    }
    if (stack_bytes > 0x10000)
        stack_bytes = 0x10000;
    sp = (sp - 24 - ((stack_bytes + 15) & ~15u) - 64) & ~15u;
    for (int i = 0; i < 32; ++i)
        t->cpu.gpr[i] = 0;
    wr32(sp, 0);
    if (stack_bytes && stack_from)
        memmove(amiga + sp + 24, amiga + stack_from, stack_bytes);
    t->cpu.gpr[1] = sp;
    for (int i = 0; i < 15; ++i)
        if (map[i] >= 0)
            t->cpu.gpr[map[i]] = rd32(args + PPC_ARGS_REGS + 4 * (uint32_t)i);
    for (int i = 0; i < 8; ++i) {
        uint64_t bits = (uint64_t)rd32(args + PPC_ARGS_FREGS + 8 * (uint32_t)i) << 32 |
                        rd32(args + PPC_ARGS_FREGS + 8 * (uint32_t)i + 4);

        t->cpu.fpr[1 + i] = bits;
    }
    if ((flags & (PPF_LINEAR | AMITHLON_PPF_R13)) == (PPF_LINEAR | AMITHLON_PPF_R13))
        t->cpu.gpr[13] = rd32(args + PPC_ARGS_REGS + 32);
    memcpy(old_startup, t->startup, sizeof(old_startup));
    old_want_port = t->want_port;
    old_port = t->msgport;
    if (flags & AMITHLON_PPF_MSGPORT) {
        t->want_port = 1;
        t->msgport = 0;
    }
    if (flags & AMITHLON_PPF_STARTUP)
        for (int i = 0; i < 4; ++i)
            t->startup[i] = rd32(args + PPC_ARGS_REGS + 36 + 4 * (uint32_t)i);
    t->cpu.gpr[0] = 0x57415250;     /* "WARP", as WarpOS passes it */
    t->cpu.lr = stubs;
    t->cpu.pc = offset ? rd32(code + offset + 2) : code;
    if (verbose || tracing)
        say("task %u: RunPPC 0x%08x, flags %x, r3 %08x r4 %08x\n", t->id, t->cpu.pc, flags, t->cpu.gpr[3],
            t->cpu.gpr[4]);

    if (run_until(t, STOP_RETURN))
        status = PPERR_MISCERR;
    memcpy(t->startup, old_startup, sizeof(old_startup));
    if (flags & AMITHLON_PPF_MSGPORT) {
        if (t->msgport) {
            lock();
            powerup_delete_port(t->msgport);
            unlock();
        }
        t->want_port = old_want_port;
        t->msgport = old_port;
    }
    if (tracing)
        say("task %u: RunPPC returns r3 %08x (status %u)\n", t->id, t->cpu.gpr[3], status);
    for (int i = 0; i < 15; ++i)
        if (map[i] >= 0)
            wr32(args + PPC_ARGS_REGS + 4 * (uint32_t)i, t->cpu.gpr[map[i]]);
    if (flags & PPF_LINEAR)
        for (int i = 2; i < 8; ++i)
            wr32(args + PPC_ARGS_REGS + 4 * (uint32_t)i, t->cpu.gpr[3 + i]);
    for (int i = 0; i < 8; ++i) {
        wr32(args + PPC_ARGS_FREGS + 8 * (uint32_t)i, (uint32_t)(t->cpu.fpr[1 + i] >> 32));
        wr32(args + PPC_ARGS_FREGS + 8 * (uint32_t)i + 4, (uint32_t)t->cpu.fpr[1 + i]);
    }
    if (saved) {
        t->cpu = *saved;
        free(saved);
    }
    lock();
    t->depth--;
    t->block = outer_block;
    unlock();
    wr32(block + offsetof(struct amithlon_ppc_call, status), status);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    /* From here on the block is the 68k's again, possibly gone. */
    {
        uint32_t task = rd32(block + offsetof(struct amithlon_ppc_call, task));
        uint32_t mask = rd32(block + offsetof(struct amithlon_ppc_call, mask));

        wr32(block + offsetof(struct amithlon_ppc_call, state), AMITHLON_PPC_DONE);
        signal_68k(task, mask);
    }
}

/* --- tasks ------------------------------------------------------------------------- */

static void task_unlink(struct task *t)
{
    for (struct task **p = &tasks; *p; p = &(*p)->next)
        if (*p == t) {
            *p = t->next;
            break;
        }
    --task_count;
    pthread_cond_broadcast(&task_gone);
}

/* The thread's end: with the lock not held. */
static void task_finish(struct task *t)
{
    lock();
    task_unlink(t);
    if (!t->quit) {
        warpos_task_gone(t);
        pool_free(t->stack);
        pool_free(t->taskppc);
    }
    unlock();
    pthread_cond_destroy(&t->wake);
    free(t->crashed);
    free(t);
}

_Noreturn void task_exit_self(void)
{
    if (!holding)
        lock();
    self->quit = self->quit ? self->quit : 2;
    quit_now();
}

static void *mirror_main(void *p)
{
    struct task *t = p;
    sigjmp_buf top;

    self = t;
    thread_top = &top;
    if (sigsetjmp(top, 0) == 0) {
        lock();
        for (;;) {
            uint32_t type, block;

            while (!t->queued)
                wait_on(&t->wake);
            dequeue(t, &type, &block);
            if (type != AMITHLON_PPC_RUN) {
                say("task %u: message %u for 0x%08x out of turn\n", t->id, type, block);
                continue;
            }
            unlock();
            serve_run(t, block);
            lock();
        }
    }
    if (t->quit == 2)
        t->quit = 0;    /* its own end, not a reset: free what it had */
    task_finish(t);
    return 0;
}

static void *independent_main(void *p)
{
    struct task *t = p;
    sigjmp_buf top;

    self = t;
    thread_top = &top;
    if (sigsetjmp(top, 0) == 0) {
        if (run_until(t, STOP_EXIT) == 0 && t->exit_code) {
            t->cpu.gpr[2] = t->exit_r2;
            t->cpu.lr = stubs + 8;
            t->cpu.pc = t->exit_code;
            run_until(t, STOP_EXIT);
        }
        t->quit = 2;
    }
    if (t->quit == 2)
        t->quit = 0;
    task_finish(t);
    return 0;
}

static struct task *task_new(const char *name, uint32_t stack_size, int priority)
{
    struct task *t = calloc(1, sizeof(*t));

    if (!t)
        return 0;
    t->stack_size = (stack_size + 31) & ~31u;
    t->stack = pool_alloc(t->stack_size);
    t->taskppc = pool_alloc(256 + TASK_NAME);
    if (!t->stack || !t->taskppc) {
        pool_free(t->stack);
        pool_free(t->taskppc);
        free(t);
        return 0;
    }
    t->id = next_id++;
    t->priority = priority;
    t->allocated = 0xffff;      /* exec's: the low 16 are the system's */
    pthread_cond_init(&t->wake, 0);
    ppc_reset(&t->cpu, amiga, SPACE);
    t->cpu.native = native;
    t->cpu.user = t;
#ifdef PPC_JIT
    if (use_jit && ppc_jit_enable(&t->cpu))
        say("no JIT for task %u: interpreted\n", t->id);
#endif
    warpos_init_taskppc(t, name);
    return t;
}

static int task_start(struct task *t, void *(*main_function)(void *))
{
    pthread_attr_t attributes;
    int r;

    pthread_attr_init(&attributes);
    pthread_attr_setdetachstate(&attributes, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&attributes, 8u << 20);
    t->next = tasks;
    tasks = t;
    ++task_count;
    r = pthread_create(&t->thread, &attributes, main_function, t);
    pthread_attr_destroy(&attributes);
    if (r) {
        task_unlink(t);
        pool_free(t->stack);
        pool_free(t->taskppc);
        free(t);
        return -1;
    }
    return 0;
}

/* Forgets the oldest idle mirror tasks past MAX_MIRRORS: nothing tells us
 * that a 68k task has ended. */
static void trim_mirrors(void)
{
    unsigned int mirrors = 0;
    struct task *oldest = 0;

    for (struct task *t = tasks; t; t = t->next)
        if (t->mirror) {
            ++mirrors;
            if (!t->depth && !t->queued && !t->quit && (!oldest || t->last_used < oldest->last_used))
                oldest = t;
        }
    if (mirrors >= MAX_MIRRORS && oldest) {
        oldest->quit = 2;
        pthread_cond_signal(&oldest->wake);
    }
}

static struct task *mirror_of(uint32_t task68k)
{
    struct task *t;
    char name[TASK_NAME];
    const char *own;

    for (t = tasks; t; t = t->next)
        if (t->mirror == task68k && !t->quit)
            return t;
    trim_mirrors();
    own = task68k ? amiga_string(rd32(task68k + 10)) : 0;
    snprintf(name, sizeof(name), "%s", own ? own : "68k task");
    t = task_new(name, MIRROR_STACK, (int8_t)rd8(task68k + 9));
    if (!t)
        return 0;
    t->mirror = task68k;
    if (task_start(t, mirror_main))
        return 0;
    if (verbose)
        say("task %u: the mirror of 68k task 0x%08x \"%s\"\n", t->id, task68k, name);
    return t;
}

struct task *task_create(const char *name, uint32_t code, uint32_t stack_size, const uint32_t r[11],
                         int priority)
{
    struct task *t = task_new(name, stack_size < 16384 ? 16384 : stack_size, priority);
    uint32_t sp;

    if (!t)
        return 0;
    t->independent = 1;
    sp = (t->stack + t->stack_size - 64) & ~15u;
    wr32(sp, 0);
    t->cpu.gpr[1] = sp;
    for (int i = 2; i <= 10; ++i)
        t->cpu.gpr[i] = r[i];
    t->exit_r2 = r[2];
    t->cpu.lr = stubs + 8;
    t->cpu.pc = code;
    if (task_start(t, independent_main))
        return 0;
    return t;
}

void task_remove(struct task *t)
{
    t->quit = 2;
    pthread_cond_broadcast(&t->wake);
}

/* Stops every task; for a reset or a new emulator. With the lock held. */
static void stop_all(void)
{
    struct timespec deadline;

    for (struct task *t = tasks; t; t = t->next) {
        t->quit = 1;
        pthread_cond_broadcast(&t->wake);
    }
    warpos_reset();
    server_busy = 0;
    pthread_cond_broadcast(&server_free);
    clock_gettime(CLOCK_REALTIME, &deadline);
    deadline.tv_sec += 3;
    while (tasks)
        if (pthread_cond_timedwait(&task_gone, &big, &deadline)) {
            say("%u tasks do not stop\n", task_count);
            break;
        }
}

/* --- messages ------------------------------------------------------------------------ */

static void hello(uint32_t area, pid_t pid)
{
    uint32_t pool, pool_size;

    stop_all();
    control_address = 0;
    emulator = pid;
    if (map_emulator(1))
        return;
    if (rd32(area) != AMITHLON_PPC_MAGIC || rd32(area + 4) != AMITHLON_PPC_VERSION) {
        say("no control area at 0x%08x\n", area);
        return;
    }
    library_base = rd32(area + offsetof(struct amithlon_ppc_control, library));
    sysbase = rd32(area + offsetof(struct amithlon_ppc_control, sysbase));
    pool = rd32(area + offsetof(struct amithlon_ppc_control, pool));
    pool_size = rd32(area + offsetof(struct amithlon_ppc_control, pool_size));
    server_block = rd32(area + offsetof(struct amithlon_ppc_control, server));
    cpu_mhz = rd32(area + offsetof(struct amithlon_ppc_control, cpu_mhz));
    if (!cpu_mhz)
        cpu_mhz = 233;
    pool_init(pool, pool_size);
    stubs = pool_alloc(32);
    if (!stubs) {
        say("no pool\n");
        return;
    }
    wr32(stubs, PPC_NATIVE_CALL(NATIVE_RETURN));
    wr32(stubs + 4, 0x4e800020);
    wr32(stubs + 8, PPC_NATIVE_CALL(NATIVE_EXIT));
    wr32(stubs + 12, 0x4e800020);
    wr32(area + offsetof(struct amithlon_ppc_control, trace), tracing ? 1 : 0);
    control_address = area;
    say("powerpc.library at 0x%08x, pool of %u KiB at 0x%08x\n", library_base, pool_size >> 10, pool);
}

static void message(const struct amithlon_ppc_message *m)
{
    struct task *t;

    lock();
    switch (m->type) {
    case AMITHLON_PPC_HELLO:
        hello(m->a, (pid_t)m->b);
        break;
    case AMITHLON_PPC_RUN:
        if (!control_address)
            break;
        t = mirror_of(rd32(m->a + offsetof(struct amithlon_ppc_call, task)));
        if (!t) {
            say("no task for the RunPPC of 0x%08x\n", rd32(m->a + offsetof(struct amithlon_ppc_call, task)));
            wr32(m->a + offsetof(struct amithlon_ppc_call, status), PPERR_MISCERR);
            wr32(m->a + offsetof(struct amithlon_ppc_call, state), AMITHLON_PPC_DONE);
            unlock();
            signal_68k(rd32(m->a + offsetof(struct amithlon_ppc_call, task)),
                       rd32(m->a + offsetof(struct amithlon_ppc_call, mask)));
            return;
        }
        /* the 68k may have loaded the code it runs: no old translations */
        ppc_jit_flush();
        enqueue(t, AMITHLON_PPC_RUN, m->a);
        break;
    case AMITHLON_PPC_REPLY:
        for (t = tasks; t; t = t->next)
            if (t->waiting == m->a) {
                enqueue(t, AMITHLON_PPC_REPLY, m->a);
                break;
            }
        if (!t)
            say("a reply for 0x%08x, which no task waits for\n", m->a);
        break;
    case AMITHLON_PPC_BYE:
        stop_all();
        control_address = 0;
        say("the Amiga has let go\n");
        break;
    case AMITHLON_PPC_SIGNAL:
        /* a TaskPPC, or a 68k task whose mirror it is (ppc.library's PPCSignalTask) */
        t = task_of_taskppc(m->a);
        for (struct task *u = tasks; !t && u; u = u->next)
            if (u->mirror == m->a)
                t = u;
        if (t) {
            t->signals |= m->b;
            pthread_cond_broadcast(&t->wake);
        }
        break;
    case AMITHLON_PPC_PUTMSG:
    case AMITHLON_PPC_XREPLY:
        if (control_address)
            warpos_put_from_68k(m->a, m->b, m->type == AMITHLON_PPC_XREPLY);
        break;
    case AMITHLON_PPC_KERNEL:
        if (control_address)
            powerup_from_68k(m->a);
        break;
    default:
        say("unknown message %u\n", m->type);
        break;
    }
    unlock();
}

#ifdef PPC_HOST
/* tests/ppc_host: the messages come from the harness through "fifo" (a pipe) */
int ppc_daemon_main(int fifo, int trace, int jit)
{
    struct sigaction action;

    tracing = trace;
    use_jit = jit;
#else
int main(int argc, char **argv)
{
    struct sigaction action;
    int fifo;

    for (int i = 1; i < argc; ++i)
        if (!strcmp(argv[i], "-v"))
            verbose = 1;
    {
        /* amithlon.ppc_trace on the kernel's command line: every 68k call */
        char line[1024] = "";
        FILE *cmdline = fopen("/proc/cmdline", "r");

        if (cmdline) {
            if (!fgets(line, sizeof(line), cmdline))
                line[0] = 0;
            fclose(cmdline);
        }
        tracing = strstr(line, "amithlon.ppc_trace") != 0;
        /* amithlon.ppc_nojit: interpreted only */
        use_jit = !strstr(line, "amithlon.ppc_nojit");
        swap_wanted = !strstr(line, "amithlon.ppc_swap=0");
    }
#endif
    setvbuf(stderr, 0, _IOLBF, 0);
    {
        pthread_t watch;

        if (pthread_create(&watch, 0, ring_watch, 0) == 0)
            pthread_detach(watch);
    }
    memset(&action, 0, sizeof(action));
    action.sa_sigaction = segv;
    action.sa_flags = SA_SIGINFO | SA_NODEFER;
    sigaction(SIGSEGV, &action, 0);
    sigaction(SIGBUS, &action, 0);
    signal(SIGPIPE, SIG_IGN);

#ifndef PPC_HOST
    mkdir("/run", 0755);
    unlink(AMITHLON_PPC_FIFO);
    if (mkfifo(AMITHLON_PPC_FIFO, 0600)) {
        say("%s: %s\n", AMITHLON_PPC_FIFO, strerror(errno));
        return 1;
    }
    /* Read and write: the FIFO never sees its last writer go. */
    fifo = open(AMITHLON_PPC_FIFO, O_RDWR | O_CLOEXEC);
    if (fifo < 0) {
        say("%s: %s\n", AMITHLON_PPC_FIFO, strerror(errno));
        return 1;
    }
    say("a PowerPC 604e for the Amiga, waiting at %s\n", AMITHLON_PPC_FIFO);
#endif
    for (;;) {
        struct amithlon_ppc_message m;
        ssize_t n = read(fifo, &m, sizeof(m));

        if (n == sizeof(m))
            message(&m);
        else if (n < 0 && errno != EINTR)
            break;
    }
    return 1;
}
