/* SPDX-License-Identifier: GPL-2.0-only */
/* The sound card: five requests of Amithlon's sound driver on /dev/dsp0.
 *
 * The driver maps the card's ring buffer, starts the card, and from then on
 * writes one fragment for every fragment the card reports as played. It
 * therefore stays one whole buffer ahead of the card. docs/SOUND.md has the
 * details and the measurements behind the changes made here.
 */
#include <linux/soundcard.h>

/* The driver's devices are /dev/dsp0 and /dev/mixer0, which /soundinit
 * makes the OSS devices of the card it chose: of the first card they are
 * 14:3 and 14:0, of each further card 16 more. */
#define OSS_DSP 3
#define OSS_MIXER 0

static int fd_is_oss(long pid, int fd, unsigned int kind)
{
    char path[48];
    struct stat info;

    if (fd < 0)
        return 0;
    (void)format(path, sizeof(path), "/proc/%ld/fd/%d", pid, fd);
    return sys(__NR_stat, path, &info) == 0 && (info.st_mode & S_IFMT) == S_IFCHR &&
           (info.st_rdev & ~0xf0UL) == DEVICE(14, kind);
}

/* Whenever it opens the card, the driver sets two of its volumes: the OSS
 * "volume", which is ALSA's Master control, to what the AHI preferences
 * say, and that is full; and the OSS "pcm" to full. On a real card full is
 * as loud as the machine gets, and where a control goes above 0 dB (the
 * PCM control of an AC97 codec: +12 dB) it is louder than undistorted.
 *
 * With amithlon.volume=N on the kernel command line the card's volumes are
 * the ones /soundinit has set from that number (sound_init.c), and these
 * two requests of the driver are answered with success and not passed on.
 * Without the option they pass, as on the original.
 */
static int sound_volume_fixed(void)
{
    static int fixed = -1;

    if (fixed < 0)
        fixed = boot_option("amithlon.volume");
    return fixed;
}

/* The end of a sound holds the emulator up for at most the first of these,
 * and no longer once the card has stood still for the second. */
#define DRAIN_LIMIT_MS 400
#define DRAIN_STALLED_MS 60

/* The task whose request to start the card is under way, and whether the
 * card is running because such a request succeeded. */
static const struct task *sound_starting;
static int sound_playing;

/* The task whose request to start the card is under way, for the message
 * in sound_call_exit. */
static const struct task *sound_start_asked;

/* The driver stops the card the moment AHI has handed over the last of a
 * sound, when the card still has a buffer of it to play: the end of every
 * sound was cut off. So the request to stop is held back here, with the
 * driver's task stopped at it, until the card has played what the driver
 * wrote. That is the whole Amiga standing still for up to the length of
 * the buffer, 46 ms, once at the end of a sound.
 *
 * How far the card has to play follows from its position alone. The driver
 * wrote one fragment for each one played, so it has written up to the last
 * fragment boundary the card passed, plus one buffer. Behind that the ring
 * holds old sound, which must not be heard again. An emulated card does
 * not play evenly but takes its sound in steps (QEMU: about 10 ms), so the
 * wait ends as soon as one more step, as large as the largest seen, could
 * go past the end; at least one fragment is always left.
 *
 * The descriptor is the driver's own, duplicated into this process, so
 * that the position can be asked for without the driver. Its thread that
 * asks the same question has been ended before the request to stop.
 */
static void sound_drain(const struct task *task, int fd)
{
    long process = sys(__NR_pidfd_open, task->pid, 0);
    long dsp = process < 0 ? -1 : sys(__NR_pidfd_getfd, process, fd, 0);
    struct audio_buf_info layout;
    struct count_info played;

    if (dsp >= 0 && sys(__NR_ioctl, dsp, SNDCTL_DSP_GETOSPACE, &layout) == 0 && layout.fragsize > 0 &&
        sys(__NR_ioctl, dsp, SNDCTL_DSP_GETOPTR, &played) == 0) {
        int start = played.bytes, before = played.bytes, step = layout.fragsize;
        int end = (start / layout.fragsize + layout.fragstotal) * layout.fragsize;
        unsigned int stalled = 0;

        for (unsigned int ms = 0; ms < DRAIN_LIMIT_MS && played.bytes >= start && played.bytes + step <= end; ++ms) {
            sleep_ms(1);
            if (sys(__NR_ioctl, dsp, SNDCTL_DSP_GETOPTR, &played))
                break;
            if (played.bytes - before > step)
                step = played.bytes - before;
            stalled = played.bytes == before ? stalled + 1 : 0;
            before = played.bytes;
            if (stalled == DRAIN_STALLED_MS)
                break;
        }
    }
    if (dsp >= 0)
        (void)sys(__NR_close, dsp);
    if (process >= 0)
        (void)sys(__NR_close, process);
}

/* The driver opens the card for playing and recording and, before it looks
 * at whether the card can record at all, asks how much there is to read
 * (SNDCTL_DSP_GETISPACE) and gives up if that fails. An OSS driver of 2001
 * answered; ALSA's emulation refuses when the device has no recording
 * side: an HDMI output, many USB DACs, a codec with outputs only. Such a
 * card would be silent. So the question is asked here first, on a copy of
 * the driver's descriptor, and if it fails the driver gets the layout of
 * the playing side with nothing to read. Its next steps find out by
 * themselves that the card cannot record, and it goes on playing only.
 * Returns 1 if the request was answered here.
 */
static int sound_no_recording(struct task *task, int fd, __u32 pointer)
{
    long process = sys(__NR_pidfd_open, task->pid, 0);
    long dsp = process < 0 ? -1 : sys(__NR_pidfd_getfd, process, fd, 0);
    struct audio_buf_info space;
    int answered = 0;

    if (dsp >= 0 && sys(__NR_ioctl, dsp, SNDCTL_DSP_GETISPACE, &space) != 0 &&
        sys(__NR_ioctl, dsp, SNDCTL_DSP_GETOSPACE, &space) == 0) {
        space.fragments = 0;
        space.bytes = 0;
        answered = tracee_write(task->pid, pointer, &space, sizeof(space)) == 0;
    }
    if (dsp >= 0)
        (void)sys(__NR_close, dsp);
    if (process >= 0)
        (void)sys(__NR_close, process);
    if (answered)
        call_cancel(task, 0);
    return answered;
}

/* A task is about to make an ioctl request. Returns 1 if it is one of the
 * few on the sound card that are handled here.
 */
static int sound_ioctl(struct task *task, int fd, __u32 request, __u32 pointer)
{
    int value;

    if (request == SNDCTL_DSP_GETISPACE)
        return fd_is_oss(task->pid, fd, OSS_DSP) && sound_no_recording(task, fd, pointer);
    if (request == MIXER_WRITE(SOUND_MIXER_VOLUME) || request == MIXER_WRITE(SOUND_MIXER_PCM)) {
        /* The driver makes these requests on the dsp device, which OSS
         * allows, although it has /dev/mixer0 open as well. */
        if (!sound_volume_fixed() ||
            (!fd_is_oss(task->pid, fd, OSS_DSP) && !fd_is_oss(task->pid, fd, OSS_MIXER)))
            return 0;
        call_cancel(task, 0);
        return 1;
    }
    if ((request != SNDCTL_DSP_SETFRAGMENT && request != SNDCTL_DSP_SETTRIGGER) ||
        !fd_is_oss(task->pid, fd, OSS_DSP))
        return 0;
    if (request == SNDCTL_DSP_SETFRAGMENT) {
        /* The driver asks for a buffer of at most 3 fragments. Answer
         * "done" without passing the request on: the layout is then the
         * one /soundinit has set for the emulator, which the kernel would
         * otherwise cut down to those 3 fragments. sound_init.c explains
         * why 3 is the one number it must not be. */
        call_cancel(task, 0);
    } else if (tracee_read(task->pid, pointer, &value, sizeof(value)) == 0) {
        if (value & PCM_ENABLE_OUTPUT)
            sound_start_asked = task;
        if (value & PCM_ENABLE_OUTPUT) {
            sound_starting = task;
        } else if (sound_playing) {
            sound_playing = 0;
            sound_drain(task, fd);
        }
    }
    return 1;
}

/* The driver maps the card's playing buffer with PROT_WRITE and, in the
 * full duplex mode (0x001C0001), its recording buffer with PROT_READ, both
 * shared. Which buffer a mapping gets is decided by those flags: ALSA's
 * OSS emulation gives a mapping that may be written the playing buffer.
 * The 68k side of the driver then writes into the recording buffer anyway
 * (it starts with a byte at its beginning), and the emulator, whose store
 * to a read-only page it does not expect, dies of the fault. So right
 * after the mapping is made the task is made to call mprotect on it with
 * PROT_READ | PROT_WRITE, which the kernel allows because the descriptor is
 * open for both: the mapping stays the recording buffer and becomes
 * writable. What is written there the card overwrites with what it records.
 */
#define I386_MPROTECT 125

static void sound_mmap_entry(struct task *task, const struct old_mmap *request)
{
    task->record_map_length = 0;
    if (request->protection == PROT_READ && (request->flags & MAP_SHARED) && request->length &&
        fd_is_oss(task->pid, request->fd, OSS_DSP))
        task->record_map_length = request->length;
}

/* At the end of that mmap: the task goes back to its int $0x80 with the
 * registers of an mprotect. Returns 1 if it did. */
static int sound_mmap_exit(struct task *task, long result)
{
    struct user_regs_struct regs;
    unsigned char instruction[2];
    unsigned long length = task->record_map_length;

    task->record_map_length = 0;
    if (!length || (unsigned long)result >= (unsigned long)-4095L)
        return 0;
    if (ptrace(PTRACE_GETREGS, task->pid, 0, &regs) < 0 ||
        tracee_read(task->pid, (__u32)(regs.rip - 2), instruction, 2) ||
        instruction[0] != 0xcd || instruction[1] != 0x80) {
        print("supervisor: the sound card's recording buffer stays read-only\n");
        return 0;
    }
    task->injected_regs = regs;
    task->injected_regs.rax = (unsigned long)result;
    regs.rip -= 2;
    regs.rax = I386_MPROTECT;
    regs.orig_rax = I386_MPROTECT;
    regs.rbx = (unsigned long)result;
    regs.rcx = length;
    regs.rdx = PROT_READ | PROT_WRITE;
    if (ptrace(PTRACE_SETREGS, task->pid, 0, &regs) < 0)
        fatal("could not change a task's registers");
    task->injected = 1;
    return 1;
}

/* A system call stop while the call sound_mmap_exit made is due. Returns 1
 * if it is that call's: at its entry nothing is to be done, at its exit
 * the task's own registers come back, with the result of its mmap.
 *
 * It need not be. A signal (the timer's) can come before the task gets
 * back to its int $0x80, and then its handler runs first, with every
 * signal blocked, and makes calls of its own. Taking one of those for the
 * mprotect put the mmap's registers back in the middle of the handler: its
 * sigreturn never came, and the emulator went on with every signal
 * blocked, until its next wait for one (sigsuspend) never ended. MKD
 * DeathTrial hung so, when it started its music, in about one run of
 * three. The call is the injected one only at the address of that int
 * $0x80 and with its number. */
static int sound_injected_stop(struct task *task, long result)
{
    struct user_regs_struct regs;

    if (ptrace(PTRACE_GETREGS, task->pid, 0, &regs) < 0)
        fatal("could not read a task's registers");
    if (regs.orig_rax != I386_MPROTECT || regs.rip != task->injected_regs.rip)
        return 0;
    if (task->injected == 1) {
        task->injected = 2;
        return 1;
    }
    if (result)
        print("supervisor: making the sound card's recording buffer writable failed (%ld)\n", result);
    if (ptrace(PTRACE_SETREGS, task->pid, 0, &task->injected_regs) < 0)
        fatal("could not change a task's registers");
    task->injected = 0;
    return 1;
}

/* amithlon.sound_trace: the driver's requests on the card that the filter
 * selects, in order, with their results (for finding out what it does;
 * its own messages go nowhere). */
static const struct task *sound_traced;
static char sound_traced_what[48];

static int sound_starts(const char *text, const char *start)
{
    while (*start)
        if (*text++ != *start++)
            return 0;
    return 1;
}

static int sound_contains(const char *text, const char *part)
{
    for (; *text; ++text)
        if (sound_starts(text, part))
            return 1;
    return 0;
}

static void sound_trace_entry(struct task *task, unsigned long number, const __u64 *arguments)
{
    static int on = -1;
    int fd = (int)arguments[0], value = 0;
    struct old_mmap request;

    if (on < 0)
        on = boot_option("amithlon.sound_trace") ? 1 : 0;
    if (!on)
        return;
    if (number == I386_OLD_MMAP) {
        if (tracee_read(task->pid, (__u32)arguments[0], &request, sizeof(request)) ||
            !fd_is_oss(task->pid, request.fd, OSS_DSP))
            return;
        (void)format(sound_traced_what, sizeof(sound_traced_what), "mmap(%d, length %d, prot %d)",
                     request.fd, (int)request.length, (int)request.protection);
    } else if (number == I386_CLOSE) {
        if (!fd_is_oss(task->pid, fd, OSS_DSP) && !fd_is_oss(task->pid, fd, OSS_MIXER))
            return;
        (void)format(sound_traced_what, sizeof(sound_traced_what), "close(%d)", fd);
    } else if (number == I386_IOCTL) {
        __u32 request_number = (__u32)arguments[1];

        if (!fd_is_oss(task->pid, fd, OSS_DSP) && !fd_is_oss(task->pid, fd, OSS_MIXER))
            return;
        (void)tracee_read(task->pid, (__u32)arguments[2], &value, sizeof(value));
        (void)format(sound_traced_what, sizeof(sound_traced_what), "ioctl(%d, %x, %x)", fd,
                     (int)request_number, value);
    } else if (number == 5 /* open */) {
        char path[16];

        path[0] = 0;
        if (tracee_read(task->pid, (__u32)arguments[0], path, sizeof(path)) ||
            (!sound_starts(path, "/dev/dsp") && !sound_starts(path, "/dev/mixer")))
            return;
        path[sizeof(path) - 1] = 0;
        (void)format(sound_traced_what, sizeof(sound_traced_what), "open(%s, %x)", path,
                     (unsigned int)arguments[1]);
    } else {
        return;
    }
    sound_traced = task;
}

/* After a failed open of the card: what of the emulator still has it, its
 * mappings and the threads with their system calls. */
static void sound_trace_holders(long pid)
{
    char path[48], text[4096], *line, *end;
    long fd, length;
    int thread;
    static int dumps;

    if (dumps++ >= 2)
        return;

    (void)format(path, sizeof(path), "/proc/%ld/maps", pid);
    fd = sys(__NR_open, path, O_RDONLY, 0);
    length = fd < 0 ? 0 : sys(__NR_read, fd, text, sizeof(text) - 1);
    if (fd >= 0)
        (void)sys(__NR_close, fd);
    text[length > 0 ? length : 0] = 0;
    for (line = text; *line; line = end) {
        for (end = line; *end && *end != '\n'; ++end)
            ;
        if (*end)
            *end++ = 0;
        if (sound_contains(line, "dsp") || sound_contains(line, "snd"))
            print("supervisor: sound:   mapped %s\n", line);
    }
    for (thread = (int)pid - 16; thread < (int)pid + 64; ++thread) {
        static const char *const what[] = {"comm", "syscall", "wchan", "stack"};
        unsigned int i;

        for (i = 0; i < sizeof(what) / sizeof(what[0]); ++i) {
            (void)format(path, sizeof(path), "/proc/%d/%s", thread, what[i]);
            fd = sys(__NR_open, path, O_RDONLY, 0);
            if (fd < 0)
                break;
            length = sys(__NR_read, fd, text, 200);
            (void)sys(__NR_close, fd);
            text[length > 0 ? length : 0] = 0;
            for (end = text; *end; ++end)
                if (*end == '\n')
                    *end = '|';
            print("supervisor: sound:   process %d %s: %s\n", thread, what[i], text);
        }
    }
}

/* A traced system call of the task has ended with this result. */
static void sound_call_exit(const struct task *task, long result)
{
    if (task == sound_traced) {
        sound_traced = 0;
        print("supervisor: sound: task %d %s = %ld\n", (int)task->pid, sound_traced_what, result);
        if (result < 0 && sound_starts(sound_traced_what, "open(/dev/dsp"))
            sound_trace_holders(task->pid);
    }
    /* The driver of 2001 (update 1.31), as it was before ahi_driver_fix.py:
     * when AHI_FreeAudio finds the card playing it means to stop it, but
     * passes the request to trigger() on the stack instead of in %eax, and
     * the stop becomes a start of a card with nothing mapped. ALSA refuses
     * it (EPIPE); then the emulator dies (MadWizards' Cruel karma forms).
     * Only said here. */
    if (task == sound_start_asked) {
        static int told;

        sound_start_asked = 0;
        if (result == -EPIPE && !told++)
            print("supervisor: the sound driver started the card without its buffers (EPIPE): the bug of "
                  "amithlon.elf that ahi_driver_fix.py fixes; the emulator may now die\n");
    }
    if (task == sound_starting) {
        sound_starting = 0;
        sound_playing = result == 0;
    }
}
