/* SPDX-License-Identifier: MIT */
/* ppc_host: amithlon-ppc without Amithlon. The daemon's own code (the CPU,
 * WarpOS, PowerUp) runs as it does next to the emulator; the 68k side is
 * Musashi running the real 68k programs and libraries (powerpc.library,
 * ppc.library, runelf), with exec and dos written here in C on the host's
 * files. The Amithlon glue (the resolver at 0xdff1fc, open_elf and the
 * ppcn_* functions of powerpc.elf) and the Signal ring are ours too.
 *
 * One host thread for every 68k task; only the one that holds "the CPU"
 * runs Musashi. A task that waits gives the CPU away. */
#ifndef PPC_HOST_H
#define PPC_HOST_H

#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include "../../userspace/ppc/ppc_daemon.h"

/* --- memory ------------------------------------------------------------------------ */

#define HOST_RAM_END 0x20000000u        /* 512 MiB of Amiga memory */
#define HOST_HEAP_START 0x01000000u     /* below: our own structures */
#define HOST_LOW_END 0x00f00000u        /* the low area, for host_low_alloc */

extern uint32_t ppc_host_memory_end;

uint32_t mem_alloc(uint32_t size, uint32_t attributes); /* AllocMem */
void mem_free(uint32_t address, uint32_t size);
uint32_t mem_alloc_vec(uint32_t size, uint32_t attributes);
void mem_free_vec(uint32_t address);
uint32_t mem_avail(uint32_t attributes);
uint32_t host_low_alloc(uint32_t size); /* never freed */

uint32_t amiga_strdup(const char *s);
void wr_bstr(uint32_t address, const char *s);  /* a BCPL string */
char *rd_bstr(uint32_t bptr, char *out, size_t size);

#define MEMF_PUBLIC 1u
#define MEMF_CHIP 2u
#define MEMF_FAST 4u
#define MEMF_CLEAR 0x10000u
#define MEMF_LARGEST 0x20000u

/* --- lists ------------------------------------------------------------------------ */

void hl_new(uint32_t list);
void hl_add_tail(uint32_t list, uint32_t node);
void hl_add_head(uint32_t list, uint32_t node);
void hl_remove(uint32_t node);
uint32_t hl_rem_head(uint32_t list);
uint32_t hl_rem_tail(uint32_t list);
void hl_enqueue(uint32_t list, uint32_t node);
uint32_t hl_find_name(uint32_t list, const char *name);
int hl_empty(uint32_t list);

/* --- the 68k CPU and its tasks ---------------------------------------------------- */

struct regs {
    uint32_t d[8], a[8];
};

struct htask {
    struct htask *next;
    uint32_t task;              /* struct Task or Process */
    int process;
    pthread_t thread;
    pthread_cond_t wake;
    int waiting;                /* in Wait (or another wait of ours) */
    int done;                   /* nested calls: the innermost has returned */
    int depth;
    int forbid;                 /* Forbid/Disable: no other task runs */
    void *context;              /* Musashi's, while another task has the CPU */
    uint32_t entry, stack, stack_size;
    uint32_t init_d0, init_a0;  /* for a program: the argument string */
    uint32_t exit_code;
    int exited;
    void (*on_exit)(struct htask *t);
    uint32_t seglist;           /* to unload when it ends (CreateNewProc, NP_FreeSeglist) */
    int free_seglist;
    uint32_t close_input, close_output;
    uint32_t user;              /* for the creator */
};

void cpu_init(void);
struct htask *task_of(uint32_t task);
struct htask *task_self(void);
struct htask *htask_new(uint32_t task, uint32_t entry, uint32_t stack_size, int process);
void htask_start(struct htask *t);      /* its thread: runs entry until rts */
void htask_run_here(struct htask *t);   /* the same, on the calling thread (the main program) */

/* while holding the CPU: */
uint32_t call68k(uint32_t address, struct regs *r);    /* r: in and out; returns d0 */
void cpu_release(void);                 /* before blocking on the host */
void cpu_acquire(void);
void sched_lock(void);
void sched_unlock(void);
void sched_wait(pthread_cond_t *cond);  /* with sched_lock held, the CPU given away */
void sched_broadcast(void);             /* something changed for the waiters of sched_wait_any */
void sched_wait_any(void);              /* with sched_lock held: until sched_broadcast */
/* with sched_lock held, by a thread that is not a 68k task: until "cond" or "until" */
void sched_timed_wait(pthread_cond_t *cond, const struct timespec *until);
struct htask *host_tasks_for_find(void);    /* with sched_lock held */
void htask_exit_now(uint32_t code);

/* exec's signals, from any host thread */
void host_signal(uint32_t task, uint32_t mask);
uint32_t host_wait(uint32_t mask);      /* while holding the CPU */

/* --- library calls ------------------------------------------------------------- */

struct trap;
typedef uint32_t (*trap_fn)(struct regs *r, struct trap *trap);

struct trap {
    trap_fn fn;
    const char *library, *name;
    int lvo;
    uint32_t base;
    void *user;
};

struct fd_function {
    const char *library, *name;
    int lvo;
    const char *regs;
};
extern const struct fd_function fd_functions[];

struct c_function {
    const char *name;
    trap_fn fn;
};

uint32_t trap_new(trap_fn fn, const char *library, const char *name, int lvo, uint32_t base, void *user);
uint32_t trap_code(uint32_t trap);      /* an A-line opcode */
/* A library made of C functions: the fd names of "fd_library", "functions"
 * for those we have, a trap that says what is missing for the others. */
uint32_t c_library(const char *name, const char *fd_library, int version, uint32_t positive_size,
                   const struct c_function *functions);
uint32_t library_open(const char *name, uint32_t version);  /* OpenLibrary, while holding the CPU */
void library_close(uint32_t base);

extern uint32_t sysbase_address, dosbase_address;
extern int host_trace, host_strict;
void host_log(const char *format, ...) __attribute__((format(printf, 1, 2)));
_Noreturn void host_fail(const char *format, ...) __attribute__((format(printf, 1, 2)));

/* --- exec, dos and the rest ------------------------------------------------------ */

void exec_init(void);
void dos_init(const char *root, const char *ram);
void misc_init(void);
uint32_t exec_raw_do_fmt(uint32_t format, uint32_t data, uint32_t put, uint32_t put_data);
uint32_t exec_find_task(const char *name);
void exec_put_msg(uint32_t port, uint32_t message);
uint32_t exec_get_msg(uint32_t port);
void exec_reply_msg(uint32_t message);
uint32_t exec_wait_port(uint32_t port);
uint32_t exec_alloc_signal(uint32_t task, int wanted);
void exec_free_signal(uint32_t task, int signal);
uint32_t exec_make_library(uint32_t functions, uint32_t struct_init, uint32_t init, uint32_t size,
                           uint32_t seglist);
uint32_t exec_init_resident(uint32_t resident, uint32_t seglist);
void exec_add_library(uint32_t library);
uint32_t exec_new_task_struct(const char *name, int process, uint32_t stack_size);
void exec_task_gone(struct htask *t);
uint32_t exec_open_device(uint32_t name, uint32_t unit, uint32_t request, uint32_t flags);
uint32_t exec_do_io(uint32_t request);

uint32_t dos_load_seg(const char *amiga_path);
void dos_unload_seg(uint32_t seglist);
uint32_t dos_console_handle(int input);
int dos_run_program(const char *amiga_path, const char *arguments, uint32_t stack_size);
uint32_t dos_new_process(uint32_t tags);
void dos_set_ioerr(uint32_t value);

void glue_init(int trace, int jit);
int glue_daemon_started(void);

/* task field offsets */
#define TC_NODE_TYPE 8
#define TC_NODE_PRI 9
#define TC_NODE_NAME 10
#define TC_FLAGS 14
#define TC_STATE 15
#define TC_IDNESTCNT 16
#define TC_TDNESTCNT 17
#define TC_SIGALLOC 18
#define TC_SIGWAIT 22
#define TC_SIGRECVD 26
#define TC_SIGEXCEPT 30
#define TC_TRAPALLOC 34
#define TC_SPREG 54
#define TC_SPLOWER 58
#define TC_SPUPPER 62
#define TC_MEMENTRY 74
#define TC_USERDATA 88
#define TASK_SIZE 92
#define PR_MSGPORT 92
#define PR_SEGLIST 128
#define PR_STACKSIZE 132
#define PR_TASKNUM 140
#define PR_STACKBASE 144
#define PR_RESULT2 148
#define PR_CURRENTDIR 152
#define PR_CIS 156
#define PR_COS 160
#define PR_CONSOLETASK 164
#define PR_FILESYSTEMTASK 168
#define PR_CLI 172
#define PR_RETURNADDR 176
#define PR_WINDOWPTR 184
#define PR_HOMEDIR 188
#define PR_FLAGS 192
#define PR_EXITCODE 196
#define PR_EXITDATA 200
#define PR_ARGUMENTS 204
#define PR_LOCALVARS 208
#define PR_SHELLPRIVATE 220
#define PR_CES 224
#define PROCESS_SIZE 228
#define CLI_RESULT2 0
#define CLI_SETNAME 4
#define CLI_COMMANDDIR 8
#define CLI_RETURNCODE 12
#define CLI_COMMANDNAME 16
#define CLI_FAILLEVEL 20
#define CLI_PROMPT 24
#define CLI_STANDARDINPUT 28
#define CLI_CURRENTINPUT 32
#define CLI_COMMANDFILE 36
#define CLI_INTERACTIVE 40
#define CLI_BACKGROUND 44
#define CLI_CURRENTOUTPUT 48
#define CLI_DEFAULTSTACK 52
#define CLI_STANDARDOUTPUT 56
#define CLI_MODULE 60
#define CLI_SIZE 64
#define MP_FLAGS 14
#define MP_SIGBIT 15
#define MP_SIGTASK 16
#define MP_MSGLIST 20
#define MSGPORT_SIZE 34
#define MN_REPLYPORT 14
#define MN_LENGTH 18
#define NT_TASK 1
#define NT_DEVICE 3
#define NT_MSGPORT 4
#define NT_MESSAGE 5
#define NT_FREEMSG 6
#define NT_REPLYMSG 7
#define NT_LIBRARY 9
#define NT_PROCESS 13
#define NT_SEMAPHORE 15
#define TS_RUN 2
#define TS_READY 3
#define TS_WAIT 4
#define TS_REMOVED 6
#define LIB_FLAGS 14
#define LIB_NEGSIZE 16
#define LIB_POSSIZE 18
#define LIB_VERSION 20
#define LIB_REVISION 22
#define LIB_IDSTRING 24
#define LIB_SUM 28
#define LIB_OPENCNT 32
#define LIB_SIZE 34

static inline uint32_t bptr(uint32_t address) { return address >> 2; }
static inline uint32_t baddr(uint32_t b) { return b << 2; }

#endif
