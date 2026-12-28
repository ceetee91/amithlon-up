/* SPDX-License-Identifier: MIT */
/* ppc_host: the libraries' loading, utility.library, the Amithlon glue for
 * powerpc.library, amithlon-ppc in a thread, and main. */
#define _GNU_SOURCE
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "host.h"
#include "../../include/amithlon_ppc.h"
#include "m68k.h"

int ppc_daemon_main(int fifo, int trace, int jit);
void dos_assign(const char *assignment);
void dos_set_console(int in_fd, int out_fd, int in_interactive, int out_interactive);

/* --- OpenLibrary ------------------------------------------------------------------ */

static const char *file_part(const char *name)
{
    const char *p = strrchr(name, '/');

    if (!p)
        p = strrchr(name, ':');
    return p ? p + 1 : name;
}

static uint32_t find_library(const char *name)
{
    uint32_t found;

    sched_lock();
    found = hl_find_name(sysbase_address + 378, name);
    if (!found)
        found = hl_find_name(sysbase_address + 350, name);
    sched_unlock();
    return found;
}

static uint32_t find_romtag(uint32_t seglist)
{
    for (uint32_t seg = seglist; seg; seg = rd32(baddr(seg))) {
        uint32_t start = baddr(seg) + 4, end = baddr(seg) - 4 + rd32(baddr(seg) - 4);

        for (uint32_t a = start; a + 26 <= end; a += 2)
            if (rd16(a) == 0x4afc && rd32(a + 2) == a)
                return a;
    }
    return 0;
}

static uint32_t stub_library(const char *name)
{
    char fd[64];
    size_t n = strlen(name);

    if (n < 9 || strcmp(name + n - 8, ".library") || n - 8 >= sizeof(fd))
        return 0;
    memcpy(fd, name, n - 8);
    fd[n - 8] = 0;
    for (const struct fd_function *f = fd_functions; f->library; ++f)
        if (!strcmp(f->library, fd)) {
            host_log("%s: none here; every call to it will say so\n", name);
            return c_library(name, f->library, 40, 512, 0);
        }
    return 0;
}

uint32_t library_open(const char *name, uint32_t version)
{
    const char *base = file_part(name);
    uint32_t library = find_library(base);
    struct regs r = {{0}};

    if (!library) {
        char path[PATH_MAX];
        const char *tries[] = {"%s", "LIBS:%s", "PROGDIR:libs/%s", "PROGDIR:%s"};

        for (unsigned int i = 0; !library && i < sizeof(tries) / sizeof(tries[0]); ++i) {
            uint32_t seglist, romtag;

            if (i == 0 && !strchr(name, ':') && !strchr(name, '/'))
                continue;
            snprintf(path, sizeof(path), tries[i], i ? base : name);
            seglist = dos_load_seg(path);
            if (!seglist)
                continue;
            romtag = find_romtag(seglist);
            if (!romtag) {
                host_log("%s: no romtag in it\n", path);
                dos_unload_seg(seglist);
                continue;
            }
            library = exec_init_resident(romtag, seglist);
            if (host_trace)
                host_log("%s loaded from %s: 0x%08x\n", base, path, library);
        }
        dos_set_ioerr(0);
    }
    if (!library)
        library = stub_library(base);
    if (!library) {
        if (host_trace)
            host_log("OpenLibrary(\"%s\", %u): not there\n", name, version);
        return 0;
    }
    if (rd16(library + LIB_VERSION) < version) {
        host_log("OpenLibrary(\"%s\", %u): only version %u\n", name, version, rd16(library + LIB_VERSION));
        return 0;
    }
    r.d[0] = version;
    r.a[6] = library;
    return call68k(library - 6, &r);
}

void library_close(uint32_t base)
{
    struct regs r = {{0}};

    if (!base)
        return;
    r.a[6] = base;
    call68k(base - 12, &r);
}

/* --- utility.library -------------------------------------------------------------- */

static uint32_t next_tag(uint32_t *at)
{
    while (*at) {
        uint32_t t = rd32(*at), d = rd32(*at + 4);

        switch (t) {
        case 0: *at = 0; return 0;
        case 1: *at += 8; continue;
        case 2: *at = d; continue;
        case 3: *at += 8 * (d + 1); continue;
        }
        {
            uint32_t item = *at;

            *at += 8;
            return item;
        }
    }
    return 0;
}

static uint32_t find_tag(uint32_t tag, uint32_t list)
{
    uint32_t at = list, item;

    while ((item = next_tag(&at)))
        if (rd32(item) == tag)
            return item;
    return 0;
}

static uint32_t GetTagData(struct regs *r, struct trap *t)
{
    uint32_t item = find_tag(r->d[0], r->a[0]);

    return item ? rd32(item + 4) : r->d[1];
}

static uint32_t FindTagItem(struct regs *r, struct trap *t) { return find_tag(r->d[0], r->a[0]); }

static uint32_t NextTagItem(struct regs *r, struct trap *t)
{
    uint32_t at = rd32(r->a[0]), item = next_tag(&at);

    wr32(r->a[0], at);
    return item;
}

static uint32_t CallHookPkt(struct regs *r, struct trap *t)
{
    struct regs q = {{0}};

    q.a[0] = r->a[0];
    q.a[1] = r->a[1];
    q.a[2] = r->a[2];
    q.a[6] = rd32(r->a[0] + 16);
    return call68k(rd32(r->a[0] + 8), &q);
}

static uint32_t SMult32(struct regs *r, struct trap *t) { return (uint32_t)((int32_t)r->d[0] * (int32_t)r->d[1]); }
static uint32_t UMult32(struct regs *r, struct trap *t) { return r->d[0] * r->d[1]; }

static uint32_t SDivMod32(struct regs *r, struct trap *t)
{
    int32_t a = (int32_t)r->d[0], b = (int32_t)r->d[1];

    if (!b)
        return 0;
    r->d[1] = (uint32_t)(a % b);
    return (uint32_t)(a / b);
}

static uint32_t UDivMod32(struct regs *r, struct trap *t)
{
    if (!r->d[1])
        return 0;
    {
        uint32_t q = r->d[0] / r->d[1];

        r->d[1] = r->d[0] % r->d[1];
        return q;
    }
}

static uint32_t SMult64(struct regs *r, struct trap *t)
{
    int64_t v = (int64_t)(int32_t)r->d[0] * (int32_t)r->d[1];

    r->d[1] = (uint32_t)v;
    return (uint32_t)((uint64_t)v >> 32);
}

static uint32_t UMult64(struct regs *r, struct trap *t)
{
    uint64_t v = (uint64_t)r->d[0] * r->d[1];

    r->d[1] = (uint32_t)v;
    return (uint32_t)(v >> 32);
}

static uint32_t Stricmp(struct regs *r, struct trap *t)
{
    return (uint32_t)strcasecmp((char *)amiga + r->a[0], (char *)amiga + r->a[1]);
}

static uint32_t Strnicmp(struct regs *r, struct trap *t)
{
    return (uint32_t)strncasecmp((char *)amiga + r->a[0], (char *)amiga + r->a[1], r->d[0]);
}

static uint32_t ToUpper(struct regs *r, struct trap *t) { return (uint32_t)toupper((int)(r->d[0] & 0xff)); }
static uint32_t ToLower(struct regs *r, struct trap *t) { return (uint32_t)tolower((int)(r->d[0] & 0xff)); }

static const struct c_function utility_functions[] = {
    {"GetTagData", GetTagData}, {"FindTagItem", FindTagItem}, {"NextTagItem", NextTagItem},
    {"CallHookPkt", CallHookPkt}, {"SMult32", SMult32}, {"UMult32", UMult32}, {"SDivMod32", SDivMod32},
    {"UDivMod32", UDivMod32}, {"SMult64", SMult64}, {"UMult64", UMult64}, {"Stricmp", Stricmp},
    {"Strnicmp", Strnicmp}, {"ToUpper", ToUpper}, {"ToLower", ToLower},
    {0, 0},
};

void misc_init(void)
{
    uint32_t utility = c_library("utility.library", "utility", 40, LIB_SIZE, utility_functions);

    wr32(dosbase_address + 34 + 4 * 7, utility);    /* dl_UtilityBase */
}

/* --- the Amithlon glue -------------------------------------------------------------------- */

static int message_pipe[2] = {-1, -1};
static int daemon_trace, daemon_jit;
static uint32_t control_area;
static pthread_mutex_t kick_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t kick_cond = PTHREAD_COND_INITIALIZER;
static int kicked;
#define FAKE_ELF 0x0000ee00u

static void *daemon_thread(void *unused)
{
    ppc_daemon_main(message_pipe[0], daemon_trace, daemon_jit);
    return 0;
}

static void send_message(uint32_t type, uint32_t a, uint32_t b)
{
    struct amithlon_ppc_message m = {type, a, b, 0};

    if (write(message_pipe[1], &m, sizeof(m)) != sizeof(m))
        host_fail("the message pipe: %s\n", strerror(errno));
}

void ppc_host_kick(void)
{
    pthread_mutex_lock(&kick_lock);
    kicked = 1;
    pthread_cond_signal(&kick_cond);
    pthread_mutex_unlock(&kick_lock);
}

/* as ppc_native.c's drain: the daemon's Signal requests */
static void *drain_thread(void *unused)
{
    for (;;) {
        struct timespec until;

        pthread_mutex_lock(&kick_lock);
        clock_gettime(CLOCK_REALTIME, &until);
        until.tv_nsec += 50 * 1000000;
        if (until.tv_nsec >= 1000000000) {
            until.tv_sec += 1;
            until.tv_nsec -= 1000000000;
        }
        while (!kicked)
            if (pthread_cond_timedwait(&kick_cond, &kick_lock, &until) == ETIMEDOUT)
                break;
        kicked = 0;
        pthread_mutex_unlock(&kick_lock);
        if (!control_area)
            continue;
        {
            volatile struct amithlon_ppc_control *c = (void *)(amiga + control_area);
            uint32_t tail = c->ring_tail;

            while (tail != __atomic_load_n(&c->ring_head, __ATOMIC_ACQUIRE)) {
                uint32_t task = c->ring[tail % AMITHLON_PPC_RING].task;
                uint32_t mask = c->ring[tail % AMITHLON_PPC_RING].mask;

                ++tail;
                __atomic_store_n(&c->ring_tail, tail, __ATOMIC_RELEASE);
                if (task)
                    host_signal(task, mask);
            }
        }
    }
    return 0;
}

static int started;

int glue_daemon_started(void)
{
    return started;
}

static void start_daemon(void)
{
    pthread_t thread;

    if (started)
        return;
    started = 1;
    if (pipe(message_pipe))
        host_fail("no pipe\n");
    if (pthread_create(&thread, 0, daemon_thread, 0) || pthread_create(&thread, 0, drain_thread, 0))
        host_fail("no thread\n");
}

static uint32_t symbol_stub(uint32_t trap)
{
    uint32_t block = host_low_alloc(8);

    wr16(block + 1, (uint16_t)trap_code(trap));
    wr16(block + 3, (uint16_t)trap_code(trap));
    return block;
}

static uint32_t native_version(struct regs *r, struct trap *t) { return AMITHLON_PPC_VERSION; }

static uint32_t native_open(struct regs *r, struct trap *t)
{
    start_daemon();
    control_area = r->d[0];
    send_message(AMITHLON_PPC_HELLO, r->d[0], (uint32_t)getpid());
    return 0;
}

static uint32_t native_send(struct regs *r, struct trap *t)
{
    send_message(r->d[0], r->d[1], r->d[2]);
    return 0;
}

static uint32_t native_log(struct regs *r, struct trap *t)
{
    fprintf(stderr, "%s", (char *)amiga + r->d[0]);
    return 0;
}

static uint32_t native_close(struct regs *r, struct trap *t)
{
    send_message(AMITHLON_PPC_BYE, 0, 0);
    control_area = 0;
    return 0;
}

static uint32_t open_elf(struct regs *r, struct trap *t)
{
    const char *path = (char *)amiga + r->d[0];
    size_t n = strlen(path);

    if (n >= 11 && !strcasecmp(path + n - 11, "powerpc.elf"))
        return FAKE_ELF;
    host_log("open_elf(\"%s\"): only powerpc.elf is here\n", path);
    return 0;
}

static uint32_t close_elf(struct regs *r, struct trap *t) { return 0; }

static uint32_t resolve(struct regs *r, struct trap *t)
{
    static const struct {
        const char *name;
        trap_fn fn;
        int in_object;
    } symbols[] = {
        {"open_elf", open_elf, 0}, {"close_elf", close_elf, 0},
        {"ppcn_version", native_version, 1}, {"ppcn_open", native_open, 1}, {"ppcn_send", native_send, 1},
        {"ppcn_log", native_log, 1}, {"ppcn_close", native_close, 1},
    };
    static uint32_t stubs[sizeof(symbols) / sizeof(symbols[0])];
    const char *name = (char *)amiga + r->d[0];

    for (unsigned int i = 0; i < sizeof(symbols) / sizeof(symbols[0]); ++i)
        if (!strcmp(symbols[i].name, name) && symbols[i].in_object == (r->d[1] != 0)) {
            if (!stubs[i])
                stubs[i] = symbol_stub(trap_new(symbols[i].fn, "amithlon", symbols[i].name, 0, 0, 0));
            return stubs[i];
        }
    if (host_trace)
        host_log("the resolver has no \"%s\"\n", name);
    return 0;
}

void glue_init(int trace, int jit)
{
    daemon_trace = trace;
    daemon_jit = jit;
    wr32(0xdff1fc, symbol_stub(trap_new(resolve, "amithlon", "resolver", 0, 0, 0)));
}

/* --- the watchdog --------------------------------------------------------------- */

static int timeout_seconds;

static void *watchdog(void *unused)
{
    sleep((unsigned int)timeout_seconds);
    {
        extern const char *volatile host_last_trap;
        extern uint32_t host_pc_now(void);
        const char *trap = host_last_trap;

        uint32_t pc = host_pc_now();

        host_log("still running after %d seconds: 68k pc 0x%08x, last trap %s; the tasks\n", timeout_seconds, pc,
                 trap ? trap : "none");
        if (pc >= 16 && pc < 0x01000000)
            host_log("  code at pc-16: %08x %08x %08x %08x | %08x %08x %08x %08x\n", rd32(pc - 16), rd32(pc - 12),
                     rd32(pc - 8), rd32(pc - 4), rd32(pc), rd32(pc + 4), rd32(pc + 8), rd32(pc + 12));
    }
    /* the lock if it can be had: a thread that never lets it go is a finding too */
    {
        extern int sched_trylock_for(int ms);

        if (!sched_trylock_for(2000))
            host_log("  (the scheduler's lock is held and not given back)\n");
    }
    for (struct htask *t = host_tasks_for_find(); t; t = t->next) {
        uint32_t task = t->task;

        host_log("  0x%08x %-30s %s wait %08x got %08x\n", task,
                 rd32(task + 10) ? (char *)amiga + rd32(task + 10) : "?", t->waiting ? "waiting" : "running",
                 rd32(task + TC_SIGWAIT), rd32(task + TC_SIGRECVD));
    }
    fflush(stderr);
    _exit(124);
}

/* --- main ---------------------------------------------------------------------------- */

static void usage(void)
{
    fprintf(stderr,
            "usage: ppc_host [options] PROGRAM [ARGUMENT...]\n"
            "Runs an Amiga program (68k, with PowerUp or WarpOS code for amithlon-ppc) on the host.\n"
            "  --root DIR        SYS: (the current directory if not given); LIBS: is SYS:LIBS\n"
            "  --ram DIR         RAM: (a new directory in /tmp if not given)\n"
            "  --assign NAME=DIR another volume or assign\n"
            "  --stack BYTES     the program's stack (default 65536)\n"
            "  --input FILE      the console's input (default: standard input)\n"
            "  --output FILE     the console's output (default: standard output)\n"
            "  --interactive     the console's output counts as interactive (IsInteractive)\n"
            "  --timeout SECONDS stop with status 124 and the tasks' state\n"
            "  --trace           amithlon-ppc's trace (amithlon.ppc_trace) and the harness's\n"
            "  --trace68k        every library call of the 68k too\n"
            "  --nojit           the PPC interpreted only\n"
            "  --strict          stop at a missing library function or a bad free\n");
    exit(2);
}

int main(int argc, char **argv)
{
    const char *root = 0, *ram = 0, *input = 0, *output = 0;
    char cwd[PATH_MAX], ram_buffer[PATH_MAX], line[8192] = "";
    uint32_t stack = 65536;
    int i, trace = 0, jit = 1, interactive = 0, code;
    const char *assigns[32];
    int assign_count = 0;

    for (i = 1; i < argc && argv[i][0] == '-' && argv[i][1] == '-'; ++i) {
        const char *o = argv[i];

        if (!strcmp(o, "--root") && i + 1 < argc)
            root = argv[++i];
        else if (!strcmp(o, "--ram") && i + 1 < argc)
            ram = argv[++i];
        else if (!strcmp(o, "--assign") && i + 1 < argc && assign_count < 32)
            assigns[assign_count++] = argv[++i];
        else if (!strcmp(o, "--stack") && i + 1 < argc)
            stack = (uint32_t)strtoul(argv[++i], 0, 0);
        else if (!strcmp(o, "--input") && i + 1 < argc)
            input = argv[++i];
        else if (!strcmp(o, "--output") && i + 1 < argc)
            output = argv[++i];
        else if (!strcmp(o, "--interactive"))
            interactive = 1;
        else if (!strcmp(o, "--timeout") && i + 1 < argc)
            timeout_seconds = atoi(argv[++i]);
        else if (!strcmp(o, "--trace"))
            trace = 1;
        else if (!strcmp(o, "--trace68k"))
            trace = 2;
        else if (!strcmp(o, "--nojit"))
            jit = 0;
        else if (!strcmp(o, "--strict"))
            host_strict = 1;
        else if (!strcmp(o, "--"))
            break;
        else
            usage();
    }
    if (i < argc && !strcmp(argv[i], "--"))
        ++i;
    if (i >= argc)
        usage();
    if (!root) {
        if (!getcwd(cwd, sizeof(cwd)))
            host_fail("no current directory\n");
        root = cwd;
    } else {
        root = realpath(root, cwd) ? cwd : root;
    }
    if (!ram) {
        snprintf(ram_buffer, sizeof(ram_buffer), "/tmp/ppc_host-ram-XXXXXX");
        if (!mkdtemp(ram_buffer))
            host_fail("no RAM: directory\n");
        ram = ram_buffer;
    }
    host_trace = trace;
    setvbuf(stdout, 0, _IONBF, 0);
    cpu_init();
    exec_init();
    dos_init(root, ram);
    for (int a = 0; a < assign_count; ++a)
        dos_assign(assigns[a]);
    misc_init();
    glue_init(trace, jit);
    {
        int in_fd = 0, out_fd = 1;

        if (input && (in_fd = open(input, O_RDONLY)) < 0)
            host_fail("%s: %s\n", input, strerror(errno));
        if (output && (out_fd = open(output, O_WRONLY | O_CREAT | O_TRUNC, 0644)) < 0)
            host_fail("%s: %s\n", output, strerror(errno));
        dos_set_console(in_fd, out_fd, input ? 0 : isatty(0), interactive || (!output && isatty(1)));
    }
    for (int a = i + 1; a < argc; ++a) {
        int quote = strchr(argv[a], ' ') != 0 || !argv[a][0];

        if (strlen(line) + strlen(argv[a]) + 4 >= sizeof(line))
            host_fail("the command line is too long\n");
        if (a > i + 1)
            strcat(line, " ");
        if (quote)
            strcat(line, "\"");
        strcat(line, argv[a]);
        if (quote)
            strcat(line, "\"");
    }
    if (timeout_seconds > 0) {
        pthread_t thread;

        pthread_create(&thread, 0, watchdog, 0);
    }
    signal(SIGPIPE, SIG_IGN);
    {
        /* a host path for the program: as SYS: relative, or as given */
        char name[PATH_MAX];
        const char *program = argv[i];

        if (!strchr(program, ':'))
            snprintf(name, sizeof(name), "%s", program);
        else
            snprintf(name, sizeof(name), "%s", program);
        code = dos_run_program(name, line, stack);
    }
    if (trace)
        host_log("the program returned %d\n", code);
    fflush(stdout);
    fflush(stderr);
    _exit(code & 0xff);
}
