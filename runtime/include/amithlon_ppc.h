/* SPDX-License-Identifier: MIT */
/* The PowerPC of Amithlon: what powerpc.library (68k), ppc.elf (native
 * i386 code in the emulator) and amithlon-ppc (the daemon with the PPC
 * CPU, x86-64) share. docs/PPC.md tells the whole story.
 *
 *   68k task ── RunPPC ──► call block in Amiga memory, "run" message
 *                          through the FIFO ──► amithlon-ppc
 *   amithlon-ppc ── a 68k call or the end ──► call block, a request in
 *                          the signal ring, signal 63 to the emulator
 *   the emulator ──► ppc.elf's hook ──► exec Signal() of the 68k task
 *
 * Fields in Amiga memory are big-endian, as the 68k sees them, except the
 * signal ring, which only x86 code touches.
 */
#ifndef AMITHLON_PPC_H
#define AMITHLON_PPC_H

#ifdef __m68k__
typedef unsigned long amithlon_ppc_u32;
#else
#include <stdint.h>
typedef uint32_t amithlon_ppc_u32;
#endif

/* The daemon reads this FIFO; ppc.elf writes to it. */
#define AMITHLON_PPC_FIFO "/run/amithlon-ppc"
#define AMITHLON_PPC_VERSION 1

/* --- messages, ppc.elf to the daemon: 16 bytes each, host order ------------ */

enum amithlon_ppc_message_type {
    AMITHLON_PPC_HELLO = 1,     /* a = control area, b = emulator's pid */
    AMITHLON_PPC_RUN = 2,       /* a = call block: run PPC code */
    AMITHLON_PPC_REPLY = 3,     /* a = call block: the 68k call is done */
    AMITHLON_PPC_BYE = 4,       /* the Amiga resets or the library goes */
    AMITHLON_PPC_SIGNAL = 5,    /* a = TaskPPC, b = signals (from the 68k) */
    AMITHLON_PPC_PUTMSG = 6,    /* a = MsgPortPPC, b = message (PutXMsg) */
    AMITHLON_PPC_KERNEL = 7,    /* a = struct amithlon_ppc_kernel: a PowerUp call from the 68k */
    AMITHLON_PPC_XREPLY = 8,    /* a = MsgPortPPC, b = XMsg of PutXMsgPPC the 68k has replied */
};

struct amithlon_ppc_message {
    amithlon_ppc_u32 type, a, b, c;
};

/* --- the control area, made by powerpc.library ------------------------------ */

#define AMITHLON_PPC_MAGIC 0x50504331u     /* "PPC1" */
#define AMITHLON_PPC_RING 128

struct amithlon_ppc_control {
    /* big-endian, written by the library before HELLO */
    amithlon_ppc_u32 magic;
    amithlon_ppc_u32 version;
    amithlon_ppc_u32 library;           /* PowerPCBase */
    amithlon_ppc_u32 sysbase;
    amithlon_ppc_u32 pool, pool_size;   /* memory for the daemon's own use */
    amithlon_ppc_u32 server;            /* the call block of the library's 68k process */
    amithlon_ppc_u32 cpu_mhz;           /* for GetInfo, 0 = the daemon's choice */
    amithlon_ppc_u32 trace;             /* written by the daemon: the library logs its own steps */
    amithlon_ppc_u32 xreply;            /* the server's 68k port for replies to PutXMsgPPC's messages */
    amithlon_ppc_u32 reserved[6];
    /* host order: Signal(task, mask) requests, daemon to ppc.elf */
    amithlon_ppc_u32 ring_head;         /* the daemon's next entry */
    amithlon_ppc_u32 ring_tail;         /* ppc.elf's next entry */
    struct {
        amithlon_ppc_u32 task, mask;
    } ring[AMITHLON_PPC_RING];
};

/* --- XMsgs of AllocXMsgPPC -------------------------------------------------- */

/* The daemon puts 8 bytes in front of each: this magic and the message's
 * own reply port, a MsgPortPPC. PutXMsgPPC sends the message to the 68k
 * with the server's port (xreply) as its reply port, so that an exec
 * ReplyMsg reaches the server, which puts the reply port back and hands
 * the message to the daemon (AMITHLON_PPC_XREPLY). Exec cannot signal a
 * PPC task itself. */
#define AMITHLON_XMSG_MAGIC 0x584d5347u    /* "XMSG" */
#define AMITHLON_XMSG_HEADER 8u

/* --- a call block: one RunPPC, from the 68k task that waits in it -------- */

enum amithlon_ppc_state {
    AMITHLON_PPC_FREE = 0,
    AMITHLON_PPC_QUEUED = 1,    /* the 68k has asked: run */
    AMITHLON_PPC_RUNNING = 2,   /* the PPC runs it */
    AMITHLON_PPC_CALL68K = 3,   /* the PPC wants "call" run on the 68k */
    AMITHLON_PPC_DONE = 4,      /* finished: "status" and the PPCArgs are written */
};

/* What "call" asks for. */
enum amithlon_ppc_call_kind {
    AMITHLON_PPC_RUN68K = 0,    /* call: a PPCArgs to run on the 68k (Run68K) */
    AMITHLON_PPC_ALLOC = 1,     /* a: size, b: attributes; result: AllocVec's */
    AMITHLON_PPC_FREE_MEMORY = 2, /* a: block, for FreeVec */
};

struct amithlon_ppc_call {
    amithlon_ppc_u32 state;     /* AMITHLON_PPC_* above */
    amithlon_ppc_u32 task;      /* the 68k task to signal */
    amithlon_ppc_u32 mask;      /* with this */
    amithlon_ppc_u32 args;      /* the PPCArgs of RunPPC */
    amithlon_ppc_u32 status;    /* RunPPC's result */
    amithlon_ppc_u32 kind;      /* of the 68k call: AMITHLON_PPC_RUN68K... */
    amithlon_ppc_u32 call;      /* its PPCArgs */
    amithlon_ppc_u32 a, b;      /* or its arguments */
    amithlon_ppc_u32 result;    /* and its result */
    amithlon_ppc_u32 ppc_task;  /* the TaskPPC that runs it (the daemon's) */
    amithlon_ppc_u32 reserved[5];
};

/* --- a PowerUp kernel call from the 68k (ppc.library's ports) ------------- */

/* Big-endian, in Amiga memory. The daemon carries out "function" (a
 * POWERUP_* number of amithlon_powerup.h) with the arguments, as if a PPC
 * task owned by the 68k task "task" had called it, writes the results,
 * sets "done" and signals "mask" to "task". Nothing in it waits. */
/* Functions of struct amithlon_ppc_kernel past PowerUp's own (include/amithlon_powerup.h):
 * powerpc.library's CreatePPCTask from the 68k, args[0] the tags of CreateTaskPPC */
#define AMITHLON_KERNEL_CREATETASKPPC 0x1000u
/* ppc.library's exception hooks: args[0] a buffer of
 * AMITHLON_EXCEPTION_BYTES for PowerUp's ExceptionMsg (version 1) of the
 * last crash of the PPC task the calling 68k task mirrors; result 1 if
 * there was one (it is then forgotten), 0 if not */
#define AMITHLON_KERNEL_EXCEPTION 0x1001u
#define AMITHLON_EXCEPTION_BYTES 636u
/* ppc.library's PPCGetTaskAttrs(PPCTASKINFOTAG_MSGPORT): args[0] the 68k
 * process of a PowerUp task; result its own port, 0 while it does not run */
#define AMITHLON_KERNEL_TASKPORT 0x1002u

struct amithlon_ppc_kernel {
    amithlon_ppc_u32 function;
    amithlon_ppc_u32 args[6];
    amithlon_ppc_u32 result, result2;
    amithlon_ppc_u32 task, mask;
    amithlon_ppc_u32 done;
};

/* A PowerUp port in the pool: a List of messages at 0, the name at 16,
 * the 68k task that owns it at 80 (0 for a PPC task's) and the number of
 * the signal it gets at 84. Messages: a Node, then the reply port 16,
 * data 20, length 24, id 28, type 32 (0 normal, 1 reply). */
#define AMITHLON_PU_PORT_NAME 16
#define AMITHLON_PU_PORT_OWNER68K 80
#define AMITHLON_PU_PORT_SIGNAL 84
#define AMITHLON_PU_PORT_SIZE 88
#define AMITHLON_PU_MSG_SIZE 40

/* --- WarpOS's PPCArgs (powerpc/powerpc.h) ---------------------------------- */

#define PPC_ARGS_CODE 0
#define PPC_ARGS_OFFSET 4
#define PPC_ARGS_FLAGS 8
#define PPC_ARGS_STACKPTR 12
#define PPC_ARGS_STACKSIZE 16
#define PPC_ARGS_REGS 20        /* d0-d7, a0-a6 */
#define PPC_ARGS_FREGS 80       /* fp0-fp7, doubles */
#define PPC_ARGS_SIZE 144

#define PPF_ASYNC 1
#define PPF_LINEAR 2
#define PPF_THROW 4
/* Ours, for ppc.library's PowerUp code: with PPF_LINEAR, r13 (the small
 * data base) comes from PP_REGS[8] (a0, unused then). */
#define AMITHLON_PPF_R13 0x80000000u
/* Ours too: PP_REGS[9-12] (a1-a4) are the PowerUp task's startup message,
 * its data, length and ID (PPCTASKTAG_STARTUP_MSG...), which the task
 * reads back with PPCGetTaskAttr. vbcc's PowerUp startup takes argc,
 * argv and the standard handles from the data. */
#define AMITHLON_PPF_STARTUP 0x40000000u
/* Ours too: the PowerUp task has a message port of its own
 * (PPCTASKTAG_MSGPORT), which amithlon-ppc makes when the task first asks
 * for it with PPCGetTaskAttr and deletes when the run ends. */
#define AMITHLON_PPF_MSGPORT 0x20000000u

#define PPERR_SUCCESS 0
#define PPERR_ASYNCERR 1
#define PPERR_WAITERR 2
#define PPERR_MISCERR 3

/* The PPC entries of powerpc.library's jump table: LVO -300 is the first,
 * one every 6 bytes; their code is a native call with the slot's number. */
#define AMITHLON_PPC_FIRST_LVO 300
/* PowerPCBase fields that amithlon-ppc reads */
#define AMITHLON_PPC_BASE_DOSLIB 38
#define AMITHLON_PPC_BASE_PPCLIB 54     /* ppc.library puts itself there */
#define AMITHLON_PPC_SLOTS 99     /* -300 to -888 */

#endif
