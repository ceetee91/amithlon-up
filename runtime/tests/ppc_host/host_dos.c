/* SPDX-License-Identifier: MIT */
/* ppc_host: dos.library in C, on the host's files. */
#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include "host.h"

uint32_t dosbase_address;

#define ERROR_NO_FREE_STORE 103
#define ERROR_BAD_TEMPLATE 114
#define ERROR_BAD_NUMBER 115
#define ERROR_REQUIRED_ARG_MISSING 116
#define ERROR_TOO_MANY_ARGS 118
#define ERROR_LINE_TOO_LONG 120
#define ERROR_OBJECT_IN_USE 202
#define ERROR_OBJECT_EXISTS 203
#define ERROR_DIR_NOT_FOUND 204
#define ERROR_OBJECT_NOT_FOUND 205
#define ERROR_ACTION_NOT_KNOWN 209
#define ERROR_OBJECT_WRONG_TYPE 212
#define ERROR_WRITE_PROTECTED 214
#define ERROR_DIRECTORY_NOT_EMPTY 216
#define ERROR_SEEK_ERROR 219
#define ERROR_DISK_FULL 221
#define ERROR_NO_MORE_ENTRIES 232
#define ERROR_FILE_NOT_OBJECT 121
#define MODE_OLDFILE 1005
#define MODE_NEWFILE 1006
#define MODE_READWRITE 1004
#define SHARED_LOCK (-2)
#define EXCLUSIVE_LOCK (-1)
#define DOSTRUE 0xffffffffu

/* --- volumes ------------------------------------------------------------------------ */

#define VOLUMES 32
static struct volume {
    char name[32];
    char path[PATH_MAX];
} volumes[VOLUMES];
static int volume_count;
static char ram_dir[PATH_MAX];

static void add_volume(const char *name, const char *path)
{
    for (int i = 0; i < volume_count; ++i)
        if (!strcasecmp(volumes[i].name, name)) {
            snprintf(volumes[i].path, sizeof(volumes[i].path), "%s", path);
            return;
        }
    if (volume_count == VOLUMES)
        return;
    snprintf(volumes[volume_count].name, sizeof(volumes[0].name), "%s", name);
    snprintf(volumes[volume_count].path, sizeof(volumes[0].path), "%s", path);
    ++volume_count;
}

void dos_assign(const char *assignment)
{
    char name[64];
    const char *equal = strchr(assignment, '=');

    if (!equal || equal - assignment >= (long)sizeof(name))
        host_fail("--assign NAME=DIRECTORY, not \"%s\"\n", assignment);
    memcpy(name, assignment, (size_t)(equal - assignment));
    name[equal - assignment] = 0;
    if (name[strlen(name) - 1] == ':')
        name[strlen(name) - 1] = 0;
    add_volume(name, equal + 1);
}

/* --- per-object host data: handles and locks ------------------------------------- */

enum kind { K_FILE, K_CONSOLE, K_NIL, K_LOCK };

struct object {
    enum kind kind;
    int fd;
    char path[PATH_MAX];
    int unget;                  /* -1 none */
    int directory;
    char **entries;             /* ExNext */
    int entry_count;
    int interactive;
    int exclusive;              /* MODE_NEWFILE: FFS holds it so until it is closed */
};

#define OBJECTS 4096
static struct object *objects[OBJECTS];
static pthread_mutex_t object_lock = PTHREAD_MUTEX_INITIALIZER;
static uint32_t fs_port, console_port;
static int console_in_interactive = 1, console_out_interactive;
static int stdin_fd = 0, stdout_fd = 1;

/* fh_Args (36) and fl_Key (4) hold our index + 1 */
static uint32_t object_new(enum kind kind, int fd, const char *path)
{
    struct object *o = calloc(1, sizeof(*o));
    uint32_t i;

    o->kind = kind;
    o->fd = fd;
    o->unget = -1;
    snprintf(o->path, sizeof(o->path), "%s", path ? path : "");
    pthread_mutex_lock(&object_lock);
    for (i = 0; i < OBJECTS && objects[i]; ++i)
        ;
    if (i == OBJECTS)
        host_fail("too many open files and locks\n");
    objects[i] = o;
    pthread_mutex_unlock(&object_lock);
    return i + 1;
}

static void object_free(uint32_t index)
{
    struct object *o;

    if (!index || index > OBJECTS)
        return;
    pthread_mutex_lock(&object_lock);
    o = objects[index - 1];
    objects[index - 1] = 0;
    pthread_mutex_unlock(&object_lock);
    if (!o)
        return;
    for (int i = 0; i < o->entry_count; ++i)
        free(o->entries[i]);
    free(o->entries);
    if (o->fd > 2 && o->kind == K_FILE)
        close(o->fd);
    free(o);
}

#define FH_TYPE 8
#define FH_ARGS 36
#define FH_SIZE 44
#define FL_KEY 4
#define FL_ACCESS 8
#define FL_TASK 12
#define FL_SIZE 20

static struct object *handle(uint32_t fh)
{
    uint32_t a = baddr(fh), index;

    if (!fh || a >= HOST_RAM_END)
        return 0;
    index = rd32(a + FH_ARGS);
    return index && index <= OBJECTS ? objects[index - 1] : 0;
}

static struct object *lock_object(uint32_t lock)
{
    uint32_t a = baddr(lock), index;

    if (!lock || a >= HOST_RAM_END)
        return 0;
    index = rd32(a + FL_KEY);
    return index && index <= OBJECTS ? objects[index - 1] : 0;
}

static uint32_t new_handle(enum kind kind, int fd, const char *path)
{
    uint32_t fh = mem_alloc(FH_SIZE, MEMF_PUBLIC | MEMF_CLEAR);

    wr32(fh + FH_TYPE, kind == K_FILE ? fs_port : console_port);
    wr32(fh + 4, kind == K_FILE ? 0 : DOSTRUE);    /* fh_Interactive (fh_Port in BCPL) */
    wr32(fh + FH_ARGS, object_new(kind, fd, path));
    return bptr(fh);
}

static uint32_t new_lock(const char *path, int32_t access)
{
    uint32_t l = mem_alloc(FL_SIZE, MEMF_PUBLIC | MEMF_CLEAR);

    wr32(l + FL_KEY, object_new(K_LOCK, -1, path));
    wr32(l + FL_ACCESS, (uint32_t)access);
    wr32(l + FL_TASK, fs_port);
    return bptr(l);
}

uint32_t dos_console_handle(int input)
{
    uint32_t fh = new_handle(K_CONSOLE, input ? stdin_fd : stdout_fd, "*");

    handle(fh)->interactive = input ? console_in_interactive : console_out_interactive;
    return fh;
}

/* --- the current process ----------------------------------------------------------- */

static uint32_t me(void)
{
    struct htask *t = task_self();

    return t ? t->task : 0;
}

void dos_set_ioerr(uint32_t value)
{
    uint32_t p = me();

    if (p && rd8(p + TC_NODE_TYPE) == NT_PROCESS)
        wr32(p + PR_RESULT2, value);
}

static uint32_t fail(uint32_t error)
{
    dos_set_ioerr(error);
    return 0;
}

static __thread const char *cd_override;

static const char *current_dir(void)
{
    uint32_t p = me();

    if (cd_override)
        return cd_override;
    struct object *o = p && rd8(p + TC_NODE_TYPE) == NT_PROCESS ? lock_object(rd32(p + PR_CURRENTDIR)) : 0;

    return o ? o->path : volumes[0].path;
}

static const char *home_dir(void)
{
    uint32_t p = me();
    struct object *o = p && rd8(p + TC_NODE_TYPE) == NT_PROCESS ? lock_object(rd32(p + PR_HOMEDIR)) : 0;

    return o ? o->path : current_dir();
}

/* --- names --------------------------------------------------------------------------- */

static void parent_of(char *path)
{
    char *slash = strrchr(path, '/');

    if (slash && slash != path)
        *slash = 0;
    else if (slash)
        slash[1] = 0;
}

/* the host's name for an Amiga one; 0 if its volume is not known */
static int host_name(const char *amiga_name, char *out, size_t size)
{
    const char *colon = strchr(amiga_name, ':'), *rest = amiga_name;
    char path[PATH_MAX];

    if (colon) {
        char volume[64];
        int found = -1;

        if (colon - amiga_name >= (long)sizeof(volume))
            return 0;
        memcpy(volume, amiga_name, (size_t)(colon - amiga_name));
        volume[colon - amiga_name] = 0;
        if (!volume[0]) {
            /* ":x": the root of the current directory's volume */
            const char *cd = current_dir();

            for (int i = 0; i < volume_count && found < 0; ++i)
                if (!strncmp(cd, volumes[i].path, strlen(volumes[i].path)))
                    found = i;
            if (found < 0)
                found = 0;
            snprintf(path, sizeof(path), "%s", volumes[found].path);
        } else if (!strcasecmp(volume, "PROGDIR")) {
            snprintf(path, sizeof(path), "%s", home_dir());
        } else {
            for (int i = 0; i < volume_count && found < 0; ++i)
                if (!strcasecmp(volume, volumes[i].name))
                    found = i;
            if (found < 0)
                return 0;
            snprintf(path, sizeof(path), "%s", volumes[found].path);
        }
        rest = colon + 1;
    } else {
        snprintf(path, sizeof(path), "%s", current_dir());
    }
    while (*rest) {
        const char *slash = strchr(rest, '/');
        size_t n = slash ? (size_t)(slash - rest) : strlen(rest);
        char part[256];
        DIR *d;
        struct dirent *e;

        if (n == 0) {
            parent_of(path);
            rest += 1;
            continue;
        }
        if (n >= sizeof(part))
            return 0;
        memcpy(part, rest, n);
        part[n] = 0;
        /* the name as it is on the disk, case aside */
        d = opendir(path);
        if (d) {
            while ((e = readdir(d)))
                if (!strcasecmp(e->d_name, part)) {
                    snprintf(part, sizeof(part), "%s", e->d_name);
                    break;
                }
            closedir(d);
        }
        if (strlen(path) + 1 + strlen(part) + 1 > sizeof(path))
            return 0;
        if (path[strlen(path) - 1] != '/')
            strcat(path, "/");
        strcat(path, part);
        rest += n + (slash ? 1 : 0);
    }
    snprintf(out, size, "%s", path);
    return 1;
}

/* the Amiga's name for a host one */
static void amiga_name(const char *path, char *out, size_t size)
{
    int best = -1;
    size_t best_length = 0;

    for (int i = 0; i < volume_count; ++i) {
        size_t n = strlen(volumes[i].path);

        if (!strncmp(path, volumes[i].path, n) && (path[n] == 0 || path[n] == '/') && n >= best_length) {
            best = i;
            best_length = n;
        }
    }
    if (best < 0) {
        snprintf(out, size, "%s", path);
        return;
    }
    snprintf(out, size, "%s:%s", volumes[best].name, path[best_length] == '/' ? path + best_length + 1 : "");
}

static const char *string_at(uint32_t a)
{
    return a && a < HOST_RAM_END ? (char *)amiga + a : "";
}

static int console_name(const char *n)
{
    return !strcmp(n, "*") || !strcasecmp(n, "CONSOLE:") || !strncasecmp(n, "CON:", 4) || !strncasecmp(n, "RAW:", 4);
}

/* --- files ------------------------------------------------------------------------------ */

static uint32_t dos_open(const char *name, uint32_t mode)
{
    char path[PATH_MAX];
    int fd, flags;

    if (console_name(name))
        return dos_console_handle(mode == MODE_OLDFILE && strcmp(name, "*") ? 1 : mode == MODE_OLDFILE);
    if (!strcasecmp(name, "NIL:"))
        return new_handle(K_NIL, -1, "NIL:");
    if (!host_name(name, path, sizeof(path)))
        return fail(ERROR_OBJECT_NOT_FOUND);
    flags = mode == MODE_NEWFILE ? O_RDWR | O_CREAT | O_TRUNC : mode == MODE_READWRITE ? O_RDWR | O_CREAT : O_RDWR;
    fd = open(path, flags, 0644);
    if (fd < 0 && mode == MODE_OLDFILE)
        fd = open(path, O_RDONLY);
    if (fd < 0)
        return fail(errno == ENOENT ? ERROR_OBJECT_NOT_FOUND : errno == EISDIR ? ERROR_OBJECT_WRONG_TYPE
                    : ERROR_WRITE_PROTECTED);
    {
        struct stat st;

        if (!fstat(fd, &st) && S_ISDIR(st.st_mode)) {
            close(fd);
            return fail(ERROR_OBJECT_WRONG_TYPE);
        }
    }
    if (host_trace)
        host_log("Open(\"%s\", %u) = %s\n", name, mode, path);
    {
        uint32_t fh = new_handle(K_FILE, fd, path);
        struct object *o = objects[rd32(baddr(fh) + FH_ARGS) - 1];

        o->exclusive = mode == MODE_NEWFILE;
        return fh;
    }
}

static uint32_t Open(struct regs *r, struct trap *t) { return dos_open(string_at(r->d[1]), r->d[2]); }

static uint32_t Close(struct regs *r, struct trap *t)
{
    uint32_t a = baddr(r->d[1]);

    if (!r->d[1])
        return DOSTRUE;
    object_free(rd32(a + FH_ARGS));
    mem_free(a, FH_SIZE);
    return DOSTRUE;
}

static int32_t host_read(struct object *o, uint32_t buffer, uint32_t length)
{
    int32_t done = 0;
    ssize_t n;

    if (o->kind == K_NIL || !length)
        return 0;
    if (o->unget >= 0) {
        amiga[buffer] = (uint8_t)o->unget;
        o->unget = -1;
        ++done;
        --length;
        ++buffer;
        if (!length || o->kind == K_CONSOLE)
            return done;
    }
    if (o->kind == K_CONSOLE) {
        /* may wait for the user: without the CPU */
        cpu_release();
        n = read(o->fd, amiga + buffer, length);
        cpu_acquire();
    } else {
        n = read(o->fd, amiga + buffer, length);
    }
    return n < 0 ? -1 : done + (int32_t)n;
}

static uint32_t Read(struct regs *r, struct trap *t)
{
    struct object *o = handle(r->d[1]);

    if (!o)
        return (uint32_t)fail(ERROR_OBJECT_WRONG_TYPE) - 1;
    if (r->d[2] + r->d[3] > HOST_RAM_END)
        return 0xffffffffu;
    return (uint32_t)host_read(o, r->d[2], r->d[3]);
}

static int32_t host_write(struct object *o, uint32_t buffer, uint32_t length)
{
    ssize_t n;

    if (o->kind == K_NIL)
        return (int32_t)length;
    /* a console handle reads and writes the same window: what is written to the
     * console's input goes to its output (vbcc 0.7's startup writes stdout to Input()) */
    n = write(o->kind == K_CONSOLE && o->fd == stdin_fd ? stdout_fd : o->fd, amiga + buffer, length);
    if (n < 0)
        dos_set_ioerr(ERROR_DISK_FULL);
    return n < 0 ? -1 : (int32_t)n;
}

static uint32_t Write(struct regs *r, struct trap *t)
{
    struct object *o = handle(r->d[1]);

    if (!o)
        return (uint32_t)fail(ERROR_OBJECT_WRONG_TYPE) - 1;
    if (r->d[2] + r->d[3] > HOST_RAM_END)
        return 0xffffffffu;
    return (uint32_t)host_write(o, r->d[2], r->d[3]);
}

static uint32_t pr_handle(int offset)
{
    uint32_t p = me();

    return p && rd8(p + TC_NODE_TYPE) == NT_PROCESS ? rd32(p + (uint32_t)offset) : 0;
}

static uint32_t Input(struct regs *r, struct trap *t) { return pr_handle(PR_CIS); }
static uint32_t Output(struct regs *r, struct trap *t) { return pr_handle(PR_COS); }

static uint32_t SelectInput(struct regs *r, struct trap *t)
{
    uint32_t old = pr_handle(PR_CIS);

    wr32(me() + PR_CIS, r->d[1]);
    return old;
}

static uint32_t SelectOutput(struct regs *r, struct trap *t)
{
    uint32_t old = pr_handle(PR_COS);

    wr32(me() + PR_COS, r->d[1]);
    return old;
}

static uint32_t Seek(struct regs *r, struct trap *t)
{
    struct object *o = handle(r->d[1]);
    off_t old, now;
    int whence = (int32_t)r->d[3] < 0 ? SEEK_SET : r->d[3] == 0 ? SEEK_CUR : SEEK_END;

    if (!o || o->kind != K_FILE)
        return o && o->kind == K_NIL ? 0 : (uint32_t)fail(ERROR_SEEK_ERROR) - 1;
    old = lseek(o->fd, 0, SEEK_CUR);
    if (o->unget >= 0) {
        --old;
        o->unget = -1;
        lseek(o->fd, old, SEEK_SET);
    }
    now = lseek(o->fd, (off_t)(int32_t)r->d[2], whence);
    if (now < 0) {
        dos_set_ioerr(ERROR_SEEK_ERROR);
        return 0xffffffffu;
    }
    return (uint32_t)old;
}

static uint32_t SetFileSize(struct regs *r, struct trap *t)
{
    struct object *o = handle(r->d[1]);
    off_t at;
    int whence = (int32_t)r->d[3] < 0 ? SEEK_SET : r->d[3] == 0 ? SEEK_CUR : SEEK_END;

    if (!o || o->kind != K_FILE)
        return 0xffffffffu;
    at = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? lseek(o->fd, 0, SEEK_CUR) : lseek(o->fd, 0, SEEK_END);
    at += (int32_t)r->d[2];
    if (ftruncate(o->fd, at))
        return 0xffffffffu;
    return (uint32_t)at;
}

static uint32_t IsInteractive(struct regs *r, struct trap *t)
{
    struct object *o = handle(r->d[1]);

    return o && o->kind == K_CONSOLE && o->interactive ? DOSTRUE : 0;
}

static uint32_t WaitForChar(struct regs *r, struct trap *t)
{
    struct object *o = handle(r->d[1]);
    struct pollfd p;
    int n;

    if (!o || o->kind != K_CONSOLE)
        return 0;
    if (o->unget >= 0)
        return DOSTRUE;
    p.fd = o->fd;
    p.events = POLLIN;
    cpu_release();
    n = poll(&p, 1, (int)(r->d[2] / 1000));
    cpu_acquire();
    return n > 0 ? DOSTRUE : 0;
}

static uint32_t SetMode(struct regs *r, struct trap *t) { return DOSTRUE; }

static uint32_t FGetC(struct regs *r, struct trap *t)
{
    struct object *o = handle(r->d[1]);
    uint32_t buffer = 0x00f00000u - 16;    /* a byte of the low area, of this task's */
    uint8_t c;
    ssize_t n;

    (void)buffer;
    if (!o || o->kind == K_NIL)
        return 0xffffffffu;
    if (o->unget >= 0) {
        int u = o->unget;

        o->unget = -1;
        return (uint32_t)u;
    }
    if (o->kind == K_CONSOLE) {
        cpu_release();
        n = read(o->fd, &c, 1);
        cpu_acquire();
    } else {
        n = read(o->fd, &c, 1);
    }
    return n == 1 ? c : 0xffffffffu;
}

static uint32_t UnGetC(struct regs *r, struct trap *t)
{
    struct object *o = handle(r->d[1]);

    if (!o)
        return 0;
    if ((int32_t)r->d[2] == -1)
        return DOSTRUE;     /* "the last character again": not kept here */
    o->unget = (int)(r->d[2] & 0xff);
    return DOSTRUE;
}

static uint32_t FPutC(struct regs *r, struct trap *t)
{
    struct object *o = handle(r->d[1]);
    uint8_t c = (uint8_t)r->d[2];

    if (!o)
        return 0xffffffffu;
    if (o->kind != K_NIL && write(o->fd, &c, 1) != 1)
        return 0xffffffffu;
    return c;
}

static uint32_t FRead(struct regs *r, struct trap *t)
{
    struct object *o = handle(r->d[1]);
    uint32_t block = r->d[3], count = r->d[4], done = 0;

    if (!o || !block)
        return 0;
    while (done < count) {
        int32_t n = host_read(o, r->d[2] + done * block, block);

        if (n != (int32_t)block)
            break;
        ++done;
    }
    return done;
}

static uint32_t FWrite(struct regs *r, struct trap *t)
{
    struct object *o = handle(r->d[1]);

    if (!o || !r->d[3])
        return 0;
    {
        int32_t n = host_write(o, r->d[2], r->d[3] * r->d[4]);

        return n < 0 ? 0 : (uint32_t)n / r->d[3];
    }
}

static uint32_t FGets(struct regs *r, struct trap *t)
{
    struct object *o = handle(r->d[1]);
    uint32_t buffer = r->d[2], length = r->d[3], n = 0;

    if (!o || length < 2)
        return 0;
    while (n < length - 1) {
        struct regs q = *r;
        uint32_t c = FGetC(&q, t);

        if (c == 0xffffffffu)
            break;
        wr8(buffer + n++, (uint8_t)c);
        if (c == '\n')
            break;
    }
    wr8(buffer + n, 0);
    return n ? buffer : 0;
}

static uint32_t FPuts(struct regs *r, struct trap *t)
{
    struct object *o = handle(r->d[1]);
    const char *s = string_at(r->d[2]);

    if (!o)
        return 0xffffffffu;
    return host_write(o, r->d[2], (uint32_t)strlen(s)) < 0 ? 0xffffffffu : 0;
}

static uint32_t Flush(struct regs *r, struct trap *t) { return DOSTRUE; }
static uint32_t SetVBuf(struct regs *r, struct trap *t) { return 0; }

static uint32_t print_to(uint32_t fh, uint32_t format, uint32_t args)
{
    struct object *o = handle(fh);
    uint32_t buffer;
    int32_t n;

    if (!o)
        return 0xffffffffu;
    buffer = mem_alloc(65536, MEMF_PUBLIC);
    exec_raw_do_fmt(format, args, 0x00000000u, 0);
    {
        /* RawDoFmt into the buffer: with the standard PutChProc */
        static uint32_t stuff;

        if (!stuff) {
            stuff = host_low_alloc(4);
            wr16(stuff, 0x16c0);
            wr16(stuff + 2, 0x4e75);
        }
        exec_raw_do_fmt(format, args, stuff, buffer);
    }
    n = host_write(o, buffer, (uint32_t)strlen((char *)amiga + buffer));
    mem_free(buffer, 65536);
    return (uint32_t)n;
}

static uint32_t VFPrintf(struct regs *r, struct trap *t) { return print_to(r->d[1], r->d[2], r->d[3]); }
static uint32_t VPrintf(struct regs *r, struct trap *t) { return print_to(pr_handle(PR_COS), r->d[1], r->d[2]); }

static uint32_t PutStr(struct regs *r, struct trap *t)
{
    struct object *o = handle(pr_handle(PR_COS));

    if (!o)
        return 0xffffffffu;
    return host_write(o, r->d[1], (uint32_t)strlen(string_at(r->d[1]))) < 0 ? 0xffffffffu : 0;
}

static uint32_t WriteChars(struct regs *r, struct trap *t)
{
    struct object *o = handle(pr_handle(PR_COS));

    return o ? (uint32_t)host_write(o, r->d[1], r->d[2]) : 0xffffffffu;
}

/* --- locks and directories -------------------------------------------------------- */

static uint32_t dos_lock(const char *name, int32_t access)
{
    char path[PATH_MAX];
    struct stat st;

    if (!host_name(name, path, sizeof(path)) || stat(path, &st))
        return fail(ERROR_OBJECT_NOT_FOUND);
    return new_lock(path, access);
}

static uint32_t Lock(struct regs *r, struct trap *t) { return dos_lock(string_at(r->d[1]), (int32_t)r->d[2]); }

static uint32_t UnLock(struct regs *r, struct trap *t)
{
    uint32_t a = baddr(r->d[1]);

    if (!r->d[1])
        return 0;
    object_free(rd32(a + FL_KEY));
    mem_free(a, FL_SIZE);
    return 0;
}

static uint32_t DupLock(struct regs *r, struct trap *t)
{
    struct object *o = lock_object(r->d[1]);

    if (!r->d[1])
        return new_lock(volumes[0].path, SHARED_LOCK);
    return o ? new_lock(o->path, SHARED_LOCK) : 0;
}

static uint32_t DupLockFromFH(struct regs *r, struct trap *t)
{
    struct object *o = handle(r->d[1]);

    return o && o->kind == K_FILE ? new_lock(o->path, SHARED_LOCK) : 0;
}

static uint32_t OpenFromLock(struct regs *r, struct trap *t)
{
    struct object *o = lock_object(r->d[1]);
    char path[PATH_MAX];
    uint32_t fh;

    if (!o)
        return 0;
    snprintf(path, sizeof(path), "%s", o->path);
    fh = new_handle(K_FILE, open(path, O_RDWR) >= 0 ? -1 : -1, path);
    {
        struct object *f = handle(fh);

        f->fd = open(path, O_RDWR);
        if (f->fd < 0)
            f->fd = open(path, O_RDONLY);
    }
    UnLock(r, t);
    return fh;
}

static uint32_t ParentDir(struct regs *r, struct trap *t)
{
    struct object *o = lock_object(r->d[1]);
    char path[PATH_MAX];

    if (!o)
        return 0;
    for (int i = 0; i < volume_count; ++i)
        if (!strcmp(o->path, volumes[i].path))
            return 0;           /* a root has none */
    snprintf(path, sizeof(path), "%s", o->path);
    parent_of(path);
    return new_lock(path, SHARED_LOCK);
}

static uint32_t ParentOfFH(struct regs *r, struct trap *t)
{
    struct object *o = handle(r->d[1]);
    char path[PATH_MAX];

    if (!o || o->kind != K_FILE)
        return 0;
    snprintf(path, sizeof(path), "%s", o->path);
    parent_of(path);
    return new_lock(path, SHARED_LOCK);
}

static uint32_t CurrentDir(struct regs *r, struct trap *t)
{
    uint32_t p = me(), old = rd32(p + PR_CURRENTDIR);

    wr32(p + PR_CURRENTDIR, r->d[1]);
    return old;
}

static void date_stamp(time_t when, uint32_t ds)
{
    int64_t s = (int64_t)when - 252460800;

    if (s < 0)
        s = 0;
    wr32(ds, (uint32_t)(s / 86400));
    wr32(ds + 4, (uint32_t)(s % 86400 / 60));
    wr32(ds + 8, (uint32_t)(s % 60 * 50));
}

#define FIB_DISKKEY 0
#define FIB_DIRENTRYTYPE 4
#define FIB_FILENAME 8
#define FIB_PROTECTION 116
#define FIB_ENTRYTYPE 120
#define FIB_SIZE 124
#define FIB_NUMBLOCKS 128
#define FIB_DATE 132
#define FIB_COMMENT 144
#define FIB_BYTES 260

static int fill_fib(const char *path, uint32_t fib, int root)
{
    struct stat st;
    const char *name = strrchr(path, '/');
    int32_t type;

    if (stat(path, &st))
        return 0;
    memset(amiga + fib, 0, FIB_BYTES);
    name = name ? name + 1 : path;
    if (root) {
        for (int i = 0; i < volume_count; ++i)
            if (!strcmp(path, volumes[i].path))
                name = volumes[i].name;
    }
    type = S_ISDIR(st.st_mode) ? (root ? 1 : 2) : -3;
    wr32(fib + FIB_DIRENTRYTYPE, (uint32_t)type);
    wr32(fib + FIB_ENTRYTYPE, (uint32_t)type);
    snprintf((char *)amiga + fib + FIB_FILENAME, 108, "%s", name);
    wr32(fib + FIB_PROTECTION, (st.st_mode & S_IWUSR) ? 0 : 0x5);  /* not writable: ----w-d set */
    wr32(fib + FIB_SIZE, S_ISDIR(st.st_mode) ? 0 : (uint32_t)st.st_size);
    wr32(fib + FIB_NUMBLOCKS, (uint32_t)((st.st_size + 511) / 512));
    date_stamp(st.st_mtime, fib + FIB_DATE);
    return 1;
}

static int is_root(const char *path)
{
    for (int i = 0; i < volume_count; ++i)
        if (!strcmp(path, volumes[i].path))
            return 1;
    return 0;
}

static int compare_names(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

static uint32_t Examine(struct regs *r, struct trap *t)
{
    struct object *o = r->d[1] ? lock_object(r->d[1]) : 0;
    const char *path = o ? o->path : volumes[0].path;

    if (!fill_fib(path, r->d[2], is_root(path)))
        return fail(ERROR_OBJECT_NOT_FOUND);
    if (o) {
        DIR *d = opendir(path);
        struct dirent *e;

        for (int i = 0; i < o->entry_count; ++i)
            free(o->entries[i]);
        free(o->entries);
        o->entries = 0;
        o->entry_count = 0;
        if (d) {
            int room = 0;

            while ((e = readdir(d))) {
                if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
                    continue;
                if (o->entry_count == room) {
                    room = room ? room * 2 : 32;
                    o->entries = realloc(o->entries, (size_t)room * sizeof(char *));
                }
                o->entries[o->entry_count++] = strdup(e->d_name);
            }
            closedir(d);
            qsort(o->entries, (size_t)o->entry_count, sizeof(char *), compare_names);
        }
    }
    wr32(r->d[2] + FIB_DISKKEY, 0);
    return DOSTRUE;
}

static uint32_t ExNext(struct regs *r, struct trap *t)
{
    struct object *o = lock_object(r->d[1]);
    uint32_t n = rd32(r->d[2] + FIB_DISKKEY);
    char path[PATH_MAX];

    if (!o)
        return fail(ERROR_OBJECT_WRONG_TYPE);
    for (; (int)n < o->entry_count; ++n) {
        if (snprintf(path, sizeof(path), "%s/%s", o->path, o->entries[n]) >= (int)sizeof(path))
            continue;
        if (fill_fib(path, r->d[2], 0)) {
            wr32(r->d[2] + FIB_DISKKEY, n + 1);
            return DOSTRUE;
        }
    }
    return fail(ERROR_NO_MORE_ENTRIES);
}

static uint32_t ExamineFH(struct regs *r, struct trap *t)
{
    struct object *o = handle(r->d[1]);

    if (!o || o->kind != K_FILE || !fill_fib(o->path, r->d[2], 0))
        return fail(ERROR_OBJECT_WRONG_TYPE);
    return DOSTRUE;
}

static uint32_t Info(struct regs *r, struct trap *t)
{
    uint32_t id = r->d[2];

    memset(amiga + id, 0, 36);
    wr32(id + 8, 82);           /* id_DiskState: ID_VALIDATED */
    wr32(id + 12, 1u << 20);    /* id_NumBlocks */
    wr32(id + 16, 1u << 18);    /* id_NumBlocksUsed */
    wr32(id + 20, 512);         /* id_BytesPerBlock */
    wr32(id + 24, 0x444f5301);  /* id_DiskType: DOS\1 */
    return DOSTRUE;
}

static uint32_t CreateDir(struct regs *r, struct trap *t)
{
    char path[PATH_MAX];

    if (!host_name(string_at(r->d[1]), path, sizeof(path)))
        return fail(ERROR_DIR_NOT_FOUND);
    if (mkdir(path, 0755))
        return fail(errno == EEXIST ? ERROR_OBJECT_EXISTS : ERROR_DIR_NOT_FOUND);
    return new_lock(path, EXCLUSIVE_LOCK);
}

static uint32_t DeleteFile(struct regs *r, struct trap *t)
{
    char path[PATH_MAX];

    if (!host_name(string_at(r->d[1]), path, sizeof(path)))
        return fail(ERROR_OBJECT_NOT_FOUND);
    if (!unlink(path) || !rmdir(path))
        return DOSTRUE;
    return fail(errno == ENOTEMPTY ? ERROR_DIRECTORY_NOT_EMPTY : ERROR_OBJECT_NOT_FOUND);
}

static uint32_t Rename(struct regs *r, struct trap *t)
{
    char from[PATH_MAX], to[PATH_MAX];

    if (!host_name(string_at(r->d[1]), from, sizeof(from)) || !host_name(string_at(r->d[2]), to, sizeof(to)))
        return fail(ERROR_OBJECT_NOT_FOUND);
    if (rename(from, to))
        return fail(ERROR_OBJECT_NOT_FOUND);
    return DOSTRUE;
}

/* As FFS does it: a file open with MODE_NEWFILE is in use until it is closed, so its
 * protection cannot change (RAM-handler lets it); bzip2's ports find this out on disk. */
static uint32_t SetProtection(struct regs *r, struct trap *t)
{
    char path[PATH_MAX];
    int in_use = 0;

    if (!host_name(string_at(r->d[1]), path, sizeof(path)))
        return fail(ERROR_OBJECT_NOT_FOUND);
    if (access(path, F_OK))
        return fail(ERROR_OBJECT_NOT_FOUND);
    if (ram_dir[0] && !strncmp(path, ram_dir, strlen(ram_dir)))
        return DOSTRUE;
    pthread_mutex_lock(&object_lock);
    for (int i = 0; i < OBJECTS; ++i)
        if (objects[i] && objects[i]->kind == K_FILE && objects[i]->exclusive && !strcmp(objects[i]->path, path))
            in_use = 1;
    pthread_mutex_unlock(&object_lock);
    if (in_use) {
        host_log("SetProtection(\"%s\"): it is open for writing, and FFS says 202 (object in use) to that\n",
                 string_at(r->d[1]));
        return fail(ERROR_OBJECT_IN_USE);
    }
    return DOSTRUE;
}
static uint32_t SetComment(struct regs *r, struct trap *t) { return DOSTRUE; }
static uint32_t SetFileDate(struct regs *r, struct trap *t) { return DOSTRUE; }

static uint32_t SameLock(struct regs *r, struct trap *t)
{
    struct object *a = lock_object(r->d[1]), *b = lock_object(r->d[2]);

    if (!a || !b)
        return 0xffffffffu;
    return !strcmp(a->path, b->path) ? 0 : 1;
}

static uint32_t name_into(const char *path, uint32_t buffer, uint32_t length)
{
    char name[PATH_MAX];

    amiga_name(path, name, sizeof(name));
    if (strlen(name) + 1 > length)
        return fail(ERROR_LINE_TOO_LONG);
    strcpy((char *)amiga + buffer, name);
    return DOSTRUE;
}

static uint32_t NameFromLock(struct regs *r, struct trap *t)
{
    struct object *o = lock_object(r->d[1]);

    return name_into(o ? o->path : volumes[0].path, r->d[2], r->d[3]);
}

static uint32_t NameFromFH(struct regs *r, struct trap *t)
{
    struct object *o = handle(r->d[1]);

    return o ? name_into(o->path, r->d[2], r->d[3]) : 0;
}

static uint32_t FilePart(struct regs *r, struct trap *t)
{
    const char *s = string_at(r->d[1]), *p = s, *c;

    if ((c = strrchr(p, '/')))
        p = c + 1;
    else if ((c = strrchr(p, ':')))
        p = c + 1;
    return r->d[1] + (uint32_t)(p - s);
}

static uint32_t PathPart(struct regs *r, struct trap *t)
{
    const char *s = string_at(r->d[1]), *p = s, *c;

    if ((c = strrchr(p, '/')))
        p = c;
    else if ((c = strrchr(p, ':')))
        p = c + 1;
    return r->d[1] + (uint32_t)(p - s);
}

static uint32_t AddPart(struct regs *r, struct trap *t)
{
    char *dir = (char *)amiga + r->d[1];
    const char *file = string_at(r->d[2]);
    size_t n = strlen(dir);

    if (strchr(file, ':')) {
        if (strlen(file) + 1 > r->d[3])
            return 0;
        memmove(dir, file, strlen(file) + 1);
        return DOSTRUE;
    }
    if (n + 1 + strlen(file) + 1 > r->d[3])
        return 0;
    if (n && dir[n - 1] != ':' && dir[n - 1] != '/')
        strcat(dir, "/");
    strcat(dir, file);
    return DOSTRUE;
}

/* --- time ---------------------------------------------------------------------------- */

static uint32_t DateStamp(struct regs *r, struct trap *t)
{
    struct timeval now;

    gettimeofday(&now, 0);
    date_stamp(now.tv_sec, r->d[1]);
    wr32(r->d[1] + 8, rd32(r->d[1] + 8) + (uint32_t)(now.tv_usec / 20000));
    return r->d[1];
}

static uint32_t Delay(struct regs *r, struct trap *t)
{
    cpu_release();
    usleep(r->d[1] * 20000u);
    cpu_acquire();
    return 0;
}

static uint32_t CompareDates(struct regs *r, struct trap *t)
{
    for (int i = 0; i < 12; i += 4) {
        int32_t a = (int32_t)rd32(r->d[1] + (uint32_t)i), b = (int32_t)rd32(r->d[2] + (uint32_t)i);

        if (a != b)
            return a < b ? 1 : 0xffffffffu;
    }
    return 0;
}

/* --- the process ---------------------------------------------------------------------- */

static uint32_t IoErr(struct regs *r, struct trap *t) { return pr_handle(PR_RESULT2); }

static uint32_t SetIoErr(struct regs *r, struct trap *t)
{
    uint32_t old = pr_handle(PR_RESULT2);

    dos_set_ioerr(r->d[1]);
    return old;
}

static uint32_t Cli(struct regs *r, struct trap *t) { return baddr(pr_handle(PR_CLI)); }
static uint32_t GetArgStr(struct regs *r, struct trap *t) { return pr_handle(PR_ARGUMENTS); }

static uint32_t SetArgStr(struct regs *r, struct trap *t)
{
    uint32_t old = pr_handle(PR_ARGUMENTS);

    wr32(me() + PR_ARGUMENTS, r->d[1]);
    return old;
}

static uint32_t GetConsoleTask(struct regs *r, struct trap *t) { return pr_handle(PR_CONSOLETASK); }
static uint32_t GetFileSysTask(struct regs *r, struct trap *t) { return pr_handle(PR_FILESYSTEMTASK); }

static uint32_t SetConsoleTask(struct regs *r, struct trap *t)
{
    uint32_t old = pr_handle(PR_CONSOLETASK);

    wr32(me() + PR_CONSOLETASK, r->d[1]);
    return old;
}

static uint32_t GetProgramName(struct regs *r, struct trap *t)
{
    uint32_t cli = baddr(pr_handle(PR_CLI));
    char name[256];

    if (!cli || !r->d[2])
        return 0;
    rd_bstr(rd32(cli + CLI_COMMANDNAME), name, sizeof(name));
    snprintf((char *)amiga + r->d[1], r->d[2], "%s", name);
    return strlen(name) < r->d[2] ? DOSTRUE : 0;
}

static uint32_t SetProgramName(struct regs *r, struct trap *t)
{
    uint32_t cli = baddr(pr_handle(PR_CLI));

    if (!cli)
        return 0;
    wr_bstr(baddr(rd32(cli + CLI_COMMANDNAME)), string_at(r->d[1]));
    return DOSTRUE;
}

static uint32_t GetCurrentDirName(struct regs *r, struct trap *t)
{
    return name_into(current_dir(), r->d[1], r->d[2]);
}

static uint32_t GetProgramDir(struct regs *r, struct trap *t) { return pr_handle(PR_HOMEDIR); }

static uint32_t SetProgramDir(struct regs *r, struct trap *t)
{
    uint32_t old = pr_handle(PR_HOMEDIR);

    wr32(me() + PR_HOMEDIR, r->d[1]);
    return old;
}

static uint32_t Exit(struct regs *r, struct trap *t)
{
    htask_exit_now(r->d[1]);
    return 0;
}

static uint32_t AllocDosObject(struct regs *r, struct trap *t)
{
    static const uint32_t sizes[] = {FH_SIZE, 16, FIB_BYTES, 68, CLI_SIZE, 32};
    uint32_t type = r->d[1], o;

    if (type >= sizeof(sizes) / sizeof(sizes[0]))
        return 0;
    o = mem_alloc_vec(sizes[type], MEMF_PUBLIC | MEMF_CLEAR);
    if (type == 3 && o) {       /* DOS_STDPKT: the packet after the message, linked */
        wr32(o + 10, o + 20);
        wr32(o + 20, o);
        return o + 20;
    }
    return o;
}

static uint32_t FreeDosObject(struct regs *r, struct trap *t)
{
    if (r->d[2])
        mem_free_vec(r->d[1] == 3 ? r->d[2] - 20 : r->d[2]);
    return 0;
}

static const char *fault_text(uint32_t code)
{
    switch (code) {
    case ERROR_NO_FREE_STORE: return "not enough memory available";
    case ERROR_BAD_TEMPLATE: return "bad template";
    case ERROR_BAD_NUMBER: return "bad number";
    case ERROR_REQUIRED_ARG_MISSING: return "required argument missing";
    case ERROR_TOO_MANY_ARGS: return "wrong number of arguments";
    case ERROR_LINE_TOO_LONG: return "argument line invalid or too long";
    case ERROR_OBJECT_IN_USE: return "object is in use";
    case ERROR_OBJECT_EXISTS: return "object already exists";
    case ERROR_DIR_NOT_FOUND: return "directory not found";
    case ERROR_OBJECT_NOT_FOUND: return "object not found";
    case ERROR_OBJECT_WRONG_TYPE: return "object is not of required type";
    case ERROR_WRITE_PROTECTED: return "disk is write-protected";
    case ERROR_DIRECTORY_NOT_EMPTY: return "directory not empty";
    case ERROR_SEEK_ERROR: return "seek error";
    case ERROR_DISK_FULL: return "disk is full";
    case ERROR_NO_MORE_ENTRIES: return "no more entries in directory";
    }
    return 0;
}

static uint32_t Fault(struct regs *r, struct trap *t)
{
    const char *text = fault_text(r->d[1]), *header = string_at(r->d[2]);
    char line[300];

    if (text)
        snprintf(line, sizeof(line), "%s%s%s", header, *header ? ": " : "", text);
    else
        snprintf(line, sizeof(line), "%s%serror %u", header, *header ? ": " : "", r->d[1]);
    if (!r->d[4])
        return 0;
    snprintf((char *)amiga + r->d[3], r->d[4], "%s", line);
    return (uint32_t)strlen((char *)amiga + r->d[3]);
}

static uint32_t PrintFault(struct regs *r, struct trap *t)
{
    const char *text = fault_text(r->d[1]), *header = string_at(r->d[2]);
    struct object *o = handle(pr_handle(PR_CES) ? pr_handle(PR_CES) : pr_handle(PR_COS));
    char line[300];
    int n;

    if (!r->d[1])
        return 0;
    if (text)
        n = snprintf(line, sizeof(line), "%s%s%s\n", header, *header ? ": " : "", text);
    else
        n = snprintf(line, sizeof(line), "%s%serror %u\n", header, *header ? ": " : "", r->d[1]);
    if (o && o->kind != K_NIL && write(o->fd, line, (size_t)n) < 0)
        return 0;
    return DOSTRUE;
}

static uint32_t GetVar(struct regs *r, struct trap *t)
{
    char path[PATH_MAX], name[300];
    int fd;
    ssize_t n;

    snprintf(name, sizeof(name), "ENV:%s", string_at(r->d[1]));
    if (!r->d[3] || !host_name(name, path, sizeof(path)) || (fd = open(path, O_RDONLY)) < 0) {
        dos_set_ioerr(ERROR_OBJECT_NOT_FOUND);
        return 0xffffffffu;
    }
    n = read(fd, amiga + r->d[2], r->d[3] - 1);
    close(fd);
    if (n < 0)
        n = 0;
    if ((r->d[4] & 0x100) == 0)     /* not GVF_BINARY_VAR: to the first newline */
        for (ssize_t i = 0; i < n; ++i)
            if (amiga[r->d[2] + i] == '\n') {
                n = i;
                break;
            }
    amiga[r->d[2] + n] = 0;
    return (uint32_t)n;
}

static uint32_t SetVar(struct regs *r, struct trap *t)
{
    char path[PATH_MAX], name[300];
    int fd;
    uint32_t length = r->d[3] == 0xffffffffu ? (uint32_t)strlen(string_at(r->d[2])) : r->d[3];

    snprintf(name, sizeof(name), "ENV:%s", string_at(r->d[1]));
    if (!host_name(name, path, sizeof(path)) || (fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644)) < 0)
        return 0;
    if (write(fd, amiga + r->d[2], length) < 0)
        length = 0;
    close(fd);
    return DOSTRUE;
}

static uint32_t DeleteVar(struct regs *r, struct trap *t)
{
    char path[PATH_MAX], name[300];

    snprintf(name, sizeof(name), "ENV:%s", string_at(r->d[1]));
    return host_name(name, path, sizeof(path)) && !unlink(path) ? DOSTRUE : 0;
}

static uint32_t FindVar(struct regs *r, struct trap *t) { return 0; }

static uint32_t StrToLong(struct regs *r, struct trap *t)
{
    const char *s = string_at(r->d[1]), *p = s;
    char *end;
    long v;

    while (*p == ' ' || *p == '\t')
        ++p;
    v = strtol(p, &end, 10);
    if (end == p)
        return 0xffffffffu;
    wr32(r->d[2], (uint32_t)v);
    return (uint32_t)(end - s);
}

static uint32_t CheckSignal(struct regs *r, struct trap *t)
{
    uint32_t task = me(), got;

    sched_lock();
    got = rd32(task + TC_SIGRECVD) & r->d[1];
    wr32(task + TC_SIGRECVD, rd32(task + TC_SIGRECVD) & ~got);
    sched_unlock();
    return got;
}

static uint32_t DeviceProc(struct regs *r, struct trap *t) { return fs_port; }
static uint32_t IsFileSystem(struct regs *r, struct trap *t) { return DOSTRUE; }
static uint32_t MaxCli(struct regs *r, struct trap *t) { return 1; }
static uint32_t dos_false(struct regs *r, struct trap *t) { return 0; }
static uint32_t dos_true(struct regs *r, struct trap *t) { return DOSTRUE; }

static uint32_t SystemTagList(struct regs *r, struct trap *t)
{
    host_log("SystemTagList(\"%s\"): the harness has no shell\n", string_at(r->d[1]));
    return 0xffffffffu;
}

/* --- patterns -------------------------------------------------------------------------- */

/* ParsePattern: AmigaDOS wildcards (#?, ?, #x, (a|b), ~) copied; 1 if wild */
static uint32_t ParsePattern(struct regs *r, struct trap *t)
{
    const char *s = string_at(r->d[1]);
    int wild = strpbrk(s, "#?(|~*[") != 0;

    if (strlen(s) * 2 + 2 > r->d[3])
        return 0xffffffffu;
    strcpy((char *)amiga + r->d[2], s);
    return wild ? 1 : 0;
}

static int match(const char *p, const char *s, int nocase)
{
    for (;; ++p, ++s) {
        if (p[0] == '#' && p[1] == '?') {
            for (p += 2;; ++s) {
                if (match(p, s, nocase))
                    return 1;
                if (!*s)
                    return 0;
            }
        }
        if (*p == '*') {
            for (++p;; ++s) {
                if (match(p, s, nocase))
                    return 1;
                if (!*s)
                    return 0;
            }
        }
        if (!*p)
            return !*s;
        if (!*s)
            return 0;
        if (*p == '?')
            continue;
        if (nocase ? tolower((unsigned char)*p) != tolower((unsigned char)*s) : *p != *s)
            return 0;
    }
}

static uint32_t MatchPattern(struct regs *r, struct trap *t)
{
    return match(string_at(r->d[1]), string_at(r->d[2]), 0) ? DOSTRUE : 0;
}

static uint32_t MatchPatternNoCase(struct regs *r, struct trap *t)
{
    return match(string_at(r->d[1]), string_at(r->d[2]), 1) ? DOSTRUE : 0;
}

/* --- ReadArgs ---------------------------------------------------------------------------- */

#define RDA_BUFFER 0
#define RDA_LENGTH 4
#define RDA_CURCHR 8
#define RDA_DALIST 12
#define RDA_FLAGS 28
#define RDARGS_SIZE 32

struct item {
    char names[4][32];
    int name_count;
    int a, k, s, n, m, f, t;
};

static int parse_template(const char *template, struct item *items, int most)
{
    int count = 0;

    while (*template && count < most) {
        struct item *it = &items[count++];
        char part[128];
        size_t n = strcspn(template, ",");
        char *p, *slash;

        memset(it, 0, sizeof(*it));
        if (n >= sizeof(part))
            n = sizeof(part) - 1;
        memcpy(part, template, n);
        part[n] = 0;
        template += n + (template[n] == ',');
        slash = strchr(part, '/');
        for (p = slash; p && *p; ++p) {
            switch (toupper((unsigned char)p[1])) {
            case 'A': it->a = 1; break;
            case 'K': it->k = 1; break;
            case 'S': it->s = 1; break;
            case 'N': it->n = 1; break;
            case 'M': it->m = 1; break;
            case 'F': it->f = 1; break;
            case 'T': it->t = 1; break;
            }
            p = strchr(p + 1, '/');
            if (!p)
                break;
            --p;
        }
        if (slash)
            *slash = 0;
        for (p = strtok(part, "="); p && it->name_count < 4; p = strtok(0, "="))
            snprintf(it->names[it->name_count++], 32, "%s", p);
    }
    return count;
}

/* the words of an argument line: quotes as AmigaDOS has them ("*" escapes, "*N" newline) */
static int split_line(const char *line, char words[][256], int most, const char **rests)
{
    int n = 0;

    for (;;) {
        char *w;
        int i = 0;

        while (*line == ' ' || *line == '\t')
            ++line;
        if (!*line || *line == '\n' || *line == ';' || n == most)
            break;
        rests[n] = line;
        w = words[n++];
        if (*line == '"') {
            for (++line; *line && *line != '"' && *line != '\n' && i < 255; ++line) {
                if (*line == '*' && line[1]) {
                    ++line;
                    w[i++] = (*line == 'N' || *line == 'n') ? '\n' : (*line == 'E' || *line == 'e') ? 27 : *line;
                } else {
                    w[i++] = *line;
                }
            }
            if (*line == '"')
                ++line;
        } else {
            while (*line && *line != ' ' && *line != '\t' && *line != '\n' && i < 255)
                w[i++] = *line++;
        }
        w[i] = 0;
    }
    return n;
}

static int keyword_of(struct item *items, int count, const char *word, const char **value)
{
    char key[256];
    const char *equal = strchr(word, '=');
    size_t n = equal ? (size_t)(equal - word) : strlen(word);

    if (n >= sizeof(key))
        return -1;
    memcpy(key, word, n);
    key[n] = 0;
    *value = equal ? equal + 1 : 0;
    for (int i = 0; i < count; ++i)
        for (int j = 0; j < items[i].name_count; ++j)
            if (!strcasecmp(items[i].names[j], key))
                return i;
    return -1;
}

static uint32_t ReadArgs(struct regs *r, struct trap *t)
{
    struct item items[64];
    char words[128][256];
    const char *rests[128];
    int used[128] = {0}, count, word_count, filled[64] = {0};
    const char *template = string_at(r->d[1]), *line;
    uint32_t array = r->d[2], rdargs = r->d[3], memory;
    char buffer[4096];
    uint32_t at;

    if (!rdargs) {
        rdargs = mem_alloc_vec(RDARGS_SIZE, MEMF_PUBLIC | MEMF_CLEAR);
        wr32(rdargs + RDA_FLAGS, 0x80000000u);     /* ours: free it in FreeArgs */
    }
    if (rd32(rdargs + RDA_BUFFER)) {
        uint32_t n = rd32(rdargs + RDA_LENGTH) - rd32(rdargs + RDA_CURCHR);

        if (n >= sizeof(buffer))
            n = sizeof(buffer) - 1;
        memcpy(buffer, amiga + rd32(rdargs + RDA_BUFFER) + rd32(rdargs + RDA_CURCHR), n);
        buffer[n] = 0;
        line = buffer;
    } else {
        line = string_at(pr_handle(PR_ARGUMENTS));
    }
    count = parse_template(template, items, 64);
    word_count = split_line(line, words, 128, rests);
    /* our memory for the values, freed by FreeArgs: 64 KiB is plenty */
    memory = mem_alloc_vec(65536, MEMF_PUBLIC | MEMF_CLEAR);
    wr32(rdargs + RDA_DALIST, memory);
    at = memory;
    if (word_count == 1 && !strcmp(words[0], "?")) {
        /* the template, as help: not asked for again here */
        return fail(ERROR_REQUIRED_ARG_MISSING);
    }
    /* keywords first */
    for (int w = 0; w < word_count; ++w) {
        const char *value;
        int i = keyword_of(items, count, words[w], &value);

        if (i < 0 || (filled[i] && !items[i].m))
            continue;
        if (items[i].s || items[i].t) {
            wr32(array + 4u * (uint32_t)i, DOSTRUE);
            filled[i] = used[w] = 1;
            continue;
        }
        if (!value) {
            if (w + 1 >= word_count)
                return fail(ERROR_REQUIRED_ARG_MISSING);
            used[w] = 1;
            value = words[++w];
            if (items[i].f)
                value = rests[w];
        }
        used[w] = 1;
        if (items[i].n) {
            char *end;
            long v = strtol(value, &end, 10);

            if (end == value)
                return fail(ERROR_BAD_NUMBER);
            wr32(at, (uint32_t)v);
            wr32(array + 4u * (uint32_t)i, at);
            at += 4;
        } else {
            strcpy((char *)amiga + at, value);
            if (items[i].f) {
                size_t n = strlen((char *)amiga + at);

                while (n && (amiga[at + n - 1] == '\n' || amiga[at + n - 1] == ' '))
                    amiga[at + --n] = 0;
                for (int x = w; x < word_count; ++x)
                    used[x] = 1;
            }
            wr32(array + 4u * (uint32_t)i, at);
            at += (uint32_t)strlen(value) + 1;
            at = (at + 3) & ~3u;
        }
        filled[i] = 1;
    }
    /* then the rest, in order */
    for (int i = 0, w = 0; i < count; ++i) {
        if (filled[i] || items[i].k || items[i].s || items[i].t)
            continue;
        while (w < word_count && used[w])
            ++w;
        if (w >= word_count)
            break;
        if (items[i].m) {
            uint32_t list = at, n = 0;
            int x;

            for (x = w; x < word_count; ++x)
                if (!used[x])
                    ++n;
            at += 4 * (n + 1);
            for (x = w, n = 0; x < word_count; ++x)
                if (!used[x]) {
                    strcpy((char *)amiga + at, words[x]);
                    wr32(list + 4 * n++, at);
                    at = (at + (uint32_t)strlen(words[x]) + 4) & ~3u;
                    used[x] = 1;
                }
            wr32(list + 4 * n, 0);
            wr32(array + 4u * (uint32_t)i, list);
        } else if (items[i].f) {
            strcpy((char *)amiga + at, rests[w]);
            {
                size_t n = strlen((char *)amiga + at);

                while (n && (amiga[at + n - 1] == '\n' || amiga[at + n - 1] == ' '))
                    amiga[at + --n] = 0;
            }
            wr32(array + 4u * (uint32_t)i, at);
            at = (at + (uint32_t)strlen((char *)amiga + at) + 4) & ~3u;
            for (; w < word_count; ++w)
                used[w] = 1;
        } else if (items[i].n) {
            char *end;
            long v = strtol(words[w], &end, 10);

            if (end == words[w])
                return fail(ERROR_BAD_NUMBER);
            wr32(at, (uint32_t)v);
            wr32(array + 4u * (uint32_t)i, at);
            at += 4;
            used[w] = 1;
        } else {
            strcpy((char *)amiga + at, words[w]);
            wr32(array + 4u * (uint32_t)i, at);
            at = (at + (uint32_t)strlen(words[w]) + 4) & ~3u;
            used[w] = 1;
        }
        filled[i] = 1;
    }
    for (int w = 0; w < word_count; ++w)
        if (!used[w])
            return fail(ERROR_TOO_MANY_ARGS);
    for (int i = 0; i < count; ++i)
        if (items[i].a && !filled[i])
            return fail(ERROR_REQUIRED_ARG_MISSING);
    return rdargs;
}

static uint32_t FreeArgs(struct regs *r, struct trap *t)
{
    uint32_t rdargs = r->d[1];

    if (!rdargs)
        return 0;
    mem_free_vec(rd32(rdargs + RDA_DALIST));
    wr32(rdargs + RDA_DALIST, 0);
    if (rd32(rdargs + RDA_FLAGS) & 0x80000000u)
        mem_free_vec(rdargs);
    return 0;
}

static uint32_t FindArg(struct regs *r, struct trap *t)
{
    struct item items[64];
    int count = parse_template(string_at(r->d[1]), items, 64);

    for (int i = 0; i < count; ++i)
        for (int j = 0; j < items[i].name_count; ++j)
            if (!strcasecmp(items[i].names[j], string_at(r->d[2])))
                return (uint32_t)i;
    return 0xffffffffu;
}

/* --- LoadSeg ------------------------------------------------------------------------------ */

#define HUNK_UNIT 0x3e7
#define HUNK_NAME 0x3e8
#define HUNK_CODE 0x3e9
#define HUNK_DATA 0x3ea
#define HUNK_BSS 0x3eb
#define HUNK_RELOC32 0x3ec
#define HUNK_RELOC16 0x3ed
#define HUNK_RELOC8 0x3ee
#define HUNK_EXT 0x3ef
#define HUNK_SYMBOL 0x3f0
#define HUNK_DEBUG 0x3f1
#define HUNK_END 0x3f2
#define HUNK_HEADER 0x3f3
#define HUNK_DREL32 0x3f7
#define HUNK_RELOC32SHORT 0x3fc
#define HUNK_RELRELOC32 0x3fd

static uint32_t be(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

static uint32_t load_hunks(const uint8_t *file, size_t size, const char *what)
{
    size_t at = 0;
    uint32_t count, first, last, *addresses = 0, *sizes = 0, current = 0, seglist = 0, i;

#define NEED(n) do { if (at + (n) > size) goto bad; } while (0)
#define LONG() (at += 4, be(file + at - 4))
    NEED(8);
    if (LONG() != HUNK_HEADER)
        goto bad;
    while (LONG())                      /* resident library names: none in a load file */
        NEED(4);
    NEED(12);
    count = LONG();
    first = LONG();
    last = LONG();
    if (last < first || last - first + 1 > count || count > 4096)
        goto bad;
    count = last - first + 1;
    addresses = calloc(count, sizeof(uint32_t));
    sizes = calloc(count, sizeof(uint32_t));
    for (i = 0; i < count; ++i) {
        uint32_t s;

        NEED(4);
        s = LONG();
        if ((s & 0xc0000000u) == 0xc0000000u) {
            NEED(4);
            (void)LONG();
        }
        sizes[i] = (s & 0x3fffffffu) * 4;
        addresses[i] = mem_alloc(sizes[i] + 8, MEMF_PUBLIC | MEMF_CLEAR);
        if (!addresses[i])
            goto bad;
        wr32(addresses[i], sizes[i] + 8);
        if (i)      /* the previous one's "next": before its data */
            wr32(addresses[i - 1] - 4, bptr(addresses[i] + 4));
        addresses[i] += 8;              /* the data */
        if (getenv("PPC_HOST_SEGMENTS"))     /* where a pc of a crash is */
            fprintf(stderr, "host: %s hunk %u at 0x%08x, %u bytes\n", what, i, addresses[i], sizes[i]);
    }
    seglist = bptr(addresses[0] - 4);
    while (at + 4 <= size) {
        uint32_t type = LONG() & 0x3fffffffu;

        switch (type) {
        case HUNK_CODE:
        case HUNK_DATA:
        case HUNK_BSS: {
            uint32_t longs;

            NEED(4);
            longs = LONG() & 0x3fffffffu;
            if (current >= count || longs * 4 > sizes[current])
                goto bad;
            if (type != HUNK_BSS) {
                NEED((size_t)longs * 4);
                memcpy(amiga + addresses[current], file + at, (size_t)longs * 4);
                at += (size_t)longs * 4;
            }
            break;
        }
        case HUNK_RELOC32:
        case HUNK_RELRELOC32:
            for (;;) {
                uint32_t n, target;

                NEED(4);
                n = LONG();
                if (!n)
                    break;
                NEED(4 + (size_t)n * 4);
                target = LONG();
                if (target >= count || current >= count)
                    goto bad;
                while (n--) {
                    uint32_t offset = LONG(), spot = addresses[current] + offset;

                    if (offset + 4 > sizes[current])
                        goto bad;
                    wr32(spot, rd32(spot) + addresses[target] - (type == HUNK_RELRELOC32 ? spot : 0));
                }
            }
            break;
        case HUNK_RELOC32SHORT:
        case HUNK_DREL32: {
            size_t start = at;

            for (;;) {
                uint32_t n, target;

                NEED(2);
                n = (uint32_t)file[at] << 8 | file[at + 1];
                at += 2;
                if (!n)
                    break;
                NEED(2 + (size_t)n * 2);
                target = (uint32_t)file[at] << 8 | file[at + 1];
                at += 2;
                if (target >= count || current >= count)
                    goto bad;
                while (n--) {
                    uint32_t offset = (uint32_t)file[at] << 8 | file[at + 1], spot = addresses[current] + offset;

                    at += 2;
                    if (offset + 4 > sizes[current])
                        goto bad;
                    wr32(spot, rd32(spot) + addresses[target]);
                }
            }
            if ((at - start) & 2)
                at += 2;
            break;
        }
        case HUNK_SYMBOL:
            for (;;) {
                uint32_t n;

                NEED(4);
                n = LONG() & 0xffffffu;
                if (!n)
                    break;
                NEED(((size_t)n + 1) * 4);
                at += ((size_t)n + 1) * 4;
            }
            break;
        case HUNK_DEBUG:
        case HUNK_NAME: {
            uint32_t n;

            NEED(4);
            n = LONG();
            NEED((size_t)n * 4);
            at += (size_t)n * 4;
            break;
        }
        case HUNK_END:
            ++current;
            break;
        default:
            host_log("%s: hunk type 0x%x the harness does not know (at %zu)\n", what, type, at - 4);
            goto bad;
        }
    }
    free(addresses);
    free(sizes);
    return seglist;
bad:
    host_log("%s: not a load file the harness can load\n", what);
    free(addresses);
    free(sizes);
    if (seglist)
        dos_unload_seg(seglist);
    return 0;
#undef NEED
#undef LONG
}

uint32_t dos_load_seg(const char *name)
{
    char path[PATH_MAX];
    FILE *f;
    uint8_t *data;
    long size;
    uint32_t seglist;

    if (!host_name(name, path, sizeof(path)) || !(f = fopen(path, "rb")))
        return fail(ERROR_OBJECT_NOT_FOUND);
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    data = malloc((size_t)size + 1);
    if (fread(data, 1, (size_t)size, f) != (size_t)size)
        size = 0;
    fclose(f);
    seglist = load_hunks(data, (size_t)size, name);
    free(data);
    if (!seglist)
        return fail(ERROR_FILE_NOT_OBJECT);
    if (host_trace)
        host_log("LoadSeg(\"%s\") = 0x%08x\n", name, baddr(seglist));
    return seglist;
}

void dos_unload_seg(uint32_t seglist)
{
    while (seglist) {
        uint32_t a = baddr(seglist), next = rd32(a);

        mem_free(a - 4, rd32(a - 4));
        seglist = next;
    }
}

static uint32_t LoadSeg(struct regs *r, struct trap *t) { return dos_load_seg(string_at(r->d[1])); }
static uint32_t UnLoadSeg(struct regs *r, struct trap *t) { dos_unload_seg(r->d[1]); return DOSTRUE; }

/* --- processes ---------------------------------------------------------------------------- */

static uint32_t tag_value(uint32_t tags, uint32_t tag, uint32_t fallback, int *present)
{
    for (uint32_t at = tags; at;) {
        uint32_t t = rd32(at), d = rd32(at + 4);

        switch (t) {
        case 0: at = 0; continue;
        case 1: at += 8; continue;
        case 2: at = d; continue;
        case 3: at += 8 * (d + 1); continue;
        }
        if (t == tag) {
            if (present)
                *present = 1;
            return d;
        }
        at += 8;
    }
    if (present)
        *present = 0;
    return fallback;
}

static void process_end(struct htask *t)
{
    uint32_t p = t->task;

    if (t->close_input && rd32(p + PR_CIS))
        Close(&(struct regs){.d = {0, rd32(p + PR_CIS)}}, 0);
    if (t->close_output && rd32(p + PR_COS))
        Close(&(struct regs){.d = {0, rd32(p + PR_COS)}}, 0);
    if (t->free_seglist && t->seglist)
        dos_unload_seg(t->seglist);
}

uint32_t dos_new_process(uint32_t tags)
{
    int present;
    uint32_t seglist = tag_value(tags, 0x800003e9u, 0, 0);
    uint32_t entry = tag_value(tags, 0x800003ebu, 0, 0);
    uint32_t stack = tag_value(tags, 0x800003f3u, 4000, 0);
    uint32_t name = tag_value(tags, 0x800003f4u, 0, 0);
    uint32_t parent = me(), p;
    struct htask *t;

    if (!entry && seglist)
        entry = baddr(seglist) + 4;
    if (!entry)
        return 0;
    p = exec_new_task_struct(name ? string_at(name) : "New Process", 1, stack);
    wr8(p + TC_NODE_PRI, (uint8_t)tag_value(tags, 0x800003f5u, 0, 0));
    wr32(p + PR_CIS, tag_value(tags, 0x800003ecu, 0, &present));
    if (!present)
        wr32(p + PR_CIS, new_handle(K_NIL, -1, "NIL:"));
    wr32(p + PR_COS, tag_value(tags, 0x800003edu, 0, &present));
    if (!present)
        wr32(p + PR_COS, new_handle(K_NIL, -1, "NIL:"));
    wr32(p + PR_CES, tag_value(tags, 0x800003f0u, 0, 0));
    {
        struct object *cd = parent && rd8(parent + TC_NODE_TYPE) == NT_PROCESS
                                ? lock_object(rd32(parent + PR_CURRENTDIR)) : 0;
        uint32_t lock = tag_value(tags, 0x800003f2u, 0, &present);

        wr32(p + PR_CURRENTDIR, present ? lock : new_lock(cd ? cd->path : volumes[0].path, SHARED_LOCK));
    }
    wr32(p + PR_HOMEDIR, tag_value(tags, 0x800003f8u, parent ? rd32(parent + PR_HOMEDIR) : 0, 0));
    wr32(p + PR_ARGUMENTS, tag_value(tags, 0x800003fdu, 0, 0));
    wr32(p + PR_CONSOLETASK, console_port);
    wr32(p + PR_FILESYSTEMTASK, fs_port);
    t = htask_new(p, entry, stack, 1);
    t->seglist = seglist;
    t->free_seglist = (int)tag_value(tags, 0x800003eau, seglist ? 1 : 0, 0);
    t->close_input = (int)tag_value(tags, 0x800003eeu, 1, 0);
    t->close_output = (int)tag_value(tags, 0x800003efu, 1, 0);
    t->on_exit = process_end;
    if (t->init_a0 == 0 && rd32(p + PR_ARGUMENTS)) {
        t->init_a0 = rd32(p + PR_ARGUMENTS);
        t->init_d0 = (uint32_t)strlen(string_at(t->init_a0));
    }
    if (host_trace)
        host_log("CreateNewProc \"%s\" at 0x%08x\n", name ? string_at(name) : "New Process", entry);
    htask_start(t);
    return p;
}

static uint32_t CreateNewProc(struct regs *r, struct trap *t) { return dos_new_process(r->d[1]); }

static uint32_t CreateProc(struct regs *r, struct trap *t)
{
    uint32_t tags = mem_alloc(48, MEMF_PUBLIC | MEMF_CLEAR), p;

    wr32(tags, 0x800003f4u);
    wr32(tags + 4, r->d[1]);
    wr32(tags + 8, 0x800003f5u);
    wr32(tags + 12, r->d[2]);
    wr32(tags + 16, 0x800003e9u);
    wr32(tags + 20, r->d[3]);
    wr32(tags + 24, 0x800003f3u);
    wr32(tags + 28, r->d[4]);
    wr32(tags + 32, 0x800003eau);
    wr32(tags + 36, 0);
    p = dos_new_process(tags);
    mem_free(tags, 48);
    return p ? p + PR_MSGPORT : 0;
}

/* The program, as a Shell would run it: its own process with a CLI. */
int dos_run_program(const char *name, const char *arguments, uint32_t stack_size)
{
    uint32_t seglist = dos_load_seg(name), p, cli, line, command;
    char path[PATH_MAX], home[PATH_MAX];
    const char *base = strrchr(name, '/') ? strrchr(name, '/') + 1 : strchr(name, ':') ? strchr(name, ':') + 1 : name;
    struct htask *t;

    if (!seglist)
        host_fail("cannot load \"%s\"\n", name);
    p = exec_new_task_struct(base, 1, stack_size);
    cli = mem_alloc(CLI_SIZE, MEMF_PUBLIC | MEMF_CLEAR);
    command = mem_alloc(256, MEMF_PUBLIC | MEMF_CLEAR);
    wr_bstr(command, base);
    wr32(cli + CLI_COMMANDNAME, bptr(command));
    {
        uint32_t s = mem_alloc(256, MEMF_PUBLIC | MEMF_CLEAR), prompt = mem_alloc(64, MEMF_PUBLIC | MEMF_CLEAR);

        amiga_name(current_dir(), path, sizeof(path));
        wr_bstr(s, path);
        wr32(cli + CLI_SETNAME, bptr(s));
        wr_bstr(prompt, "%N> ");
        wr32(cli + CLI_PROMPT, bptr(prompt));
    }
    wr32(cli + CLI_DEFAULTSTACK, stack_size / 4);
    wr32(cli + CLI_FAILLEVEL, 10);
    wr32(cli + CLI_MODULE, seglist);
    wr32(p + PR_CLI, bptr(cli));
    wr32(p + PR_CIS, dos_console_handle(1));
    wr32(p + PR_COS, dos_console_handle(0));
    wr32(p + PR_CES, dos_console_handle(0));
    wr32(cli + CLI_STANDARDINPUT, rd32(p + PR_CIS));
    wr32(cli + CLI_CURRENTINPUT, rd32(p + PR_CIS));
    wr32(cli + CLI_STANDARDOUTPUT, rd32(p + PR_COS));
    wr32(cli + CLI_CURRENTOUTPUT, rd32(p + PR_COS));
    wr32(cli + CLI_INTERACTIVE, 0);
    wr32(p + PR_CURRENTDIR, new_lock(volumes[0].path, SHARED_LOCK));
    if (!host_name(name, home, sizeof(home)))
        snprintf(home, sizeof(home), "%s", volumes[0].path);
    parent_of(home);
    wr32(p + PR_HOMEDIR, new_lock(home, SHARED_LOCK));
    wr32(p + PR_CONSOLETASK, console_port);
    wr32(p + PR_FILESYSTEMTASK, fs_port);
    line = mem_alloc((uint32_t)strlen(arguments) + 2, MEMF_PUBLIC | MEMF_CLEAR);
    sprintf((char *)amiga + line, "%s\n", arguments);
    wr32(p + PR_ARGUMENTS, line);
    t = htask_new(p, baddr(seglist) + 4, stack_size, 1);
    t->init_a0 = line;
    t->init_d0 = (uint32_t)strlen(arguments) + 1;
    wr32(p + PR_STACKBASE, bptr(t->stack + t->stack_size));
    htask_run_here(t);
    return (int)t->exit_code;
}

/* --- packets: what programs send to the handlers themselves -------------------------- */

static struct object *object_by_index(uint32_t index)
{
    return index && index <= OBJECTS ? objects[index - 1] : 0;
}

/* BSTR name, relative to a lock's directory */
static void packet_name(uint32_t lock, uint32_t bname, char *out, size_t size)
{
    struct object *o = lock_object(lock);

    rd_bstr(bname, out, size);
    cd_override = o ? o->path : 0;
}

static uint32_t packet(uint32_t port, int32_t action, const uint32_t *arg, uint32_t *res2)
{
    char name[512];
    struct regs q = {{0}};
    uint32_t result = 0;

    *res2 = 0;
    switch (action) {
    case 23:                    /* ACTION_EXAMINE_OBJECT */
    case 24:                    /* ACTION_EXAMINE_NEXT */
        q.d[1] = arg[0];
        q.d[2] = baddr(arg[1]);
        result = action == 23 ? Examine(&q, 0) : ExNext(&q, 0);
        break;
    case 1034: {                /* ACTION_EXAMINE_FH: fh_Arg1 */
        struct object *o = object_by_index(arg[0]);

        result = o && o->kind == K_FILE && fill_fib(o->path, baddr(arg[1]), 0) ? DOSTRUE : 0;
        break;
    }
    case 8:                     /* ACTION_LOCATE_OBJECT */
        packet_name(arg[0], arg[1], name, sizeof(name));
        result = dos_lock(name, (int32_t)arg[2]);
        break;
    case 15:                    /* ACTION_FREE_LOCK */
        q.d[1] = arg[0];
        UnLock(&q, 0);
        result = DOSTRUE;
        break;
    case 19:                    /* ACTION_COPY_DIR */
        q.d[1] = arg[0];
        result = DupLock(&q, 0);
        break;
    case 29:                    /* ACTION_PARENT */
        q.d[1] = arg[0];
        result = ParentDir(&q, 0);
        break;
    case 40:                    /* ACTION_SAME_LOCK */
        q.d[1] = arg[0];
        q.d[2] = arg[1];
        result = SameLock(&q, 0) == 0 ? DOSTRUE : 0;
        break;
    case 25:                    /* ACTION_DISK_INFO */
    case 26:                    /* ACTION_INFO */
        q.d[2] = baddr(action == 25 ? arg[0] : arg[1]);
        result = Info(&q, 0);
        break;
    case 1027:                  /* ACTION_IS_FILESYSTEM */
    case 994:                   /* ACTION_SCREEN_MODE */
    case 995:                   /* ACTION_CHANGE_SIGNAL */
    case 21:                    /* ACTION_SET_PROTECT */
    case 28:                    /* ACTION_SET_COMMENT */
    case 34:                    /* ACTION_SET_DATE */
    case 31:                    /* ACTION_FLUSH */
        result = DOSTRUE;
        break;
    case 16:                    /* ACTION_DELETE_OBJECT */
        packet_name(arg[0], arg[1], name, sizeof(name));
        q.d[1] = amiga_strdup(name);
        result = DeleteFile(&q, 0);
        mem_free_vec(q.d[1]);
        break;
    case 22:                    /* ACTION_CREATE_DIR */
        packet_name(arg[0], arg[1], name, sizeof(name));
        q.d[1] = amiga_strdup(name);
        result = CreateDir(&q, 0);
        mem_free_vec(q.d[1]);
        break;
    case 17: {                  /* ACTION_RENAME_OBJECT */
        char to[512], from_path[PATH_MAX], to_path[PATH_MAX];

        packet_name(arg[0], arg[1], name, sizeof(name));
        result = host_name(name, from_path, sizeof(from_path));
        packet_name(arg[2], arg[3], to, sizeof(to));
        result = result && host_name(to, to_path, sizeof(to_path)) && !rename(from_path, to_path) ? DOSTRUE : 0;
        break;
    }
    case 1004:                  /* ACTION_FINDUPDATE */
    case 1005:                  /* ACTION_FINDINPUT */
    case 1006: {                /* ACTION_FINDOUTPUT: into the caller's FileHandle */
        uint32_t fh, made;

        packet_name(arg[1], arg[2], name, sizeof(name));
        made = dos_open(name, (uint32_t)action);
        cd_override = 0;
        if (!made)
            break;
        fh = baddr(arg[0]);
        memcpy(amiga + fh, amiga + baddr(made), FH_SIZE);
        mem_free(baddr(made), FH_SIZE);
        result = DOSTRUE;
        break;
    }
    case 82:                    /* ACTION_READ: fh_Arg1, buffer, length */
    case 87: {                  /* ACTION_WRITE */
        struct object *o = object_by_index(arg[0]);

        result = o ? (uint32_t)(action == 82 ? host_read(o, arg[1], arg[2]) : host_write(o, arg[1], arg[2]))
                   : 0xffffffffu;
        break;
    }
    case 1008: {                /* ACTION_SEEK */
        struct object *o = object_by_index(arg[0]);
        off_t old;

        if (!o || o->kind != K_FILE) {
            result = 0xffffffffu;
            break;
        }
        old = lseek(o->fd, 0, SEEK_CUR);
        result = lseek(o->fd, (off_t)(int32_t)arg[1], (int32_t)arg[2] < 0 ? SEEK_SET : arg[2] ? SEEK_END : SEEK_CUR)
                 < 0 ? 0xffffffffu : (uint32_t)old;
        break;
    }
    case 1007:                  /* ACTION_END */
        object_free(arg[0]);
        result = DOSTRUE;
        break;
    case 20: {                  /* ACTION_WAIT_CHAR */
        struct pollfd pf = {stdin_fd, POLLIN, 0};

        result = poll(&pf, 1, 0) > 0 ? DOSTRUE : 0;
        break;
    }
    default:
        host_log("a packet the harness does not have: action %d to port 0x%08x (args %08x %08x %08x)\n", action,
                 port, arg[0], arg[1], arg[2]);
        *res2 = ERROR_ACTION_NOT_KNOWN;
        cd_override = 0;
        return 0;
    }
    cd_override = 0;
    if (!result)
        *res2 = pr_handle(PR_RESULT2);
    return result;
}

static uint32_t DoPkt(struct regs *r, struct trap *t)
{
    uint32_t args[5] = {r->d[3], r->d[4], r->d[5], r->d[6], r->d[7]}, res2, res1;

    res1 = packet(r->d[1], (int32_t)r->d[2], args, &res2);
    dos_set_ioerr(res2);
    return res1;
}

/* struct DosPacket: dp_Link 0, dp_Port 4, dp_Type 8, dp_Res1 12, dp_Res2 16, dp_Arg1 20... */
static uint32_t SendPkt(struct regs *r, struct trap *t)
{
    uint32_t dp = r->d[1], args[5], res2;

    for (int i = 0; i < 5; ++i)
        args[i] = rd32(dp + 20 + 4 * (uint32_t)i);
    wr32(dp + 12, packet(r->d[2], (int32_t)rd32(dp + 8), args, &res2));
    wr32(dp + 16, res2);
    wr32(dp + 4, r->d[2]);
    {
        uint32_t message = rd32(dp);

        wr32(message + 10, dp);         /* ln_Name: the packet */
        wr32(message + MN_REPLYPORT, r->d[3]);
        exec_reply_msg(message);
    }
    return 0;
}

static uint32_t WaitPkt(struct regs *r, struct trap *t)
{
    uint32_t port = me() + PR_MSGPORT, message;

    exec_wait_port(port);
    message = exec_get_msg(port);
    return message ? rd32(message + 10) : 0;
}

static const struct c_function dos_functions[] = {
    {"DoPkt", DoPkt}, {"SendPkt", SendPkt}, {"WaitPkt", WaitPkt},
    {"Open", Open}, {"Close", Close}, {"Read", Read}, {"Write", Write}, {"Input", Input}, {"Output", Output},
    {"SelectInput", SelectInput}, {"SelectOutput", SelectOutput}, {"Seek", Seek}, {"SetFileSize", SetFileSize},
    {"IsInteractive", IsInteractive}, {"WaitForChar", WaitForChar}, {"SetMode", SetMode},
    {"FGetC", FGetC}, {"UnGetC", UnGetC}, {"FPutC", FPutC}, {"FRead", FRead}, {"FWrite", FWrite},
    {"FGets", FGets}, {"FPuts", FPuts}, {"Flush", Flush}, {"SetVBuf", SetVBuf}, {"VFPrintf", VFPrintf},
    {"VPrintf", VPrintf}, {"PutStr", PutStr}, {"WriteChars", WriteChars},
    {"Lock", Lock}, {"UnLock", UnLock}, {"DupLock", DupLock}, {"DupLockFromFH", DupLockFromFH},
    {"OpenFromLock", OpenFromLock}, {"ParentDir", ParentDir}, {"ParentOfFH", ParentOfFH},
    {"CurrentDir", CurrentDir}, {"Examine", Examine}, {"ExNext", ExNext}, {"ExamineFH", ExamineFH},
    {"Info", Info}, {"CreateDir", CreateDir}, {"DeleteFile", DeleteFile}, {"Rename", Rename},
    {"SetProtection", SetProtection}, {"SetComment", SetComment}, {"SetFileDate", SetFileDate},
    {"SameLock", SameLock}, {"NameFromLock", NameFromLock}, {"NameFromFH", NameFromFH},
    {"FilePart", FilePart}, {"PathPart", PathPart}, {"AddPart", AddPart},
    {"DateStamp", DateStamp}, {"Delay", Delay}, {"CompareDates", CompareDates},
    {"IoErr", IoErr}, {"SetIoErr", SetIoErr}, {"Cli", Cli}, {"GetArgStr", GetArgStr}, {"SetArgStr", SetArgStr},
    {"GetConsoleTask", GetConsoleTask}, {"SetConsoleTask", SetConsoleTask}, {"GetFileSysTask", GetFileSysTask},
    {"GetProgramName", GetProgramName}, {"SetProgramName", SetProgramName},
    {"GetCurrentDirName", GetCurrentDirName}, {"SetCurrentDirName", dos_true},
    {"GetProgramDir", GetProgramDir}, {"SetProgramDir", SetProgramDir}, {"Exit", Exit},
    {"AllocDosObject", AllocDosObject}, {"FreeDosObject", FreeDosObject}, {"Fault", Fault},
    {"PrintFault", PrintFault}, {"GetVar", GetVar}, {"SetVar", SetVar}, {"DeleteVar", DeleteVar},
    {"FindVar", FindVar}, {"StrToLong", StrToLong}, {"CheckSignal", CheckSignal},
    {"DeviceProc", DeviceProc}, {"IsFileSystem", IsFileSystem}, {"MaxCli", MaxCli},
    {"SystemTagList", SystemTagList}, {"ParsePattern", ParsePattern}, {"ParsePatternNoCase", ParsePattern},
    {"MatchPattern", MatchPattern}, {"MatchPatternNoCase", MatchPatternNoCase}, {"ReadArgs", ReadArgs},
    {"FreeArgs", FreeArgs}, {"FindArg", FindArg}, {"LoadSeg", LoadSeg}, {"UnLoadSeg", UnLoadSeg},
    {"CreateNewProc", CreateNewProc}, {"CreateProc", CreateProc}, {"StartNotify", dos_false},
    {"EndNotify", dos_false}, {"ErrorReport", dos_false}, {"AssignLock", dos_true}, {"AssignLate", dos_true},
    {"AssignPath", dos_true}, {"AssignAdd", dos_true}, {"Inhibit", dos_true},
    {0, 0},
};

void dos_init(const char *root, const char *ram)
{
    char path[PATH_MAX];

    add_volume("SYS", root);
    snprintf(ram_dir, sizeof(ram_dir), "%s", ram);
    add_volume("RAM", ram);
    snprintf(path, sizeof(path), "%s/T", ram);
    mkdir(path, 0755);
    add_volume("T", path);
    snprintf(path, sizeof(path), "%s/ENV", ram);
    mkdir(path, 0755);
    add_volume("ENV", path);
    add_volume("ENVARC", path);
    snprintf(path, sizeof(path), "%s/LIBS", root);
    add_volume("LIBS", path);
    snprintf(path, sizeof(path), "%s/C", root);
    add_volume("C", path);
    snprintf(path, sizeof(path), "%s/S", root);
    add_volume("S", path);
    snprintf(path, sizeof(path), "%s/DEVS", root);
    add_volume("DEVS", path);
    snprintf(path, sizeof(path), "%s/FONTS", root);
    add_volume("FONTS", path);
    fs_port = host_low_alloc(MSGPORT_SIZE);
    console_port = host_low_alloc(MSGPORT_SIZE);
    hl_new(fs_port + MP_MSGLIST);
    hl_new(console_port + MP_MSGLIST);
    wr8(fs_port + MP_FLAGS, 2);         /* PA_IGNORE: packets to it are not answered */
    wr8(console_port + MP_FLAGS, 2);
    dosbase_address = c_library("dos.library", "dos", 40, 350, dos_functions);
    console_out_interactive = isatty(stdout_fd);
}

void dos_set_console(int in_fd, int out_fd, int in_interactive, int out_interactive)
{
    stdin_fd = in_fd;
    stdout_fd = out_fd;
    console_in_interactive = in_interactive;
    console_out_interactive = out_interactive;
}
