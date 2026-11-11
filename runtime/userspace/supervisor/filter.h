/* SPDX-License-Identifier: GPL-2.0-only */
/* Which of the emulator's system calls stop it for the supervisor.
 *
 * Stopping a task at every system call would be far too slow: the emulator
 * makes thousands a second. A seccomp filter, installed in the emulator's
 * process just before it starts, picks out the few calls the supervisor
 * has to see and lets everything else run without a stop. It is a
 * selection, not a sandbox: every call is allowed.
 */
#define TRACE_IF_EQUAL(value) \
    BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (value), 0, 1), \
    BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_TRACE)
#define LOAD(field) BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, field))
#define ALLOW BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW)

static const struct sock_filter filter_program[] = {
    /* Only 32-bit calls matter: the emulator is a 32-bit program. */
    LOAD(arch),
    BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, AUDIT_ARCH_I386, 1, 0),
    ALLOW,

    LOAD(nr),
    TRACE_IF_EQUAL(I386_OLD_MMAP),      /* memory.h, framebuffer.h */
    TRACE_IF_EQUAL(I386_CLOSE),         /* framebuffer: is /dev/fb0 still open? */
    TRACE_IF_EQUAL(I386_FORK),          /* new tasks, see main.c */
    TRACE_IF_EQUAL(I386_CLONE),
    TRACE_IF_EQUAL(I386_VFORK),
    TRACE_IF_EQUAL(I386_CLONE3),
    TRACE_IF_EQUAL(I386_REBOOT),        /* power.h */
    TRACE_IF_EQUAL(I386_TIME),          /* clock.h */
    TRACE_IF_EQUAL(I386_SETTIMEOFDAY),

    /* ioctl: only the framebuffer requests and five of the sound driver
     * (sound.h). The next 24 instructions are skipped for any other call. */
    BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, I386_IOCTL, 0, 24),
    LOAD(args[1]),
    TRACE_IF_EQUAL(SNDCTL_DSP_SETFRAGMENT),
    TRACE_IF_EQUAL(SNDCTL_DSP_GETISPACE),
    TRACE_IF_EQUAL(SNDCTL_DSP_SETTRIGGER),
    TRACE_IF_EQUAL(MIXER_WRITE(SOUND_MIXER_VOLUME)),
    TRACE_IF_EQUAL(MIXER_WRITE(SOUND_MIXER_PCM)),
    TRACE_IF_EQUAL(FBIOGET_VSCREENINFO),
    TRACE_IF_EQUAL(FBIOPUT_VSCREENINFO),
    TRACE_IF_EQUAL(FBIOGET_FSCREENINFO),
    TRACE_IF_EQUAL(FBIOGETCMAP),
    TRACE_IF_EQUAL(FBIOPUTCMAP),
    TRACE_IF_EQUAL(FBIOPAN_DISPLAY),
    ALLOW,

    ALLOW,
};

/* Called in the child that is about to become the emulator. Returns 0 on
 * success.
 */
static long filter_install(void)
{
    struct sock_fprog program = {
        .len = sizeof(filter_program) / sizeof(filter_program[0]),
        .filter = (struct sock_filter *)filter_program,
    };
    long result = sys(__NR_prctl, PR_SET_NO_NEW_PRIVS, 1);

    if (result)
        return result;
    return sys(__NR_prctl, PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &program);
}

#undef TRACE_IF_EQUAL
#undef LOAD
#undef ALLOW
